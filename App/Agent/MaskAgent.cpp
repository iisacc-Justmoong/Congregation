#include "MaskAgent.h"
#include "LayerAlignmentAgent.h"
#include "Canvas/Artwork.h"
#include "Canvas/SnapLayerTargets.h"
#include "Canvas/SnapSolver.h"
#include "Canvas/SnapSettings.h"
#include "Tools/BrushLimits.h"
#include "Canvas/LayerCssExport.h"
#include "Canvas/LayerSvgExport.h"
#include "Canvas/LayerQuickExport.h"
#include "Canvas/LayerQuickExportFiles.h"
#if CONGREGATION_DESKTOP_SEMANTIC
#include "Application/ObjectMaskJob.h"
#include "Application/SemanticSelectionJob.h"
#include "Canvas/SelectionStoragePolicy.h"
#endif
#include "Canvas/SelectionColorExpansion.h"
#include "Canvas/SelectionEdgesPolicy.h"
#include "Canvas/SelectionCropBounds.h"
#if CONGREGATION_DESKTOP_PRINT
#include "Print/PrintInvocation.h"
#include "Print/PrintResources.h"
#include "Print/PrintSnapshot.h"
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
#include "Application/DocumentWorkspace.h"
#include "Application/PixelRatioSession.h"
#include "Application/BrushPresetSession.h"
#include "Application/BrushPresetRuntime.h"
#include "Application/PatternPresetSession.h"
#include "Application/CustomShapePresetSession.h"
#include "Canvas/SampledBrush.h"
#include "Canvas/PatternCapture.h"
#include "Application/WorkspaceHistoryPurge.h"
#endif
#include "Timeline/LayerIsolationFilter.h"
#if CONGREGATION_LAYER_NAME_FILTER
#include "Timeline/LayerNameFilter.h"
#endif
#include <Document/LayerLayout.h>
#include <iiFileProvider>
#include <algorithm>
#include <array>
#include <cmath>
#include <istream>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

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

// Decode explicit visual identities without coercion. The bounded array is
// caller-owned; Artwork validates uniqueness and document membership.
std::vector<std::string> layer_ids(const Value& value, std::string_view key) {
    const auto* entry = member(value, key);
    const auto items = entry ? entry->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
    if (!items || items->get().empty() || items->get().size() > 10000)
        throw std::invalid_argument("Missing or invalid " + std::string(key));
    std::vector<std::string> result; result.reserve(items->get().size());
    for (const auto& item : items->get()) {
        const auto id = item.get<std::string>();
        if (!id || id->get().empty()) throw std::invalid_argument("Invalid layer identity");
        result.push_back(id->get());
    }
    return result;
}

// Copy explicit bounded PNG input from the caller. Validate the header and
// decoded extent before invoking a codec; no ambient clipboard is consulted.
std::vector<std::uint8_t> paste_png_bytes(const Value& value) {
    const auto* entry = member(value, "png");
    const auto items = entry ? entry->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
    if (!items || items->get().size() < 24 || items->get().size() > 131072)
        throw std::invalid_argument("Invalid PNG byte count");
    std::vector<std::uint8_t> bytes; bytes.reserve(items->get().size());
    for (const auto& item : items->get()) {
        const auto byte = std::visit([](const auto& raw) -> std::int64_t {
            using T = std::decay_t<decltype(raw)>;
            if constexpr (std::is_same_v<T, std::int64_t>) return raw;
            else if constexpr (std::is_same_v<T, std::uint64_t>) return raw <= 255 ? std::int64_t(raw) : -1;
            else return -1;
        }, item.storage());
        if (byte < 0 || byte > 255) throw std::invalid_argument("Invalid PNG byte");
        bytes.push_back(static_cast<std::uint8_t>(byte));
    }
    constexpr std::array<std::uint8_t, 16> header{137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82};
    if (!std::equal(header.begin(), header.end(), bytes.begin())) throw std::invalid_argument("Expected a PNG image");
    const auto word = [&](std::size_t offset) {
        return (std::uint32_t(bytes[offset]) << 24) | (std::uint32_t(bytes[offset + 1]) << 16) |
               (std::uint32_t(bytes[offset + 2]) << 8) | std::uint32_t(bytes[offset + 3]);
    };
    const auto width = word(16), height = word(20);
    if (!width || !height || std::uint64_t(width) * height > 4ULL * 1024 * 1024)
        throw std::invalid_argument("PNG dimensions exceed the agent image budget");
    return bytes;
}

// Preserve exact on-disk rational components; JSON booleans, reals, zero and
// out-of-range integers are rejected rather than rounded or coerced.
std::uint32_t positive_component(const Value& value, std::string_view key) {
    const auto* entry = member(value, key);
    if (!entry) throw std::invalid_argument("Missing " + std::string(key));
    const auto component = std::visit([](const auto& item) -> std::uint64_t {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, std::int64_t>) return item > 0 ? std::uint64_t(item) : 0;
        else if constexpr (std::is_same_v<T, std::uint64_t>) return item;
        else return 0;
    }, entry->storage());
    if (!component || component > std::numeric_limits<std::uint32_t>::max())
        throw std::invalid_argument("Invalid " + std::string(key));
    return static_cast<std::uint32_t>(component);
}

// A failed operation is an ordinary protocol result, not a process crash.
Value failure(std::string error) {
    return Value(Object{{"ok", Value(false)}, {"error", Value(std::move(error))}});
}

// Remember the source's bytes so an explicit save cannot overwrite a later edit.
std::string digest(const std::filesystem::path& path) {
    return iiFileProvider::native::sha256(iiFileProvider::native::File::read(path));
}
// Preserve integer tokens without floating-point conversion or bool coercion.
std::uint64_t unsigned_integer(const Value& value, std::string_view key) {
    const auto* entry = member(value, key);
    if (!entry) throw std::invalid_argument("Missing " + std::string(key));
    if (auto number = entry->get<std::uint64_t>()) return number->get();
    if (auto number = entry->get<std::int64_t>(); number && number->get() >= 0)
        return static_cast<std::uint64_t>(number->get());
    throw std::invalid_argument("Invalid " + std::string(key));
}

#if CONGREGATION_DESKTOP_DOCUMENTS
std::string_view document_status(ii::document::Status status) {
    using S=ii::document::Status;
    switch(status) {
    case S::ok:return "ok"; case S::pending:return "pending"; case S::completed:return "completed";
    case S::cancelled:return "cancelled"; case S::failed:return "failed"; case S::invalid:return "invalid";
    case S::not_found:return "not_found"; case S::duplicate:return "duplicate"; case S::busy:return "busy";
    case S::stale:return "stale"; case S::changed:return "changed";
    }
    return "invalid";
}
std::string_view document_effect(ii::document::EffectKind effect) {
    using E=ii::document::EffectKind;
    switch(effect) {
    case E::none:return "none"; case E::decide_close:return "decide_close"; case E::decide_revert:return "decide_revert";
    case E::save:return "save"; case E::save_copy:return "save_copy"; case E::revert:return "revert";
    }
    return "none";
}
// Return owned metadata and opaque effect tokens; the agent retains no GUI
// window, file handle or pointer through the serialized response.
Value document_value(const ii::document::Result& state,const DocumentWorkspaceState& workspace) {
    Value::Array documents,recent,closed;
    for(const auto& document:state.documents) {
        const auto owner=std::ranges::find(workspace.documents,document.id,&WorkspaceDocument::id);
        auto name=owner==workspace.documents.end() ? std::string{} : owner->display_name;
        if(!document.path.empty()) name=path_text(native_path(document.path).filename());
        if(name.empty()) name="Untitled";
        documents.emplace_back(Object{{"id",Value(document.id)},{"path",Value(document.path)},
            {"name",Value(name)},{"dirty",Value(document.dirty)},{"revision",Value(document.revision)}});
    }
    for(const auto& path:state.recent) recent.emplace_back(path);
    for(const auto& id:state.closed) closed.emplace_back(id);
    return Value(Object{{"status",Value(document_status(state.status))},{"active",Value(state.active)},
        {"documents",Value(std::move(documents))},{"recent",Value(std::move(recent))},
        {"closed",Value(std::move(closed))},
        {"effect",Value(Object{{"kind",Value(document_effect(state.effect.kind))},
            {"token",Value(state.effect.token)},{"document_id",Value(state.effect.document_id)},
            {"path",Value(state.effect.path)},{"revision",Value(state.effect.revision)}})}});
}
bool successful_document_status(ii::document::Status status) {
    using S=ii::document::Status;
    return status==S::ok || status==S::pending || status==S::completed || status==S::cancelled;
}

// Return detached metadata only; image pixels and storage handles stay in
// this independent agent's explicitly created private workspace.
Value brush_preset_value(const BrushPresetSessionState& state, const std::string& selected) {
    Value::Array entries;
    entries.reserve(state.entries.size());
    for (const auto& entry : state.entries)
        entries.emplace_back(Object{{"id", Value(entry.id)}, {"name", Value(entry.preset.name)},
            {"width", Value(std::uint64_t(entry.preset.tip.width))},
            {"height", Value(std::uint64_t(entry.preset.tip.height))}});
    return Value(Object{{"entries", Value(std::move(entries))}, {"generation", Value(state.generation)},
                        {"selected_id", Value(selected)}});
}

