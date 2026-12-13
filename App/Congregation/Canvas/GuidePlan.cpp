#include "GuidePlan.h"
#include <algorithm>
#include <cmath>
#include <new>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace congregation::native {
std::expected<iiSharedCanvas::SelectionLayerRelations,std::string>
plan_guide_edit(const iiSharedCanvas::Document& document,const GuideRequest& request) {
    using namespace iiSharedCanvas;
    if (!request.maximum_guides || request.maximum_guides>SerializationLimits{}.maximumGuides ||
        document.relations.guides.size()>request.maximum_guides || request.additions.size()>request.maximum_guides ||
        request.moves.size()>request.maximum_guides || request.ids.size()>request.maximum_guides)
        return std::unexpected("Invalid guide work budget");
    try {
        auto next=document.relations;
        if (request.operation==GuideOperation::add) {
            if (request.additions.empty() || request.additions.size()>request.maximum_guides-next.guides.size())
                return std::unexpected("The new guides exceed the document guide budget");
            next.guides.insert(next.guides.end(),request.additions.begin(),request.additions.end());
        } else if (request.operation==GuideOperation::move || request.operation==GuideOperation::move_and_remove) {
            if (request.moves.empty()) return std::unexpected("Select guides to move");
            std::unordered_map<std::string_view,double> positions;
            for (const auto& move:request.moves)
                if (move.id.empty() || !std::isfinite(move.position) || !positions.emplace(move.id,move.position).second)
                    return std::unexpected("Invalid or duplicate guide movement");
            std::size_t found=0;
            for (auto& guide:next.guides) if (const auto value=positions.find(guide.id);value!=positions.end()) {
                guide.position=value->second;++found;
            }
            if (found!=positions.size()) return std::unexpected("A selected guide is unavailable");
            if (request.operation==GuideOperation::move_and_remove) {
                if (request.ids.empty()) return std::unexpected("Select guides to remove");
                std::unordered_set<std::string_view> ids;
                for (const auto& id:request.ids)
                    if (id.empty() || positions.contains(id) || !ids.insert(id).second)
                        return std::unexpected("Invalid, overlapping or duplicate guide identity");
                if (std::erase_if(next.guides,[&](const auto& guide){return ids.contains(guide.id);})!=ids.size())
                    return std::unexpected("A selected guide is unavailable");
            }
        } else if (request.operation==GuideOperation::remove) {
            if (request.ids.empty()) return std::unexpected("Select guides to remove");
            std::unordered_set<std::string_view> ids;
            for (const auto& id:request.ids)
                if (id.empty() || !ids.insert(id).second) return std::unexpected("Invalid or duplicate guide identity");
            if (std::erase_if(next.guides,[&](const auto& guide){return ids.contains(guide.id);})!=ids.size())
                return std::unexpected("A selected guide is unavailable");
        } else if (request.operation==GuideOperation::clear_all) next.guides.clear();
        else if (request.operation==GuideOperation::clear_canvas)
            std::erase_if(next.guides,[](const auto& guide){return guide.artboardId.empty();});
        else if (request.operation==GuideOperation::clear_artboard) {
            if (request.artboard.empty() || !findArtboard(document,request.artboard))
                return std::unexpected("Select an artboard with guides");
            std::erase_if(next.guides,[&](const auto& guide){return guide.artboardId==request.artboard;});
        } else return std::unexpected("Unknown guide operation");
        if (const auto error=next.validate(document);!error.empty()) return std::unexpected(error);
        return next;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to edit guides");}
      catch (const std::exception& error) {return std::unexpected(std::string("Cannot edit guides: ")+error.what());}
}
std::expected<SnapLayerTargets,std::string>
guide_snap_targets(const iiSharedCanvas::Document& document,std::string_view artboard,std::size_t maximum_guides) {
    using namespace iiSharedCanvas;
    if (!maximum_guides || document.relations.guides.size()>maximum_guides)
        return std::unexpected("Guide snap targets exceed their work budget");
    const auto* board=artboard.empty() ? nullptr : findArtboard(document,std::string(artboard));
    if (!artboard.empty() && !board) return std::unexpected("The guide artboard is unavailable");
    try {
        SnapLayerTargets result;
        for (const auto& guide:document.relations.guides) {
            if (!guide.artboardId.empty() && guide.artboardId!=artboard) continue;
            auto value=guide.position;
            if (!guide.artboardId.empty()) value+=guide.orientation==GuideOrientation::Vertical ? board->region.origin.x : board->region.origin.y;
            if (!std::isfinite(value)) return std::unexpected("A guide target is invalid");
            (guide.orientation==GuideOrientation::Vertical ? result.x : result.y).push_back(value);
        }
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for guide snap targets");}
}
} // namespace congregation::native
