#include <Agent/MaskAgent.h>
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
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
const Value& member(const Value& value, const char* key) {
    const auto item = value.find(key); if (!item) throw std::runtime_error(std::string("missing ") + key); return item->get();
}
Value call(MaskAgentSession& agent, const char* method, Object params = {}) {
    return agent.invoke(Value(Object{{"method", Value(method)}, {"params", Value(std::move(params))}}));
}
const Value& success(const Value& value) {
    const auto ok = member(value, "ok").get<bool>();
    if (!ok || !ok->get()) throw std::runtime_error("pixel ratio agent request failed");
    return member(value, "result");
}
std::size_t count(const Value& value) {
    const auto entries = member(value, "entries").get<Value::Array>();
    if (!entries) throw std::runtime_error("pixel ratio entries are not an array");
    return entries->get().size();
}
std::uint64_t integer(const Value& value, const char* key) {
    const auto item = member(value, key).get<std::uint64_t>();
    if (!item) throw std::runtime_error("invalid pixel ratio component");
    return item->get();
}
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(), "cannot create agent resources");
    MaskAgentSession agent(directory.path()), other(directory.path());
    auto result = call(agent, "pixel_ratio_catalog");
    check(count(success(result)) == 8, "the independent session did not expose defaults");
    result = call(agent, "define_pixel_ratio", {{"id", Value("custom")}, {"name", Value("작업용")}, {"factor", Value("1.25")}});
    check(count(success(result)) == 9, "the agent did not define a custom ratio");
    const auto invalid = call(agent, "define_pixel_ratio", {{"id", Value("other")}, {"name", Value("작업용")}, {"factor", Value("2")}});
    check(!member(invalid, "ok").get<bool>()->get() && count(success(call(agent, "pixel_ratio_catalog"))) == 9,
          "a name collision changed the agent catalog");
    check(count(success(call(other, "pixel_ratio_catalog"))) == 8, "an agent changed another session's presets");
    success(call(agent, "create_document", {{"width", Value(8)}, {"height", Value(8)}}));
    result = call(agent, "apply_pixel_ratio", {{"id", Value("custom")}});
    const auto& state = success(result);
    check(integer(state, "pixel_aspect_numerator") == 5 && integer(state, "pixel_aspect_denominator") == 4,
          "the agent did not apply its selected exact ratio");
    result = call(agent, "delete_pixel_ratio", {{"id", Value("view-aspect-pal")}});
    check(count(success(result)) == 8, "the agent did not delete a default ratio");
    result = call(agent, "reset_pixel_ratios", {{"mode", Value("append")}});
    check(count(success(result)) == 9, "append reset did not restore defaults and retain custom ratios");
    result = call(agent, "reset_pixel_ratios", {{"mode", Value("replace")}});
    check(count(success(result)) == 8, "replace reset did not remove custom ratios");
    result = call(agent, "state");
    check(integer(success(result), "pixel_aspect_numerator") == 5,
          "resetting presets changed the already open document");
    result = call(agent, "undo");
    check(integer(success(result), "pixel_aspect_numerator") == 1,
          "the ratio selection was not an undoable document edit");
    std::cout << "MASK_AGENT_PIXEL_RATIO_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}
