#include "ShapeRasterization.h"
#include <Document/ShapeCombinationPlan.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <new>
#include <optional>
#include <set>
#include <type_traits>
#include <utility>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;

// A Bézier curve lies inside the hull of its controls. This conservative
// bound therefore detects content that would be clipped by the raster asset.
struct Bounds final { double left = 0, top = 0, right = 0, bottom = 0; bool present = false; };

bool include(Bounds& bounds, Point point) noexcept {
    if (!std::isfinite(point.x) || !std::isfinite(point.y)) return false;
    if (!bounds.present) { bounds = {point.x, point.y, point.x, point.y, true}; return true; }
    bounds.left = std::min(bounds.left, point.x); bounds.right = std::max(bounds.right, point.x);
    bounds.top = std::min(bounds.top, point.y); bounds.bottom = std::max(bounds.bottom, point.y);
    return true;
}

Bounds unite(Bounds first, const Bounds& second) noexcept {
    if (!second.present) return first;
    if (!first.present) return second;
    first.left = std::min(first.left, second.left); first.top = std::min(first.top, second.top);
    first.right = std::max(first.right, second.right); first.bottom = std::max(first.bottom, second.bottom);
    return first;
}

// Transform all corners to obtain a conservative hull for rotations, shears
// and reflections. Nonfinite results are rejected before rendering.
std::optional<Bounds> transformed(Bounds bounds, const AffineTransform& t) noexcept {
    if (!bounds.present) return bounds;
    Bounds result;
    for (const auto point : std::array<Point, 4>{{{bounds.left, bounds.top}, {bounds.right, bounds.top},
                                                  {bounds.left, bounds.bottom}, {bounds.right, bounds.bottom}}})
        if (!include(result, {t.m11 * point.x + t.m21 * point.y + t.translationX,
                              t.m12 * point.x + t.m22 * point.y + t.translationY})) return {};
    return result;
}

// The SDK renderer can flatten one curve into 1,024 segments. Counting that
// maximum bounds the work before the renderer receives untrusted geometry.
std::optional<std::pair<Bounds, std::size_t>> path_bounds(const VectorPath& path, bool stroke) noexcept {
    Bounds bounds; std::size_t cost = 0;
    for (const auto& command : path.commands) {
        if (command.valueless_by_exception()) return {};
        bool ok = true; std::size_t increment = 1;
        std::visit([&](const auto& value) {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, MoveTo> || std::is_same_v<T, LineTo>) ok = include(bounds, value.point);
            else if constexpr (std::is_same_v<T, QuadraticTo>) {
                increment = 1024; ok = include(bounds, value.control) && include(bounds, value.end);
            } else if constexpr (std::is_same_v<T, CubicTo>) {
                increment = 1024; ok = include(bounds, value.control1) && include(bounds, value.control2) && include(bounds, value.end);
            }
        }, command);
        if (!ok || cost > std::numeric_limits<std::size_t>::max() - increment) return {};
        cost += increment;
    }
    if (stroke && path.stroke && bounds.present) {
        const auto radius = path.stroke->width / 2;
        if (!std::isfinite(radius) || radius < 0) return {};
        bounds.left -= radius; bounds.top -= radius; bounds.right += radius; bounds.bottom += radius;
        if (!std::isfinite(bounds.left) || !std::isfinite(bounds.top) ||
            !std::isfinite(bounds.right) || !std::isfinite(bounds.bottom)) return {};
    }
    return std::pair{bounds, cost};
}

// Postorder expressions permit nonrecursive bounds and cost calculation. A
// subtraction or intersection cannot extend beyond its first operand.
std::optional<std::pair<Bounds, std::size_t>> geometry(const VectorAsset& asset, std::size_t budget) {
    if (asset.paths.empty() || asset.paths.size() > budget || asset.id.size() > 4096) return {};
    std::vector<std::pair<Bounds, std::size_t>> paths; paths.reserve(asset.paths.size());
    for (const auto& path : asset.paths) {
        auto value = path_bounds(path, !asset.shape.has_value());
        if (!value || value->second > budget) return {};
        if (!asset.shape && !path.fill && !path.stroke) value->first = {};
        paths.push_back(*value);
    }
    if (!asset.shape) {
        Bounds bounds; std::size_t cost = 0;
        for (const auto& value : paths) {
            if (value.second > budget - cost) return {};
            cost += value.second; bounds = unite(bounds, value.first);
        }
        return std::pair{bounds, cost};
    }
    const auto& expression = *asset.shape;
    if (expression.nodes.empty() || expression.nodes.size() > budget || expression.root >= expression.nodes.size()) return {};
    std::vector<std::pair<Bounds, std::size_t>> nodes; nodes.reserve(expression.nodes.size());
    for (const auto& node : expression.nodes) {
        std::pair<Bounds, std::size_t> value;
        if (node.kind == ShapeExpressionKind::Path) {
            if (node.first >= paths.size()) return {};
            value = paths[node.first];
        } else {
            if (node.first >= nodes.size()) return {};
            value = nodes[node.first];
            if (node.kind == ShapeExpressionKind::Transform) {
                const auto bounds = transformed(value.first, node.transform);
                if (!bounds) return {};
                value.first = *bounds;
            } else {
                if (node.second >= nodes.size() ||
                    (node.kind != ShapeExpressionKind::Union && node.kind != ShapeExpressionKind::Subtract &&
                     node.kind != ShapeExpressionKind::Intersect && node.kind != ShapeExpressionKind::ExclusiveOr)) return {};
                const auto& other = nodes[node.second];
                if (other.second > budget - value.second) return {};
                value.second += other.second;
                if (node.kind == ShapeExpressionKind::Union || node.kind == ShapeExpressionKind::ExclusiveOr)
                    value.first = unite(value.first, other.first);
            }
        }
        if (value.second >= budget) return {};
        ++value.second; nodes.push_back(value);
    }
    return nodes[expression.root];
}

