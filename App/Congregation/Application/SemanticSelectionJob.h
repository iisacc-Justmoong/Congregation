#pragma once

#include "SemanticInference.h"
#include "SemanticSelectionSnapshot.h"
#include <filesystem>

namespace congregation::native {

// The owner chooses the model location, document snapshot, selection storage
// and all work limits. The worker borrows these immutable values only until
// return; it has no access to a live document, window, network or history.
struct SemanticSelectionJobRequest final {
    SemanticSelectionKind kind;
    const SemanticSelectionSnapshot& snapshot;
    std::filesystem::path model_directory;
    bool tiled = false;
    ii::visual::vision::Limits limits{};
    iiSharedCanvas::TiledMaskLimits tile_limits{};
};

// Render the detached frame, verify the caller-provided local model files,
// infer coverage and return a complete owned selection plan. Invalid input,
// resources and budget failures return an error without changing the input.
// The caller controls scheduling, model file stability and result publication.
[[nodiscard]] std::expected<SemanticSelectionMask, std::string>
execute_semantic_selection_job(const SemanticSelectionJobRequest& request);

} // namespace congregation::native
