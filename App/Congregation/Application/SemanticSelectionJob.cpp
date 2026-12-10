#include "SemanticSelectionJob.h"

#include <utility>

namespace congregation::native {

std::expected<SemanticSelectionMask, std::string>
execute_semantic_selection_job(const SemanticSelectionJobRequest& request) {
    if ((request.kind != SemanticSelectionKind::subject && request.kind != SemanticSelectionKind::sky) ||
        request.limits.image.pixel_bytes < 4)
        return std::unexpected("The semantic selection request or work limit is invalid");
    const auto models = load_semantic_model_resources(request.model_directory, request.limits.model_bytes);
    if (!models) return std::unexpected(models.error());
    auto image = capture_semantic_selection({request.snapshot.document, request.snapshot.frame,
        request.snapshot.region, request.limits.image.dimension, request.limits.image.pixel_bytes / 4});
    if (!image) return std::unexpected(image.error());
    auto coverage = execute_semantic_inference({request.kind, *image, *models, request.limits});
    if (!coverage) return std::unexpected(coverage.error());
    return plan_semantic_mask({iiSharedCanvas::canvasRegion(request.snapshot.document),
        request.snapshot.region, *coverage, request.tiled, request.limits.image.pixel_bytes / 4, request.tile_limits});
}

} // namespace congregation::native