// Largest singular value of the document transform, evaluated after scaling
// to avoid overflow. Downscaling retains at least native source resolution.
std::optional<double> density(const AffineTransform& value) noexcept {
    if (!std::isfinite(value.translationX) || !std::isfinite(value.translationY)) return {};
    const auto scale = std::max({std::abs(value.m11), std::abs(value.m12), std::abs(value.m21), std::abs(value.m22)});
    if (!std::isfinite(scale) || scale == 0) return {};
    const auto a = value.m11 / scale, b = value.m12 / scale, c = value.m21 / scale, d = value.m22 / scale;
    const auto determinant = a * d - b * c;
    if (!std::isfinite(determinant) || determinant == 0) return {};
    const auto sum = a*a + b*b + c*c + d*d;
    const auto magnitude = scale * std::sqrt((sum + std::sqrt(std::max(0., sum*sum - 4*determinant*determinant))) / 2);
    if (!std::isfinite(magnitude)) return {};
    return std::max(1., magnitude);
}
} // namespace

std::expected<std::vector<RasterizedShape>, std::string>
prepare_shape_rasterization(const ShapeRasterizationRequest& request) {
    if (request.layer_ids.empty() || request.maximum_pixels == 0 || request.maximum_work == 0)
        return std::unexpected("Select at least one shape and provide nonzero work limits");
    try {
        std::set<std::string> seen;
        std::vector<RasterizedShape> result; result.reserve(request.layer_ids.size());
        std::size_t remaining_pixels = request.maximum_pixels, remaining_work = request.maximum_work;
        for (const auto& id : request.layer_ids) {
            if (id.empty() || !seen.insert(id).second) return std::unexpected("Shape layer identities must be unique");
            const auto* layer = findLayer(request.document, id);
            const auto* vector_layer = layer ? std::get_if<StaticVectorLayer>(layer) : nullptr;
            if (!vector_layer || request.document.relations.locks.effective(request.document, id) != LayerLock::None)
                return std::unexpected("Each selected layer must be an unlocked static shape");
            const auto& properties = vector_layer->properties;
            if (properties.artboardId && !findArtboard(request.document, *properties.artboardId))
                return std::unexpected("The shape's artboard is unavailable");
            // Styles operate in document coordinates after the content is
            // sampled and remain editable on the replacement layer. Filters
            // operate at asset resolution, so resampling their input could
            // change their appearance and remains unsupported here.
            if (!properties.motion.empty() ||
                std::ranges::any_of(properties.appearance.filters, [](const auto& filter) { return filter.enabled; }))
                return std::unexpected("Animated shapes and enabled asset-resolution filters are not yet supported");
            const auto* asset = findVectorAsset(request.document, vector_layer->content.assetId);
            if (!asset || asset->viewport.width <= 0 || asset->viewport.height <= 0)
                return std::unexpected("The vector content or its viewport is unavailable");
            if (const auto issue = validateShapeExpression(*asset); !issue.empty())
                return std::unexpected(issue);
            const auto analyzed = geometry(*asset, remaining_work);
            if (!analyzed || !analyzed->first.present || analyzed->first.left < 0 || analyzed->first.top < 0 ||
                analyzed->first.right > asset->viewport.width || analyzed->first.bottom > asset->viewport.height)
                return std::unexpected("The shape geometry exceeds its safe raster domain or work limit");
            const auto frame = properties.frameRange ? properties.frameRange->firstFrame : FrameIndex{0};
            if (frame >= request.document.timeline.frameCount) return std::unexpected("The shape frame is invalid");
            const auto resolution = density(sampleLayerAt(request.document, *layer, frame).transform);
            if (!resolution) return std::unexpected("The shape transform is invalid");
            const auto width = std::ceil(double(asset->viewport.width) * *resolution);
            const auto height = std::ceil(double(asset->viewport.height) * *resolution);
            if (!std::isfinite(width) || !std::isfinite(height) || width < 1 || height < 1 ||
                width > std::numeric_limits<int>::max() || height > std::numeric_limits<int>::max())
                return std::unexpected("The shape resolution exceeds the coordinate limit");
            const auto w = static_cast<std::size_t>(width), h = static_cast<std::size_t>(height);
            if (h > remaining_pixels / w) return std::unexpected("The shapes exceed the pixel budget");
            const auto pixels = w * h;
            if (analyzed->second == 0 || analyzed->second > remaining_work / 16 ||
                pixels > remaining_work / (analyzed->second * 16))
                return std::unexpected("The shapes exceed the rendering work budget");
            remaining_pixels -= pixels; remaining_work -= pixels * analyzed->second * 16;
            Document detached; detached.formatVersion = request.document.formatVersion; detached.extent = asset->viewport;
            detached.assets.emplace_back(*asset);
            detached.layers.emplace_back(StaticVectorLayer{{"shape", "Shape"}, StaticSource{asset->id}});
            auto rendered = renderFrameRegion(detached, 0, {{0, 0}, asset->viewport},
                                              {static_cast<int>(w), static_cast<int>(h)}, RasterSampling::Nearest);
            if (!rendered.ok()) return std::unexpected(rendered.message.empty() ? "Cannot rasterize the selected shape" : rendered.message);
            result.push_back({id, std::move(rendered.pixels), double(w) / asset->viewport.width,
                              double(h) / asset->viewport.height});
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to prepare the selected shapes");
    } catch (const std::exception& error) {
        return std::unexpected(error.what());
    }
}
} // namespace congregation::native
