#include "SequenceCaptionRaster.h"
#include <Timeline/SequenceFramePlan.h>
#include <iiGUI/Text.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <new>
#include <set>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <unordered_set>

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
namespace {
// The selected captions and sequence are immutable and caller-owned; only the
// returned detached pixel buffers survive this synchronous native-font call.
std::expected<std::vector<SequenceCaptionBitmap>,std::string> rasterize_selected(
    const iiSharedCanvas::TimelineSequence& sequence,std::span<const SequenceFrameCaption> captions,
    const SequenceCaptionPolicy* policy,std::size_t maximum_pixels,const SequenceCaptionTextBackend& backend) {
    if (captions.empty()) return std::vector<SequenceCaptionBitmap>{};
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
        std::vector<SequenceCaptionBitmap> output;output.reserve(captions.size());
        for (const auto& caption:captions) {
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
                              std::make_shared<const ::RasterLayer>(std::move(pixels)),sequence.id});
        }
        return output;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to rasterize sequence captions");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot rasterize sequence captions: ")+error.what());
    }
}
} // namespace

std::expected<std::vector<SequenceCaptionBitmap>,std::string>
rasterize_sequence_captions(const iiSharedCanvas::TimelineSequence& sequence,std::uint64_t first_frame,
                            std::uint64_t last_frame,const SequenceCaptionPolicy* policy,
                            std::size_t maximum_items,std::size_t maximum_pixels,
                            const SequenceCaptionTextBackend& backend) {
    auto captions=select_sequence_frame_captions(sequence,first_frame,last_frame,maximum_items);
    if (!captions) return std::unexpected(captions.error());
    auto result=rasterize_selected(sequence,*captions,policy,maximum_pixels,backend);
    // The original API represents one root sequence and leaves its identity
    // implicit. Preserve that contract for existing callers and agents.
    if (result) for (auto& bitmap:*result) bitmap.sequence_id.clear();
    return result;
}