// Publish only detached catalog metadata; pixel storage remains owned by this
// explicitly constructed agent workspace and is never borrowed from a GUI.
Value pattern_preset_value(const PatternPresetSessionState& state) {
    Value::Array entries;
    entries.reserve(state.entries.size());
    for (const auto& entry : state.entries)
        entries.emplace_back(Object{{"id", Value(entry.id)}, {"name", Value(entry.name)},
            {"width", Value(std::uint64_t(entry.tile.width))}, {"height", Value(std::uint64_t(entry.tile.height))}});
    return Value(Object{{"entries", Value(std::move(entries))}, {"generation", Value(state.generation)}});
}

// Expose detached names and dimensions only; geometry stays in this session's
// explicitly owned catalog and is never borrowed from another window.
Value shape_preset_value(const CustomShapePresetSessionState& state) {
    Value::Array entries;
    entries.reserve(state.entries.size());
    for (const auto& entry : state.entries)
        entries.emplace_back(Object{{"id", Value(entry.id)}, {"name", Value(entry.name)},
            {"width", Value(std::uint64_t(entry.shape.asset.viewport.width))},
            {"height", Value(std::uint64_t(entry.shape.asset.viewport.height))}});
    return Value(Object{{"entries", Value(std::move(entries))}, {"generation", Value(state.generation)}});
}

// Serialize only detached preset values and the generation needed to reject
// a stale later request. The session never exposes the GUI's settings owner.
Value pixel_ratio_value(const PixelRatioSessionState& state) {
    Value::Array entries;
    entries.reserve(state.entries.size());
    for (const auto& entry : state.entries)
        entries.emplace_back(Object{{"id",Value(entry.id)},{"name",Value(entry.name)},
            {"numerator",Value(std::uint64_t(entry.numerator))},
            {"denominator",Value(std::uint64_t(entry.denominator))},{"builtin",Value(entry.builtin)}});
    return Value(Object{{"entries",Value(std::move(entries))},{"generation",Value(state.generation)}});
}
#endif
} // namespace

// Keep mutable session state and file conflict tracking behind the public API.
struct MaskAgentSession::Impl final {
    // Give the document owner an isolated working directory for its lifetime.
    explicit Impl(const std::filesystem::path& root) : temporary(root)
#if CONGREGATION_DESKTOP_DOCUMENTS
        , workspace(temporary.path()), fallback(std::make_unique<Artwork>(temporary.path())), artwork(fallback.get()),
          pixel_ratios{temporary.path() / "pixel-ratios.json", default_pixel_ratio_catalog()},
          brush_presets{temporary.path() / "brush-presets.json"},
          pattern_presets{temporary.path() / "pattern-presets.json"},
          shape_presets{temporary.path() / "shape-presets.json"}
#endif
    {
        if (!temporary.isValid()) throw std::runtime_error("Cannot create an isolated agent workspace");
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (auto loaded = execute_pixel_ratio_session(pixel_ratios, {}); !loaded)
            throw std::runtime_error(loaded.error());
        if (auto loaded = execute_brush_preset_session(brush_presets, {}); !loaded)
            throw std::runtime_error(loaded.error());
        if (auto loaded = execute_pattern_preset_session(pattern_presets, {}); !loaded)
            throw std::runtime_error(loaded.error());
        if (auto loaded = execute_custom_shape_preset_session(shape_presets, {}); !loaded)
            throw std::runtime_error(loaded.error());
#endif
#if !CONGREGATION_DESKTOP_DOCUMENTS
        artwork = std::make_unique<Artwork>(temporary.path());
#endif
        artwork->pixel_selection_applied = [this] { selection_edges_visible = true; };
    }

#if CONGREGATION_DESKTOP_DOCUMENTS
    // The workspace owns every opened Artwork. A close result keeps former
    // owners alive until this pointer has been rebound by the caller.
    void bind_active() {
        auto* selected=active_workspace_artwork(workspace);
        auto* next=selected ? selected : fallback.get();
        if(artwork==next) return;
        artwork=next;
        auto* current=artwork;
        artwork->pixel_selection_applied=[this,current] { if(artwork==current) selection_edges_visible=true; };
        layer_isolation=false;
#if CONGREGATION_LAYER_NAME_FILTER
        layer_name_query.reset();
#endif
    }
#endif

    // Report durable document state and this independent session's view and selection state.
    Value state() const {
        const auto* layer = iiSharedCanvas::findLayer(artwork->document(), artwork->selected());
        const auto* appearance = layer ? &iiSharedCanvas::layerProperties(*layer).appearance : nullptr;
        Value::Array layers;
        std::vector<LayerFilterRow> ordered_rows;
        const auto& document_layers = artwork->document().layers;
        ordered_rows.reserve(document_layers.size());
        for (auto item = document_layers.rbegin(); item != document_layers.rend(); ++item)
            ordered_rows.push_back({iiSharedCanvas::layerProperties(*item).id, false});
        Value::Array visible_layers, selected_layer_ids;
        const auto selected = artwork->selected_layers();
        for (const auto& id : selected) selected_layer_ids.emplace_back(id);
        auto indexes = visible_layer_rows(ordered_rows, layer_isolation, std::span<const std::string>(selected));
#if CONGREGATION_LAYER_NAME_FILTER
        if (layer_name_query) {
            std::vector<LayerNameRow> names;
            names.reserve(document_layers.size());
            for (auto item = document_layers.rbegin(); item != document_layers.rend(); ++item) {
                const auto& properties = iiSharedCanvas::layerProperties(*item);
                names.push_back({properties.id, properties.name, false});
            }
            auto matches = matching_layer_rows(names, *layer_name_query);
            if (!matches) throw std::runtime_error(matches.error());
            indexes = std::move(*matches);
        }
#endif
        for (const auto index : indexes)
            visible_layers.emplace_back(std::string(ordered_rows[index].id));
        Value::Array groups;
        for (const auto& group : artwork->document().relations.groups.groups()) {
            groups.emplace_back(Object{{"id", Value(group.id)}, {"name", Value(group.name)},
                {"parent_id", Value(group.parentId)}, {"visible", Value(group.visible)},
                {"has_mask", Value(group.mask.has_value())},
                {"mask_enabled", Value(group.mask && group.mask->enabled)},
                {"empty_above_layer", Value(group.emptyAboveLayerId)},
                {"mode", Value(group.mode == iiSharedCanvas::LayerGroupMode::PassThrough ? "pass_through" : "isolated")}});
        }
        layers.reserve(artwork->document().layers.size());
        for (const auto& item : artwork->document().layers) {
            const auto& properties = iiSharedCanvas::layerProperties(item);
            layers.emplace_back(Object{{"id", Value(properties.id)}, {"name", Value(properties.name)},
                {"group_id", Value(std::string(artwork->document().relations.groups.groupOf(properties.id)))},
                {"artwork", Value(iiSharedCanvas::layerRole(item) == iiSharedCanvas::LayerRole::Artwork)},
                {"has_mask", Value(properties.appearance.rasterMask.has_value())},
                {"has_vector_mask", Value(properties.appearance.vectorMask.has_value())},
                {"vector_mask_enabled", Value(properties.appearance.vectorMask && properties.appearance.vectorMask->enabled)},
                {"clipped", Value(properties.appearance.clippedToBelow)}});
        }
        return Value(Object{{"document_open", Value(!artwork->recovery().empty())},
                            {"layer_id", Value(artwork->selected())},
                            {"selected_layer_ids", Value(std::move(selected_layer_ids))},
                            {"layers", Value(std::move(layers))},
                            {"groups", Value(std::move(groups))},
                            {"layer_isolation", Value(layer_isolation)},
                            {"has_copied_layer_style", Value(copied_layer_style.has_value())},
                            {"selection_edges_visible", Value(selection_edges_visible)},
                            {"view_flipped", Value(view_flipped)},
                            {"pixel_aspect_correction", Value(pixel_aspect_correction)},
                            {"snap_enabled", Value(snap_settings.enabled)},
                            {"snap_grid", Value(snap_settings.grid)},
                            {"snap_document_bounds", Value(snap_settings.document_bounds)},
                            {"snap_layers", Value(snap_settings.layers)},
                            {"pixel_aspect_numerator", Value(std::uint64_t(artwork->document().pixelAspectRatio.numerator))},
                            {"pixel_aspect_denominator", Value(std::uint64_t(artwork->document().pixelAspectRatio.denominator))},
#if CONGREGATION_LAYER_NAME_FILTER
                            {"layer_name_search_active", Value(layer_name_query.has_value())},
                            {"layer_name_search_query", Value(layer_name_query.value_or(std::string{}))},
#endif
                            {"visible_layers", Value(std::move(visible_layers))},
                            {"mask_selected", Value(artwork->layer_mask_selected())},
                            {"has_selection", Value(artwork->has_selection())},
                            {"canvas_width", Value(std::uint64_t(artwork->document().extent.width))},
                            {"canvas_height", Value(std::uint64_t(artwork->document().extent.height))},
                            {"has_mask", Value(appearance && appearance->rasterMask.has_value())},
                            {"has_vector_mask", Value(appearance && appearance->vectorMask.has_value())},
                            {"vector_mask_enabled", Value(appearance && appearance->vectorMask && appearance->vectorMask->enabled)},
                            {"clipped", Value(appearance && appearance->clippedToBelow)},
                            {"can_undo", Value(artwork->can_undo())},
                            {"can_redo", Value(artwork->can_redo())},
                            {"history_generation", Value(artwork->history_generation())},
                            {"revision", Value(artwork->revision())}});
    }

