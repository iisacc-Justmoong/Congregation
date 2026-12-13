#include "LayerAlignment.h"
#include "LayerContentGeometry.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <unordered_map>
#include <unordered_set>

namespace congregation::native {
using namespace iiSharedCanvas;

std::expected<std::vector<LayerOffset>, std::string>
plan_layer_layout(const Document& document, std::span<const std::string> selected,
                  FrameIndex frame, std::optional<CanvasRegion> reference,
                  LayerLayoutCommand command, std::uint64_t remaining)
{
    if (selected.empty() || frame >= document.timeline.frameCount)
        return std::unexpected("Select a layer at a valid frame");
    std::optional<LayerAlignment> alignment;
    std::optional<LayerAxis> axis;
    LayerDistribution distribution = LayerDistribution::Centers;
    enum class Edge { none, start, end } edge = Edge::none;
    switch (command) {
    case LayerLayoutCommand::align_top: alignment = LayerAlignment::Top; break;
    case LayerLayoutCommand::align_vertical_centers: alignment = LayerAlignment::Middle; break;
    case LayerLayoutCommand::align_bottom: alignment = LayerAlignment::Bottom; break;
    case LayerLayoutCommand::align_left: alignment = LayerAlignment::Left; break;
    case LayerLayoutCommand::align_horizontal_centers: alignment = LayerAlignment::Center; break;
    case LayerLayoutCommand::align_right: alignment = LayerAlignment::Right; break;
    case LayerLayoutCommand::distribute_top: axis = LayerAxis::Vertical; edge = Edge::start; break;
    case LayerLayoutCommand::distribute_vertical_centers: axis = LayerAxis::Vertical; break;
    case LayerLayoutCommand::distribute_bottom: axis = LayerAxis::Vertical; edge = Edge::end; break;
    case LayerLayoutCommand::distribute_left: axis = LayerAxis::Horizontal; edge = Edge::start; break;
    case LayerLayoutCommand::distribute_horizontal_centers: axis = LayerAxis::Horizontal; break;
    case LayerLayoutCommand::distribute_right: axis = LayerAxis::Horizontal; edge = Edge::end; break;
    case LayerLayoutCommand::distribute_horizontal_gaps:
        axis = LayerAxis::Horizontal; distribution = LayerDistribution::Gaps; break;
    case LayerLayoutCommand::distribute_vertical_gaps:
        axis = LayerAxis::Vertical; distribution = LayerDistribution::Gaps; break;
    default: return std::unexpected("Unknown layer layout command");
    }
    if (selected.size() < 2 && (!alignment || !reference))
        return std::unexpected("Select at least two layers or a selection boundary");
    if (reference && (reference->extent.width <= 0 || reference->extent.height <= 0))
        return std::unexpected("The selection boundary is empty");
    try {
        std::unordered_set<std::string_view> seen;
        std::unordered_map<std::string_view, const Layer*> available;
        available.reserve(document.layers.size());
        for (const auto& layer : document.layers)
            available.emplace(layerProperties(layer).id, &layer);
        std::vector<LayerGeometry> geometry;
        geometry.reserve(selected.size());
        LayerContentBounds combined;
        for (const auto& id : selected) {
            if (id.empty() || !seen.insert(id).second)
                return std::unexpected("Layer selection contains duplicate or empty IDs");
            const auto found = available.find(id);
            if (found == available.end()) return std::unexpected("A selected layer no longer exists");
            const auto measured = measure_layer_content(document, *found->second, frame, remaining);
            if (!measured) return std::unexpected(measured.error());
            if (!measured->any) return std::unexpected("A selected layer has no visible content");
            const auto& b = *measured;
            geometry.push_back({id, {b.left, b.top, b.right - b.left, b.bottom - b.top}});
            if (!combined.any) combined = b;
            else {
                combined.left = std::min(combined.left, b.left);
                combined.top = std::min(combined.top, b.top);
                combined.right = std::max(combined.right, b.right);
                combined.bottom = std::max(combined.bottom, b.bottom);
            }
        }
        LayerLayoutResult layout;
        if (alignment) {
            const LayerBounds bounds = reference
                ? LayerBounds{double(reference->origin.x), double(reference->origin.y),
                              double(reference->extent.width), double(reference->extent.height)}
                : LayerBounds{combined.left, combined.top, combined.right - combined.left,
                              combined.bottom - combined.top};
            layout = LayerAlignmentSolver{}(geometry, bounds, *alignment);
        } else {
            // The SDK distributes centers or empty gaps. A zero-size proxy
            // converts an edge into the same center-spacing contract.
            auto anchors = geometry;
            if (edge != Edge::none) for (auto& item : anchors) {
                auto& b = item.bounds;
                if (*axis == LayerAxis::Horizontal) {
                    if (edge == Edge::end) b.x += b.width;
                    b.width = 0;
                } else {
                    if (edge == Edge::end) b.y += b.height;
                    b.height = 0;
                }
            }
            layout = LayerDistributionSolver{}(anchors, *axis, distribution);
        }
        if (!layout.ok()) return std::unexpected(layout.error);
        constexpr double limit = 2147483647.0;
        for (std::size_t i = 0; i < layout.offsets.size(); ++i) {
            const auto& b = geometry[i].bounds;
            const auto& offset = layout.offsets[i];
            if (!std::isfinite(offset.x) || !std::isfinite(offset.y) ||
                std::abs(b.x + offset.x) > limit || std::abs(b.x + b.width + offset.x) > limit ||
                std::abs(b.y + offset.y) > limit || std::abs(b.y + b.height + offset.y) > limit)
                return std::unexpected("The resulting content exceeds the supported coordinate range");
        }
        return std::move(layout.offsets);
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to plan layer layout");
    }
}

std::expected<std::vector<LayerOffset>, std::string>
plan_group_alignment(const Document& document, std::span<const std::string> selected,
                     std::string_view group_id, FrameIndex frame, CanvasRegion reference,
                     LayerLayoutCommand command, std::uint64_t remaining)
{
    if (group_id.empty() || selected.empty() || frame >= document.timeline.frameCount ||
        reference.extent.width <= 0 || reference.extent.height <= 0)
        return std::unexpected("Select a group and a nonempty selection at a valid frame");
    std::optional<LayerAlignment> alignment;
    switch (command) {
    case LayerLayoutCommand::align_top: alignment = LayerAlignment::Top; break;
    case LayerLayoutCommand::align_vertical_centers: alignment = LayerAlignment::Middle; break;
    case LayerLayoutCommand::align_bottom: alignment = LayerAlignment::Bottom; break;
    case LayerLayoutCommand::align_left: alignment = LayerAlignment::Left; break;
    case LayerLayoutCommand::align_horizontal_centers: alignment = LayerAlignment::Center; break;
    case LayerLayoutCommand::align_right: alignment = LayerAlignment::Right; break;
    default: return std::unexpected("A single group cannot be distributed");
    }
    try {
        const auto& tree = document.relations.groups;
        if (!tree.find(group_id)) return std::unexpected("The selected group no longer exists");
        std::unordered_set<std::string_view> ids;
        for (const auto& id : selected)
            if (id.empty() || !ids.insert(id).second)
                return std::unexpected("Group selection contains duplicate or empty IDs");
        // Group masks use document coordinates and have no transform in the
        // model. Moving children alone would silently detach their appearance.
        for (const auto& group : tree.groups()) {
            if (!tree.descendsFrom(group.id, group_id)) continue;
            if (group.mask ||
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
                group.vectorMask ||
#endif
                std::ranges::any_of(group.appearance.styles.effects,
                                                  [](const auto& effect) { return effect.enabled; }))
                return std::unexpected("Group masks or styles require a group-aware alignment");
        }
        for (const auto& link : document.relations.links.edges()) {
            const auto inGroup=[&](const std::string& id) {
                return ids.contains(id) || (tree.find(id) && tree.descendsFrom(id,group_id));
            };
            if (inGroup(link.first) != inGroup(link.second))
                return std::unexpected("The selected group has a link to an outside layer");
        }
        LayerContentBounds bounds;
        std::vector<std::string> descendants;
        descendants.reserve(selected.size());
        for (const auto& layer : document.layers) {
            const auto& properties = layerProperties(layer);
            const auto parent = tree.groupOf(properties.id);
            if (!tree.descendsFrom(parent, group_id)) continue;
            if (!ids.contains(properties.id)) return std::unexpected("The group selection changed");
            descendants.push_back(properties.id);
            if (properties.artboardId) return std::unexpected("Group alignment cannot move artboard content");
            bool visible = layerExistsAt(document, layer, frame) && sampleLayerAt(document, layer, frame).visible;
            auto ancestor = parent;
            std::size_t depth = 0;
            while (!ancestor.empty()) {
                const auto* item = tree.find(ancestor);
                if (!item || ++depth > tree.groups().size()) return std::unexpected("Invalid group hierarchy");
                visible = visible && item->visible;
                ancestor = item->parentId;
            }
            if (!visible) continue;
            const auto measured = measure_layer_content(document, layer, frame, remaining);
            if (!measured) return std::unexpected(measured.error());
            if (!measured->any) continue;
            if (!bounds.any) bounds = *measured;
            else {
                bounds.left = std::min(bounds.left, measured->left);
                bounds.top = std::min(bounds.top, measured->top);
                bounds.right = std::max(bounds.right, measured->right);
                bounds.bottom = std::max(bounds.bottom, measured->bottom);
            }
        }
        if (descendants.size() != selected.size()) return std::unexpected("The group selection changed");
        if (!bounds.any) return std::unexpected("The selected group has no visible content");
        const LayerGeometry geometry{std::string(group_id),
            {bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top}};
        const LayerBounds target{double(reference.origin.x), double(reference.origin.y),
                                 double(reference.extent.width), double(reference.extent.height)};
        const auto layout = LayerAlignmentSolver{}(std::span(&geometry, 1), target, *alignment);
        if (!layout.ok()) return std::unexpected(layout.error);
        if (layout.offsets.size() != 1) return std::unexpected("The group alignment plan is incomplete");
        const auto& move = layout.offsets.front();
        constexpr double limit = 2147483647.0;
        if (!std::isfinite(move.x) || !std::isfinite(move.y) ||
            std::abs(bounds.left + move.x) > limit || std::abs(bounds.right + move.x) > limit ||
            std::abs(bounds.top + move.y) > limit || std::abs(bounds.bottom + move.y) > limit)
            return std::unexpected("The resulting group exceeds the supported coordinate range");
        std::vector<LayerOffset> result;
        result.reserve(descendants.size());
        for (auto& id : descendants) result.push_back({std::move(id), move.x, move.y});
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to plan group alignment");
    }
}

std::expected<NodeLayoutPlan, std::string>
plan_node_layout(const Document& document, std::span<const std::string> selected,
                 FrameIndex frame, std::optional<CanvasRegion> reference,
                 LayerLayoutCommand command, std::uint64_t remaining)
{
    if (selected.empty() || frame>=document.timeline.frameCount)
        return std::unexpected("Select a layer or group at a valid frame");
    if (reference && (reference->extent.width<=0 || reference->extent.height<=0))
        return std::unexpected("The selection boundary is empty");
    std::optional<LayerAlignment> alignment;
    std::optional<LayerAxis> axis;
    LayerDistribution distribution=LayerDistribution::Centers;
    enum class Edge { none, start, end } edge=Edge::none;
    switch (command) {
    case LayerLayoutCommand::align_top: alignment=LayerAlignment::Top;break;
    case LayerLayoutCommand::align_vertical_centers: alignment=LayerAlignment::Middle;break;
    case LayerLayoutCommand::align_bottom: alignment=LayerAlignment::Bottom;break;
    case LayerLayoutCommand::align_left: alignment=LayerAlignment::Left;break;
    case LayerLayoutCommand::align_horizontal_centers: alignment=LayerAlignment::Center;break;
    case LayerLayoutCommand::align_right: alignment=LayerAlignment::Right;break;
    case LayerLayoutCommand::distribute_top: axis=LayerAxis::Vertical;edge=Edge::start;break;
    case LayerLayoutCommand::distribute_vertical_centers: axis=LayerAxis::Vertical;break;
    case LayerLayoutCommand::distribute_bottom: axis=LayerAxis::Vertical;edge=Edge::end;break;
    case LayerLayoutCommand::distribute_left: axis=LayerAxis::Horizontal;edge=Edge::start;break;
    case LayerLayoutCommand::distribute_horizontal_centers: axis=LayerAxis::Horizontal;break;
    case LayerLayoutCommand::distribute_right: axis=LayerAxis::Horizontal;edge=Edge::end;break;
    case LayerLayoutCommand::distribute_horizontal_gaps: axis=LayerAxis::Horizontal;distribution=LayerDistribution::Gaps;break;
    case LayerLayoutCommand::distribute_vertical_gaps: axis=LayerAxis::Vertical;distribution=LayerDistribution::Gaps;break;
    default: return std::unexpected("Unknown layer layout command");
    }
    if (selected.size()<2 && (!alignment || !reference))
        return std::unexpected("Select at least two rows or a selection boundary");
    try {
        const auto& tree=document.relations.groups;
        constexpr std::uint64_t relationshipLimit=64ULL*1024*1024;
        const std::uint64_t relationshipCount=document.layers.size()+tree.groups().size()+
            tree.memberships().size()+document.relations.links.edges().size()+1;
        if (selected.size()>relationshipLimit/relationshipCount)
            return std::unexpected("The layer layout exceeds its relationship budget");
        std::unordered_set<std::string_view> layerIds,nodes;
        std::unordered_map<std::string_view,const Layer*> available;
        for (const auto& layer:document.layers) {
            const auto& id=layerProperties(layer).id;layerIds.insert(id);available.emplace(id,&layer);
        }
        for (const auto& id:selected)
            if (id.empty() || !nodes.insert(id).second || (!layerIds.contains(id) && !tree.find(id)))
                return std::unexpected("Layer selection contains a missing or duplicate row");
        for (const auto& id:selected) {
            const auto* group=tree.find(id);
            auto parent=group ? std::string_view(group->parentId) : tree.groupOf(id);
            for (std::size_t depth=0;!parent.empty();++depth) {
                const auto* item=tree.find(parent);
                if (!item || depth>=tree.groups().size() || nodes.contains(parent))
                    return std::unexpected("Layer selection contains overlapping groups");
                parent=item->parentId;
            }
        }
        std::vector<LayerGeometry> geometry;geometry.reserve(selected.size());
        LayerContentBounds combined;
        for (const auto& id:selected) {
            LayerContentBounds bounds;
            const auto include=[&](const LayerContentBounds& b) {
                if (!b.any) return;
                if (!bounds.any) bounds=b;
                else {bounds.left=std::min(bounds.left,b.left);bounds.top=std::min(bounds.top,b.top);
                      bounds.right=std::max(bounds.right,b.right);bounds.bottom=std::max(bounds.bottom,b.bottom);}
            };
            if (!tree.find(id)) {
                auto measured=measure_layer_content(document,*available.at(id),frame,remaining);
                if (!measured) return std::unexpected(measured.error());
                include(*measured);
            } else {
                for (const auto& layer:document.layers) {
                    const auto& properties=layerProperties(layer);
                    auto parent=tree.groupOf(properties.id);
                    if (!tree.descendsFrom(parent,id)) continue;
                    bool visible=sampleLayerAt(document,layer,frame).visible;
                    double haloX=0,haloY=0;
                    for (std::size_t depth=0;!parent.empty();++depth) {
                        const auto* group=tree.find(parent);
                        if (!group || depth>=tree.groups().size()) return std::unexpected("Invalid group hierarchy");
                        visible=visible && group->visible;
                        if (tree.descendsFrom(parent,id)) {
                            double x=0,y=0;
                            for (const auto& effect:group->appearance.styles.effects) if (effect.enabled) {
                                x=std::max(x,3*effect.radius+std::abs(effect.offsetX)+2);
                                y=std::max(y,3*effect.radius+std::abs(effect.offsetY)+2);
                            }
                            haloX+=x;haloY+=y;
                        }
                        parent=group->parentId;
                    }
                    if (!visible) continue;
                    auto measured=measure_layer_content(document,layer,frame,remaining);
                    if (!measured) return std::unexpected(measured.error());
                    if (measured->any) {
                        measured->left-=haloX;measured->right+=haloX;
                        measured->top-=haloY;measured->bottom+=haloY;
                        if (!std::isfinite(measured->left) || !std::isfinite(measured->right) ||
                            !std::isfinite(measured->top) || !std::isfinite(measured->bottom))
                            return std::unexpected("Group bounds exceed the coordinate range");
                        include(*measured);
                    }
                }
            }
            if (!bounds.any) return std::unexpected("A selected row has no visible content");
            geometry.push_back({id,{bounds.left,bounds.top,bounds.right-bounds.left,bounds.bottom-bounds.top}});
            if (!combined.any) combined=bounds;
            else {combined.left=std::min(combined.left,bounds.left);combined.top=std::min(combined.top,bounds.top);
                  combined.right=std::max(combined.right,bounds.right);combined.bottom=std::max(combined.bottom,bounds.bottom);}
        }
        LayerLayoutResult layout;
        if (alignment) {
            const LayerBounds target=reference ? LayerBounds{double(reference->origin.x),double(reference->origin.y),
                double(reference->extent.width),double(reference->extent.height)} :
                LayerBounds{combined.left,combined.top,combined.right-combined.left,combined.bottom-combined.top};
            layout=LayerAlignmentSolver{}(geometry,target,*alignment);
        } else {
            auto anchors=geometry;
            if (edge!=Edge::none) for (auto& item:anchors) {
                auto& b=item.bounds;
                if (*axis==LayerAxis::Horizontal) {if (edge==Edge::end) b.x+=b.width;b.width=0;}
                else {if (edge==Edge::end) b.y+=b.height;b.height=0;}
            }
            layout=LayerDistributionSolver{}(anchors,*axis,distribution);
        }
        if (!layout.ok() || layout.offsets.size()!=geometry.size())
            return std::unexpected(layout.ok() ? "The layout plan is incomplete" : layout.error);
        constexpr double limit=2147483647.0;
        for (std::size_t i=0;i<geometry.size();++i) {
            const auto& b=geometry[i].bounds;const auto& move=layout.offsets[i];
            if (!std::isfinite(move.x) || !std::isfinite(move.y) ||
                std::abs(b.x+move.x)>limit || std::abs(b.x+b.width+move.x)>limit ||
                std::abs(b.y+move.y)>limit || std::abs(b.y+b.height+move.y)>limit)
                return std::unexpected("The resulting content exceeds the supported coordinate range");
        }
        // A selected group moves all nested groups and layers, including
        // hidden members. Follow persistent links from every reached node.
        std::unordered_map<std::string_view,std::vector<std::string_view>> adjacent,children;
        for (const auto& link:document.relations.links.edges()) {
            adjacent[link.first].push_back(link.second);adjacent[link.second].push_back(link.first);
        }
        for (const auto& group:tree.groups()) if (!group.parentId.empty()) children[group.parentId].push_back(group.id);
        for (const auto& member:tree.memberships()) children[member.groupId].push_back(member.layerId);
        std::unordered_map<std::string,std::pair<double,double>> moves;
        for (std::size_t i=0;i<selected.size();++i) {
            const auto& offset=layout.offsets[i];
            std::vector<std::string_view> pending{selected[i]};
            std::unordered_set<std::string_view> visited;
            while (!pending.empty()) {
                const auto id=pending.back();pending.pop_back();
                if (!visited.insert(id).second) continue;
                if (!layerIds.contains(id) && !tree.find(id)) return std::unexpected("A linked row no longer exists");
                const auto [entry,inserted]=moves.emplace(std::string(id),std::pair{offset.x,offset.y});
                if (!inserted && entry->second!=std::pair{offset.x,offset.y})
                    return std::unexpected("Linked rows require conflicting layout movements");
                if (const auto found=adjacent.find(id);found!=adjacent.end())
                    pending.insert(pending.end(),found->second.begin(),found->second.end());
                if (const auto found=children.find(id);found!=children.end())
                    pending.insert(pending.end(),found->second.begin(),found->second.end());
            }
        }
        NodeLayoutPlan result;
        for (const auto& layer:document.layers) {
            const auto& id=layerProperties(layer).id;
            if (const auto found=moves.find(id);found!=moves.end())
                result.layers.push_back({id,found->second.first,found->second.second});
        }
        for (const auto& group:tree.groups()) if (const auto found=moves.find(group.id);found!=moves.end())
            result.groups.push_back({group.id,found->second.first,found->second.second});
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to plan layer rows");
    }
}
} // namespace congregation::native
