#include "SequenceCaptionRaster.h"
#include <iiGUI/Text.h>
#include <algorithm>
#include <cmath>
#include <new>
#include <stdexcept>

namespace congregation::native {
SequenceCaptionTextBackend native_sequence_caption_text_backend() {
    return {
        [](ii::gui::TextRun run) -> std::expected<ii::gui::TextMetrics,std::string> {
            auto result=ii::gui::measure_wrapped_text_layout(std::move(run));
            if (!result) return std::unexpected(result.error().message);
            return *result;
        },
        [](ii::gui::TextRun run) -> std::expected<ii::gui::TextBitmap,std::string> {
            auto result=ii::gui::render_text(std::move(run));
            if (!result) return std::unexpected(result.error().message);
            return std::move(*result);
        }
    };
}
std::expected<std::vector<SequenceCaptionBitmap>,std::string>
rasterize_sequence_captions(const iiSharedCanvas::TimelineSequence& sequence,std::uint64_t first_frame,
                            std::uint64_t last_frame,const SequenceCaptionPolicy* policy,
                            std::size_t maximum_items,std::size_t maximum_pixels,
                            const SequenceCaptionTextBackend& backend) {
    auto captions=select_sequence_frame_captions(sequence,first_frame,last_frame,maximum_items);
    if (!captions) return std::unexpected(captions.error());
    if (captions->empty()) return std::vector<SequenceCaptionBitmap>{};
    if (!policy || !backend.measure || !backend.paint || !maximum_pixels || sequence.canvasExtent.width<=0 || sequence.canvasExtent.height<=0 ||
        sequence.canvasExtent.width>8192 || sequence.canvasExtent.height>8192)
        return std::unexpected("The caption rendering policy or sequence extent is unavailable");
    try {
        const auto width=sequence.canvasExtent.width,height=sequence.canvasExtent.height;
        const auto side=std::int32_t(std::int64_t(width)*policy->side_margin_permyriad/10000);
        const auto bottom=std::int32_t(std::int64_t(height)*policy->bottom_margin_permyriad/10000);
        const auto max_height=std::int32_t(std::int64_t(height)*policy->maximum_height_permyriad/10000);
        const auto text_width=width-2*side;
        if (text_width<=0 || max_height<=0 || bottom+max_height>height)
            return std::unexpected("The caption safe area is too small for this sequence");
        std::vector<SequenceCaptionBitmap> output;output.reserve(captions->size());
        for (const auto& caption:*captions) {
            const auto& style=caption.clip.style;
            if (style.italic || style.outlineWidth!=0 || style.background.alpha!=0 || !style.properties.empty() ||
                !style.writingDirection.empty() || (!style.verticalAlignment.empty() && style.verticalAlignment!="bottom") ||
                (!style.horizontalAlignment.empty() && style.horizontalAlignment!="center" &&
                 style.horizontalAlignment!="left" && style.horizontalAlignment!="right"))
                return std::unexpected("The caption style requires an unsupported text renderer");
            const auto valid_color=[](const auto& color) {
                return std::isfinite(color.red) && std::isfinite(color.green) && std::isfinite(color.blue) &&
                    std::isfinite(color.alpha) && color.red>=0 && color.red<=1 && color.green>=0 && color.green<=1 &&
                    color.blue>=0 && color.blue<=1 && color.alpha>=0 && color.alpha<=1;
            };
            const auto font=style.fontSize==0 ? std::clamp(double(height)*policy->font_size_permyriad/10000.,1.,256.) : style.fontSize;
            if (!valid_color(style.fill) || !std::isfinite(font) || font<1 || font>256)
                return std::unexpected("The caption font or color is outside native text limits");
            ii::gui::TextRun run;
            run.bounds={0,0,float(text_width),float(max_height)};
            run.text=caption.clip.text;
            run.color={float(style.fill.red),float(style.fill.green),float(style.fill.blue),float(style.fill.alpha)};
            run.font_size=float(font);run.font_weight=style.bold ? 700 : 400;
            run.alignment=style.horizontalAlignment=="left" ? ii::gui::TextAlignment::left :
                style.horizontalAlignment=="right" ? ii::gui::TextAlignment::right : ii::gui::TextAlignment::center;
            run.font_family=style.fontFamily.empty() ? policy->font_family : style.fontFamily;
            run.underline=style.underline;
            auto measured=backend.measure(run);
            if (!measured || !std::isfinite(measured->height) || measured->height<=0 || measured->height>max_height)
                return std::unexpected("The caption text does not fit its safe area");
            const auto text_height=std::int32_t(std::ceil(measured->height));
            const auto count=std::uint64_t(text_width)*std::uint64_t(text_height);
            // The native RGBA bitmap and the detached ARGB copy coexist briefly.
            if (count>maximum_pixels/2) return std::unexpected("Caption images exceed the supplied pixel budget");
            maximum_pixels-=std::size_t(count)*2;
            run.bounds.height=float(text_height);
            auto bitmap=backend.paint(std::move(run));
            if (!bitmap || bitmap->width!=std::uint32_t(text_width) || bitmap->height!=std::uint32_t(text_height) ||
                bitmap->rgba.size()!=count*4)
                return std::unexpected("Cannot rasterize the caption text");
            ::RasterLayer pixels{text_width,text_height,{}};
            pixels.pixels.resize(std::size_t(count));
            for (std::size_t i=0;i<pixels.pixels.size();++i) {
                const auto* p=bitmap->rgba.data()+4*i;
                const auto alpha=std::uint32_t(std::lround(p[3]*caption.track_opacity));
                pixels.pixels[i]=(alpha<<24)|(std::uint32_t(p[0])<<16)|(std::uint32_t(p[1])<<8)|p[2];
            }
            output.push_back({caption.track_id,caption.clip.properties.id,side,height-bottom-text_height,
                              std::make_shared<const ::RasterLayer>(std::move(pixels))});
        }
        return output;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to rasterize sequence captions");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot rasterize sequence captions: ")+error.what());
    }
}
} // namespace congregation::native
