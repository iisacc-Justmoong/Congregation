#include <Agent/MaskAgent.h>
#include <iiFileProvider>
#include <iiJson>
#include <cmath>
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
    const auto ok = field(value,"ok").get<bool>();
    if (!ok || !ok->get()) throw std::runtime_error("Agent snap request failed");
    return field(value,"result");
}
bool flag(const Value& value, const char* key) {
    const auto entry = field(value,key).get<bool>(); if (!entry) throw std::runtime_error("Expected a boolean");
    return entry->get();
}
double real(const Value& value, const char* key) {
    const auto entry = field(value,key).get<double>(); if (!entry) throw std::runtime_error("Expected a real number");
    return entry->get();
}
}
int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(), "cannot create agent resources");
    MaskAgentSession agent(directory.path()), other(directory.path());
    success(call(agent,"create_document",{{"width",Value(64)},{"height",Value(64)}}));
    success(call(other,"create_document",{{"width",Value(64)},{"height",Value(64)}}));
    success(call(agent,"render_clouds",{{"operation",Value("clouds")},{"foreground",Value(std::uint64_t(0xff000000))},
        {"background",Value(std::uint64_t(0xffffffff))},{"seed",Value(std::uint64_t(1))}}));
    auto configured = call(agent,"set_snap_settings",{{"enabled",Value(true)}, {"grid",Value(false)},
                                                        {"document_bounds",Value(true)}});
    check(flag(success(configured),"snap_enabled") && flag(success(configured),"snap_document_bounds"),
          "The agent did not publish its own snap settings");
    check(!flag(success(call(other,"state")),"snap_enabled"), "A snap setting leaked into another session");
    auto request = Object{{"x",Value(60.)},{"y",Value(59.)},{"scale_x",Value(2.)},{"scale_y",Value(2.)},
                          {"grid_visible",Value(false)},{"tolerance",Value(8.)}};
    auto snapped = call(agent,"snap_position",request);
    check(real(success(snapped),"x") == 64. && real(success(snapped),"y") == 59. &&
          flag(success(snapped),"matched_x") && !flag(success(snapped),"matched_y"),
          "The agent used the wrong document edge or screen-space threshold");
    success(call(agent,"set_snap_settings",{{"enabled",Value(true)},{"grid",Value(true)},
                                               {"document_bounds",Value(false)}}));
    request = {{"x",Value(31.)},{"y",Value(9.)},{"scale_x",Value(1.)},{"scale_y",Value(1.)},
               {"grid_visible",Value(true)},{"grid_interval_x",Value(32.)},{"grid_interval_y",Value(32.)},
               {"tolerance",Value(8.)}};
    snapped = call(agent,"snap_position",request);
    check(real(success(snapped),"x") == 32. && real(success(snapped),"y") == 9., "The explicit grid was not used");
    request["grid_visible"] = Value(false);
    snapped = call(agent,"snap_position",request);
    check(real(success(snapped),"x") == 31., "A hidden grid attracted agent coordinates");
    request["scale_x"] = Value(0.);
    const auto rejected = call(agent,"snap_position",request);
    check(!flag(rejected,"ok") && flag(success(call(agent,"state")),"snap_enabled"),
          "An invalid request changed agent state");
    auto layer_settings = call(agent,"set_snap_settings",{{"enabled",Value(true)},{"grid",Value(false)},
        {"document_bounds",Value(false)},{"layers",Value(true)}});
    check(flag(success(layer_settings),"snap_layers"), "The layer snap preference was not published");
    request = {{"x",Value(60.)},{"y",Value(30.)},{"scale_x",Value(1.)},{"scale_y",Value(1.)},
               {"grid_visible",Value(false)},{"tolerance",Value(8.)},{"frame",Value(0)}};
    snapped = call(agent,"snap_position",request);
    check(real(success(snapped),"x") == 64., "The agent ignored the document's layer boundary");
    const auto active = field(success(layer_settings), "layer_id").get<std::string>();
    check(bool(active), "The fixture has no selected layer identity");
    request["excluded_layer_ids"] = Value(Value::Array{Value(active->get())});
    snapped = call(agent,"snap_position",request);
    check(real(success(snapped),"x") == 60., "The agent snapped to an excluded layer");
    request["excluded_layer_ids"] = Value(Value::Array{Value("missing")});
    check(!flag(call(agent,"snap_position",request),"ok"), "An unknown excluded layer was accepted");
    request.erase("frame");
    check(!flag(call(agent,"snap_position",request),"ok"), "A layer snap without an explicit frame was accepted");
    std::cout << "MASK_AGENT_SNAP_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
