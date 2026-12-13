#pragma once

#include <Document/Document.h>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace congregation::native {
// The caller supplies explicit ICC profiles and all work limits. Conversion
// owns no window, file, system profile or mutable document; its input remains
// borrowed only until this synchronous preparation returns.
struct ColorModeConversionLimits final {
    std::size_t maximumAssets=0,maximumPixels=0,maximumBytes=0,maximumReferenceChecks=0;
};
struct ColorModeConversionPlan final {
    std::uint64_t sourceRevision=0;
    std::optional<iiSharedCanvas::DocumentColorEncoding> encoding;
    std::vector<iiSharedCanvas::RasterAsset> rasters;
    // Flattening conversions own a detached complete candidate and its new
    // selected layer. Other conversions replace only the listed rasters.
    std::optional<iiSharedCanvas::Document> flattened;
    std::string flattenedLayer;
};

// Bound repeated document asset-reference scans, including linear asset
// lookups for static sources and keyframes. The estimate reads only the
// borrowed document and does not allocate or publish any state.
[[nodiscard]] bool color_reference_work_within(const iiSharedCanvas::Document&,
    std::size_t maximumChecks,std::size_t scansPerAsset) noexcept;

// Prepare detached native channels and their color-managed RGB previews. Each
// shared asset is converted once. Alpha, identities, visibility and ordering
// are retained. A color asset shared with a mask or an unsupported visual
// source is rejected rather than silently altered. No part is published on
// failure; the owner must verify the revision and publish the complete plan.
[[nodiscard]] std::expected<ColorModeConversionPlan,std::string>
prepare_color_mode_conversion(const iiSharedCanvas::Document&,
    iiSharedCanvas::DocumentColorEncoding,ColorModeConversionLimits,
    const iiSharedCanvas::DocumentColorProfile& legacySrgb);

// Flatten process artwork into independent spot or alpha channels. Profiles,
// fresh IDs and budgets are caller supplied; no state is published on error.
// Layered legacy RGB8 and simple native 8/16-bit raster frames are supported.
[[nodiscard]] std::expected<ColorModeConversionPlan,std::string>
prepare_multichannel_conversion(const iiSharedCanvas::Document&,
    const iiSharedCanvas::DocumentColorProfile& legacySrgb,
    const iiSharedCanvas::DocumentColorProfile& labProfile,ColorModeConversionLimits,
    std::string layerId,std::string assetPrefix);

// Flatten supported process-color raster layers against white without reducing
// their native 8/16-bit or floating-point samples to the RGB8 preview. The
// result owns all output values and the owner publishes it as one undoable edit.
[[nodiscard]] std::expected<ColorModeConversionPlan,std::string>
prepare_native_flatten(const iiSharedCanvas::Document&,ColorModeConversionLimits,
    std::string layerId,std::string assetPrefix);

// Composite the chosen native raster layers over transparency in a detached
// region. Visible-stack merges retain hidden layers; ordinary merges retain
// their common group. The caller owns limits, IDs and atomic publication.
[[nodiscard]] std::expected<ColorModeConversionPlan,std::string>
prepare_native_layer_merge(const iiSharedCanvas::Document&,std::span<const std::string>,
    iiSharedCanvas::CanvasRegion,ColorModeConversionLimits,std::string layerId,
    std::string assetPrefix,bool visibleStack);

// Change spot-channel depth or combine explicitly accepted multichannel data
// into a process color mode. Inputs remain borrowed; all raster replacements
// are returned together for a revision-bound atomic publication.
[[nodiscard]] std::expected<ColorModeConversionPlan,std::string>
prepare_multichannel_reencoding(const iiSharedCanvas::Document&,
    iiSharedCanvas::DocumentColorEncoding target,
    const iiSharedCanvas::DocumentColorProfile& grayProfile,
    const iiSharedCanvas::DocumentColorProfile& legacySrgb,ColorModeConversionLimits);

// Synchronize a detached sRGB raster edit into its original native channels.
// Untouched pixels, hidden color and unchanged high-precision alpha retain
// their exact source bytes. Changed RGB values are converted to the working
// profile and displayed again through the preview profile, including gamut
// mapping. The returned asset owns every buffer; failure leaves the inputs
// untouched. The caller chooses the replacement ID and serializes publication.
[[nodiscard]] std::expected<iiSharedCanvas::RasterAsset,std::string>
prepare_native_preview_edit(const iiSharedCanvas::DocumentColorEncoding&,
    const iiSharedCanvas::RasterAsset&,std::string replacementId,::RasterLayer edited,
    std::size_t maximumBytes);
