#pragma once
#include <iiSharedCanvas>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <string>

namespace congregation::native {
// An exact effect-domain tick uses floor plus a nonnegative proper fraction.
// It owns no project data and represents negative transition handles without
// rounding large sequence origins through floating point.
struct SequenceEffectTime final {
    std::int64_t whole=0;
    std::uint64_t remainder=0,denominator=1;
    friend bool operator==(const SequenceEffectTime&,const SequenceEffectTime&)=default;
};

// A clip time belongs to its original content window; the optional track time
// belongs to the original track effect map. An absent track time denotes a
// mapped gap, whereas an absent snapshot denotes a legacy, untimed plan.
struct SequenceEffectTimes final {
    SequenceEffectTime clip;
    std::optional<SequenceEffectTime> track;
    friend bool operator==(const SequenceEffectTimes&,const SequenceEffectTimes&)=default;
};

// Determine a single effect's half-open availability without mutating it.
// Timed effects in legacy plans fail explicitly; an effect-map gap is inactive.
// Cancellation and work limits are managed by the caller.
[[nodiscard]] inline std::expected<bool,std::string> sequence_effect_active(
    const iiSharedCanvas::TimelineEffect& effect,const std::optional<SequenceEffectTimes>& snapshot,bool track) {
    if (!effect.enabled || effect.bypass) return false;
    const SequenceEffectTime* time=nullptr;
    if (snapshot) {
        if (track && !snapshot->track) return false;
        time=track ? &*snapshot->track : &snapshot->clip;
        if (!time->denominator || time->remainder>=time->denominator)
            return std::unexpected("The sequence effect time is invalid");
    }
    if (!effect.activeRange) return true;
    const auto range=*effect.activeRange;
    if (range.start<0 || range.duration<=0 ||
        range.start>std::numeric_limits<std::int64_t>::max()-range.duration)
        return std::unexpected("The sequence effect range is invalid");
    if (!time) return std::unexpected("The sequence effect requires an exact time");
    return time->whole>=range.start && time->whole<range.start+range.duration;
}
} // namespace congregation::native