    iiFileProvider::native::TemporaryDirectory temporary;
#if CONGREGATION_DESKTOP_DOCUMENTS
    DocumentWorkspaceState workspace;
    std::unique_ptr<Artwork> fallback;
    Artwork* artwork = nullptr;
    std::uint64_t next_document_id = 0;
    // This catalog belongs to the agent's temporary workspace. It never
    // reads or changes settings owned by an already open application window.
    PixelRatioSessionState pixel_ratios;
    BrushPresetSessionState brush_presets;
    PatternPresetSessionState pattern_presets;
    CustomShapePresetSessionState shape_presets;
    std::optional<BrushPreset> active_sampled_brush;
    std::string active_sampled_brush_id;
#else
    std::unique_ptr<Artwork> artwork;
    std::filesystem::path saved_path;
    std::string saved_digest;
    std::uint64_t saved_revision = 0;
#endif
    // This session owns a detached style value; it never borrows a GUI window
    // or accesses the operating-system clipboard.
    std::optional<CopiedLayerStyle> copied_layer_style;
    bool layer_isolation = false;
    // This preference belongs only to the independent agent session; the
    // session has no authority over any open native window or its renderer.
    bool selection_edges_visible = true;
    // The agent session stores its own view setting; it does not control a GUI.
    bool view_flipped = false;
    // The independent session has no authority over a native window.
    bool pixel_aspect_correction = true;
    // This detached view preference is owned by the independent agent and
    // never grants access to an application's open windows.
    CanvasSnapSettings snap_settings;
#if CONGREGATION_LAYER_NAME_FILTER
    std::optional<std::string> layer_name_query;
#endif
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
        if (method == "purge_clipboard") {
            // An independent headless session owns no GUI image cache and
            // has no authority over an application's or system clipboard.
            const auto bytes = impl_->copied_layer_style
                ? impl_->copied_layer_style->effects.effects.capacity() * sizeof(iiSharedCanvas::LayerStyle) : 0;
            impl_->copied_layer_style.reset();
            return Value(Object{{"ok", Value(true)}, {"result", Value(Object{{"released_bytes", Value(std::uint64_t(bytes))}})}});
        }
        if (method == "purge_video_cache") {
            // Independent agent sessions do not own a canvas view or any
            // preview tiles. No running application's cache is accessible.
            return Value(Object{{"ok", Value(true)}, {"result", Value(Object{{"removed_tiles", Value(std::uint64_t{0})}})}});
        }
#if CONGREGATION_DESKTOP_PRINT && CONGREGATION_DESKTOP_DOCUMENTS
        if (method == "print_one_copy") {
            // This independent session never grants access to an open GUI
            // window. The caller authorizes the single job and system-default
            // query and chooses the printer and resource directory explicitly.
            if (!boolean(params,"allow_print") || !boolean(params,"allow_system_defaults"))
                return failure("Printing and system-default access require explicit authorization");
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                impl_->artwork->recovery().empty()) return failure("Open a document before printing");
            auto& document=*impl_->artwork;
            if (document.stroke_active()) return failure("Finish the current stroke before printing");
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=document.revision())
                return failure("The document changed; request printing again");
            const auto frame=unsigned_integer(params,"frame");
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid print frame");
            const auto printer=text(params,"printer");
            const auto resources=load_print_resources(native_path(text(params,"resource_directory")));
            if (!resources) return failure(resources.error());
            const auto snapshot=prepare_print_snapshot({document.document(),static_cast<iiSharedCanvas::FrameIndex>(frame),
                iiSharedCanvas::canvasRegion(document.document()),resources->defaults.maximum_pixels,
                resources->defaults.maximum_snapshot_bytes});
            if (!snapshot) return failure(std::string(snapshot.error()));
            const auto& owner=impl_->workspace.documents[impl_->workspace.active_index];
            const auto title=!owner.identity.empty() ? path_text(owner.identity.filename()) :
                !owner.display_name.empty() ? owner.display_name : std::string{"Untitled"};
            const auto outcome=execute_desktop_print({snapshot->document,snapshot->frame,snapshot->region,
                resources->defaults,resources->profile_bytes,printer,title,true,true});
            if (outcome.status==DesktopPrintStatus::invalid) return failure(std::string(outcome.message));
            const auto status=outcome.status==DesktopPrintStatus::accepted ? "accepted" :
                outcome.status==DesktopPrintStatus::uncertain ? "uncertain" : "rejected";
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"status",Value(status)},{"job_id",Value(std::uint64_t(std::max(0,outcome.job_id)))},
                {"message",Value(std::string(outcome.message))},{"revision",Value(document.revision())}})}});
        }
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (method == "purge_all") {
            // Each headless session owns its document histories only. It has
            // no authority over any window's caches or the system clipboard.
            const auto ticket = prepare_workspace_history_purge(impl_->workspace);
            if (!ticket) return failure(ticket.error());
            const auto purged = execute_workspace_history_purge(impl_->workspace, *ticket);
            if (!purged) return failure(purged.error());
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"documents",Value(std::uint64_t(ticket->documents.size()))},
                {"released_bytes",Value(std::uint64_t{0})},{"removed_tiles",Value(std::uint64_t{0})}})}});
        }
        if (method == "purge_histories" || method == "purge_undo") {
            if (impl_->workspace.documents.empty()) return failure("Open a document before editing");
            const auto ticket = prepare_workspace_history_purge(impl_->workspace);
            if (!ticket) return failure(ticket.error());
            const auto purged = execute_workspace_history_purge(impl_->workspace, *ticket);
            if (!purged) return failure(purged.error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
        if (method == "brush_preset_catalog")
            return Value(Object{{"ok", Value(true)}, {"result", brush_preset_value(impl_->brush_presets, impl_->active_sampled_brush_id)}});
        if (method == "pattern_preset_catalog")
            return Value(Object{{"ok", Value(true)}, {"result", pattern_preset_value(impl_->pattern_presets)}});
        if (method == "shape_preset_catalog")
            return Value(Object{{"ok", Value(true)}, {"result", shape_preset_value(impl_->shape_presets)}});
        if (method == "select_brush_preset") {
            if (member(params, "expected_generation") &&
                unsigned_integer(params, "expected_generation") != impl_->brush_presets.generation)
                return failure("The brush catalog changed; request the operation again");
            const auto id = text(params, "id");
            const auto item = std::ranges::find_if(impl_->brush_presets.entries, [&](const auto& entry) { return entry.id == id; });
            if (item == impl_->brush_presets.entries.end()) return failure("The brush preset does not exist");
            if (const auto checked = apply_sampled_brush_tip(BrushState{}, item->preset); !checked) return failure(checked.error());
            impl_->active_sampled_brush = item->preset;
            impl_->active_sampled_brush_id = id;
            return Value(Object{{"ok", Value(true)}, {"result", brush_preset_value(impl_->brush_presets, id)}});
        }
        if (method == "pixel_ratio_catalog" || method == "define_pixel_ratio" ||
            method == "delete_pixel_ratio" || method == "reset_pixel_ratios") {
            if (method != "pixel_ratio_catalog") {
                PixelRatioSessionRequest operation;
                operation.expected_generation = member(params,"expected_generation")
                    ? unsigned_integer(params,"expected_generation") : impl_->pixel_ratios.generation;
                if (method == "define_pixel_ratio") {
                    operation.operation = PixelRatioSessionOperation::define;
                    operation.id = text(params,"id"); operation.name = text(params,"name");
                    operation.factor = text(params,"factor");
                } else if (method == "delete_pixel_ratio") {
                    operation.operation = PixelRatioSessionOperation::erase;
                    operation.id = text(params,"id");
                } else {
                    const auto mode = text(params,"mode");
                    if (mode == "append") operation.operation = PixelRatioSessionOperation::reset_append;
                    else if (mode == "replace") operation.operation = PixelRatioSessionOperation::reset_replace;
                    else return failure("Unknown pixel ratio reset mode");
                }
                auto updated = execute_pixel_ratio_session(impl_->pixel_ratios, operation);
                if (!updated) return failure(updated.error());
            }
            return Value(Object{{"ok",Value(true)},{"result",pixel_ratio_value(impl_->pixel_ratios)}});
        }
        if (method == "apply_pixel_ratio") {
            if (!impl_->artwork || impl_->artwork->recovery().empty())
                return failure("Open a document before editing");
            const auto id = text(params,"id");
            const auto item = std::ranges::find(impl_->pixel_ratios.entries,id,&PixelRatioEntry::id);
            if (item == impl_->pixel_ratios.entries.end()) return failure("The pixel ratio preset does not exist");
            if (member(params,"expected_generation") &&
                unsigned_integer(params,"expected_generation") != impl_->pixel_ratios.generation)
                return failure("The pixel ratio list changed; request the operation again");
            if (!impl_->artwork->set_pixel_aspect_ratio({item->numerator,item->denominator}))
                return failure(impl_->artwork->error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
        if (method=="open" || method=="open_as" || method=="create_document" || method=="duplicate_document" || method=="document_state" ||
            method=="activate_document" || method=="close_document" || method=="close_all_documents" ||
            method=="close_other_documents" || method=="decide_document_close" ||
            method=="restore_recent_documents" || method=="save") {
            WorkspaceRequest operation;
            if(method=="open" || method=="open_as" || method=="create_document" || method=="duplicate_document") {
                if(impl_->next_document_id==std::numeric_limits<std::uint64_t>::max())
                    return failure("Document identity space is exhausted");
                operation.id="document-"+std::to_string(++impl_->next_document_id);
                if(method=="open" || method=="open_as") {
                    operation.operation=method=="open_as" ? WorkspaceOperation::open_as : WorkspaceOperation::open;
                    operation.path=std::filesystem::absolute(native_path(text(params,"path")));
                    if(method=="open_as") operation.format=text(params,"format");
                } else if(method=="duplicate_document") {
                    WorkspaceRequest sync;sync.operation=WorkspaceOperation::synchronize;
                    auto current=execute_document_workspace(impl_->workspace,sync);
                    if(!current.error.empty()) return failure(current.error);
                    operation.operation=WorkspaceOperation::duplicate;
                    operation.source_id=member(params,"document_id") ? text(params,"document_id") : current.session.active;
                    const auto source=std::ranges::find(current.session.documents,operation.source_id,&ii::document::Document::id);
                    if(source==current.session.documents.end()) return failure("The source document is not open");
                    operation.display_name=text(params,"name");
                    operation.expected_revision=member(params,"expected_revision") ? unsigned_integer(params,"expected_revision") : source->revision;
                    if(member(params,"merge_visible")) operation.merge_visible=boolean(params,"merge_visible");
                } else {
                    const auto width=unsigned_integer(params,"width"),height=unsigned_integer(params,"height");
                    if(!width || !height || width>std::numeric_limits<int>::max() || height>std::numeric_limits<int>::max())
                        return failure("Invalid document dimensions");
                    operation.operation=WorkspaceOperation::create;
                    operation.width=static_cast<int>(width);operation.height=static_cast<int>(height);
                }
            } else if(method=="document_state") operation.operation=WorkspaceOperation::synchronize;
            else if(method=="activate_document") {
                operation.operation=WorkspaceOperation::activate;operation.id=text(params,"document_id");
            } else if(method=="close_document") {
                operation.operation=WorkspaceOperation::close;operation.id=text(params,"document_id");
            } else if(method=="close_all_documents") operation.operation=WorkspaceOperation::close_all;
            else if(method=="close_other_documents") operation.operation=WorkspaceOperation::close_others;
            else if(method=="decide_document_close") {
                operation.operation=WorkspaceOperation::decide;operation.token=unsigned_integer(params,"token");
                const auto decision=text(params,"decision");
                if(decision=="save") operation.decision=ii::document::Decision::save;
                else if(decision=="discard") operation.decision=ii::document::Decision::discard;
                else if(decision=="cancel") operation.decision=ii::document::Decision::cancel;
                else return failure("Unknown close decision");
            } else if(method=="restore_recent_documents") {
                operation.operation=WorkspaceOperation::restore_recent;
                const auto* item=member(params,"paths");
                const auto paths=item ? item->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
                if(!paths) return failure("Recent paths must be an array");
                for(const auto& value:paths->get()) {
                    const auto path=value.get<std::string>();
                    if(!path) return failure("Recent paths must be text");
                    operation.recent.push_back(path->get());
                }
            } else {
                WorkspaceRequest sync;sync.operation=WorkspaceOperation::synchronize;
                auto state=execute_document_workspace(impl_->workspace,sync);
                if(!state.error.empty()) return failure(state.error);
                operation.operation=WorkspaceOperation::save;
                operation.id=member(params,"document_id") ? text(params,"document_id") : state.session.active;
                const auto metadata=std::ranges::find(state.session.documents,operation.id,&ii::document::Document::id);
                if(metadata==state.session.documents.end()) return failure("The document is not open");
                if(member(params,"path")) operation.path=std::filesystem::absolute(native_path(text(params,"path")));
                if(member(params,"token")) operation.token=unsigned_integer(params,"token");
                operation.expected_revision=member(params,"expected_revision") ? unsigned_integer(params,"expected_revision") :
                    (operation.token && state.session.effect.token==operation.token ? state.session.effect.revision : metadata->revision);
                if(member(params,"allow_replace")) operation.allow_replace=boolean(params,"allow_replace");
                if(member(params,"replacement_digest")) operation.replacement_digest=text(params,"replacement_digest");
            }
            auto result=execute_document_workspace(impl_->workspace,operation);
            // Keep closed owners alive in result until the active borrow moves.
            impl_->bind_active();
            if(!result.error.empty()) return failure(result.error);
            if(!successful_document_status(result.session.status))
                return failure("Document request " + std::string(document_status(result.session.status)));
            if(method=="open" || method=="open_as" || (method=="save" && operation.token==0))
                return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
            return Value(Object{{"ok",Value(true)},{"result",document_value(result.session,impl_->workspace)}});
        }
#endif
        auto& art = *impl_->artwork;
        const PixelSelectionIdentity selection_before{art.selection_mask_handle(), art.tiled_selection_handle()};
        if (method != "open" && method != "state" && art.recovery().empty())
            return failure("Open a document before editing");
        if (method == "rasterize_vector_mask") {
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document revision is stale");
            if (!art.rasterize_selected_vector_masks()) return failure(art.error());
            return Value(Object{{"ok", Value(true)}, {"result", impl_->state()}});
        }
        if (method == "rasterize_video") {
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document revision is stale");
            const auto frame = unsigned_integer(params, "frame");
            if (frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max())
                throw std::invalid_argument("The frame exceeds the document index range");
            if (!art.rasterize_selected_videos(static_cast<iiSharedCanvas::FrameIndex>(frame))) return failure(art.error());
            return Value(Object{{"ok", Value(true)}, {"result", impl_->state()}});
        }
        if (method == "rasterize_shape") {
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document revision is stale");
            if (!art.rasterize_selected_shapes()) return failure(art.error());
            return Value(Object{{"ok", Value(true)}, {"result", impl_->state()}});
        }
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (method == "define_shape_preset" || method == "apply_shape_preset") {
            if (art.stroke_active()) return failure("Finish the current stroke before using a shape");
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document revision is stale");
            const auto generation = member(params, "expected_generation")
                ? unsigned_integer(params, "expected_generation") : impl_->shape_presets.generation;
            if (generation != impl_->shape_presets.generation)
                return failure("The shape catalog changed; request the operation again");
            const auto frame = unsigned_integer(params, "frame");
            if (frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("The shape frame is invalid");
            const auto id = text(params, "id");
            if (id.size() > 1024) return failure("The shape identity is too long");
            if (method == "apply_shape_preset") {
                const auto item = std::ranges::find_if(impl_->shape_presets.entries,
                    [&](const auto& entry) { return entry.id == id; });
                if (item == impl_->shape_presets.entries.end()) return failure("The shape preset does not exist");
                const auto color = unsigned_integer(params, "color");
                if (color > std::numeric_limits<std::uint32_t>::max()) return failure("The shape color is invalid");
                if (!art.insert_custom_shape(item->shape, {number(params, "x"), number(params, "y")},
                                             static_cast<std::uint32_t>(color), static_cast<iiSharedCanvas::FrameIndex>(frame)))
                    return failure(art.error());
                return Value(Object{{"ok", Value(true)}, {"result", impl_->state()}});
            }
            const auto name = text(params, "name");
            if (name.size() > 1024 || name.find_first_not_of(" \t\r\n") == std::string::npos)
                return failure("Enter a valid shape name");
            auto captured = capture_custom_shape({art.document(), art.selected(),
                static_cast<iiSharedCanvas::FrameIndex>(frame), CustomShapePresetLimits::paths,
                CustomShapePresetLimits::commands});
            if (!captured) return failure(captured.error());
            CustomShapePresetSessionRequest request;
            request.operation = CustomShapePresetSessionOperation::define;
            request.expected_generation = generation;
            request.entry = {id, name, std::move(*captured)};
            if (auto saved = execute_custom_shape_preset_session(impl_->shape_presets, request); !saved)
                return failure(saved.error());
            return Value(Object{{"ok", Value(true)}, {"result", shape_preset_value(impl_->shape_presets)}});
        }
        if (method == "define_pattern_preset" || method == "apply_pattern_preset") {
            if (art.stroke_active()) return failure("Finish the current stroke before using a pattern");
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document revision is stale");
            const auto generation = member(params, "expected_generation")
                ? unsigned_integer(params, "expected_generation") : impl_->pattern_presets.generation;
            if (generation != impl_->pattern_presets.generation)
                return failure("The pattern catalog changed; request the operation again");
            const auto frame = unsigned_integer(params, "frame");
            if (frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("The pattern frame is invalid");
            const auto id = text(params, "id");
            if (id.size() > 1024) return failure("The pattern identity is too long");
            if (method == "apply_pattern_preset") {
                const auto item = std::ranges::find_if(impl_->pattern_presets.entries,
                    [&](const auto& entry) { return entry.id == id; });
                if (item == impl_->pattern_presets.entries.end()) return failure("The pattern preset does not exist");
                if (!art.apply_pattern(item->tile, static_cast<iiSharedCanvas::FrameIndex>(frame), pattern_catalog_maximum_pixels))
                    return failure(art.error());
                return Value(Object{{"ok", Value(true)}, {"result", impl_->state()}});
            }
            const auto name = text(params, "name");
            if (name.size() > 1024 || name.find_first_not_of(" \t\r\n") == std::string::npos)
                return failure("Enter a valid pattern name");
            const auto dense = art.selection_mask_handle();
            const auto tiled = art.tiled_selection_handle();
            auto captured = capture_pattern({art.document(), dense.get(), tiled.get(),
                static_cast<iiSharedCanvas::FrameIndex>(frame), std::numeric_limits<std::uint32_t>::max(),
                pattern_catalog_maximum_pixels,
                dense || tiled ? std::nullopt : std::optional<iiSharedCanvas::CanvasRegion>{art.active_canvas_region()}});
            if (!captured) return failure(captured.error());
            PatternPresetSessionRequest request;
            request.operation = PatternPresetSessionOperation::define;
            request.expected_generation = generation;
            request.entry = {id, name, std::move(captured->tile)};
            if (auto saved = execute_pattern_preset_session(impl_->pattern_presets, request); !saved) return failure(saved.error());
            return Value(Object{{"ok", Value(true)}, {"result", pattern_preset_value(impl_->pattern_presets)}});
        }
        if (method == "define_brush_preset") {
            if (art.stroke_active()) return failure("Finish the current stroke before defining a brush");
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document revision is stale");
            const auto frame = unsigned_integer(params, "frame");
            if (frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("The brush frame is invalid");
            const auto dense = art.selection_mask_handle();
            const auto tiled = art.tiled_selection_handle();
            BrushPreset base;
            auto sampled = capture_sampled_brush({art.document(), dense.get(), tiled.get(),
                static_cast<iiSharedCanvas::FrameIndex>(frame), base, text(params, "name"), sampled_brush_tip_maximum, 64ULL * 1024 * 1024});
            if (!sampled) return failure(sampled.error());
            BrushPresetSessionRequest request;
            request.operation = BrushPresetSessionOperation::define;
            request.expected_generation = member(params, "expected_generation")
                ? unsigned_integer(params, "expected_generation") : impl_->brush_presets.generation;
            request.entry = {text(params, "id"), std::move(sampled->preset)};
            if (auto saved = execute_brush_preset_session(impl_->brush_presets, request); !saved) return failure(saved.error());
            return Value(Object{{"ok", Value(true)},
                {"result", brush_preset_value(impl_->brush_presets, impl_->active_sampled_brush_id)}});
        }
#endif
        bool success = true;
        std::vector<std::string> copy_warnings;
        std::string video_import_warning;
#if !CONGREGATION_DESKTOP_DOCUMENTS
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
            auto* owner = impl_.get();
            impl_->artwork->pixel_selection_applied = [owner] { owner->selection_edges_visible = true; };
            impl_->layer_isolation = false;
#if CONGREGATION_LAYER_NAME_FILTER
            impl_->layer_name_query.reset();
#endif
        } else
#endif
        if (method == "state") {
            // State inspection has no side effects.
        } else if (method == "revert") {
            success = art.revert_to_saved();
        } else if (method == "set_view_flipped") {
            impl_->view_flipped = boolean(params, "flipped");
        } else if (method == "set_pixel_aspect_correction") {
            impl_->pixel_aspect_correction = boolean(params, "enabled");
        } else if (method == "set_snap_settings") {
            // Validate every field before publishing any preference.
            const CanvasSnapSettings settings{boolean(params, "enabled"), boolean(params, "grid"),
                                               boolean(params, "document_bounds"),
                                               member(params, "layers") ? boolean(params, "layers") : false};
            impl_->snap_settings = settings;
        } else if (method == "snap_to_all") {
            // Grid visibility belongs to this caller; the resulting window
            // preference and all selected targets remain session-local.
            const auto next = update_snap_settings({impl_->snap_settings, SnapSettingsAction::all,
                                                     boolean(params, "grid_visible")});
            if (!next) return failure(std::string(next.error()));
            impl_->snap_settings = *next;
        } else if (method == "snap_position") {
            const auto x = number(params, "x"), y = number(params, "y");
            const auto scale_x = number(params, "scale_x"), scale_y = number(params, "scale_y");
            const auto tolerance = number(params, "tolerance");
            const bool grid_visible = boolean(params, "grid_visible");
            if (scale_x <= 0 || scale_y <= 0 || tolerance < 0) return failure("Invalid snap scale or tolerance");
            std::vector<double> target_x, target_y;
            if (impl_->snap_settings.document_bounds && art.document().canvasMode == iiSharedCanvas::CanvasMode::Finite) {
                const auto region = art.active_canvas_region();
                target_x = {double(region.origin.x), double(region.origin.x) + region.extent.width};
                target_y = {double(region.origin.y), double(region.origin.y) + region.extent.height};
            }
            if (impl_->snap_settings.enabled && impl_->snap_settings.layers) {
                const auto frame = unsigned_integer(params, "frame");
                if (frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid snap frame");
                std::vector<std::string> excluded;
                if (const auto* entry = member(params, "excluded_layer_ids")) {
                    const auto items = entry->get<Value::Array>();
                    if (!items || items->get().size() > 4096) return failure("Invalid excluded layer identities");
                    for (const auto& item : items->get()) {
                        const auto id = item.get<std::string>();
                        if (!id || id->get().empty() || !iiSharedCanvas::findLayer(art.document(), id->get()))
                            return failure("An excluded layer does not exist");
                        excluded.push_back(id->get());
                    }
                    auto ordered = excluded;
                    std::sort(ordered.begin(), ordered.end());
                    if (std::adjacent_find(ordered.begin(), ordered.end()) != ordered.end())
                        return failure("Duplicate excluded layer identities");
                }
                auto targets = collect_snap_layer_targets({art.document(), static_cast<iiSharedCanvas::FrameIndex>(frame),
                                                           excluded, 64ULL * 1024 * 1024, 4096});
                if (!targets) return failure(targets.error());
                target_x.insert(target_x.end(), targets->x.begin(), targets->x.end());
                target_y.insert(target_y.end(), targets->y.begin(), targets->y.end());
            }
            std::optional<SnapGrid> grid_x, grid_y;
            if (impl_->snap_settings.enabled && impl_->snap_settings.grid && grid_visible) {
                grid_x = SnapGrid{0, number(params, "grid_interval_x")};
                grid_y = SnapGrid{0, number(params, "grid_interval_y")};
            }
            const std::array anchors_x{x}, anchors_y{y};
            const auto comparisons = target_x.size() + target_y.size() +
                std::size_t(grid_x.has_value()) + std::size_t(grid_y.has_value());
            const auto result = resolve_snap({impl_->snap_settings.enabled, false, tolerance, comparisons + 2,
                {anchors_x, target_x, grid_x, scale_x},
                {anchors_y, target_y, grid_y, scale_y}});
            if (!result) return failure(std::string(result.error()));
            if (!std::isfinite(x + result->x) || !std::isfinite(y + result->y))
                return failure("Snapped coordinates exceed numeric range");
            return Value(Object{{"ok", Value(true)}, {"result", Value(Object{
                {"x", Value(x + result->x)}, {"y", Value(y + result->y)},
                {"matched_x", Value(result->matched_x)}, {"matched_y", Value(result->matched_y)}})}});
        } else if (method == "set_pixel_aspect_ratio") {
            const auto numerator = positive_component(params, "numerator");
            const auto denominator = positive_component(params, "denominator");
            success = art.set_pixel_aspect_ratio({numerator, denominator});
        } else if (method == "set_selection_edges_visible") {
            impl_->selection_edges_visible = boolean(params, "visible");
        } else if (method == "set_layer_isolation") {
            const bool enabled = boolean(params, "enabled");
            if (enabled && !iiSharedCanvas::findLayer(art.document(), art.selected()))
                return failure("Select a layer before isolating layers");
#if CONGREGATION_LAYER_NAME_FILTER
            if (enabled) impl_->layer_name_query.reset();
#endif
            impl_->layer_isolation = enabled;
        } else if (method == "select_layers") {
            auto ids = layer_ids(params, "layer_ids");
            success = art.select_layers(std::move(ids), text(params, "active"));
        } else if (method == "import_video") {
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision()) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=art.history_generation()))
                return failure("The document or history changed; request video import again");
            const auto frame=unsigned_integer(params,"frame");
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid video frame");
            const auto path=text(params,"path");
            if (path.empty()) return failure("A video path is required");
            success=art.import_video(native_path(path),number(params,"x"),number(params,"y"),
                                     static_cast<iiSharedCanvas::FrameIndex>(frame),&video_import_warning);
        } else if (method == "import_image_sequence") {
            // The worker receives every file authority explicitly and checks
            // the caller's observed document generation before reading bytes.
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision()) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=art.history_generation()))
                return failure("The document or history changed; request image import again");
            const auto frame=unsigned_integer(params,"frame");
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid image sequence frame");
            const auto* item=member(params,"paths");
            const auto values=item ? item->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
            if (!values || values->get().empty() || values->get().size()>256) return failure("Choose between one and 256 image paths");
            std::vector<std::filesystem::path> paths;paths.reserve(values->get().size());
            for (const auto& value : values->get()) {
                const auto path=value.get<std::string>();
                if (!path || path->get().empty()) return failure("Image paths must be nonempty text");
                paths.push_back(native_path(path->get()));
            }
            success=art.import_image_sequence(std::move(paths),number(params,"x"),number(params,"y"),
                static_cast<iiSharedCanvas::FrameIndex>(frame),&video_import_warning);
        } else if (method == "edit_video_frame") {
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision()) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=art.history_generation()))
                return failure("The document or history changed; request the video frame edit again");
            const auto frame=unsigned_integer(params,"frame");
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid video frame");
            const auto name=text(params,"operation");
            const auto operation=name=="insert" ? std::optional{VideoFrameOperation::insert_blank} :
                name=="duplicate" ? std::optional{VideoFrameOperation::duplicate} :
                name=="delete" ? std::optional{VideoFrameOperation::remove} : std::nullopt;
            if (!operation) return failure("Unknown video frame operation");
            success=art.edit_video_frame(*operation,static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "new_blank_video_layer") {
            if ((member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision()) ||
                (member(params, "expected_generation") && unsigned_integer(params, "expected_generation") != art.history_generation()))
                return failure("The document or history changed; request the video layer again");
            const auto frame = unsigned_integer(params, "frame");
            if (frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max())
                return failure("The frame exceeds the document index range");
            success = art.add_blank_video_layer(static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "combine_shapes") {
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision()) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=art.history_generation()))
                return failure("The document or history changed; request the combination again");
            const auto name=text(params,"operation");
            const auto operation=name=="union" ? std::optional{iiSharedCanvas::ShapeBooleanOperation::Union} :
                name=="subtract" ? std::optional{iiSharedCanvas::ShapeBooleanOperation::Subtract} :
                name=="intersect" ? std::optional{iiSharedCanvas::ShapeBooleanOperation::Intersect} :
                name=="xor" ? std::optional{iiSharedCanvas::ShapeBooleanOperation::ExclusiveOr} : std::nullopt;
            if (!operation) return failure("Unknown Boolean shape operation");
            success=art.combine_selected_shapes(*operation);
        } else if (method == "group_layers") {
            success = art.group_selected_layers(text(params, "group_id"), text(params, "name"));
        } else if (method == "ungroup_layers") {
            success = art.ungroup_layer(text(params, "group_id"));
        } else if (method == "set_group_visible") {
            success = art.set_group_visible(text(params, "group_id"), boolean(params, "visible"));
        } else if (method == "link_layers") {
            success = art.set_selected_layers_linked(boolean(params, "linked"));
        } else if (method == "select_linked_layers") {
            success = art.select_linked_layers();
#if CONGREGATION_LAYER_NAME_FILTER
        } else if (method == "find_layers") {
            const auto* supplied_query = member(params, "query");
            const auto query = supplied_query ? supplied_query->get<std::string>() : std::unexpected(ii::json::ValueError{});
            if (!query) throw std::invalid_argument("Missing or invalid query");
            std::vector<LayerNameRow> names;
            for (const auto& item : art.document().layers) {
                const auto& properties = iiSharedCanvas::layerProperties(item);
                names.push_back({properties.id, properties.name, false});
            }
            const auto checked = matching_layer_rows(names, query->get());
            if (!checked) return failure(checked.error());
            impl_->layer_isolation = false;
            impl_->layer_name_query = query->get();
        } else if (method == "clear_layer_filter") {
            impl_->layer_name_query.reset();
            impl_->layer_isolation = false;
#endif
        } else if (method == "select_layer") {
            success = art.select(text(params, "layer_id"));
        } else if (method == "select_all_layers") {
            success = art.select_all_layers();
        } else if (method == "translate_layers") {
            // Coordinates are explicit caller data. Artwork owns atomic
            // publication and rejects nonfinite, locked, or stale targets.
            success = art.translate_selected_layers(number(params, "dx"), number(params, "dy"));
        } else if (method == "layout_layers") {
            const auto operation = layer_layout_command_for_name(text(params, "operation"));
            if (!operation) return failure("Unknown layer layout operation");
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            success = art.layout_selected_layers(*operation, static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "transform_layers") {
            const auto name = text(params, "operation");
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            FixedLayerTransform operation;
            if (name == "rotate_180") operation = FixedLayerTransform::rotate_180;
            else if (name == "rotate_clockwise") operation = FixedLayerTransform::rotate_clockwise;
            else if (name == "rotate_counterclockwise") operation = FixedLayerTransform::rotate_counterclockwise;
            else if (name == "flip_horizontal") operation = FixedLayerTransform::flip_horizontal;
            else if (name == "flip_vertical") operation = FixedLayerTransform::flip_vertical;
            else return failure("Unknown layer transform");
            success = art.transform_fixed_layers(operation, static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "deselect_layers") {
            success = art.deselect_layers();
        } else if (method == "rename_layer") {
            success = art.rename(text(params, "layer_id"), text(params, "name"));
        } else if (method == "flatten_image") {
            success = art.flatten_image();
        } else if (method == "merge_down") {
            success = art.merge_down();
        } else if (method == "merge_layers") {
            success = art.merge_selected_layers();
        } else if (method == "merge_visible") {
            success = art.merge_visible();
        } else if (method == "auto_adjust") {
            const auto operation = text(params, "operation");
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            if (operation != "tone" && operation != "contrast" && operation != "color")
                throw std::invalid_argument("Invalid automatic adjustment");
            const auto kind = operation == "tone" ? AutoAdjustment::tone :
                operation == "contrast" ? AutoAdjustment::contrast : AutoAdjustment::color;
            success = art.auto_adjust(kind, static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "sharpen") {
            const auto operation = text(params, "operation");
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            if (operation != "sharpen" && operation != "more" && operation != "edges")
                throw std::invalid_argument("Invalid sharpening filter");
            const auto kind = operation == "sharpen" ? SharpenFilter::sharpen :
                operation == "more" ? SharpenFilter::more : SharpenFilter::edges;
            success = art.sharpen(kind, static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "render_clouds") {
            const auto operation = text(params, "operation");
            CloudRenderKind kind;
            if (operation == "clouds") kind = CloudRenderKind::clouds;
            else if (operation == "difference_clouds") kind = CloudRenderKind::difference_clouds;
            else throw std::invalid_argument("Invalid cloud operation");
            const auto component = [&](std::string_view key) {
                const auto value = unsigned_integer(params, key);
                if (value > std::numeric_limits<std::uint32_t>::max())
                    throw std::invalid_argument("Invalid " + std::string(key));
                return static_cast<std::uint32_t>(value);
            };
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            const CloudRenderRequest request{kind, component("foreground"), component("background"), component("seed")};
            success = art.render_clouds(request, static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "remove_matte") {
            // The session owns the document and executes on its serialized
            // thread. A stale caller revision cannot authorize a pixel edit.
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document changed; request matte removal again");
            const auto matte = text(params, "matte");
            if (matte != "black" && matte != "white") throw std::invalid_argument("Invalid matte color");
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            success = art.apply_immediate_filter(matte == "black" ? ImmediateRasterFilter::remove_black_matte :
                                                   ImmediateRasterFilter::remove_white_matte,
                                                   static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "defringe_layer") {
            // The session owns this document; optional caller-observed values
            // prevent a delayed agent request from editing a newer state.
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision()) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=art.history_generation()))
                return failure("The document or history changed; request defringe again");
            const auto width=unsigned_integer(params,"width");
            const auto frame=member(params,"frame") ? unsigned_integer(params,"frame") : 0;
            if (!width || width>255 || frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max())
                throw std::invalid_argument("Invalid defringe width or frame");
            success=art.defringe_layer(static_cast<std::size_t>(width),static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "equalize_image") {
            // Explicit targets and revision guards are owned by the request;
            // this session serializes the document and history transaction.
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision") != art.revision()) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation") != art.history_generation()))
                return failure("The document changed; request Equalize again");
            const auto target=text(params,"target");
            if (target!="selected_area" && target!="entire_layer")
                throw std::invalid_argument("Invalid Equalize target");
            const auto frame=member(params,"frame") ? unsigned_integer(params,"frame") : 0;
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max())
                throw std::invalid_argument("Invalid Equalize frame");
            success=art.equalize_image(target=="selected_area" ? EqualizeTarget::selected_area : EqualizeTarget::entire_layer,
                                       static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "adjust_image") {
            // This session owns the document; caller-supplied guards prevent a
            // stale request from publishing a later edit on the owner thread.
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision") != art.revision()) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation") != art.history_generation()))
                return failure("The document changed; request the adjustment again");
            const auto operation = text(params, "operation");
            if (operation != "invert" && operation != "desaturate") throw std::invalid_argument("Invalid image adjustment");
            const auto frame = member(params,"frame") ? number(params,"frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            success = art.apply_immediate_filter(operation == "invert" ? ImmediateRasterFilter::invert :
                                                                          ImmediateRasterFilter::desaturate,
                                                   static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "raster_filter") {
            const auto operation = text(params, "operation");
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            auto kind = ImmediateRasterFilter::blur;
            if (operation == "average") kind = ImmediateRasterFilter::average;
            else if (operation == "blur") kind = ImmediateRasterFilter::blur;
            else if (operation == "blur_more") kind = ImmediateRasterFilter::blur_more;
            else if (operation == "despeckle") kind = ImmediateRasterFilter::despeckle;
            else if (operation == "facet") kind = ImmediateRasterFilter::facet;
            else if (operation == "fragment") kind = ImmediateRasterFilter::fragment;
            else if (operation == "find_edges") kind = ImmediateRasterFilter::find_edges;
            else if (operation == "solarize") kind = ImmediateRasterFilter::solarize;
            else if (operation == "ntsc_colors") kind = ImmediateRasterFilter::ntsc_colors;
            else throw std::invalid_argument("Invalid immediate raster filter");
            success = art.apply_immediate_filter(kind, static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "quick_export_jpg") {
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            const auto quality = member(params, "quality") ? number(params, "quality") : -1.;
            const auto matte = member(params, "matte_argb") ? number(params, "matte_argb") : 4294967295.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame ||
                quality < -1 || quality > 100 || std::floor(quality) != quality ||
                matte < 4278190080. || matte > 4294967295. || std::floor(matte) != matte)
                throw std::invalid_argument("Invalid quick export frame, quality or opaque matte");
            if (art.stroke_active()) return failure("Finish the current stroke before exporting");
            const auto selected = art.selected_layers();
            const auto group = member(params, "group_id") ? text(params, "group_id") : std::string{};
            auto targets = quick_export_targets(art.document(), selected, group);
            if (!targets) return failure(targets.error());
            const QuickExportSettings settings{.quality = static_cast<int>(quality),
                                               .matte_argb = static_cast<std::uint32_t>(matte)};
            auto images = quick_export_jpg(art.document(), static_cast<iiSharedCanvas::FrameIndex>(frame), *targets, settings);
            if (!images) return failure(images.error());
            const auto output = publish_quick_export(native_path(text(params, "directory")), *images);
            Value::Array paths, warnings;
            for (const auto& path : output.written) paths.emplace_back(path_text(path));
            for (const auto& image : *images)
                for (const auto& warning : image.warnings) warnings.emplace_back(image.label + ": " + warning);
            if (!output.ok()) {
                std::string message = output.error;
                for (const auto& path : output.written) message += " — already exported: " + path_text(path);
                return Value(Object{{"ok", Value(false)}, {"error", Value(std::move(message))},
                                    {"written", Value(std::move(paths))}});
            }
            return Value(Object{{"ok", Value(true)}, {"result", Value(Object{
                {"paths", Value(std::move(paths))}, {"warnings", Value(std::move(warnings))},
                {"revision", Value(art.revision())}})}});
        } else if (method == "layer_css") {
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            if (art.stroke_active()) return failure("Finish the current stroke before copying CSS");
            if (art.selected_layers().size() > 1) return failure("Select one layer for this export");
            auto css = layer_css_export(art.document(), art.selected(), static_cast<iiSharedCanvas::FrameIndex>(frame));
            if (!css) return failure(css.error());
            Value::Array losses;
            losses.reserve(css->losses.size());
            for (const auto& loss : css->losses) losses.emplace_back(loss);
            return Value(Object{{"ok", Value(true)}, {"result", Value(Object{
                {"declarations", Value(std::move(css->declarations))}, {"losses", Value(std::move(losses))}})}});
        } else if (method == "layer_svg") {
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            if (art.stroke_active()) return failure("Finish the current stroke before copying SVG");
            if (art.selected_layers().size() > 1) return failure("Select one layer for this export");
            auto svg = layer_svg_export(art.document(), art.selected(), static_cast<iiSharedCanvas::FrameIndex>(frame),
                                        art.active_canvas_region());
            if (!svg) return failure(svg.error());
            if (svg->svg.size() > 1024 * 1024) return failure("SVG exceeds the agent response budget");
            Value::Array warnings, rasterized_layers;
            for (const auto& value : svg->warnings) warnings.emplace_back(value);
            for (const auto& value : svg->rasterizedLayers) rasterized_layers.emplace_back(value);
            return Value(Object{{"ok", Value(true)}, {"result", Value(Object{
                {"svg", Value(std::move(svg->svg))}, {"rasterized", Value(svg->rasterized)},
                {"warnings", Value(std::move(warnings))}, {"rasterized_layers", Value(std::move(rasterized_layers))}})}});
        } else if (method == "arrange_layer") {
            const auto direction = text(params, "direction");
            using iiSharedCanvas::LayerArrangement;
            LayerArrangement action;
            if (direction == "front") action = LayerArrangement::Front;
            else if (direction == "forward") action = LayerArrangement::Forward;
            else if (direction == "backward") action = LayerArrangement::Backward;
            else if (direction == "back") action = LayerArrangement::Back;
            else return failure("Unknown layer arrangement direction");
            if (art.stroke_active()) return failure("Finish the current stroke before arranging layers");
            const auto revision = art.revision();
            const auto selected = art.selected();
            const auto plan = iiSharedCanvas::LayerArrangementPlanner{}(
                art.document(), art.selected_layers(), action);
            if (!plan.ok()) return failure(plan.error);
            success = art.apply_layer_order(plan.order, revision, selected);
        } else if (method == "reveal_all") {
            success = art.reveal_all();
        } else if (method == "crop_to_selection") {
            if (art.stroke_active()) return failure("Finish the current stroke before cropping");
            const auto dense = art.selection_mask_handle();
            const auto tiled = art.tiled_selection_handle();
            const auto bounds = selection_crop_bounds({{iiSharedCanvas::canvasOrigin(art.document()),
                                                         art.document().extent}, dense.get(), tiled.get()});
            if (!bounds) return failure(bounds.error());
            success = art.reframe_canvas(*bounds);
        } else if (method == "rotate_canvas") {
            // Signed clockwise degrees are an explicit, finite protocol input.
            success = art.rotate_canvas(number(params, "degrees"));
        } else if (method == "orient_canvas") {
            const auto name = text(params, "operation");
            CanvasOrientation operation;
            if (name == "rotate_180") operation = CanvasOrientation::rotate_180;
            else if (name == "rotate_clockwise") operation = CanvasOrientation::rotate_clockwise;
            else if (name == "rotate_counterclockwise") operation = CanvasOrientation::rotate_counterclockwise;
            else if (name == "flip_horizontal") operation = CanvasOrientation::flip_horizontal;
            else if (name == "flip_vertical") operation = CanvasOrientation::flip_vertical;
            else return failure("Unknown canvas orientation");
            success = art.orient_canvas(operation);
        } else if (method == "select_layer_mask") {
            success = art.select_layer_mask(text(params, "layer_id"));
        } else if (method == "create_layer_mask") {
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            const auto mode = member(params, "mode") ? text(params, "mode") : "automatic";
            auto initialization = LayerMaskInitialization::automatic;
            if (mode == "reveal_all") initialization = LayerMaskInitialization::reveal_all;
            else if (mode == "hide_all") initialization = LayerMaskInitialization::hide_all;
            else if (mode == "reveal_selection") initialization = LayerMaskInitialization::reveal_selection;
            else if (mode == "hide_selection") initialization = LayerMaskInitialization::hide_selection;
            else if (mode != "automatic") return failure("Unknown layer mask initialization");
            success = art.create_layer_mask(static_cast<iiSharedCanvas::FrameIndex>(frame), initialization);
        } else if (method == "set_layer_mask_enabled") {
            success = art.set_layer_mask_enabled(boolean(params, "enabled"));
        } else if (method == "remove_layer_mask") {
            success = art.remove_layer_mask();
        } else if (method == "apply_layer_mask") {
            success = art.apply_layer_mask();
        } else if (method == "create_mask_from_transparency") {
            success = art.create_mask_from_transparency();
        } else if (method == "create_vector_mask") {
            const auto mode = text(params, "mode");
            if (mode != "reveal_all" && mode != "hide_all") return failure("Unknown vector mask initialization");
            success = art.create_vector_mask(mode == "reveal_all" ? VectorMaskInitialization::reveal_all
                                                                  : VectorMaskInitialization::hide_all,
                                             text(params, "asset_id"));
        } else if (method == "set_vector_mask_enabled") {
            success = art.set_vector_mask_enabled(boolean(params, "enabled"));
        } else if (method == "remove_vector_mask") {
            success = art.remove_vector_mask();
        } else if (method == "copy_layer_style") {
            auto value = art.copy_layer_style();
            if (!value) return failure(value.error());
            impl_->copied_layer_style = std::move(*value);
        } else if (method == "paste_layer_style" || method == "clear_layer_style") {
            if ((member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision()) ||
                (member(params, "expected_generation") && unsigned_integer(params, "expected_generation") != art.history_generation()))
                return failure("The document or history changed; request the style operation again");
            if (method == "paste_layer_style") {
                if (!impl_->copied_layer_style) return failure("Copy a layer style first");
                success = art.paste_layer_style(*impl_->copied_layer_style);
            } else success = art.clear_layer_style();
        } else if (method == "set_clipping_mask") {
            success = art.set_clipping_mask(boolean(params, "enabled"));
        }
