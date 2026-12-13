#include "SequenceFrameCaptions.h"
#include <array>
#include <limits>
#include <numeric>
#include <algorithm>
#include <cmath>
#include <new>
#include <stdexcept>

namespace congregation::native {
std::expected<std::vector<SequenceFrameCaption>,std::string>
select_sequence_frame_captions(const iiSharedCanvas::TimelineSequence& sequence,std::uint64_t first_frame,
                               std::uint64_t last_frame,std::size_t maximum_items) {
    using namespace iiSharedCanvas;
    if (!maximum_items || first_frame>last_frame || !sequence.editingFrameRate.numerator ||
        !sequence.editingFrameRate.denominator || !sequence.timeBase.numerator || !sequence.timeBase.denominator)
        return std::unexpected("Invalid caption frame interval or work budget");
    try {
        // Cancel factors before bounded multiplication. Comparisons use the
        // integer quotient and remainder, avoiding overflow at clip boundaries.
        struct Offset final {std::uint64_t numerator,denominator;};
        const auto offset=[&](std::uint64_t frame) -> Offset {
            std::array<std::uint64_t,3> n{frame,sequence.editingFrameRate.denominator,sequence.timeBase.denominator};
            std::array<std::uint64_t,2> d{sequence.editingFrameRate.numerator,sequence.timeBase.numerator};
            for (auto& a:n) for (auto& b:d) {const auto g=std::gcd(a,b);a/=g;b/=g;}
            const auto multiply=[](std::uint64_t a,std::uint64_t b) {
                if (b && a>std::numeric_limits<std::uint64_t>::max()/b)
                    throw std::overflow_error("Caption frame time exceeds its integer budget");
                return a*b;
            };
            return {multiply(multiply(n[0],n[1]),n[2]),multiply(d[0],d[1])};
        };
        const auto first=offset(first_frame),last=offset(last_frame);
        const auto compare=[&](Offset position,std::int64_t tick) {
            if (tick<sequence.startTicks) return 1;
            const auto delta=std::uint64_t(tick)-std::uint64_t(sequence.startTicks);
            const auto whole=position.numerator/position.denominator;
            if (whole<delta) return -1;
            if (whole>delta || position.numerator%position.denominator) return 1;
            return 0;
        };
        const auto intersects=[&](const TimelineTickRange& range) {
            if (range.duration<=0 || range.start>std::numeric_limits<std::int64_t>::max()-range.duration)
                throw std::invalid_argument("A caption range is invalid");
            return compare(last,range.start)>=0 && compare(first,range.start+range.duration)<0;
        };
        const bool solo=std::ranges::any_of(sequence.tracks,[](const auto& item) {
            const auto* track=std::get_if<TimelineSubtitleTrack>(&item);
            return track && track->properties.enabled && !track->properties.muted && track->properties.solo;
        });
        std::vector<SequenceFrameCaption> result;
        std::size_t examined=0;
        for (const auto& item:sequence.tracks) {
            if (++examined>maximum_items) return std::unexpected("Caption selection exceeds the supplied work budget");
            const auto* track=std::get_if<TimelineSubtitleTrack>(&item);
            if (!track || !track->properties.enabled || track->properties.muted || (solo && !track->properties.solo)) continue;
            for (const auto& transition:track->transitions) {
                if (++examined>maximum_items) return std::unexpected("Caption selection exceeds the supplied work budget");
                if (transition.enabled && intersects(transition.timelineRange))
                    return std::unexpected("Active caption transitions require a subtitle transition renderer");
            }
            for (const auto& clip:track->clips) {
                if (++examined>maximum_items) return std::unexpected("Caption selection exceeds the supplied work budget");
                if (!clip.properties.enabled || !intersects(clip.properties.timelineRange)) continue;
                const auto active=[](const auto& effects) {
                    return std::ranges::any_of(effects,[](const auto& effect){return effect.enabled && !effect.bypass;});
                };
                const auto* source=std::get_if<TimelineGeneratedReference>(&clip.properties.source);
                if (!source || source->generatorId!="text" || source->kind!=TimelineStreamKind::Subtitle ||
                    !source->parameters.empty() || !clip.markup.empty() || clip.text.empty() ||
                    !clip.properties.timeMap.empty() || active(clip.properties.effects) || active(track->properties.effects) ||
                    track->properties.effectTimeMap || track->properties.blendMode!="normal" ||
                    !std::isfinite(track->properties.opacity) || track->properties.opacity<0 || track->properties.opacity>1)
                    return std::unexpected("The active caption uses unsupported source, effects, or blending");
                result.push_back({track->properties.id,clip,track->properties.opacity,sequence.id});
            }
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to select sequence captions");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot select sequence captions: ")+error.what());
    }
}
} // namespace congregation::native
