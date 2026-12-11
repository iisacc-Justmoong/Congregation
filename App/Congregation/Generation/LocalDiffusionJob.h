#pragma once

#include "GenerationJob.h"

namespace congregation::native {
// Runs the SDK's native image, selected-region or video engine on a worker.
// Model and cache paths are explicitly supplied by the caller. No document,
// GUI or Society selection is accessed, and no partial result is published.
[[nodiscard]] std::expected<GenerationJobResult, std::string> execute_local_diffusion_job(
    const GenerationJobRequest&, const std::atomic_bool& cancelled);
}
