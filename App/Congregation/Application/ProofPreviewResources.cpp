#include "ProofPreviewResources.h"
#include <Print/PrintResources.h>
#include <iiFileProvider>
#include <array>
#include <exception>
#include <utility>

namespace congregation::native {
std::expected<ProofPreviewResources,std::string>
load_proof_preview_resources(const std::filesystem::path& directory) {
    if (!directory.is_absolute()) return std::unexpected("The proof resource directory must be absolute");
    try {
        const auto bytes=iiFileProvider::native::File::read(directory/"proof-preview-policy.json",64U*1024U);
        auto policy=parse_proof_preview_policy(bytes);
        if (!policy) return std::unexpected(std::string(policy.error()));
        auto print=load_print_resources(directory);
        if (!print) return std::unexpected(print.error());
        if (policy->source_profile!=print->defaults.profile_name || policy->display_profile!=print->defaults.profile_name ||
            print->profile_bytes.size()>policy->maximum_profile_bytes)
            return std::unexpected("The canvas renderer requires the configured sRGB source and display profile");
        const auto source_hash=iiFileProvider::native::sha256({
            reinterpret_cast<const char*>(print->profile_bytes.data()),print->profile_bytes.size()});
        if (source_hash!=print->defaults.profile_sha256)
            return std::unexpected("The canvas sRGB profile does not match its configured identity");
        const auto raw=iiFileProvider::native::File::read(directory/"color"/policy->proof_profile,
                                                         policy->maximum_profile_bytes);
        iiColorManager::ProfileData srgb{policy->source_profile,std::move(print->profile_bytes)};
        iiColorManager::ProfileData proof{policy->proof_profile,{raw.begin(),raw.end()}};
        const auto source_info=iiColorManager::IccProfileParser{}.execute(srgb);
        const auto proof_info=iiColorManager::IccProfileParser{}.execute(proof);
        if (!source_info || source_info->colorSpace!="RGB " || source_info->channels!=3 ||
            !proof_info || proof_info->colorSpace!="CMYK" || proof_info->channels!=4)
            return std::unexpected("The proof resources do not contain usable RGB and CMYK ICC profiles");
        ProofPreviewSettings settings{srgb,srgb,std::move(proof),false,false,policy->warning_argb,
            policy->warning_opacity,policy->maximum_tile_pixels,policy->maximum_profile_bytes,
            policy->display_intent,policy->proof_intent,policy->black_point_compensation};
        settings.legacy_mac_gamma=policy->legacy_mac_gamma;
        // Verify that both transforms can be constructed before exposing a
        // selectable menu item, without reading any document or display state.
        const std::array<std::uint32_t,1> sample{0xffff0000U};
        auto checked=ProofPreview{}.execute({1,1,sample,settings.source_profile,settings.display_profile,
            settings.proof_profile,true,true,settings.warning_argb,settings.warning_opacity,settings.maximum_pixels,
            settings.maximum_profile_bytes,settings.display_intent,settings.proof_intent,settings.black_point_compensation});
        if (!checked) return std::unexpected(checked.error());
        for (const auto& choice:std::array{std::pair{ProofMode::protanopia,policy->protanopia_matrix},
                                         std::pair{ProofMode::deuteranopia,policy->deuteranopia_matrix}}) {
            checked=ProofPreview{}.execute({1,1,sample,settings.source_profile,settings.display_profile,
                settings.proof_profile,true,false,settings.warning_argb,settings.warning_opacity,settings.maximum_pixels,
                settings.maximum_profile_bytes,settings.display_intent,settings.proof_intent,settings.black_point_compensation,
                choice.first,choice.second});
            if (!checked) return std::unexpected(checked.error());
        }
        for (const auto mode:std::array{ProofMode::cyan_plate,ProofMode::magenta_plate,ProofMode::yellow_plate,
                                        ProofMode::black_plate,ProofMode::cmy_plates,ProofMode::legacy_mac_rgb,
                                        ProofMode::internet_srgb}) {
            if (mode==ProofMode::legacy_mac_rgb && settings.legacy_mac_gamma==0) continue;
            checked=ProofPreview{}.execute({1,1,sample,settings.source_profile,settings.display_profile,
                settings.proof_profile,true,false,settings.warning_argb,settings.warning_opacity,settings.maximum_pixels,
                settings.maximum_profile_bytes,settings.display_intent,settings.proof_intent,settings.black_point_compensation,
                mode,{},settings.legacy_mac_gamma});
            if (!checked) return std::unexpected(checked.error());
        }
        return ProofPreviewResources{std::move(*policy),std::move(settings)};
    } catch (const std::exception&) {
        return std::unexpected("Cannot read or initialize the proof configuration and ICC resources");
    }
}
} // namespace congregation::native