#if CONGREGATION_DESKTOP_SEMANTIC
        else if (method == "mask_all_objects") {
            // This session owns its document and model directory. The job
            // receives a detached snapshot and publishes only its own plan.
            if (art.stroke_active() || art.layer_mask_selected()) return failure("Finish the current interaction first");
            const auto revision=art.revision(),generation=art.history_generation();
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=revision) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=generation))
                return failure("The document revision or history is stale");
            const auto frame=unsigned_integer(params,"frame");
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("The object frame is invalid");
            const auto layers=art.selected_layers();
            if (layers.size()!=1 || layers.front()!=art.selected()) return failure("Select one layer before detecting objects");
            const auto selected=art.selected();
            const ii::visual::vision::Limits limits;
            auto snapshot=prepare_semantic_selection_snapshot({art.document(),
                static_cast<iiSharedCanvas::FrameIndex>(frame),art.active_canvas_region(),limits.image.dimension,
                limits.image.pixel_bytes/4,limits.image.pixel_bytes});
            if (!snapshot) return failure(std::string(snapshot.error()));
            auto objects=execute_object_mask_job({snapshot->document,selected,snapshot->frame,snapshot->region,
                native_path(text(params,"model_directory")),limits,{}, {}});
            if (!objects) return failure(objects.error());
            success=objects->object_count==0 || art.apply_object_mask_groups(selected,revision,generation,
                std::move(objects->relations),limits.objects);
        }
        else if (method == "select_subject" || method == "select_sky") {
            // The caller supplies the trusted model directory for this one
            // isolated session. Inference owns a detached snapshot and never
            // accesses the GUI's live document or another agent's selection.
            if (art.stroke_active()) return failure("Finish the current stroke before changing selection");
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document revision is stale");
            const auto frame = unsigned_integer(params, "frame");
            if (frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("The selection frame is invalid");
            const ii::visual::vision::Limits limits;
            auto snapshot = prepare_semantic_selection_snapshot({art.document(),
                static_cast<iiSharedCanvas::FrameIndex>(frame), art.active_canvas_region(),
                limits.image.dimension, limits.image.pixel_bytes / 4, limits.image.pixel_bytes});
            if (!snapshot) return failure(std::string(snapshot.error()));
            const auto& document = art.document();
            const bool tiled = selection_uses_tiled_storage(document.canvasMode, document.extent);
            auto selected = execute_semantic_selection_job({method == "select_subject" ? SemanticSelectionKind::subject : SemanticSelectionKind::sky,
                *snapshot, native_path(text(params, "model_directory")), tiled, limits, {}});
            if (!selected) return failure(selected.error());
            if (selected->dense) success = art.apply_selection_mask(std::move(*selected->dense));
            else if (selected->tiled) success = art.apply_tiled_selection_mask(std::move(*selected->tiled));
            else return failure("The selection result is empty");
        }
#endif
        else if (method == "select_rectangle") {
            success = art.set_selection(iiSharedCanvas::SelectionGeometry::Rectangle,
                {number(params, "x1"), number(params, "y1")}, {number(params, "x2"), number(params, "y2")});
        } else if (method == "feather_selection") {
            success = art.feather_selection(number(params, "radius"));
        } else if (method == "resize_selection") {
            const auto operation=text(params,"operation");
            if (operation!="expand" && operation!="contract")
                throw std::invalid_argument("Invalid selection resize operation");
            success = art.resize_selection(operation=="expand" ? SelectionResize::Expand : SelectionResize::Contract,
                                           positive_component(params,"radius"));
        } else if (method == "border_selection") {
            success = art.refine_selection(SelectionRefinement::Border, positive_component(params,"width"));
        } else if (method == "smooth_selection") {
            success = art.refine_selection(SelectionRefinement::Smooth, positive_component(params,"radius"));
        } else if (method == "grow_selection" || method == "similar_selection") {
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            const auto tolerance = member(params, "tolerance") ? number(params, "tolerance") : 0.;
            const auto current = member(params, "current_layer") ? boolean(params, "current_layer") : false;
            const auto antialias = member(params, "antialias") ? boolean(params, "antialias") : false;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() ||
                std::floor(frame) != frame || tolerance < 0 || tolerance > 1)
                throw std::invalid_argument("Invalid frame or color tolerance");
            if (art.stroke_active()) return failure("Finish the current stroke before changing the selection");
            const auto dense = art.selection_mask_handle();
            const auto tiled = art.tiled_selection_handle();
            auto expanded = expand_selection_colors({art.document(), art.selected(),
                static_cast<iiSharedCanvas::FrameIndex>(frame), dense.get(), tiled.get(), tolerance,
                current, antialias, method == "grow_selection"});
            if (!expanded) return failure(expanded.error());
            success = std::visit([&](auto&& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, iiSharedCanvas::RasterMask>) return art.apply_selection_mask(std::move(value));
                else return art.apply_tiled_selection_mask(std::move(value));
            }, std::move(*expanded));
        } else if (method == "paste_special_png") {
            if ((member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision()) ||
                (member(params, "expected_generation") && unsigned_integer(params, "expected_generation") != art.history_generation()))
                return failure("The document changed; request the paste again");
            const auto mode_name = text(params, "mode");
            const auto mode = mode_name == "in_place" ? PasteSpecialMode::in_place :
                              mode_name == "into_selection" ? PasteSpecialMode::into_selection :
                              mode_name == "outside_selection" ? PasteSpecialMode::outside_selection :
                              throw std::invalid_argument("Invalid paste operation");
            const iiSharedCanvas::Point position{number(params, "x"), number(params, "y")};
            auto bytes = paste_png_bytes(params);
            auto decoded = iiSharedCanvas::decodeBitmap(bytes);
            if (!decoded.ok()) return failure(decoded.result.message);
            success = art.paste_special_pixels(std::move(decoded.asset.pixels), "Pasted image", position, mode);
        } else if (method == "clear_pixels" || method == "cut_pixels") {
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            auto prepared = art.prepare_selected_pixels(static_cast<iiSharedCanvas::FrameIndex>(frame), method == "cut_pixels");
            if (!prepared) return failure(art.error());
            if (method == "clear_pixels") {
                success = art.commit_selected_pixels(std::move(*prepared));
            } else {
                // The agent returns detached bytes; it never reads or changes
                // the OS clipboard. Refuse large responses before committing.
                Value::Array bytes;
                if (prepared->clipboard.width > 0 && prepared->clipboard.height > 0) {
                    const auto encoded = iiSharedCanvas::encodeBitmap(prepared->clipboard);
                    if (!encoded.ok()) return failure(encoded.result.message);
                    if (encoded.bytes.size() > 1024 * 1024) return failure("Cut image exceeds the agent response budget");
                    bytes.reserve(encoded.bytes.size());
                    for (const auto byte : encoded.bytes) bytes.emplace_back(std::uint64_t(byte));
                }
                const auto origin = prepared->clipboard_origin;
                if (!art.commit_selected_pixels(std::move(*prepared))) return failure(art.error());
                return Value(Object{{"ok", Value(true)}, {"result", Value(Object{
                    {"state", impl_->state()}, {"clipboard_png", Value(std::move(bytes))},
                    {"origin_x", Value(std::int64_t(origin.x))}, {"origin_y", Value(std::int64_t(origin.y))}})}});
            }
        } else if (method == "paint_layer_mask") {
            if (!art.layer_mask_selected()) return failure("Select a layer mask before painting");
            const auto x1 = number(params, "x1"), y1 = number(params, "y1");
            const auto x2 = number(params, "x2"), y2 = number(params, "y2");
            const auto size = number(params, "size"), color = number(params, "argb");
            if (size <= 0 || color < 0 || color > std::numeric_limits<std::uint32_t>::max() || std::floor(color) != color)
                throw std::invalid_argument("Invalid brush size or ARGB color");
            iiSharedCanvas::BitmapBrush brush;
            brush.size = size; brush.argb = static_cast<std::uint32_t>(color);
#if CONGREGATION_DESKTOP_DOCUMENTS
            if (impl_->active_sampled_brush) {
                BrushState current;
                current.dynamics.pressureToSize = 1.0;
                current.dynamics.pressureToFlow = 1.0;
                current.dynamics.pressureToOpacity = 1.0;
                current.dynamics.pressureToOpacityEnabled = brush.pressureToOpacityEnabled;
                auto selected = apply_sampled_brush_tip(current, *impl_->active_sampled_brush);
                if (!selected) return failure(selected.error());
                brush.engineState = std::move(*selected);
            }
#endif
            success = art.begin({x1, y1}, 1, brush) && art.end({x2, y2}, 1);
            if (!success) art.cancel();
        } else if (method == "purge_histories" || method == "purge_undo") {
            success = art.purge_histories();
        } else if (method == "undo") {
            success = art.undo();
        } else if (method == "redo") {
            success = art.redo();
        } else if (method == "save_copy") {
            const auto requested = native_path(text(params, "path"));
            const auto name=member(params,"format") ? text(params,"format") : "native";
            const auto format=save_copy_format_from_name(name);
            if (!format) return failure("Unknown copy format");
            success = art.save_copy(requested,*format,&copy_warnings);
        }
