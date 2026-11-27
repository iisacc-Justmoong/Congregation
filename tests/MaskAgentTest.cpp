#include <Agent/MaskAgent.h>
#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiJson>
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using Value = ii::json::Value;
using Object = Value::Object;

namespace {
// Fail with the violated behavior while preserving the fixture for the caller.
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// Return one JSON object member or fail if the protocol response is incomplete.
const Value& member(const Value& value, std::string_view key) {
    auto found = value.find(key);
    if (!found) throw std::runtime_error("Missing response field: " + std::string(key));
    return found->get();
}

// Exercise the same request boundary used by the line-oriented agent process.
Value call(MaskAgentSession& session, std::string method, Object params = {}) {
    return session.invoke(Value(Object{{"method", Value(std::move(method))}, {"params", Value(std::move(params))}}));
}

// Create a native document with a valid lower layer for clipping.
std::string fixture(const std::filesystem::path& root, const std::filesystem::path& output) {
    Artwork original(root);
    require(original.create(32, 32) && original.add_layer(), "cannot create agent fixture");
    const auto selected = original.selected();
    require(original.save(output), "cannot save agent fixture: " + original.error());
    return selected;
}
}

int main(int argc, char** argv) try {
    if (argc == 3 && std::string_view(argv[1]) == "--serve")
        return serve_mask_agent(std::cin, std::cout, native_path(argv[2])) ? 0 : 1;
    if (argc == 4 && std::string_view(argv[1]) == "--fixture") {
        std::cout << fixture(native_path(argv[2]), native_path(argv[3])) << '\n';
        return 0;
    }
    require(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    require(directory.isValid(), "cannot isolate agent fixture");
    const auto source = directory.path() / "original.iisc";
    const auto destination = directory.path() / "edited.iisc";
    const auto id = fixture(directory.path(), source);
    const auto original = iiFileProvider::native::File::read(source);
    MaskAgentSession session(directory.path());
    const auto success = [&](Value value) {
        const auto state = member(value, "ok").get<bool>();
        require(state && state->get(), "agent request failed");
        return value;
    };
    const auto opened = success(call(session, "open", {{"path", Value(path_text(source))}}));
    const auto layers = member(member(opened, "result"), "layers").get<Value::Array>();
    require(layers && std::ranges::any_of(layers->get(), [&](const Value& value) {
                const auto name = member(value, "id").get<std::string>();
                return name && name->get() == id;
            }), "agent could not discover the document's layer identities");
    success(call(session, "select_layer", {{"layer_id", Value(id)}}));
    success(call(session, "create_layer_mask", {{"frame", Value(0)}}));
    success(call(session, "paint_layer_mask", {{"x1", Value(4.)}, {"y1", Value(4.)},
        {"x2", Value(10.)}, {"y2", Value(4.)}, {"size", Value(6.)}, {"argb", Value(std::uint64_t(0xff000000U))}}));
    success(call(session, "undo")); success(call(session, "redo"));
    success(call(session, "set_clipping_mask", {{"enabled", Value(true)}}));
    const auto state = success(call(session, "state"));
    const auto& result = member(state, "result");
    require(member(result, "has_mask").get<bool>()->get() && member(result, "clipped").get<bool>()->get(),
            "agent state did not expose the mask and clipping");
    require(iiFileProvider::native::File::read(source) == original, "agent modified the source without saving");
    const auto unsaved_open = call(session, "open", {{"path", Value(path_text(source))}});
    require(!member(unsaved_open, "ok").get<bool>()->get(), "opening another file discarded unsaved agent edits");
    iiFileProvider::native::File::write(source, "external edit");
    const auto conflict = call(session, "save", {{"path", Value(path_text(source))}});
    require(!member(conflict, "ok").get<bool>()->get() &&
            iiFileProvider::native::File::read(source) == "external edit",
            "agent overwrote a changed source file");
    success(call(session, "save", {{"path", Value(path_text(destination))}}));
    Artwork reopened(directory.path());
    require(reopened.open(destination), "cannot reopen agent output");
    const auto* item = iiSharedCanvas::findLayer(reopened.document(), id);
    require(item && iiSharedCanvas::layerProperties(*item).appearance.rasterMask &&
            iiSharedCanvas::layerProperties(*item).appearance.clippedToBelow,
            "agent changes did not survive explicit save");
    const auto invalid = call(session, "unknown");
    require(!member(invalid, "ok").get<bool>()->get(), "unknown method was accepted");
    std::cout << "mask agent passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
