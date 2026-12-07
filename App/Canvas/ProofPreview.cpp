#include "ProofPreview.h"
#if CONGREGATION_LAYER_SLICE_API
#include <iiColorManager/ColorVision.h>
#endif

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <stdexcept>

namespace congregation::native {
namespace {
std::uint8_t channel(double value) {
    return static_cast<std::uint8_t>(std::lround(std::clamp(value,0.,1.)*255.));
}
}

std::expected<std::vector<std::uint32_t>,std::string> ProofPreview::execute(const ProofPreviewRequest& input) const {
    if (!input.width || !input.height || !input.maximum_pixels ||
        std::size_t(input.width)>input.maximum_pixels/std::size_t(input.height) ||
        input.pixels.size()!=std::size_t(input.width)*input.height ||
        input.pixels.size()>std::numeric_limits<std::size_t>::max()/3 ||
        !std::isfinite(input.warning_opacity) || input.warning_opacity<0 || input.warning_opacity>1 ||
        (input.warning_argb>>24)!=255)
        return std::unexpected("Invalid proof tile, warning color or work budget");
    try {
        std::vector<std::uint32_t> result(input.pixels.begin(),input.pixels.end());
        if (!input.proof_colors && !input.gamut_warning) return result;
        for (const auto* profile:{&input.source_profile,&input.display_profile,&input.proof_profile})
            if (profile->id.empty() || profile->bytes.empty() || !input.maximum_profile_bytes ||
                profile->bytes.size()>input.maximum_profile_bytes)
                return std::unexpected("Proof ICC profile is missing or exceeds its budget");
        iiColorManager::ColorImage image;
        image.width=input.width;image.height=input.height;image.mode=iiColorManager::DocumentColorMode::Rgb;image.channels=3;
        image.samples.resize(input.pixels.size()*3);image.alpha.resize(input.pixels.size());
        for (std::size_t i=0;i<input.pixels.size();++i) {
            const auto pixel=input.pixels[i];
            image.samples[i*3]=double((pixel>>16)&255)/255.;
            image.samples[i*3+1]=double((pixel>>8)&255)/255.;
            image.samples[i*3+2]=double(pixel&255)/255.;
            image.alpha[i]=double(pixel>>24)/255.;
        }
        iiColorManager::ProofRequest request{std::move(image),input.source_profile,input.display_profile,input.proof_profile,
            input.display_intent,input.proof_intent,input.black_point_compensation};
        if (input.proof_colors || input.source_profile.bytes!=input.display_profile.bytes) {
            // Warning-only mode still presents source colors in the supplied
            // display space. The proof transform already performs this step.
            iiColorManager::ColorResult<iiColorManager::ColorImage> proof=std::unexpected(
                iiColorManager::ColorManagementError{"Unsupported proof mode"});
            if (input.proof_colors && input.mode==ProofMode::working_cmyk)
                proof=iiColorManager::SoftProofTransform{}.execute(request);
            else if (input.mode==ProofMode::working_cmyk || input.mode==ProofMode::protanopia ||
                    input.mode==ProofMode::deuteranopia) {
                auto displayed=input.source_profile.bytes==input.display_profile.bytes
                    ? iiColorManager::ColorResult<iiColorManager::ColorImage>{request.image}
                    : iiColorManager::IccColorTransform{}.execute({request.image,input.source_profile,input.display_profile,
                        iiColorManager::DocumentColorMode::Rgb,input.display_intent,input.black_point_compensation});
                if (!displayed) return std::unexpected(displayed.error().message);
#if CONGREGATION_LAYER_SLICE_API
                proof=input.proof_colors && input.mode!=ProofMode::working_cmyk
                    ? iiColorManager::ColorVisionTransform{}.execute({*displayed,input.vision_matrix,input.maximum_pixels})
                    : std::move(displayed);
#else
                if (input.proof_colors && input.mode!=ProofMode::working_cmyk)
                    return std::unexpected("Color-vision proofing is unavailable in this SDK kit");
                proof=std::move(displayed);
#endif
            }
            if (!proof) return std::unexpected(proof.error().message);
            if (proof->samples.size()!=input.pixels.size()*3 || proof->alpha.size()!=input.pixels.size())
                return std::unexpected("Proof transform returned invalid pixel storage");
            for (std::size_t i=0;i<input.pixels.size();++i) {
                if ((input.pixels[i]>>24)==0) continue;
                if (!std::isfinite(proof->samples[i*3]) || !std::isfinite(proof->samples[i*3+1]) ||
                    !std::isfinite(proof->samples[i*3+2])) return std::unexpected("Proof transform returned invalid color values");
                result[i]=(input.pixels[i]&0xff000000U) | (std::uint32_t(channel(proof->samples[i*3]))<<16) |
                    (std::uint32_t(channel(proof->samples[i*3+1]))<<8) | channel(proof->samples[i*3+2]);
            }
        }
        if (input.gamut_warning) {
            auto mask=iiColorManager::GamutWarningMaskGenerator{}.execute(request);
            if (!mask) return std::unexpected(mask.error().message);
            if (mask->size()!=input.pixels.size()) return std::unexpected("Gamut warning returned invalid mask storage");
            const auto mix=[&](std::uint32_t pixel,unsigned shift) {
                const double base=double((pixel>>shift)&255)/255.;
                const double warning=double((input.warning_argb>>shift)&255)/255.;
                return std::uint32_t(channel(base*(1-input.warning_opacity)+warning*input.warning_opacity));
            };
            for (std::size_t i=0;i<result.size();++i) {
                if (!(*mask)[i] || !(input.pixels[i]>>24) || input.warning_opacity==0) continue;
                result[i]=(input.pixels[i]&0xff000000U) | (mix(result[i],16)<<16) | (mix(result[i],8)<<8) | mix(result[i],0);
            }
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to prepare the proof tile");
    } catch (const std::length_error&) {
        return std::unexpected("Proof tile exceeds a container limit");
    }
}
} // namespace congregation::native
