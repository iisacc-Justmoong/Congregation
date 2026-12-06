#include "CustomShapeCapture.h"

#include <cmath>
#include <cstdint>
#include <exception>
#include <type_traits>
#include <utility>
#include <variant>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;

// These predicates only inspect supplied values and never dereference resources.
[[nodiscard]] bool finite(Point point) noexcept {
    return std::isfinite(point.x) && std::isfinite(point.y);
}
[[nodiscard]] bool finite(const AffineTransform& value) noexcept {
    return std::isfinite(value.m11) && std::isfinite(value.m12) &&
           std::isfinite(value.m21) && std::isfinite(value.m22) &&
           std::isfinite(value.translationX) && std::isfinite(value.translationY);
}

// A preset is a filled contour, so every subpath must start once and close
// after at least one segment. Validate coordinates before copying any geometry.
[[nodiscard]] bool closed_finite_path(const VectorPath& path) noexcept {
    bool open = false, segment = false, contour = false;
    for (const auto& command : path.commands) {
        const auto valid = std::visit([&](const auto& item) {
            using T = std::decay_t<decltype(item)>;
            if constexpr (std::is_same_v<T, MoveTo>) {
                if (open || !finite(item.point)) return false;
                open = true; segment = false; return true;
            } else if constexpr (std::is_same_v<T, LineTo>) {
                if (!open || !finite(item.point)) return false;
                segment = true; return true;
            } else if constexpr (std::is_same_v<T, QuadraticTo>) {
                if (!open || !finite(item.control) || !finite(item.end)) return false;
                segment = true; return true;
            } else if constexpr (std::is_same_v<T, CubicTo>) {
                if (!open || !finite(item.control1) || !finite(item.control2) || !finite(item.end)) return false;
                segment = true; return true;
            } else {
                if (!open || !segment) return false;
                open = false; contour = true; return true;
            }
        }, command);
        if (!valid) return false;
    }
    return contour && !open;
}

// Sampling a layer assumes ordered, finite keyframes. Bound and check this
// borrowed data before calling the SDK's sampling routine.
[[nodiscard]] bool sampleable(const LayerProperties& properties, FrameIndex frame_count,
                              std::size_t maximum_keys) noexcept {
    if (!finite(properties.transform) || properties.motion.size() > maximum_keys) return false;
    FrameIndex previous = 0;
    bool first = true;
    for (const auto& key : properties.motion) {
        const auto& v = key.value;
        if ((!first && key.frame <= previous) || key.frame >= frame_count ||
            !finite(v.position) || !finite(v.scale) || !finite(v.anchor) ||
            !std::isfinite(v.rotationDegrees) || !std::isfinite(v.opacity) ||
            (key.interpolation != MotionInterpolation::Hold &&
             key.interpolation != MotionInterpolation::Linear &&
             key.interpolation != MotionInterpolation::SmoothStep)) return false;
        previous = key.frame; first = false;
    }
    return true;
}

// The SDK resolves dynamic content with binary searches. Validate their
// ordering and bound traversal first, including the shared frame/key lists.
[[nodiscard]] bool ordered_timing(const Document& document, const Layer& layer,
                                  std::size_t budget) noexcept {
    const auto& properties = layerProperties(layer);
    if (properties.frameRange && (properties.frameRange->firstFrame > properties.frameRange->lastFrame ||
                                  properties.frameRange->lastFrame >= document.timeline.frameCount)) return false;
    const auto* source = keyframedLayerSource(layer);
    if (!source) return true;
    if (source->frameIndices.size() > budget || document.frames.size() > budget) return false;
    FrameIndex previous = 0;
    bool first = true;
    for (const auto frame : source->frameIndices) {
        if ((!first && frame <= previous) || frame >= document.timeline.frameCount) return false;
        previous = frame; first = false;
    }
    previous = 0; first = true;
    std::size_t keys = 0;
    for (const auto& frame : document.frames) {
        if ((!first && frame.index <= previous) || frame.index >= document.timeline.frameCount ||
            frame.keyframes.size() > budget - keys) return false;
        keys += frame.keyframes.size();
        for (std::size_t i = 1; i < frame.keyframes.size(); ++i)
            if (frame.keyframes[i - 1].layerId >= frame.keyframes[i].layerId) return false;
        previous = frame.index; first = false;
    }
    return true;
}
} // namespace

std::expected<CapturedCustomShape, std::string>
capture_custom_shape(const CustomShapeCaptureRequest& request) {
  try {
    const auto& document = request.document;
    if (request.layer_id.empty() || !request.maximum_paths || !request.maximum_commands ||
        request.frame >= document.timeline.frameCount)
        return std::unexpected("The layer, frame or geometry budget is invalid");
    const auto* layer = findLayer(document, std::string(request.layer_id));
    if (!layer) return std::unexpected("The selected vector layer does not exist");
    if (!ordered_timing(document, *layer, request.maximum_commands))
        return std::unexpected("The selected layer has invalid or excessive timeline data");
    const auto* resolved = resolveAssetAt(document, *layer, request.frame);
    const auto* asset = resolved ? std::get_if<VectorAsset>(resolved) : nullptr;
    if (!asset || asset->id.empty() || asset->viewport.width <= 0 || asset->viewport.height <= 0 ||
        asset->paths.empty() || asset->paths.size() > request.maximum_paths)
        return std::unexpected("The selected layer has no bounded vector geometry at this frame");
    std::size_t commands = 0;
    for (const auto& path : asset->paths) {
        if (path.commands.size() > request.maximum_commands - commands || !closed_finite_path(path))
            return std::unexpected("The selected geometry is open, malformed or exceeds its budget");
        commands += path.commands.size();
    }
    if (asset->shape && asset->shape->nodes.size() > request.maximum_commands - commands)
        return std::unexpected("The combined shape exceeds its geometry budget");
    const auto& properties = layerProperties(*layer);
    if (!sampleable(properties, document.timeline.frameCount, request.maximum_commands))
        return std::unexpected("The selected layer has invalid motion or transform data");
    if (properties.artboardId && !findArtboard(document, *properties.artboardId))
        return std::unexpected("The selected layer's artboard is unavailable");
    const auto transform = sampleLayerAt(document, *layer, request.frame).transform;
    const auto determinant = transform.m11 * transform.m22 - transform.m12 * transform.m21;
    if (!finite(transform) || !std::isfinite(determinant) || determinant == 0)
        return std::unexpected("The selected layer's sampled transform is invalid");

    // Validate only the bounded detached geometry, not unrelated user layers.
    // The SDK checks expression references, path paints and viewport invariants.
    Document detached;
    detached.extent = asset->viewport;
    detached.assets.emplace_back(*asset);
    detached.layers.emplace_back(StaticVectorLayer{{"shape-preview", "Shape"}, StaticSource{asset->id}});
    if (!validate(detached).ok()) return std::unexpected("The selected vector geometry is invalid");
    return CapturedCustomShape{std::get<VectorAsset>(std::move(detached.assets.front())), transform};
  } catch (const std::exception& error) {
    return std::unexpected(error.what());
  }
}
} // namespace congregation::native
