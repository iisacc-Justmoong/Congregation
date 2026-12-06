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
    if (!ok || !ok->get()) throw std::runtime_error("Agent pattern request failed");
    return field(value, "result");
}
std::size_t count(const Value& value, const char* key) {
    const auto entries = field(value, key).get<Value::Array>();
    if (!entries) throw std::runtime_error("Expected an array");
    return entries->get().size();
}
std::uint64_t integer(const Value& value, const char* key) {
    const auto entry = field(value, key).get<std::uint64_t>();
    if (!entry) throw std::runtime_error("Expected an unsigned integer");
    return entry->get();
}
} // namespace

int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(), "cannot create isolated agent resources");
    MaskAgentSession agent(directory.path()), other(directory.path());
    check(count(success(call(agent, "pattern_preset_catalog")), "entries") == 0,
          "the independent pattern catalog was not empty");
    success(call(agent, "create_document", {{"width", Value(8)}, {"height", Value(8)}}));
    success(call(agent, "render_clouds", {{"operation", Value("clouds")}, {"foreground", Value(std::uint64_t(0xff000000))},
        {"background", Value(std::uint64_t(0xffffffff))}, {"seed", Value(std::uint64_t(1))}}));
    const auto before = integer(success(call(agent, "state")), "revision");
    const auto layer_count = count(success(call(agent, "state")), "layers");
    Object request{{"id", Value("sample")}, {"name", Value("작업용")}, {"frame", Value(std::uint64_t(0))}};
    auto defined = call(agent, "define_pattern_preset", request);
    check(count(success(defined), "entries") == 1 && integer(success(defined), "generation") == 2 &&
              integer(success(call(agent, "state")), "revision") == before,
          "defining the complete canvas changed the document or did not save a pattern");
    check(count(success(call(other, "pattern_preset_catalog")), "entries") == 0,
          "one agent changed another session's pattern catalog");
    request["id"] = Value("duplicate");
    check(!field(call(agent, "define_pattern_preset", request), "ok").get<bool>()->get(),
          "a duplicate pattern name was accepted");
    request["name"] = Value("Other"); request["expected_generation"] = Value(std::uint64_t(1));
    check(!field(call(agent, "define_pattern_preset", request), "ok").get<bool>()->get(),
          "a stale pattern catalog generation was accepted");
    auto applied = call(agent, "apply_pattern_preset", {{"id", Value("sample")},
        {"frame", Value(std::uint64_t(0))}, {"expected_generation", Value(std::uint64_t(2))},
        {"expected_revision", Value(before)}});
    check(count(success(applied), "layers") == layer_count + 1 &&
              integer(success(applied), "revision") > before,
          "the saved pattern did not create a document layer");
    check(!field(call(agent, "apply_pattern_preset", {{"id", Value("sample")}, {"frame", Value(std::uint64_t(0))},
        {"expected_revision", Value(before)}}), "ok").get<bool>()->get(), "a stale document revision was accepted");
    check(count(success(call(agent, "undo")), "layers") == layer_count,
          "the agent's pattern layer was not undoable");
    std::cout << "MASK_AGENT_PATTERN_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}
