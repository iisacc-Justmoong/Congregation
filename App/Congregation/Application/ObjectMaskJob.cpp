#include "ObjectMaskJob.h"
#include "ObjectInstanceResources.h"
#include <Canvas/ObjectMaskCapture.h>
#include <Canvas/ObjectMaskPlan.h>
#include <iiVisualCodec/VisionOperations.h>
#include <algorithm>
#include <exception>
#include <limits>
#include <utility>
#include <vector>

namespace congregation::native {
std::expected<ObjectMaskJobResult,std::string>
execute_object_mask_job(const ObjectMaskJobRequest& request) {
    using namespace iiSharedCanvas;
    using namespace ii::visual::vision;
    if (request.stop.stop_requested()) return std::unexpected("Object detection was cancelled");
    if (request.limits.image.pixel_bytes<4 || !request.limits.objects || !request.limits.tensor_bytes)
        return std::unexpected("The object detection work limit is invalid");
    try {
        auto image=capture_object_mask_source({request.document,request.layer_id,request.frame,request.region,
            request.limits.image.dimension,request.limits.image.pixel_bytes/4});
        if (!image) return std::unexpected(image.error());
        if (request.stop.stop_requested()) return std::unexpected("Object detection was cancelled");
        auto model=load_object_instance_resources(request.model_directory,request.limits.model_bytes);
        if (!model) return std::unexpected(model.error());
        if (request.stop.stop_requested()) return std::unexpected("Object detection was cancelled");
        auto objects=YolactInstanceNcnn(std::move(model->model)).execute(image->image.view(),request.limits,request.stop);
        if (!objects) return std::unexpected(objects.error().message);
        if (request.stop.stop_requested()) return std::unexpected("Object detection was cancelled");
        auto masks=InstanceMaskExtractor{}.execute(*objects,image->image.width,image->image.height,request.limits);
        if (!masks) return std::unexpected(masks.error().message);
        std::vector<ObjectMaskGroup> groups;
        groups.reserve(masks->size());
        std::vector<std::string> names;
        names.reserve(request.document.relations.groups.groups().size()+masks->size());
        for (const auto& group:request.document.relations.groups.groups()) names.push_back(group.name);
        std::size_t serial=1;
        for (auto& mask:*masks) {
            std::string id,name;
            while (true) {
                if (serial==std::numeric_limits<std::size_t>::max())
                    return std::unexpected("No object group identity remains available");
                const auto suffix=std::to_string(serial++); id="object-mask-"+suffix; name="Object "+suffix;
                if (!findLayer(request.document,id) && !findAudioTrack(request.document,id) &&
                    !request.document.relations.groups.find(id) &&
                    std::ranges::find(names,name)==names.end()) break;
            }
            names.push_back(name);
            groups.push_back({std::move(id),std::move(name),{request.region.extent,std::move(mask.mask.values)}});
        }
        auto plan=plan_object_mask_groups({request.document,request.layer_id,request.region,groups,
            request.limits.objects,request.limits.tensor_bytes,request.tile_limits});
        if (!plan) return std::unexpected(plan.error());
        if (request.stop.stop_requested()) return std::unexpected("Object detection was cancelled");
        return ObjectMaskJobResult{std::move(*plan),groups.size()};
    } catch (const std::exception&) {return std::unexpected("Object detection could not be completed");}
}
} // namespace congregation::native