std::expected<std::vector<SequenceCaptionBitmap>,std::string>
rasterize_sequence_frame_captions(const iiSharedCanvas::Document& document,const std::string& sequence_id,
    std::span<const std::uint64_t> frames,const SequenceCaptionPolicy* policy,std::size_t maximum_items,
    std::size_t maximum_matches,std::uint64_t maximum_media_bytes,std::size_t maximum_pixels,
    const SequenceCaptionTextBackend& backend) {
    using namespace iiSharedCanvas;
    if (!document.sequenceProject || sequence_id.empty() || !maximum_items || !maximum_matches ||
        maximum_matches>maximum_items || !maximum_media_bytes || !maximum_pixels || frames.size()>maximum_items)
        return std::unexpected("Invalid nested caption request or budget");
    const auto& project=*document.sequenceProject;
    try {
        const auto* root=findTimelineSequence(project,sequence_id);
        if (!root) return std::unexpected("The caption sequence is unavailable");
        bool has_captions=false,has_nested_captions=false;
        std::vector<const TimelineSequence*> pending{root};
        std::unordered_set<std::string_view> reachable;
        std::size_t reachability_work=0;
        const auto charge_reachability=[&](std::size_t amount) {
            if (amount>maximum_items-reachability_work)
                throw std::length_error("Caption reachability exceeds its work budget");
            reachability_work+=amount;
        };
        while (!pending.empty()) {
            const auto* sequence=pending.back();pending.pop_back();
            charge_reachability(1);
            if (!reachable.insert(sequence->id).second) continue;
            charge_reachability(sequence->tracks.size());
            for (const auto& item:sequence->tracks) {
                if (const auto* subtitle=std::get_if<TimelineSubtitleTrack>(&item);
                    subtitle && subtitle->properties.enabled && !subtitle->properties.muted) {
                    charge_reachability(subtitle->clips.size());
                    if (std::ranges::any_of(subtitle->clips,[](const auto& clip){return clip.properties.enabled;})) {
                        has_captions=true;has_nested_captions=has_nested_captions || sequence!=root;
                    }
                }
                if (const auto* video=std::get_if<TimelineVideoTrack>(&item);
                    video && video->properties.enabled && !video->properties.muted) {
                    charge_reachability(video->clips.size());
                    for (const auto& clip:video->clips) if (clip.properties.enabled)
                        if (const auto* child=std::get_if<TimelineSequenceReference>(&clip.properties.source);
                            child && child->kind==TimelineStreamKind::Video) {
                            const auto* target=findTimelineSequence(project,child->sequenceId);
                            if (!target) return std::unexpected("A nested caption sequence is unavailable");
                            pending.push_back(target);
                        }
                }
            }
        }
        if (!has_captions || frames.empty()) return std::vector<SequenceCaptionBitmap>{};
        if (!has_nested_captions) {
            const auto bounds=std::ranges::minmax(frames);
            return rasterize_sequence_captions(*root,bounds.min,bounds.max,policy,maximum_items,maximum_pixels,backend);
        }
        // Each frame plan validates the project. Bound repeated scans before
        // running them on the UI owner, including video sample tables.
        std::size_t project_cost=1;
        const auto charge_project=[&](std::size_t count) {
            if (count>maximum_items-project_cost) throw std::length_error("Caption planning exceeds its work budget");
            project_cost+=count;
        };
        charge_project(project.sequences.size());charge_project(project.mediaSources.size());
        for (const auto& sequence:project.sequences) {
            charge_project(sequence.tracks.size());
            for (const auto& item:sequence.tracks) std::visit([&](const auto& track) {
                charge_project(track.clips.size());charge_project(track.transitions.size());
            },item);
        }
        for (const auto& source:project.mediaSources) {
            charge_project(source.representations.size());
            for (const auto& representation:source.representations) {
                charge_project(representation.streams.size());
                for (const auto& stream:representation.streams)
                    if (const auto* video=std::get_if<TimelineVideoStream>(&stream))
                        charge_project(video->timing.samples.size());
            }
        }
        if (frames.size()>maximum_items/project_cost)
            return std::unexpected("Caption frame planning exceeds its work budget");
        std::size_t remaining=maximum_items-frames.size()*project_cost;
        std::map<std::string,std::vector<SequenceFrameCaption>> selected;
        std::set<std::tuple<std::string,std::string,std::string>> identities;
        const auto collect=[&](const std::string& id,const std::vector<SequenceFrameCaption>& captions) {
            for (const auto& caption:captions) {
                if (!remaining) throw std::length_error("Caption selection exceeds its work budget");
                --remaining;
                if (identities.emplace(id,caption.track_id,caption.clip.properties.id).second)
                    selected[id].push_back(caption);
            }
        };
        for (const auto frame:frames) {
            auto plan=plan_sequence_frame({document,sequence_id,frame,maximum_items,maximum_matches,maximum_media_bytes});
            if (!plan) return std::unexpected(plan.error());
            if (plan->nested_frames.size()>remaining) return std::unexpected("Nested caption planning exceeds its work budget");
            remaining-=plan->nested_frames.size();
            collect(sequence_id,plan->captions);
            for (const auto& child:plan->nested_frames) collect(child.sequence_id,child.captions);
        }
        std::vector<SequenceCaptionBitmap> output;
        for (auto& [id,captions]:selected) {
            const auto* sequence=findTimelineSequence(project,id);
            if (!sequence) return std::unexpected("A caption sequence is unavailable");
            auto images=rasterize_selected(*sequence,captions,policy,maximum_pixels,backend);
            if (!images) return std::unexpected(images.error());
            for (auto& image:*images) {
                if (!image.pixels || image.pixels->pixels.size()>maximum_pixels/2)
                    return std::unexpected("Caption images exceed the supplied pixel budget");
                maximum_pixels-=image.pixels->pixels.size()*2;
                output.push_back(std::move(image));
            }
        }
        return output;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to prepare nested captions");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot prepare nested captions: ")+error.what());
    }
}
} // namespace congregation::native
