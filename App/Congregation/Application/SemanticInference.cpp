#include "SemanticInference.h"

#include <exception>
#include <utility>

namespace congregation::native {
std::expected<ii::visual::vision::Mask, std::string>
execute_semantic_inference(const SemanticInferenceRequest& request) {
    using namespace ii::visual::vision;
    const auto& frame = request.frame;
    if ((request.kind != SemanticSelectionKind::subject && request.kind != SemanticSelectionKind::sky) ||
        frame.region.extent.width <= 0 || frame.region.extent.height <= 0 ||
        frame.image.width != std::uint32_t(frame.region.extent.width) ||
        frame.image.height != std::uint32_t(frame.region.extent.height))
        return std::unexpected("The semantic inference source or model kind is invalid");
    try {
        const auto& source = request.kind == SemanticSelectionKind::subject ? request.models.subject : request.models.sky;
        if ((source.input_scaling != SemanticModelInputScaling::byte_range &&
             source.input_scaling != SemanticModelInputScaling::maximum_channel) ||
            (source.output_scaling != SemanticModelOutputScaling::unit_interval &&
             source.output_scaling != SemanticModelOutputScaling::observed_range))
            return std::unexpected("The semantic model scaling is invalid");
        NcnnMaskModel model;
        model.parameters = source.parameters; model.weights = source.weights;
        model.input_blob = source.input_blob; model.output_blob = source.output_blob;
        model.input_width = source.width; model.input_height = source.height;
        model.mean = source.mean; model.standard_deviation = source.standard_deviation;
        model.input_scaling = source.input_scaling == SemanticModelInputScaling::byte_range
            ? NcnnInputScaling::byte_range : NcnnInputScaling::maximum_channel;
        model.output_scaling = source.output_scaling == SemanticModelOutputScaling::unit_interval
            ? NcnnOutputScaling::unit_interval : NcnnOutputScaling::observed_range;
        model.threads = request.models.threads;
        model.transparent_background = request.models.transparent_background;
        auto result = request.kind == SemanticSelectionKind::subject
            ? SubjectSegmentationNcnn(std::move(model)).execute(frame.image.view(), request.limits)
            : SkySegmentationNcnn(std::move(model)).execute(frame.image.view(), request.limits);
        if (!result) return std::unexpected(result.error().message);
        return std::move(*result);
    } catch (const std::exception&) {
        return std::unexpected("The semantic inference could not be completed");
    }
}
} // namespace congregation::native
