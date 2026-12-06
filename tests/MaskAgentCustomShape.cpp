#include <Agent/MaskAgent.h>
#include <iiFileProvider>
#include <iiJson>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

using namespace congregation::native;
using namespace iiSharedCanvas;
using Value = ii::json::Value;
using Object = Value::Object;
namespace fs = std::filesystem;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void fixture(const fs::path& path) {
    Document document; document.extent = {8, 8};
    VectorPath path_data;
    path_data.commands = {MoveTo{{0, 0}}, iiSharedCanvas::LineTo{{3, 0}}, iiSharedCanvas::LineTo{{3, 3}}, ClosePath{}};
    path_data.fill = SolidPaint{0xff204060};
    document.assets.emplace_back(VectorAsset{"shape-source", {4, 4}, {std::move(path_data)}});
    document.layers.emplace_back(StaticVectorLayer{{"vector-layer", "Vector"}, StaticSource{"shape-source"}});
    const auto encoded = encodeIisc(document);
    require(encoded.ok(), "Cannot encode the isolated vector fixture");
    iiFileProvider::native::File::create(path,
        std::string_view(reinterpret_cast<const char*>(encoded.bytes.data()), encoded.bytes.size()));
}
const Value& field(const Value& value, const char* name) {
    const auto item = value.find(name);
    if (!item) throw std::runtime_error(std::string("Missing field: ") + name);
    return item->get();
}
Value call(MaskAgentSession& agent, const char* method, Object params = {}) {
    return agent.invoke(Value(Object{{"method", Value(method)}, {"params", Value(std::move(params))}}));
}
const Value& success(const Value& value) {
    const auto result = field(value, "ok").get<bool>();
    if (!result || !result->get()) throw std::runtime_error("The custom shape agent request failed");
    return field(value, "result");
}
std::size_t count(const Value& value, const char* key) {
    const auto entries = field(value, key).get<Value::Array>();
    if (!entries) throw std::runtime_error("Expected an array");
    return entries->get().size();
}
std::uint64_t number(const Value& value, const char* key) {
    const auto item = field(value, key).get<std::uint64_t>();
    if (!item) throw std::runtime_error("Expected an unsigned integer");
    return item->get();
}
} // namespace

int main(int argc, char** argv) try {
    if (argc == 3 && std::string_view(argv[1]) == "--fixture") {
        fixture(fs::path{argv[2]}); return 0;
    }
    require(argc == 2, "A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    require(directory.isValid(), "Cannot allocate isolated agent resources");
    const auto source = directory.path() / "fixture.iisc";
    fixture(source);
    const auto original = iiFileProvider::native::File::read(source);
    MaskAgentSession one(directory.path()), two(directory.path());
    require(count(success(call(one, "shape_preset_catalog")), "entries") == 0,
            "A new session did not have an empty shape catalog");
    const auto opened = call(one, "open", {{"path", Value(source.string())}});
    const auto before = number(success(opened), "revision");
    const auto layers = count(success(opened), "layers");
    Object definition{{"id", Value("sample")}, {"name", Value("나의 도형")},
                      {"frame", Value(std::uint64_t{0})}, {"expected_revision", Value(before)}};
    auto defined = call(one, "define_shape_preset", definition);
    require(count(success(defined), "entries") == 1 && number(success(defined), "generation") == 2 &&
            number(success(call(one, "state")), "revision") == before,
            "Defining a shape changed the document or failed to save the preset");
    require(count(success(call(two, "shape_preset_catalog")), "entries") == 0,
            "One session changed another session's shape catalog");
    definition["id"] = Value("duplicate");
    require(!field(call(one, "define_shape_preset", definition), "ok").get<bool>()->get(),
            "A duplicate shape name was accepted");
    definition["name"] = Value("Other"); definition["expected_generation"] = Value(std::uint64_t{1});
    require(!field(call(one, "define_shape_preset", definition), "ok").get<bool>()->get(),
            "A stale catalog generation was accepted");
    auto applied = call(one, "apply_shape_preset", {{"id", Value("sample")}, {"x", Value(2.0)},
        {"y", Value(3.0)}, {"color", Value(std::uint64_t{0xffa03020})}, {"frame", Value(std::uint64_t{0})},
        {"expected_generation", Value(std::uint64_t{2})}, {"expected_revision", Value(before)}});
    require(count(success(applied), "layers") == layers + 1 && number(success(applied), "revision") > before,
            "The saved shape did not create a vector layer");
    require(!field(call(one, "apply_shape_preset", {{"id", Value("sample")}, {"x", Value(0.0)},
        {"y", Value(0.0)}, {"color", Value(std::uint64_t{0xff000000})}, {"frame", Value(std::uint64_t{0})},
        {"expected_revision", Value(before)}}), "ok").get<bool>()->get(), "A stale document revision was accepted");
    require(count(success(call(one, "undo")), "layers") == layers, "Shape insertion could not be undone");
    require(iiFileProvider::native::File::read(source) == original, "An agent modified its source document");
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
