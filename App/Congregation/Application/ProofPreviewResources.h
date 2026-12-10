#pragma once
#include "ProofPreviewPolicy.h"
#include <Canvas/ProofPreview.h>
#include <expected>
#include <filesystem>
#include <string>

namespace congregation::native {
// A detached snapshot has no remaining authority to read the resource tree.
// The window owns it and serializes all subsequent presentation changes.
struct ProofPreviewResources final {
    ProofPreviewPolicy policy;
    ProofPreviewSettings settings;
};

// Read only the supplied absolute resource directory. The composited canvas
// and iiGUI both use encoded sRGB, so the configured source and display must
// match the separately identified sRGB resource. A CMYK proof is validated
// before the result is returned. Errors carry no partial resource snapshot.
[[nodiscard]] std::expected<ProofPreviewResources,std::string>
load_proof_preview_resources(const std::filesystem::path& directory);
} // namespace congregation::native
