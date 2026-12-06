#include <Agent/MaskAgent.h>
#include <iiFileProvider>
#include <iiJson>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using Value = ii::json::Value;
using Object = Value::Object;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
const Value& field(const Value& value, const char* key) {
    const auto entry = value.find(key); if (!entry) throw std::runtime_error(std::string("Missing ") + key);
    return entry->get();
}
Value call(MaskAgentSession& agent, const char* method, Object params = {}) {
    return agent.invoke(Value(Object{{"method", Value(method)}, {"params", Value(std::move(params))}}));
}
const Value& success(const Value& value) {
    const auto ok = field(value, "ok").get<bool>();
    if (!ok || !ok->get()) throw std::runtime_error("Agent brush request failed");
    return field(value, "result");
}
std::size_t count(const Value& value) {
    const auto entries = field(value, "entries").get<Value::Array>();
    if (!entries) throw std::runtime_error("Brush entries are not an array");
    return entries->get().size();
}
std::uint64_t integer(const Value& value, const char* key) {
    const auto entry = field(value, key).get<std::uint64_t>();
    if (!entry) throw std::runtime_error("Expected an unsigned integer");
    return entry->get();
}
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(), "cannot create isolated agent resources");
    MaskAgentSession agent(directory.path()), other(directory.path());
    check(count(success(call(agent, "brush_preset_catalog"))) == 0, "agent catalog was not initially empty");
    success(call(agent, "create_document", {{"width", Value(8)}, {"height", Value(8)}}));
    success(call(agent, "render_clouds", {{"operation", Value("clouds")}, {"foreground", Value(std::uint64_t(0xff000000))},
        {"background", Value(std::uint64_t(0xffffffff))}, {"seed", Value(std::uint64_t(1))}}));
    auto request = Object{{"id", Value("sample")}, {"name", Value("작업용")}, {"frame", Value(std::uint64_t(0))}};
    check(!field(call(agent, "define_brush_preset", request), "ok").get<bool>()->get(),
          "brush definition accepted a missing selection");
    success(call(agent, "select_rectangle", {{"x1", Value(1.)}, {"y1", Value(1.)}, {"x2", Value(5.)}, {"y2", Value(5.)}}));
    const auto before = integer(success(call(agent, "state")), "revision");
    auto defined = call(agent, "define_brush_preset", request);
    check(count(success(defined)) == 1 && integer(success(defined), "generation") == 2,
          "the independent agent did not define a brush preset");
    check(integer(success(call(agent, "state")), "revision") == before,
          "defining a brush changed the document or its history");
    check(count(success(call(other, "brush_preset_catalog"))) == 0, "one agent changed another session's catalog");
    request["id"] = Value("duplicate");
    check(!field(call(agent, "define_brush_preset", request), "ok").get<bool>()->get() &&
          count(success(call(agent, "brush_preset_catalog"))) == 1, "duplicate names changed the catalog");
    request["name"] = Value("Other"); request["expected_generation"] = Value(std::uint64_t(1));
    check(!field(call(agent, "define_brush_preset", request), "ok").get<bool>()->get(), "a stale generation was accepted");
    auto selected = call(agent, "select_brush_preset", {{"id", Value("sample")}, {"expected_generation", Value(std::uint64_t(2))}});
    const auto name = field(success(selected), "selected_id").get<std::string>();
    check(name && name->get() == "sample" && integer(success(call(agent, "state")), "revision") == before,
          "selecting a preset changed the document or selected the wrong brush");
    std::cout << "MASK_AGENT_BRUSH_PRESET_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}
