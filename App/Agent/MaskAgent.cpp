#include "MaskAgent.h"
#include "Canvas/Artwork.h"
#include <iiFileProvider>
#include <cmath>
#include <istream>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <type_traits>

namespace congregation::native {
namespace {
using Value = ii::json::Value;
using Object = Value::Object;

// Read an optional JSON member without coercing the containing value.
const Value* member(const Value& value, std::string_view key) {
    auto found = value.find(key);
    return found ? &found->get() : nullptr;
}

// Require nonempty UTF-8 text for identities and filesystem paths.
std::string text(const Value& value, std::string_view key) {
    const auto* entry = member(value, key);
    const auto result = entry ? entry->get<std::string>() : std::unexpected(ii::json::ValueError{});
    if (!result || result->get().empty()) throw std::invalid_argument("Missing or invalid " + std::string(key));
    return result->get();
}

// Accept JSON integer or real numbers, but reject booleans and non-finite values.
double number(const Value& value, std::string_view key) {
    const auto* entry = member(value, key);
    if (!entry) throw std::invalid_argument("Missing " + std::string(key));
    const auto result = std::visit([](const auto& item) -> double {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_arithmetic_v<T> && !std::is_same_v<T, bool>) return static_cast<double>(item);
        else return std::numeric_limits<double>::quiet_NaN();
    }, entry->storage());
    if (!std::isfinite(result)) throw std::invalid_argument("Invalid " + std::string(key));
    return result;
}

// Require an actual JSON boolean for state-changing options.
bool boolean(const Value& value, std::string_view key) {
    const auto* entry = member(value, key);
    const auto result = entry ? entry->get<bool>() : std::unexpected(ii::json::ValueError{});
    if (!result) throw std::invalid_argument("Missing or invalid " + std::string(key));
    return result->get();
}

// A failed operation is an ordinary protocol result, not a process crash.
Value failure(std::string error) {
    return Value(Object{{"ok", Value(false)}, {"error", Value(std::move(error))}});
}

// Remember the source's bytes so an explicit save cannot overwrite a later edit.
std::string digest(const std::filesystem::path& path) {
    return iiFileProvider::native::sha256(iiFileProvider::native::File::read(path));
}
} // namespace

// Keep mutable session state and file conflict tracking behind the public API.
struct MaskAgentSession::Impl final {
    // Give the document owner an isolated working directory for its lifetime.
    explicit Impl(const std::filesystem::path& root) : temporary(root) {
        if (!temporary.isValid()) throw std::runtime_error("Cannot create an isolated agent workspace");
        artwork = std::make_unique<Artwork>(temporary.path());
    }

    // Report only durable document state and the current session's edit target.
    Value state() const {
        const auto* layer = iiSharedCanvas::findLayer(artwork->document(), artwork->selected());
        const auto* appearance = layer ? &iiSharedCanvas::layerProperties(*layer).appearance : nullptr;
        Value::Array layers;
        layers.reserve(artwork->document().layers.size());
        for (const auto& item : artwork->document().layers) {
            const auto& properties = iiSharedCanvas::layerProperties(item);
            layers.emplace_back(Object{{"id", Value(properties.id)}, {"name", Value(properties.name)},
                {"artwork", Value(iiSharedCanvas::layerRole(item) == iiSharedCanvas::LayerRole::Artwork)},
                {"has_mask", Value(properties.appearance.rasterMask.has_value())},
                {"clipped", Value(properties.appearance.clippedToBelow)}});
        }
        return Value(Object{{"document_open", Value(!artwork->recovery().empty())},
                            {"layer_id", Value(artwork->selected())},
                            {"layers", Value(std::move(layers))},
                            {"mask_selected", Value(artwork->layer_mask_selected())},
                            {"has_mask", Value(appearance && appearance->rasterMask.has_value())},
                            {"clipped", Value(appearance && appearance->clippedToBelow)},
                            {"can_undo", Value(artwork->can_undo())},
                            {"can_redo", Value(artwork->can_redo())},
                            {"revision", Value(artwork->revision())}});
    }

    iiFileProvider::native::TemporaryDirectory temporary;
    std::unique_ptr<Artwork> artwork;
    std::filesystem::path saved_path;
    std::string saved_digest;
    std::uint64_t saved_revision = 0;
};

// Construct and destroy the isolated document owner with the session.
MaskAgentSession::MaskAgentSession(const std::filesystem::path& temporary_root)
    : impl_(std::make_unique<Impl>(temporary_root)) {}
MaskAgentSession::~MaskAgentSession() = default;

