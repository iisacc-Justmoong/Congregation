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

using namespace congregation::native;
using namespace iiSharedCanvas;
using Value = ii::json::Value;
using Object = Value::Object;
namespace fs = std::filesystem;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void fixture(const fs::path& path) {
    Document document; document.extent = {2, 1};
    auto pixels = makeRasterLayer(2, 1, 0x80bc0000U); pixels.pixels[1] = 0x80ffbbbbU;
    document.assets.emplace_back(RasterAsset{"content", std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"layer", "Layer"}, StaticSource{"content"}});
    const auto encoded = encodeIisc(document); require(encoded.ok(), "Cannot encode the matte fixture");
    iiFileProvider::native::File::create(path, std::string_view(reinterpret_cast<const char*>(encoded.bytes.data()), encoded.bytes.size()));
}
void inspect(const fs::path& path, std::string_view expected) {
    const auto bytes = iiFileProvider::native::File::read(path);
    const auto decoded = decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
    require(decoded.ok(), "Cannot decode the matte session output");
    const auto* layer = findLayer(decoded.document, "layer");
    const auto* asset = layer ? resolveAssetAt(decoded.document, *layer, 0) : nullptr;
    const auto* bitmap = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    require(bitmap && bitmap->pixels.pixels.size() == 2, "The matte fixture lost its raster");
    const auto first = bitmap->pixels.pixels[0], second = bitmap->pixels.pixels[1];
    if (expected == "original") require(first == 0x80bc0000U && second == 0x80ffbbbbU, "Expected unchanged pixels");
    else if (expected == "black") require((first >> 24) == 128 && ((first >> 16) & 255U) >= 253, "Expected black matte removal");
    else if (expected == "white") require((second >> 24) == 128 && ((second >> 8) & 255U) <= 2 && (second & 255U) <= 2,
                                           "Expected white matte removal");
    else throw std::runtime_error("Unknown inspection");
}
const Value& field(const Value& value, const char* name) {
    const auto item = value.find(name); if (!item) throw std::runtime_error(std::string("Missing field: ") + name); return item->get();
}
Value call(MaskAgentSession& agent, const char* method, Object params = {}) {
    return agent.invoke(Value(Object{{"method", Value(method)}, {"params", Value(std::move(params))}}));
}
const Value& success(const Value& value) {
    const auto ok = field(value, "ok").get<bool>(); if (!ok || !ok->get()) throw std::runtime_error("Matte agent request failed");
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
    require(!field(call(one, "remove_matte", {{"matte", Value("black")}, {"expected_revision", Value(revision + 1)}}), "ok").get<bool>()->get(),
            "A stale matte request was accepted");
    require(!field(call(one, "remove_matte", {{"matte", Value("blue")}}), "ok").get<bool>()->get(),
            "An unsupported matte was accepted");
    const auto changed = call(one, "remove_matte", {{"matte", Value("black")}, {"expected_revision", Value(revision)}});
    require(number(success(changed), "revision") > revision, "The matte removal was not committed");
    const auto converted = temporary.path() / "converted.iisc", other = temporary.path() / "other.iisc";
    (void)success(call(one, "save_copy", {{"path", Value(converted.string())}, {"format", Value("native")}}));
    (void)success(call(two, "save_copy", {{"path", Value(other.string())}, {"format", Value("native")}}));
    inspect(converted, "black"); inspect(other, "original");
    (void)success(call(one, "undo"));
    (void)success(call(one, "remove_matte", {{"matte", Value("white")}}));
    const auto white = temporary.path() / "white.iisc";
    (void)success(call(one, "save_copy", {{"path", Value(white.string())}, {"format", Value("native")}})); inspect(white, "white");
    require(iiFileProvider::native::File::read(source) == original, "An agent modified its source document");
    std::cout << "REMOVE_MATTE_AGENT_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
