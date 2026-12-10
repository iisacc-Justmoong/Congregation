#include "PrintWindowsRaster.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>

namespace congregation::native {
namespace {
// Convert a physical coordinate into the printable device coordinate system.
// Validate before rounding so conversion never overflows the platform integer.
std::expected<int, std::string> coordinate(double millimeters, double scale, int offset) {
    const double value = millimeters * scale - offset;
    if (!std::isfinite(value) || value < double(std::numeric_limits<int>::min()) + 1 ||
        value > double(std::numeric_limits<int>::max()) - 1)
        return std::unexpected("Print placement exceeds device coordinates");
    return static_cast<int>(std::lround(value));
}
}
std::expected<WindowsPrintRaster, std::string>
prepare_windows_print_raster(const WindowsRasterRequest& request) {
    const auto& frame=request.frame;
    const auto& layout=frame.layout;
    const auto& metrics=request.metrics;
    const auto positive=[](double value) { return std::isfinite(value) && value>0; };
    if (layout.error != ii::print::Error::none || layout.sheets.size()!=1 ||
        layout.sheets.front().copy!=0 || layout.sheets.front().original_sheet!=0 ||
        layout.sheets.front().placements.size()!=1 || layout.sheets.front().placements.front().page!=0 ||
        !positive(layout.paper.width) || !positive(layout.paper.height) ||
        metrics.physical_width<=0 || metrics.physical_height<=0 || metrics.printable_width<=0 ||
        metrics.printable_height<=0 || metrics.offset_x<0 || metrics.offset_y<0 ||
        std::int64_t(metrics.offset_x)+metrics.printable_width>metrics.physical_width ||
        std::int64_t(metrics.offset_y)+metrics.printable_height>metrics.physical_height ||
        frame.extent.width<=0 || frame.extent.height<=0)
        return std::unexpected("Invalid printer geometry or one-copy frame");
    const auto pixels=std::uint64_t(frame.extent.width)*std::uint64_t(frame.extent.height);
    if (pixels>std::numeric_limits<std::size_t>::max()/4 || pixels*4>request.maximum_bytes ||
        frame.rgba.size()!=pixels*4)
        return std::unexpected("The print raster exceeds its byte budget or has inconsistent pixels");
    const auto& p=layout.sheets.front().placements.front();
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !positive(p.width) || !positive(p.height) ||
        !std::isfinite(p.clip_x) || !std::isfinite(p.clip_y) || !positive(p.clip_width) || !positive(p.clip_height) ||
        p.clip_x<0 || p.clip_y<0 || p.clip_x+p.clip_width>std::nextafter(layout.paper.width,std::numeric_limits<double>::infinity()) ||
        p.clip_y+p.clip_height>std::nextafter(layout.paper.height,std::numeric_limits<double>::infinity()))
        return std::unexpected("Invalid physical print placement");
    const auto sx=double(metrics.physical_width)/layout.paper.width;
    const auto sy=double(metrics.physical_height)/layout.paper.height;
    const auto left=coordinate(p.x,sx,metrics.offset_x), top=coordinate(p.y,sy,metrics.offset_y);
    const auto right=coordinate(p.x+p.width,sx,metrics.offset_x), bottom=coordinate(p.y+p.height,sy,metrics.offset_y);
    const auto cl=coordinate(p.clip_x,sx,metrics.offset_x), ct=coordinate(p.clip_y,sy,metrics.offset_y);
    const auto cr=coordinate(p.clip_x+p.clip_width,sx,metrics.offset_x), cb=coordinate(p.clip_y+p.clip_height,sy,metrics.offset_y);
    if (!left || !top || !right || !bottom || !cl || !ct || !cr || !cb || *right<=*left || *bottom<=*top ||
        std::int64_t(*right)-*left>std::numeric_limits<int>::max() ||
        std::int64_t(*bottom)-*top>std::numeric_limits<int>::max())
        return std::unexpected("Print placement is outside the device coordinate range");
    const WindowsPrintRect clip{std::max(0,*cl),std::max(0,*ct),
                                std::min(metrics.printable_width,*cr),std::min(metrics.printable_height,*cb)};
    if (clip.right<=clip.left || clip.bottom<=clip.top || *right<=clip.left || *left>=clip.right ||
        *bottom<=clip.top || *top>=clip.bottom)
        return std::unexpected("The print placement has no printable area");
    for (std::size_t i=3;i<frame.rgba.size();i+=4)
        if (frame.rgba[i]!=255) return std::unexpected("The Windows print image must be opaque");
    try {
        std::vector<std::uint8_t> bgrx(frame.rgba.size());
        for (std::size_t i=0;i<frame.rgba.size();i+=4) {
            bgrx[i]=frame.rgba[i+2]; bgrx[i+1]=frame.rgba[i+1]; bgrx[i+2]=frame.rgba[i]; bgrx[i+3]=0;
        }
        return WindowsPrintRaster{frame.extent,std::move(bgrx),{*left,*top,*right,*bottom},clip,true};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to prepare the Windows print raster");
    }
}
std::expected<WindowsPrintRaster, std::string>
WindowsRasterPreparation::execute(const WindowsRasterRequest& request) const {
    return prepare_windows_print_raster(request);
}
} // namespace congregation::native
