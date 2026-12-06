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
#include <variant>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
using Value = ii::json::Value;
using Object = Value::Object;
namespace fs = std::filesystem;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void fixture(const fs::path& path) {
    Document document; document.extent = {4, 4}; document.timeline.frameCount = 4; document.timeline.frameRate = {24, 1};
    document.assets.emplace_back(VideoAsset{"video", {12, 1}, {makeRasterLayer(2, 2, 0xffff0000U), makeRasterLayer(2, 2, 0xff0000ffU)}});
    document.layers.emplace_back(VideoLayer{{"video-layer", "Video"}, StaticSource{"video"}});
    const auto encoded = encodeIisc(document); require(encoded.ok(), "Cannot encode video fixture");
    iiFileProvider::native::File::create(path, std::string_view(reinterpret_cast<const char*>(encoded.bytes.data()), encoded.bytes.size()));
}
void inspect(const fs::path& path, std::string_view expected) {
    const auto bytes = iiFileProvider::native::File::read(path);
    const auto decoded = decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
    require(decoded.ok(), "Cannot decode session output"); const auto* layer = findLayer(decoded.document, "video-layer");
    require(layer, "The session output lost its layer");
    if (expected == "video") require(std::holds_alternative<VideoLayer>(*layer), "Expected an editable video layer");
    else if (expected == "blue") {
        const auto* bitmap = std::get_if<StaticBitmapLayer>(layer);
        const auto* pixels = bitmap ? findRasterAsset(decoded.document, bitmap->content.assetId) : nullptr;
        require(pixels && pixels->pixels.pixels == std::vector<std::uint32_t>(4, 0xff0000ffU), "Expected the blue static frame");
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
    require(!field(call(one, "rasterize_video", {{"frame", Value(std::uint64_t{2})}, {"expected_revision", Value(revision + 1)}}), "ok").get<bool>()->get(), "A stale revision was accepted");
    require(!field(call(one, "rasterize_video", {{"frame", Value(std::uint64_t{9})}}), "ok").get<bool>()->get(), "An invalid frame was accepted");
    const auto changed = call(one, "rasterize_video", {{"frame", Value(std::uint64_t{2})}, {"expected_revision", Value(revision)}});
    require(number(success(changed), "revision") > revision, "The video frame was not committed");
    const auto output = temporary.path() / "converted.iisc"; const auto other = temporary.path() / "other.iisc";
    (void)success(call(one, "save_copy", {{"path", Value(output.string())}, {"format", Value("native")}}));
    (void)success(call(two, "save_copy", {{"path", Value(other.string())}, {"format", Value("native")}}));
    inspect(output, "blue"); inspect(other, "video");
    (void)success(call(one, "undo")); const auto undone = temporary.path() / "undone.iisc";
    (void)success(call(one, "save_copy", {{"path", Value(undone.string())}, {"format", Value("native")}})); inspect(undone, "video");
    require(iiFileProvider::native::File::read(source) == original, "An agent modified its source document");
    std::cout << "VIDEO_RASTERIZATION_AGENT_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
