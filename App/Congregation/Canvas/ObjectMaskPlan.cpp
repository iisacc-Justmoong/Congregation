#include "ObjectMaskPlan.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <unordered_set>
#include <utility>

namespace congregation::native {
namespace {
// Exclusive endpoints are widened before addition so invalid coordinates
// cannot wrap into the document. No data outside the supplied values is read.
bool contains(iiSharedCanvas::CanvasRegion domain, iiSharedCanvas::CanvasRegion region) noexcept {
    const auto valid=[](iiSharedCanvas::CanvasRegion value) {
        constexpr auto upper=std::int64_t(std::numeric_limits<std::int32_t>::max())+1;
        return value.extent.width>0 && value.extent.height>0 &&
            std::int64_t(value.origin.x)+value.extent.width<=upper &&
            std::int64_t(value.origin.y)+value.extent.height<=upper;
    };
    return valid(domain) && valid(region) && region.origin.x>=domain.origin.x && region.origin.y>=domain.origin.y &&
        std::int64_t(region.origin.x)+region.extent.width<=std::int64_t(domain.origin.x)+domain.extent.width &&
        std::int64_t(region.origin.y)+region.extent.height<=std::int64_t(domain.origin.y)+domain.extent.height;
}
}

std::expected<iiSharedCanvas::SelectionLayerRelations,std::string>
plan_object_mask_groups(const ObjectMaskPlanRequest& request) {
    using namespace iiSharedCanvas;
    const auto& document=request.document;
    if (request.layer_id.empty() || !findLayer(document,std::string(request.layer_id)) ||
        !document.relations.validate(document).empty() ||
        hasLayerLock(document.relations.locks.effective(document,request.layer_id),LayerLock::Structure))
        return std::unexpected("The source layer or its group is unavailable or structurally locked");
    const auto domain=canvasRegion(document);
    if (!contains(domain,request.region) || !request.maximum_objects || !request.maximum_pixels ||
        request.objects.size()>request.maximum_objects)
        return std::unexpected("The object-mask region or work limit is invalid");
    const auto pixels=std::uint64_t(request.region.extent.width)*std::uint64_t(request.region.extent.height);
    if (pixels>request.maximum_pixels || (!request.objects.empty() && request.objects.size()>request.maximum_pixels/pixels))
        return std::unexpected("The object-mask inputs exceed the aggregate work limit");
    try {
        auto next=document.relations;
        const std::string parent(next.groups.groupOf(request.layer_id));
        auto remaining=request.tile_limits;
        std::unordered_set<std::string_view> ids;
        ids.reserve(request.objects.size());
        for (const auto& object:request.objects) {
            if (object.id.empty() || object.name.empty() || !ids.insert(object.id).second ||
                findLayer(document,object.id) || next.groups.find(object.id) ||
                object.coverage.extent!=request.region.extent || object.coverage.alpha.size()!=pixels ||
                std::ranges::none_of(object.coverage.alpha,[](std::uint8_t value){return value!=0;}))
                return std::unexpected("An object mask or its group identity is invalid");
            auto mask=TiledMask::fromRaster(domain,request.region.origin,object.coverage,0,remaining);
            if (!mask) return std::unexpected(mask.error);
            if (mask->tile_count()>remaining.maximumTiles || mask->dense_bytes()>remaining.maximumDenseBytes)
                return std::unexpected("Object masks exceed the aggregate sparse storage limit");
            remaining.maximumTiles-=mask->tile_count(); remaining.maximumDenseBytes-=mask->dense_bytes();
            LayerGroup group{object.id,object.name,parent,LayerGroupMode::PassThrough,true};
            group.mask=LayerGroupMask{std::make_shared<const TiledMask>(std::move(mask.mask)),true,false,1.0};
            group.emptyAboveLayerId=std::string(request.layer_id);
            if (!next.groups.insert(std::move(group))) return std::unexpected("The object group could not be created");
        }
        if (const auto error=next.validate(document); !error.empty()) return std::unexpected(error);
        return next;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to prepare object masks");
    }
}

} // namespace congregation::native
