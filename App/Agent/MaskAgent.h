#pragma once

#include <iiJson>
#include <filesystem>
#include <iosfwd>
#include <memory>

namespace congregation::native {

// Owns an isolated, single-threaded artwork session for agent mask operations.
// The working copy is temporary; callers explicitly choose when and where to save.
class MaskAgentSession final {
public:
    // Create a private working directory under the supplied temporary root.
    explicit MaskAgentSession(const std::filesystem::path& temporary_root);
    // Close the working document and release the private temporary directory.
    ~MaskAgentSession();
    // A document and its undo history have exactly one session owner.
    MaskAgentSession(const MaskAgentSession&) = delete;
    MaskAgentSession& operator=(const MaskAgentSession&) = delete;

    // Dispatch one validated method request and return an owned JSON response.
    [[nodiscard]] ii::json::Value invoke(const ii::json::Value& request);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Serve one request and response per UTF-8 line until EOF; diagnostics never use stdout.
[[nodiscard]] bool serve_mask_agent(std::istream&, std::ostream&, const std::filesystem::path& temporary_root);

} // namespace congregation::native
