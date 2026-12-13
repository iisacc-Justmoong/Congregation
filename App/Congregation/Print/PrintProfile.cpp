#include "PrintProfile.h"
#include <iiColorManager/ColorManagement.h>
#include <iiFileProvider>
#include <algorithm>
#include <new>
#include <utility>

namespace congregation::native {
std::expected<VerifiedPrintProfile,std::string_view>
verify_print_profile(const PrintProfileRequest& request) {
    const auto& digest=request.trusted_srgb_sha256;
    if (request.bytes.empty() || request.bytes.size()>request.maximum_bytes ||
        request.id.empty() || request.id.size()>255 || request.id.find('\0')!=std::string_view::npos ||
        digest.size()!=64 || !std::all_of(digest.begin(),digest.end(),[](char c) {
            return (c>='0' && c<='9') || (c>='a' && c<='f');
        })) return std::unexpected("Invalid trusted print profile request");
    try {
        // Copy first: subsequent verification and PDF encoding refer to these
        // detached bytes, not mutable storage owned by the requesting thread.
        iiColorManager::ProfileData profile{std::string(request.id),
            std::vector<std::uint8_t>(request.bytes.begin(),request.bytes.end())};
        const auto hash=iiFileProvider::native::sha256({reinterpret_cast<const char*>(profile.bytes.data()),profile.bytes.size()});
        if (hash!=digest) return std::unexpected("The print profile does not match its trusted sRGB identity");
        // A trusted identity identifies sRGB; iiColorManager independently
        // validates that the bytes are a readable three-channel RGB profile.
        const auto parsed=iiColorManager::IccProfileParser{}.execute(profile);
        if (!parsed || parsed->colorSpace!="RGB " || parsed->channels!=3 ||
            (parsed->connectionSpace!="XYZ " && parsed->connectionSpace!="Lab ") ||
            !((parsed->version>=2 && parsed->version<3) || (parsed->version>=4 && parsed->version<5)))
            return std::unexpected("The trusted print profile is not a supported RGB ICC profile");
        return VerifiedPrintProfile{std::move(profile.bytes),hash,parsed->version};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to verify the print profile");
    } catch (...) {
        return std::unexpected("Cannot verify the print profile");
    }
}
} // namespace congregation::native