#if !CONGREGATION_DESKTOP_DOCUMENTS
        else if (method == "save") {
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
        }
#endif
        else {
            return failure("Unknown mask agent method");
        }
        if (!success) return failure(art.error().empty() ? "The operation could not be completed" : art.error());
        // The open operation may replace Artwork, so inspect the current owner
        // rather than retaining the earlier borrowed reference after dispatch.
        const PixelSelectionIdentity selection_after{impl_->artwork->selection_mask_handle(),
                                                       impl_->artwork->tiled_selection_handle()};
        if (selection_edges_should_restore(selection_before, selection_after))
            impl_->selection_edges_visible = true;
        auto state=impl_->state();
        if (method=="save_copy") {
            const auto object=state.get<Object>();
            if (!object) return failure("Cannot encode the copy result");
            auto result=object->get();
            Value::Array output;
            for (auto& warning:copy_warnings) output.emplace_back(std::move(warning));
            result.insert_or_assign("warnings",Value(std::move(output)));
            state=Value(std::move(result));
        }
        if (method=="import_video" || method=="import_image_sequence") {
            const auto object=state.get<Object>();
            if (!object) return failure("Cannot encode the video import result");
            auto result=object->get();Value::Array warnings;
            if (!video_import_warning.empty()) warnings.emplace_back(std::move(video_import_warning));
            result.insert_or_assign("warnings",Value(std::move(warnings)));
            state=Value(std::move(result));
        }
        return Value(Object{{"ok", Value(true)}, {"result", std::move(state)}});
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
