#include "ScannedPhotoPlan.h"
#include "CanvasDefinition.h"

#include <iiGraphicAdjust/ScannedPhotoSplit.h>
#include <limits>
#include <new>
#include <stdexcept>

namespace congregation::native {
using namespace iiSharedCanvas;

std::expected<std::vector<Document>,std::string>
plan_scanned_photos(const Document& source,FrameIndex frame,std::optional<CanvasRegion> selection,
                    const ScannedPhotoLimits& limits) {
    try {
        const auto width=source.extent.width,height=source.extent.height;
        if (source.canvasMode!=CanvasMode::Finite || !source.artboards.empty() || width<=0 || height<=0 ||
            width>CanvasMaximumDimension || height>CanvasMaximumDimension ||
            source.pixelAspectRatio.numerator==0 || source.pixelAspectRatio.numerator!=source.pixelAspectRatio.denominator ||
            frame>=source.timeline.frameCount)
            return std::unexpected("Scanned photos require a finite square-pixel canvas and a valid frame");
        const auto pixels=std::uint64_t(width)*std::uint64_t(height);
        if (!limits.maximum_pixels || pixels>limits.maximum_pixels ||
            limits.maximum_render_bytes/sizeof(std::uint32_t)<pixels)
            return std::unexpected("The scan exceeds the source render budget");
        const auto origin=canvasOrigin(source);
        std::optional<iiGraphicAdjust::PixelRect> region;
        if (selection) {
            const auto x=std::int64_t(selection->origin.x)-origin.x;
            const auto y=std::int64_t(selection->origin.y)-origin.y;
            if (x<0 || y<0 || selection->extent.width<=0 || selection->extent.height<=0 ||
                x>width-selection->extent.width || y>height-selection->extent.height)
                return std::unexpected("The scan selection is outside the canvas");
            region=iiGraphicAdjust::PixelRect{std::size_t(x),std::size_t(y),
                std::size_t(selection->extent.width),std::size_t(selection->extent.height)};
        }
        auto rendered=renderFrame(source,frame);
        if (!rendered.ok() || rendered.origin!=origin || rendered.pixels.width!=width || rendered.pixels.height!=height ||
            rendered.pixels.pixels.size()!=pixels)
            return std::unexpected(rendered.message.empty() ? "Cannot render the scan" : rendered.message);
        auto input=iiGraphicAdjust::fromArgb32(std::size_t(width),std::size_t(height),rendered.pixels.pixels);
        if (!input) return std::unexpected(std::string(input.error().message));
        const iiGraphicAdjust::ScannedPhotoSplitLimits policy{
            limits.background_tolerance,limits.minimum_rectangularity,limits.minimum_component_pixels,
            limits.maximum_pixels,limits.maximum_photos,limits.maximum_boundary_points,
            limits.maximum_geometry_comparisons,limits.maximum_output_pixels};
        auto detected=iiGraphicAdjust::ScannedPhotoSplit{}.execute({input->view(),region,bool(region),policy});
        if (!detected) return std::unexpected(std::string(detected.error().message));
        std::vector<Document> result;result.reserve(detected->size());
        for (const auto& photo:*detected) {
            if (!photo.image.width || !photo.image.height || photo.image.width>CanvasMaximumDimension || photo.image.height>CanvasMaximumDimension ||
                photo.image.width>CanvasMaximumPixels/photo.image.height)
                return std::unexpected("A scanned photograph exceeds document dimensions");
            auto argb=iiGraphicAdjust::toArgb32(photo.image.view());
            if (!argb) return std::unexpected(std::string(argb.error().message));
            Document document;document.extent={static_cast<int>(photo.image.width),static_cast<int>(photo.image.height)};
            // Cropping and straightening preserve the scan's pixel density;
            // an unknown source density remains unknown in each result.
            document.pixelsPerInch=source.pixelsPerInch;
            ::RasterLayer raster{document.extent.width,document.extent.height,std::move(*argb)};
            document.assets.emplace_back(RasterAsset{"scan-photo",std::move(raster)});
            document.layers.emplace_back(StaticBitmapLayer{{"scan-photo-layer","Photo"},StaticSource{"scan-photo"}});
            result.push_back(std::move(document));
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to prepare scanned photographs");
    } catch (const std::length_error&) {
        return std::unexpected("Scanned photograph output exceeds a container limit");
    }
}
} // namespace congregation::native