// Convert newly introduced sRGB pixels into an already encoded document's
// working channels before a layer references them. Input and returned buffers
// are detached; failures never publish or alter a document.
[[nodiscard]] std::expected<iiSharedCanvas::RasterAsset,std::string>
prepare_native_color_source(const iiSharedCanvas::DocumentColorEncoding&,
    std::string id,::RasterLayer pixels,std::size_t maximumBytes);

// Multiply native transparency by caller-supplied coverage without changing
// any color sample. The coverage has one finite [0,1] value per pixel. Input
// values remain borrowed, output owns its native samples and synchronized
// preview, and the caller bounds allocations and commits the result.
[[nodiscard]] std::expected<iiSharedCanvas::RasterAsset,std::string>
prepare_native_alpha_mask(const iiSharedCanvas::DocumentColorEncoding&,
    const iiSharedCanvas::RasterAsset&,std::string replacementId,
    std::span<const double> coverage,std::size_t maximumBytes);

// Move a selected native-color region into an explicitly bounded local raster.
// targetToSource maps output pixel centers to the old raster. The selection is
// one 8-bit coverage per source pixel; untouched native samples remain exact.
// The caller supplies interpolation, profiles, memory and publication policy.
[[nodiscard]] std::expected<iiSharedCanvas::RasterAsset,std::string>
prepare_native_transformed_selection(const iiSharedCanvas::DocumentColorEncoding&,
    const iiSharedCanvas::RasterAsset&,std::string replacementId,
    std::span<const std::uint8_t> selection,iiSharedCanvas::CanvasRegion output,
    const ::AffineTransform& targetToSource,bool bilinear,std::size_t maximumBytes);

// Invert the working-space channels using the native sample depth and one
// caller-owned 8-bit selection coverage per pixel. Alpha is never changed;
// zero-coverage and fully transparent pixels retain their exact source bytes.
// Display pixels are regenerated through the explicit preview ICC profile.
[[nodiscard]] std::expected<iiSharedCanvas::RasterAsset,std::string>
prepare_native_invert(const iiSharedCanvas::DocumentColorEncoding&,
    const iiSharedCanvas::RasterAsset&,std::string replacementId,
    std::span<const std::uint8_t> coverage,std::size_t maximumBytes);

// Remove saturation without changing the document mode or alpha. RGB uses
// the midpoint of the working channels at their original sample depth; other
// color modes use the supplied ICC profiles and retain their native depth.
// Transparent and unselected pixels remain byte-identical. All inputs are
// borrowed synchronously and the detached result is published by the caller.
[[nodiscard]] std::expected<iiSharedCanvas::RasterAsset,std::string>
prepare_native_desaturate(const iiSharedCanvas::DocumentColorEncoding&,
    const iiSharedCanvas::RasterAsset&,std::string replacementId,
    std::span<const std::uint8_t> coverage,std::size_t maximumBytes);

enum class NativeAutomaticAdjustment { Tone, Contrast, Color };
// Analyze selected visible samples at their native precision, then apply the
// corresponding image-wide automatic correction. Profiles, selection and
// memory policy are caller supplied; alpha and unselected samples are retained.
[[nodiscard]] std::expected<iiSharedCanvas::RasterAsset,std::string>
prepare_native_automatic_adjustment(const iiSharedCanvas::DocumentColorEncoding&,
    const iiSharedCanvas::RasterAsset&,std::string replacementId,
    std::span<const std::uint8_t> coverage,NativeAutomaticAdjustment,std::size_t maximumBytes);

#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
// Convert only changed display-mask pixels back into their original sample
// depth. The input is the opaque grayscale editing surface; unchanged native
// coverage and the independent original alpha remain byte-identical.
[[nodiscard]] std::expected<iiSharedCanvas::RasterAsset,std::string>
prepare_native_mask_preview_edit(const iiSharedCanvas::RasterAsset&,std::string replacementId,
    ::RasterLayer edited,std::size_t maximumBytes);

// Fill a selected fraction of each mask sample with an explicit normalized
// background value. Unselected native bytes remain exact; the detached result
// includes its synchronized grayscale preview and owns all modified buffers.
[[nodiscard]] std::expected<iiSharedCanvas::RasterAsset,std::string>
prepare_native_mask_fill(const iiSharedCanvas::RasterAsset&,std::string replacementId,
    std::span<const std::uint8_t> coverage,double background,std::size_t maximumBytes);

// Commit an opaque grayscale brush preview to the independent alpha channel,
// keeping all native grayscale samples unchanged. The source and preview are
// borrowed for the call and the returned mask owns its updated alpha preview.
[[nodiscard]] std::expected<iiSharedCanvas::RasterAsset,std::string>
prepare_native_mask_alpha_edit(const iiSharedCanvas::RasterAsset&,std::string replacementId,
    const ::RasterLayer& edited,std::size_t maximumBytes);
#endif
} // namespace congregation::native
