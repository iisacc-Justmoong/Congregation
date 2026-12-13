#pragma once
#include <iiJson/Value.h>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <string>
#include <string_view>

namespace congregation::native {
// Owner-supplied limits apply independently to source, VM memory, JSON
// exchanges and host calls. The host supplies cancellation/deadline checks.
struct ScriptLimits final {
    std::size_t source_bytes=0,heap_bytes=0,stack_bytes=0,json_bytes=0,maximum_calls=0;
    std::uint64_t timeout_milliseconds=0;
};
// Parse a bounded, versioned application resource. No file is accessed.
[[nodiscard]] std::expected<ScriptLimits,std::string> parse_script_limits(std::string_view);

// Evaluate one JavaScript source with only `document.call(method, params)`
// exposed. Dispatch receives an owned JSON request for a private document;
// the caller supplies and serializes that capability, cancellation and all
// resource budgets. No shell, native module, filesystem or network is exposed
// by this VM. A failure returns no partially published live document.
struct ScriptRequest final {
    std::string_view source,filename;
    ScriptLimits limits;
    std::function<ii::json::Value(const ii::json::Value&)> dispatch;
    std::function<bool()> interrupted;
};
[[nodiscard]] std::expected<void,std::string> run_document_script(const ScriptRequest&);
} // namespace congregation::native
