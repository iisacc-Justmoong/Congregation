#pragma once

#include <iiSharedCanvas>
#include <algorithm>
#include <cstdint>
#include <expected>
#include <string>

namespace congregation::native {

// The caller owns the remaining aggregate allowances. Each embedded reference,
// including repeated references to one asset, consumes its own allowance.
struct EmbeddedRenderBudget final {
    std::uint64_t pixels;
    std::uint64_t bytes = 64ULL * 1024 * 1024;
    std::size_t layers = 4096;
};

// Inspect linked canvases before a composite renderer can allocate their full
// views. Input documents remain immutable; the caller-owned budget can be
// partially consumed even if a later reference fails, so discard it on error.
// Exhausted limits, malformed data or nested depth beyond eight return an
// explicit error. The operation has no file, window or global state and can run
// concurrently on independently owned budgets and immutable documents.
[[nodiscard]] inline std::expected<void, std::string> inspect_embedded_canvases(
    const iiSharedCanvas::Document& document, iiSharedCanvas::FrameIndex frame,
    EmbeddedRenderBudget& budget, std::uint32_t depth)
{
    using namespace iiSharedCanvas;
    constexpr std::uint32_t maximum_depth = 8;
    if (document.layers.size() > budget.layers)
        return std::unexpected("The composite exceeds its layer budget");
    budget.layers -= document.layers.size();
    for (const auto& layer : document.layers) {
        const auto* asset = resolveAssetAt(document, layer, frame);
        const auto* linked = asset ? std::get_if<LinkedCanvasAsset>(asset) : nullptr;
        if (!linked) continue;
        if (depth >= maximum_depth || linked->document.size() > budget.bytes || budget.pixels == 0)
            return std::unexpected("The embedded canvas exceeds the capture budget");
        SerializationLimits limits;
        limits.maximumEmbeddedCanvasDepth = maximum_depth - depth;
        limits.maximumContainerBytes = std::min(limits.maximumContainerBytes, budget.bytes);
        limits.maximumEmbeddedCanvasBytes = std::min(limits.maximumEmbeddedCanvasBytes, budget.bytes);
        limits.maximumCanvasPixels = std::min(limits.maximumCanvasPixels, budget.pixels);
        limits.maximumTotalRasterPixels = std::min(limits.maximumTotalRasterPixels, budget.pixels);
        limits.maximumTotalAudioSamples = std::min(limits.maximumTotalAudioSamples, budget.pixels);
        limits.maximumCannySamples = std::min(limits.maximumCannySamples, budget.pixels);
        limits.maximumScribbleSamples = std::min(limits.maximumScribbleSamples, budget.pixels);
        limits.maximumLineArtSamples = std::min(limits.maximumLineArtSamples, budget.pixels);
        limits.maximumNormalMapSamples = std::min(limits.maximumNormalMapSamples, budget.pixels);
        limits.maximumShuffleSamples = std::min(limits.maximumShuffleSamples, budget.pixels);
        limits.maximumTileSamples = std::min(limits.maximumTileSamples, budget.pixels);
        limits.maximumReferenceSamples = std::min(limits.maximumReferenceSamples, budget.pixels);
        limits.maximumDepthSamples = std::min(limits.maximumDepthSamples, budget.pixels);
        limits.maximumTimelineProjectBytes = std::min(limits.maximumTimelineProjectBytes, budget.bytes);
        limits.maximumTimelineMediaBytes = std::min(limits.maximumTimelineMediaBytes, budget.bytes);
        auto decoded = decodeIisc(linked->document, limits);
        if (!decoded.ok() || linked->frame >= decoded.document.timeline.frameCount)
            return std::unexpected("The embedded canvas is invalid or exceeds the capture budget");
        const auto view = documentViewRegion(decoded.document);
        if (view.extent.width <= 0 || view.extent.height <= 0)
            return std::unexpected("The embedded canvas has an invalid render extent");
        const auto pixels = std::uint64_t(view.extent.width) * std::uint64_t(view.extent.height);
        if (pixels > budget.pixels)
            return std::unexpected("The embedded canvas exceeds the capture pixel budget");
        budget.pixels -= pixels;
        budget.bytes -= linked->document.size();
        if (auto nested = inspect_embedded_canvases(decoded.document, linked->frame, budget, depth + 1); !nested)
            return std::unexpected(nested.error());
    }
    return {};
}
} // namespace congregation::native
