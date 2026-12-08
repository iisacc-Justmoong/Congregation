#include "TextRasterization.h"
#if defined(IISHAREDCANVAS_TEXT_LAYER_API)
#include <iiGUI/Text.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace congregation::native {
std::expected<::RasterLayer,std::string> render_text_layer(const iiSharedCanvas::TextRasterSource& source,
                                                            int width,int height,std::size_t maximum_pixels) {
    const auto string_limit=iiSharedCanvas::SerializationLimits{}.maximumStringBytes;
    if (source.text.empty() || source.fontFamily.empty() || source.text.size()>string_limit || source.fontFamily.size()>string_limit ||
        !std::isfinite(source.fontSize) || source.fontSize<=0 ||
        source.fontSize>std::numeric_limits<float>::max() || width<=0 || height<=0 || !maximum_pixels ||
        std::size_t(width)>maximum_pixels/std::size_t(height) ||
        std::size_t(width)>std::numeric_limits<std::size_t>::max()/4/std::size_t(height))
        return std::unexpected("Invalid text source, dimensions or pixel budget");
    try {
        const auto linear=[](unsigned value) {
            const auto encoded=value/255.f;
            return encoded<=.04045f ? encoded/12.92f : std::pow((encoded+.055f)/1.055f,2.4f);
        };
        ii::gui::TextRun run{.bounds={0,0,float(width),float(height)},.text=source.text,
            .color={linear((source.argb>>16)&255),linear((source.argb>>8)&255),linear(source.argb&255),
                    float((source.argb>>24)&255)/255},.font_size=float(source.fontSize),.font_family=source.fontFamily};
        auto rendered=ii::gui::render_text(std::move(run));
        if (!rendered) return std::unexpected(rendered.error().message);
        if (rendered->width!=width || rendered->height!=height ||
            rendered->rgba.size()!=std::size_t(width)*std::size_t(height)*4)
            return std::unexpected("The native text service returned an invalid preview");
        auto pixels=::makeRasterLayer(width,height,0);
        for (std::size_t i=0;i<pixels.pixels.size();++i) {
            const auto* p=rendered->rgba.data()+i*4;
            pixels.pixels[i]=(std::uint32_t(p[3])<<24)|(std::uint32_t(p[0])<<16)|(std::uint32_t(p[1])<<8)|p[2];
        }
        return pixels;
    } catch (const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native
#endif
