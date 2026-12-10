#pragma once

#include <iiJson>
#include <iiSharedCanvas>
#include <expected>
#include <filesystem>
#include <iosfwd>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {

// A detached script carries session selection separately from the persistent
// document. Mask handles own immutable data and may safely cross to a worker.
struct AgentScriptSelection final {
    std::vector<std::string> layers;
    std::string active;
    bool layer_mask=false;
    std::shared_ptr<const iiSharedCanvas::RasterMask> dense;
    std::shared_ptr<const iiSharedCanvas::TiledMask> tiled;
    // Logical rows are separate from the flattened layer projection. They
    // carry group selection through the isolated script owner without
    // transferring a live document or mutable selection handle.
    std::vector<std::string> nodes;
    std::string active_node;
};
struct AgentScriptResult final {
    iiSharedCanvas::Document document;
    AgentScriptSelection selection;
};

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

    // Initialize one private, isolated document from caller-owned IISC bytes.
    // The supplied selection must match it. No native window is borrowed.
    [[nodiscard]] std::expected<void,std::string> begin_script(
        std::string_view snapshot,const AgentScriptSelection& selection);
    // Copy the final document and immutable selection before the session dies.
    // The caller bounds serialized document and raster storage before copying.
    [[nodiscard]] std::expected<AgentScriptResult,std::string> finish_script(std::size_t maximum_bytes) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Serve one request and response per UTF-8 line until EOF; diagnostics never use stdout.
[[nodiscard]] bool serve_mask_agent(std::istream&, std::ostream&, const std::filesystem::path& temporary_root);

} // namespace congregation::native