// Validate a requested operation, apply it through Artwork, and return its state.
Value MaskAgentSession::invoke(const Value& request) {
    try {
        const auto method = text(request, "method");
        const Value empty{Object{}};
        const auto* supplied = member(request, "params");
        const auto& params = supplied ? *supplied : empty;
        if (!params.get<Object>()) throw std::invalid_argument("params must be an object");
        auto& art = *impl_->artwork;
        if (method != "open" && method != "state" && art.recovery().empty())
            return failure("Open a document before editing");
        bool success = true;
        if (method == "open") {
            if (!art.recovery().empty() && art.revision() != impl_->saved_revision)
                return failure("Save the current agent document before opening another");
            const auto path = native_path(text(params, "path"));
            const auto before = digest(path);
            auto next = std::make_unique<Artwork>(impl_->temporary.path());
            if (!next->open(path)) return failure(next->error());
            const auto after = digest(path);
            if (before != after) return failure("The source changed while it was opened");
            impl_->saved_path = std::filesystem::weakly_canonical(path);
            impl_->saved_digest = after;
            impl_->saved_revision = next->revision();
            impl_->artwork = std::move(next);
        } else if (method == "state") {
            // State inspection has no side effects.
        } else if (method == "select_layer") {
            success = art.select(text(params, "layer_id"));
        } else if (method == "select_layer_mask") {
            success = art.select_layer_mask(text(params, "layer_id"));
        } else if (method == "create_layer_mask") {
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            success = art.create_layer_mask(static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "remove_layer_mask") {
            success = art.remove_layer_mask();
        } else if (method == "set_clipping_mask") {
            success = art.set_clipping_mask(boolean(params, "enabled"));
        } else if (method == "select_rectangle") {
            success = art.set_selection(iiSharedCanvas::SelectionGeometry::Rectangle,
                {number(params, "x1"), number(params, "y1")}, {number(params, "x2"), number(params, "y2")});
        } else if (method == "paint_layer_mask") {
            if (!art.layer_mask_selected()) return failure("Select a layer mask before painting");
            const auto x1 = number(params, "x1"), y1 = number(params, "y1");
            const auto x2 = number(params, "x2"), y2 = number(params, "y2");
            const auto size = number(params, "size"), color = number(params, "argb");
            if (size <= 0 || color < 0 || color > std::numeric_limits<std::uint32_t>::max() || std::floor(color) != color)
                throw std::invalid_argument("Invalid brush size or ARGB color");
            iiSharedCanvas::BitmapBrush brush;
            brush.size = size; brush.argb = static_cast<std::uint32_t>(color);
            success = art.begin({x1, y1}, 1, brush) && art.end({x2, y2}, 1);
            if (!success) art.cancel();
        } else if (method == "undo") {
            success = art.undo();
        } else if (method == "redo") {
            success = art.redo();
        } else if (method == "save") {
            const auto path = std::filesystem::weakly_canonical(native_path(text(params, "path")));
            if (art.stroke_active()) return failure("Finish the current stroke before saving");
            const auto encoded = iiSharedCanvas::encodeIisc(art.document());
            if (!encoded.ok()) return failure("Cannot encode the canonical document");
            const std::string_view desired{reinterpret_cast<const char*>(encoded.bytes.data()), encoded.bytes.size()};
            if (path == impl_->saved_path) {
                const auto expected = iiFileProvider::native::File::read(path);
                if (iiFileProvider::native::sha256(expected) != impl_->saved_digest)
                    return failure("The source changed since it was opened; save to another path");
                // The file provider checks the expected bytes again while
                // replacing the file, rather than relying on a prior stat.
                iiFileProvider::native::File::update(path, expected, desired);
            } else {
                success = art.save(path);
            }
            if (success) {
                impl_->saved_path = path; impl_->saved_digest = iiFileProvider::native::sha256(desired);
                impl_->saved_revision = art.revision();
            }
        } else {
            return failure("Unknown mask agent method");
        }
        if (!success) return failure(art.error().empty() ? "The operation could not be completed" : art.error());
        return Value(Object{{"ok", Value(true)}, {"result", impl_->state()}});
    } catch (const std::exception& error) {
        return failure(error.what());
    }
}

// Keep protocol responses separate from diagnostics for stdio clients.
bool serve_mask_agent(std::istream& input, std::ostream& output, const std::filesystem::path& temporary_root) {
    try {
        MaskAgentSession session(temporary_root);
        std::string line;
        while (std::getline(input, line)) {
            const auto parsed = ii::json::parse(line, {.input_bytes = 1024 * 1024});
            const auto response = parsed ? session.invoke(*parsed) : failure("Invalid JSON request");
            const auto encoded = ii::json::stringify(response);
            if (!encoded) return false;
            output << *encoded << '\n' << std::flush;
            if (!output) return false;
        }
        return input.eof();
    } catch (...) {
        return false;
    }
}
} // namespace congregation::native
