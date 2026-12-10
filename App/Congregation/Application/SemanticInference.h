#pragma once

#include "SemanticModelResources.h"
#include <Canvas/SemanticSelection.h>
#include <iiVisualCodec/NeuralSegmentation.h>

#include <expected>
#include <string>

namespace congregation::native {

enum class SemanticSelectionKind { subject, sky };

// This request borrows an immutable detached frame and explicit verified model
// configuration until return. The caller owns scheduling, file stability,
// resource limits and any eventual document update.
struct SemanticInferenceRequest final {
    SemanticSelectionKind kind;
    const SemanticSelectionImage& frame;
    const SemanticModelResources& models;
    ii::visual::vision::Limits limits;
};

// Run exactly one explicitly selected local CPU backend and return its owned
// coverage mask. Invalid input, unavailable model data and inference failures
// return an error; no document, native window or shared state is changed.
[[nodiscard]] std::expected<ii::visual::vision::Mask, std::string>
execute_semantic_inference(const SemanticInferenceRequest& request);

} // namespace congregation::native
