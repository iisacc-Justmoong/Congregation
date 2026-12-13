#pragma once

#include "SocietyModelCatalog.h"

namespace congregation::native {

// Inspects bounded iiLocalDiffusion metadata only. It neither loads model
// tensors nor starts inference. The caller schedules this on a worker and
// retains the selected Society container independently.
[[nodiscard]] std::expected<GenerationModelTraits, std::string> inspect_local_diffusion_model(
    const std::filesystem::path& path);

} // namespace congregation::native
