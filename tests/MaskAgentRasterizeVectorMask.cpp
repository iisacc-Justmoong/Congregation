#include <Agent/MaskAgent.h>
#include <iiFileProvider>
#include <iiJson>
#include <iiSharedCanvas>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
using Value = ii::json::Value;
using Object = Value::Object;
namespace fs = std::filesystem;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void fixture(const fs::path& path) {
    Document document; document.extent = {4, 4};
    document.assets.emplace_back(RasterAsset{"content", makeRasterLayer(4, 4, 0xffa04020U)});
    VectorPath path_data;
    path_data.commands = {MoveTo{{1, 1}}, iiSharedCanvas::LineTo{{3, 1}},
                          iiSharedCanvas::LineTo{{3, 3}}, iiSharedCanvas::LineTo{{1, 3}}, ClosePath{}};
    path_data.fill = SolidPaint{0x20102030U};
    document.assets.emplace_back(VectorAsset{"vector-mask", {4, 4}, {std::move(path_data)}});
    StaticBitmapLayer layer{{"layer", "Layer"}, StaticSource{"content"}};
    LayerMask mask; mask.assetId = "vector-mask"; mask.channel = MaskChannel::Alpha;
    layer.properties.appearance.vectorMask = mask; document.layers.emplace_back(std::move(layer));
    const auto encoded = encodeIisc(document); require(encoded.ok(), "Cannot encode the mask fixture");
    iiFileProvider::native::File::create(path, std::string_view(reinterpret_cast<const char*>(encoded.bytes.data()), encoded.bytes.size()));
}
void inspect(const fs::path& path, std::string_view expected) {
    const auto bytes = iiFileProvider::native::File::read(path);
    const auto decoded = decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
    require(decoded.ok(), "Cannot decode session output");
    const auto* layer = findLayer(decoded.document, "layer"); require(layer, "The session output lost its layer");
    const auto& appearance = layerProperties(*layer).appearance;
    if (expected == "vector") require(appearance.vectorMask && !appearance.rasterMask, "Expected the original vector mask");
    else if (expected == "raster") {
        const auto* pixels = appearance.rasterMask ? findRasterAsset(decoded.document, appearance.rasterMask->assetId) : nullptr;
        require(!appearance.vectorMask && pixels && pixels->pixels.width == 4 && pixels->pixels.height == 4 &&
                pixels->pixels.pixels[0] == 0 && pixels->pixels.pixels[5] == 0xffffffffU,
                "Expected the rasterized mask coverage");
    } else throw std::runtime_error("Unknown fixture inspection");
}
const Value& field(const Value& value, const char* name) {
    const auto item = value.find(name); if (!item) throw std::runtime_error(std::string("Missing field: ") + name); return item->get();
}
Value call(MaskAgentSession& agent, const char* method, Object params = {}) {
    return agent.invoke(Value(Object{{"method", Value(method)}, {"params", Value(std::move(params))}}));
}
const Value& success(const Value& value) {
    const auto ok = field(value, "ok").get<bool>(); if (!ok || !ok->get()) throw std::runtime_error("Agent request failed");
    return field(value, "result");
}
std::uint64_t number(const Value& value, const char* name) {
    const auto result = field(value, name).get<std::uint64_t>(); if (!result) throw std::runtime_error("Expected an unsigned integer"); return result->get();
}
}
int main(int argc, char** argv) try {
    if (argc == 3 && std::string_view(argv[1]) == "--fixture") { fixture(fs::path{argv[2]}); return 0; }
    if (argc == 4 && std::string_view(argv[1]) == "--inspect") { inspect(fs::path{argv[2]}, argv[3]); return 0; }
    require(argc == 2, "An isolated resources directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(fs::path{argv[1]}); require(temporary.isValid(), "Cannot create agent resources");
    const auto source = temporary.path() / "source.iisc"; fixture(source); const auto original = iiFileProvider::native::File::read(source);
    MaskAgentSession one(temporary.path()), two(temporary.path());
    const auto initial = call(one, "open", {{"path", Value(source.string())}}); const auto revision = number(success(initial), "revision");
    (void)success(call(two, "open", {{"path", Value(source.string())}}));
    require(!field(call(one, "rasterize_vector_mask", {{"expected_revision", Value(revision + 1)}}), "ok").get<bool>()->get(),
            "A stale revision was accepted");
    const auto changed = call(one, "rasterize_vector_mask", {{"expected_revision", Value(revision)}});
    require(number(success(changed), "revision") > revision, "The vector mask was not committed");
    const auto converted = temporary.path() / "converted.iisc", other = temporary.path() / "other.iisc";
    (void)success(call(one, "save_copy", {{"path", Value(converted.string())}, {"format", Value("native")}}));
    (void)success(call(two, "save_copy", {{"path", Value(other.string())}, {"format", Value("native")}}));
    inspect(converted, "raster"); inspect(other, "vector");
    (void)success(call(one, "undo")); const auto undone = temporary.path() / "undone.iisc";
    (void)success(call(one, "save_copy", {{"path", Value(undone.string())}, {"format", Value("native")}})); inspect(undone, "vector");
    require(iiFileProvider::native::File::read(source) == original, "An agent modified its source document");
    std::cout << "VECTOR_MASK_RASTERIZATION_AGENT_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
