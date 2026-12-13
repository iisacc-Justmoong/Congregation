#include "SequenceFrameComposite.h"
#include <iiGraphicAdjust>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <new>
#include <numeric>
#include <map>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <unordered_set>
#include <unordered_map>
#include <utility>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;
// Nodes borrow immutable stage values from the caller's plan until composition
// returns. The tree owns its child arrays but no project or execution object.
struct Node final {
    const SequenceFrameStage* stage=nullptr;
    std::optional<std::size_t> source_index;
    std::optional<std::size_t> upper_source_index;
    std::optional<double> blend_weight;
    std::optional<TimelineVideoSampling> sampling;
    std::vector<Node> children,upper_children;
    std::optional<SequenceFrameTransition> transition;
    std::optional<bool> child_interpolated;
    std::optional<double> child_blend_weight;
    std::optional<TimelineVideoSampling> child_sampling;
    std::optional<std::uint64_t> child_frame,upper_child_frame;
    const std::vector<SequenceFrameCaption>* child_captions=nullptr;
    const std::vector<SequenceFrameCaption>* upper_child_captions=nullptr;
};
struct CompositionBudget final {
    std::size_t pixels=0,nodes=0;
    std::uint64_t flow_comparisons=0;
};
using CaptionKey=std::tuple<std::string_view,std::string_view,std::string_view>;
using CaptionIndex=std::map<CaptionKey,const SequenceCaptionBitmap*>;

// Evaluate a scalar automation curve in its original clip or track domain.
// Empty curves use their default; keyed curves hold their endpoint values
// outside their keyframes. Only the segment's local time is converted to a
// float, so a large absolute tick cannot erase a small keyframe interval.
// The borrowed curve stays immutable; malformed values or non-monotone Bezier
// time handles fail instead of selecting an arbitrary root.
std::expected<double,std::string> evaluate_scalar_curve(const TimelineAutomationCurve& curve,
    const SequenceEffectTime& time,const TimelinePropertyValue& parameter,const std::function<bool()>& cancelled) {
    const auto numeric=[](const TimelinePropertyValue& value)->std::optional<double> {
        if (const auto* real=std::get_if<double>(&value)) return *real;
        if (const auto* integer=std::get_if<std::int64_t>(&value)) return double(*integer);
        return std::nullopt;
    };
    const auto initial=numeric(curve.defaultValue);
    if (!initial || !std::isfinite(*initial) || curve.defaultValue.index()!=parameter.index() ||
        !time.denominator || time.remainder>=time.denominator)
        return std::unexpected("Invalid sequence effect automation value or time");
    const TimelineAutomationKeyframe *left=nullptr,*right=nullptr;
    std::optional<std::int64_t> previous;
    std::size_t inspected=0;
    for (const auto& key:curve.keyframes) {
        if ((inspected++&4095U)==0 && cancelled && cancelled())
            return std::unexpected("Sequence frame composition was cancelled");
        const auto value=numeric(key.value);
        if (key.timeTicks<0 || (previous && key.timeTicks<=*previous) ||
            key.value.index()!=curve.defaultValue.index() || !value || !std::isfinite(*value) ||
            !std::isfinite(key.incoming.timeOffset) || !std::isfinite(key.incoming.valueOffset) ||
            !std::isfinite(key.outgoing.timeOffset) || !std::isfinite(key.outgoing.valueOffset) ||
            (key.interpolation!=TimelineKeyframeInterpolation::Hold &&
             key.interpolation!=TimelineKeyframeInterpolation::Linear &&
             key.interpolation!=TimelineKeyframeInterpolation::Bezier))
            return std::unexpected("Invalid sequence effect automation keyframe");
        previous=key.timeTicks;
        if (time.whole>=key.timeTicks) left=&key;
        else if (!right) right=&key;
    }
    if (curve.keyframes.empty()) return *initial;
    if (!left) return *numeric(curve.keyframes.front().value);
    const auto first=*numeric(left->value);
    if (!right || left->interpolation==TimelineKeyframeInterpolation::Hold ||
        (time.whole==left->timeTicks && !time.remainder)) return first;
    const auto second=*numeric(right->value);
    const auto span=right->timeTicks-left->timeTicks;
    const auto elapsed=static_cast<long double>(time.whole-left->timeTicks)+
        static_cast<long double>(time.remainder)/static_cast<long double>(time.denominator);
    const auto position=elapsed/static_cast<long double>(span);
    if (!(position>0 && position<1) || !std::isfinite(position))
        return std::unexpected("The sequence effect automation phase cannot be represented");
    double phase=double(position);
    if (!(phase>0 && phase<1))
        return std::unexpected("The sequence effect automation phase loses precision");
    if (left->interpolation==TimelineKeyframeInterpolation::Linear) {
        const auto value=std::lerp(first,second,phase);
        if (!std::isfinite(value)) return std::unexpected("The sequence effect automation value is not finite");
        return value;
    }
    const auto duration=double(span);
    const std::array<double,4> x{0.,left->outgoing.timeOffset/duration,
        1.+right->incoming.timeOffset/duration,1.};
    const std::array<double,4> y{first,first+left->outgoing.valueOffset,
        second+right->incoming.valueOffset,second};
    if (std::ranges::any_of(x,[](double v){return !std::isfinite(v);}) ||
        std::ranges::any_of(y,[](double v){return !std::isfinite(v);}))
        return std::unexpected("The sequence effect Bezier controls are invalid");
    const double d0=x[1],d1=x[2]-x[1],d2=1.-x[2];
    if (d0<0 || d2<0) return std::unexpected("The sequence effect Bezier time is not monotone");
    const double a=d0-2.*d1+d2,b=2.*(d1-d0);
    if (a>0) {
        const auto vertex=-b/(2.*a);
        if (vertex>0 && vertex<1 && std::fma(a*vertex,vertex,std::fma(b,vertex,d0))<0)
            return std::unexpected("The sequence effect Bezier time is not monotone");
    }
    const auto evaluate=[](std::array<double,4> control,double u) {
        for (std::size_t count=3;count>0;--count)
            for (std::size_t i=0;i<count;++i) control[i]=std::lerp(control[i],control[i+1],u);
        return control[0];
    };
    double low=0,high=1;
    for (int i=0;i<std::numeric_limits<double>::digits+4;++i) {
        const auto middle=std::midpoint(low,high);
        if (evaluate(x,middle)<phase) low=middle;else high=middle;
    }
    const auto value=evaluate(y,std::midpoint(low,high));
    if (!std::isfinite(value)) return std::unexpected("The sequence effect automation value is not finite");
    return value;
}

// These stable identities name iiGraphicAdjust operations. Active ranges and
// scalar sigma automation are evaluated on detached pixels in authored order;
// connected or unknown effects fail without publishing a partial frame. The
// shared budgets cover curve inspection and the temporary image allocations.
std::expected<void,std::string> apply_sequence_effects(RasterLayer& pixels,const std::vector<TimelineEffect>& effects,
    const std::optional<SequenceEffectTimes>& times,bool track,CompositionBudget& remaining,
    const std::function<bool()>& cancelled) {
    if (effects.size()>remaining.nodes) return std::unexpected("Sequence effects exceed the composition work budget");
    remaining.nodes-=effects.size();
    std::vector<const TimelineEffect*> active;
    for (const auto& effect:effects) {
        if (cancelled && cancelled()) return std::unexpected("Sequence frame composition was cancelled");
        auto enabled=sequence_effect_active(effect,times,track);
        if (!enabled) return std::unexpected(enabled.error());
        if (!*enabled) continue;
        if (!effect.inputIds.empty()) return std::unexpected("Connected sequence effects are unsupported");
        if (effect.automation.size()>remaining.nodes)
            return std::unexpected("Sequence effect automation exceeds the composition work budget");
        remaining.nodes-=effect.automation.size();
        for (const auto& curve:effect.automation) {
            if (curve.keyframes.size()>remaining.nodes)
                return std::unexpected("Sequence effect keyframes exceed the composition work budget");
            remaining.nodes-=curve.keyframes.size();
        }
        active.push_back(&effect);
    }
    if (active.empty()) return {};
    if (pixels.pixels.size()>remaining.pixels/9)
        return std::unexpected("Sequence effects exceed the composition memory budget");
    remaining.pixels-=pixels.pixels.size()*9;
    auto image=iiGraphicAdjust::fromArgb32(std::size_t(pixels.width),std::size_t(pixels.height),pixels.pixels);
    if (!image) return std::unexpected(std::string(image.error().message));
    for (const auto* entry:active) {
        const auto& effect=*entry;
        if (cancelled && cancelled()) return std::unexpected("Sequence frame composition was cancelled");
        using iiGraphicAdjust::Image;
        iiGraphicAdjust::Result<Image> next=std::unexpected(iiGraphicAdjust::Error{
            iiGraphicAdjust::ErrorCode::InvalidParameter,"Unsupported sequence effect"});
        if (effect.pluginId=="iiGraphicAdjust.gaussian_blur") {
            double sigma=1;
            if (effect.parameters.size()>1 || (!effect.parameters.empty() && effect.parameters.front().key!="sigma"))
                return std::unexpected("Invalid Gaussian blur effect parameters");
            if (!effect.parameters.empty()) {
                const auto& value=effect.parameters.front().value;
                if (const auto* real=std::get_if<double>(&value)) sigma=*real;
                else if (const auto* integer=std::get_if<std::int64_t>(&value)) sigma=double(*integer);
                else return std::unexpected("Invalid Gaussian blur sigma");
            }
            if (!effect.automation.empty()) {
                if (effect.parameters.empty() || effect.automation.size()!=1 ||
                    effect.automation.front().parameterId!="sigma" || !times || (track && !times->track))
                    return std::unexpected("Gaussian blur automation requires its exact effect time and sigma parameter");
                const auto& time=track ? *times->track : times->clip;
                auto evaluated=evaluate_scalar_curve(effect.automation.front(),time,effect.parameters.front().value,cancelled);
                if (!evaluated) return std::unexpected(evaluated.error());
                sigma=*evaluated;
            }
            if (!std::isfinite(sigma) || sigma<0) return std::unexpected("Invalid Gaussian blur sigma");
            next=iiGraphicAdjust::filterGaussianBlur(image->view(),sigma);
        } else {
            if (!effect.parameters.empty() || !effect.automation.empty())
                return std::unexpected("Unexpected sequence effect parameters or automation");
            if (effect.pluginId=="iiGraphicAdjust.invert") next=iiGraphicAdjust::invert(image->view());
            else if (effect.pluginId=="iiGraphicAdjust.desaturate") next=iiGraphicAdjust::desaturate(image->view());
            else if (effect.pluginId=="iiGraphicAdjust.blur") next=iiGraphicAdjust::blur(image->view());
            else if (effect.pluginId=="iiGraphicAdjust.blur_more") next=iiGraphicAdjust::blurMore(image->view());
            else if (effect.pluginId=="iiGraphicAdjust.sharpen") next=iiGraphicAdjust::filterSharpen(image->view());
            else if (effect.pluginId=="iiGraphicAdjust.sharpen_more") next=iiGraphicAdjust::sharpenMore(image->view());
            else if (effect.pluginId=="iiGraphicAdjust.sharpen_edges") next=iiGraphicAdjust::sharpenEdges(image->view());
            else if (effect.pluginId=="iiGraphicAdjust.find_edges") next=iiGraphicAdjust::findEdges(image->view());
            else if (effect.pluginId=="iiGraphicAdjust.solarize") next=iiGraphicAdjust::solarize(image->view());
        }
        if (!next) return std::unexpected(std::string(next.error().message));
        image=std::move(next);
    }
    if (cancelled && cancelled()) return std::unexpected("Sequence frame composition was cancelled");
    auto result=iiGraphicAdjust::toArgb32(image->view());
    if (!result) return std::unexpected(std::string(result.error().message));
    if (result->size()!=pixels.pixels.size()) return std::unexpected("A sequence effect changed the source dimensions");
    pixels.pixels=std::move(*result);return {};
}

std::optional<RasterBlendMode> blend_mode(std::string_view name) noexcept {
    if (name=="normal") return RasterBlendMode::SourceOver;
    if (name=="multiply") return RasterBlendMode::Multiply;
    if (name=="screen") return RasterBlendMode::Screen;
    if (name=="overlay") return RasterBlendMode::Overlay;
    return std::nullopt;
}

// Match metadata stores normalized decimal integers. Conversion failure or a
// phase whose distinct samples collapse in floating representation is an
// error; no arbitrary midpoint or nearest-frame fallback is substituted.
std::optional<double> exact_value(const iiSharedCanvas::TimelineExactRational& value) noexcept {
    const auto parse=[](const std::string& text)->std::optional<double> {
        // Exact timeline components contain decimal integers only. Parse them
        // without the process locale or a deployment-specific float parser.
        if (text.empty()) return std::nullopt;
        const bool negative=text.front()=='-';
        std::size_t index=negative ? 1 : 0;
        if (index==text.size()) return std::nullopt;
        double result=0;
        for (;index<text.size();++index) {
            if (text[index]<'0' || text[index]>'9') return std::nullopt;
            result=std::fma(result,10.,double(text[index]-'0'));
            if (!std::isfinite(result)) return std::nullopt;
        }
        return negative ? -result : result;
    };
    const auto numerator=parse(value.numerator),denominator=parse(value.denominator);
    if (!numerator || !denominator || *denominator<=0) return std::nullopt;
    const auto result=*numerator / *denominator;
    return std::isfinite(result) ? std::optional{result} : std::nullopt;
}
std::optional<double> blend_phase(const iiSharedCanvas::TimelineFrameInterpolation& value) noexcept {
    if (value.mode!=iiSharedCanvas::TimelineVideoSampling::Blend &&
        value.mode!=iiSharedCanvas::TimelineVideoSampling::OpticalFlow) return std::nullopt;
    const auto lower=exact_value(value.lowerSampleTime),upper=exact_value(value.upperSampleTime);
    std::optional<double> source;
    if (value.sourcePositionBezier) {
        const auto& expression=*value.sourcePositionBezier;
        std::array<double,4> time{},position{};
        for (std::size_t i=0;i<4;++i) {
            const auto t=exact_value(expression.timeControl[i]),p=exact_value(expression.valueControl[i]);
            if (!t || !p) return std::nullopt;
            time[i]=*t;position[i]=*p;
        }
        const auto target=exact_value(expression.target);
        if (!target || !(time[3]>time[0]) || *target<time[0] || *target>time[3]) return std::nullopt;
        // The SDK requires a nondecreasing time curve. Check its derivative
        // before bisection so a malformed external plan cannot select an
        // arbitrary root. De Casteljau evaluation avoids cubic cancellation.
        const auto d0=time[1]-time[0],d1=time[2]-time[1],d2=time[3]-time[2];
        if (!std::isfinite(d0) || !std::isfinite(d1) || !std::isfinite(d2) || d0<0 || d2<0)
            return std::nullopt;
        const auto a=d0-2*d1+d2,b=2*(d1-d0);
        if (!std::isfinite(a) || !std::isfinite(b)) return std::nullopt;
        if (a>0) {
            const auto vertex=-b/(2*a);
            if (vertex>0 && vertex<1 && a*vertex*vertex+b*vertex+d0<0) return std::nullopt;
        }
        const auto evaluate=[](std::array<double,4> control,double u) {
            for (std::size_t n=3;n>0;--n)
                for (std::size_t i=0;i<n;++i) control[i]=std::lerp(control[i],control[i+1],u);
            return control[0];
        };
        double lo=0,hi=1;
        for (int i=0;i<std::numeric_limits<double>::digits+4;++i) {
            const auto mid=std::midpoint(lo,hi);
            if (evaluate(time,mid)<*target) lo=mid;else hi=mid;
        }
        source=evaluate(position,std::midpoint(lo,hi));
    } else if (value.sourcePosition.denominator) {
        source=double(value.sourcePosition.numerator)/double(value.sourcePosition.denominator);
    }
    if (!lower || !upper || !source || !std::isfinite(*source) || !(*upper>*lower)) return std::nullopt;
    const auto phase=(*source-*lower)/(*upper-*lower);
    const auto tolerance=std::numeric_limits<double>::epsilon()*16;
    if (!std::isfinite(phase) || phase < -tolerance || phase > 1+tolerance) return std::nullopt;
    return std::clamp(phase,0.,1.);
}

// Blend straight-alpha ARGB in premultiplied form so transparent hidden colors
// cannot introduce fringes. The destination is a detached caller-owned copy.
bool blend_pixels(RasterLayer& lower,const RasterLayer& upper,double weight,const std::function<bool()>& cancelled) {
    if (lower.width!=upper.width || lower.height!=upper.height || lower.pixels.size()!=upper.pixels.size()) return false;
    const auto byte=[](double value) {return std::uint32_t(std::lround(std::clamp(value,0.,255.)));};
    for (std::size_t i=0;i<lower.pixels.size();++i) {
        if ((i&4095U)==0 && cancelled && cancelled()) return false;
        const auto a=lower.pixels[i],b=upper.pixels[i];
        const double alpha0=double(a>>24)/255.,alpha1=double(b>>24)/255.;
        const double alpha=alpha0*(1-weight)+alpha1*weight;
        std::uint32_t pixel=byte(alpha*255.)<<24;
        if (alpha>0) for (const unsigned shift:{16,8,0}) {
            const double c0=double((a>>shift)&255),c1=double((b>>shift)&255);
            pixel|=byte((c0*alpha0*(1-weight)+c1*alpha1*weight)/alpha)<<shift;
        }
        lower.pixels[i]=pixel;
    }
    return true;
}

// Select the authored sampling method without changing the borrowed upper
// raster. The optical-flow helper charges the shared memory and work budgets;
// failures do not publish a partially interpolated image.
std::expected<void,std::string> interpolate_pixels(RasterLayer& lower,const RasterLayer& upper,double phase,
    TimelineVideoSampling sampling,const SequenceCompositeRequest& request,CompositionBudget& remaining) {
    if (sampling==TimelineVideoSampling::Blend) {
        if (!blend_pixels(lower,upper,phase,request.cancelled))
            return std::unexpected("Sequence frame-blend pixels are incompatible or cancelled");
        return {};
    }
    if (sampling!=TimelineVideoSampling::OpticalFlow || !request.optical_flow)
        return std::unexpected("Sequence optical flow requires an explicit rendering policy");
    auto result=interpolate_sequence_optical_flow(lower,upper,phase,*request.optical_flow,
        remaining.pixels,remaining.flow_comparisons,request.cancelled);
    if (!result) return std::unexpected(result.error());
    lower=std::move(*result);return {};
}

// Crop is evaluated in source coordinates before the clip transform. Fractional
// edges use pixel coverage; feather multiplies existing alpha and never reads
// or changes hidden RGB. Values and units are explicit caller-owned data.
std::expected<void,std::string_view> crop_pixels(RasterLayer& image,const TimelineCrop& crop,
    SequenceCropUnits units,const std::function<bool()>& cancelled) {
    if (image.width<=0 || image.height<=0 || image.pixels.size()!=std::uint64_t(image.width)*image.height)
        return std::unexpected("The sequence crop source is invalid");
    const double sx=units==SequenceCropUnits::percent ? double(image.width)/100. : 1.;
    const double sy=units==SequenceCropUnits::percent ? double(image.height)/100. : 1.;
    const double sf=units==SequenceCropUnits::percent ? std::min(image.width,image.height)/100. : 1.;
    const double l=crop.left*sx,t=crop.top*sy,r=image.width-crop.right*sx,b=image.height-crop.bottom*sy;
    const double feather=crop.feather*sf;
    if (!std::isfinite(l) || !std::isfinite(t) || !std::isfinite(r) || !std::isfinite(b) ||
        !std::isfinite(feather) || crop.left<0 || crop.top<0 || crop.right<0 || crop.bottom<0 || feather<0)
        return std::unexpected("The sequence crop values are invalid");
    if (crop==TimelineCrop{}) return {};
    for (int y=0;y<image.height;++y) {
      if (cancelled && cancelled()) return std::unexpected("Sequence frame composition was cancelled");
      for (int x=0;x<image.width;++x) {
        const auto coverage_x=std::clamp(std::min(double(x+1),r)-std::max(double(x),l),0.,1.);
        const auto coverage_y=std::clamp(std::min(double(y+1),b)-std::max(double(y),t),0.,1.);
        double coverage=coverage_x*coverage_y;
        if (coverage>0 && feather>0) {
            const auto distance=std::min({x+.5-l,r-(x+.5),y+.5-t,b-(y+.5)});
            coverage*=std::clamp(distance/feather,0.,1.);
        }
        auto& pixel=image.pixels[std::size_t(y)*std::size_t(image.width)+std::size_t(x)];
        const auto alpha=std::uint32_t(std::lround(double(pixel>>24)*coverage));
        pixel=(pixel&0x00ffffffU)|(alpha<<24);
      }
    }
    return {};
}

// Caption rasters are prepared by the UI owner or an agent and are indexed by
// sequence as well as track and clip. Each child is painted before its parent
// clip effects or transform; no native font object enters the worker thread.
std::expected<void,std::string> paint_captions(RasterLayer& result,std::string_view sequence_id,
    const std::vector<SequenceFrameCaption>* captions,const CaptionIndex& index,
    SequenceTrackOrder order,CompositionBudget& remaining,const std::function<bool()>& cancelled) {
    if (!captions || captions->empty()) return {};
    const auto paint=[&](const SequenceFrameCaption& caption) -> std::expected<void,std::string> {
        if (!remaining.nodes) return std::unexpected("Caption lookup exceeds the composition budget");
        --remaining.nodes;
        const auto found=index.find(CaptionKey{sequence_id,caption.track_id,caption.clip.properties.id});
        const auto* bitmap=found==index.end() ? nullptr : found->second;
        if (!bitmap || !bitmap->pixels) return std::unexpected("The active caption raster is unavailable");
        const auto& overlay=*bitmap->pixels;
        if (overlay.width<=0 || overlay.height<=0 || bitmap->x<0 || bitmap->y<0 ||
            std::int64_t(bitmap->x)+overlay.width>result.width || std::int64_t(bitmap->y)+overlay.height>result.height ||
            overlay.pixels.size()!=std::uint64_t(overlay.width)*std::uint64_t(overlay.height) ||
            overlay.pixels.size()>remaining.pixels)
            return std::unexpected("The caption raster is invalid or exceeds the composition budget");
        remaining.pixels-=overlay.pixels.size();
        for (int y=0;y<overlay.height;++y) {
            if (cancelled && cancelled()) return std::unexpected("Sequence frame composition was cancelled");
            for (int x=0;x<overlay.width;++x) {
                const auto source=overlay.pixels[std::size_t(y)*std::size_t(overlay.width)+std::size_t(x)];
                auto& dest=result.pixels[std::size_t(bitmap->y+y)*std::size_t(result.width)+std::size_t(bitmap->x+x)];
                const auto sa=std::uint64_t(source>>24),da=std::uint64_t(dest>>24);
                if (!sa) continue;
                const auto a=sa*255+da*(255-sa);
                std::uint32_t value=std::uint32_t((a+127)/255)<<24;
                for (const unsigned shift:{16,8,0}) {
                    const auto fg=std::uint64_t((source>>shift)&255),bg=std::uint64_t((dest>>shift)&255);
                    value|=std::uint32_t((fg*sa*255+bg*da*(255-sa)+a/2)/a)<<shift;
                }
                dest=value;
            }
        }
        return {};
    };
    if (order==SequenceTrackOrder::first_is_bottom) {
        for (const auto& caption:*captions) if (auto painted=paint(caption);!painted) return painted;
    } else {
        for (std::size_t end=captions->size();end>0;) {
            auto begin=end-1;
            while (begin>0 && (*captions)[begin-1].track_id==(*captions)[end-1].track_id) --begin;
            for (auto i=begin;i<end;++i) if (auto painted=paint((*captions)[i]);!painted) return painted;
            end=begin;
        }
    }
    return {};
}

// An external orchestration function recursively composes nested sequence
// data. It reads only borrowed plan/rasters and charges each owned intermediate
// before allocation. Each nested sequence is isolated before its parent blend.
std::expected<RasterLayer,std::string> compose_nodes(const SequenceCompositeRequest& request,
    std::string_view sequence_id,const std::vector<Node>& nodes,const std::vector<SequenceFrameCaption>* captions,
    const CaptionIndex& caption_index,CompositionBudget& remaining) {
    if (request.cancelled && request.cancelled()) return std::unexpected("Sequence frame composition was cancelled");
    const auto sequence=std::ranges::find(request.plan.sequences,sequence_id,&SequenceFrameSequence::id);
    if (sequence==request.plan.sequences.end() || sequence->extent.width<=0 || sequence->extent.height<=0)
        return std::unexpected("A nested sequence extent is unavailable");
    const auto width=sequence->extent.width,height=sequence->extent.height;
    const auto output=std::uint64_t(width)*std::uint64_t(height);
    if (output>remaining.pixels) return std::unexpected("Sequence intermediate images exceed the composition budget");
    remaining.pixels-=std::size_t(output);
    Document document;document.extent={width,height};
    std::vector<std::vector<const Node*>> order;order.reserve(nodes.size());
    std::unordered_map<std::string_view,std::size_t> occupied;
    std::unordered_map<std::string_view,std::size_t> track_positions;
    track_positions.reserve(sequence->track_order.size());
    for (std::size_t i=0;i<sequence->track_order.size();++i)
        if (!track_positions.emplace(sequence->track_order[i],i).second)
            return std::unexpected("The sequence has duplicate track identities");
    for (const auto& node:nodes) {
        if (!node.stage || node.stage->sequence_id!=sequence_id || !track_positions.contains(node.stage->track_id))
            return std::unexpected("Invalid sequence track identities");
        const auto [found,inserted]=occupied.emplace(node.stage->track_id,order.size());
        if (inserted) order.push_back({});
        order[found->second].push_back(&node);
    }
    const auto track_index=[&](const Node* node) {
        return track_positions.at(node->stage->track_id);
    };
    std::ranges::sort(order,[&](const auto& a,const auto& b) {
        return request.track_order==SequenceTrackOrder::first_is_bottom ? track_index(a.front())<track_index(b.front())
                                                                        : track_index(a.front())>track_index(b.front());
    });
    for (const auto& group:order) {
        const auto* node=group.front();
        if (request.cancelled && request.cancelled()) return std::unexpected("Sequence frame composition was cancelled");
        const auto& stage=*node->stage;const auto& transform=stage.clip.transform;
        const auto blend=blend_mode(stage.track.blendMode);
        if (transform.blendMode!="normal" || !blend)
            return std::unexpected("Sequence clip blending requires full compositing");
        if (stage.track.effects.size()>remaining.nodes)
            return std::unexpected("Sequence track effects exceed the composition work budget");
        remaining.nodes-=stage.track.effects.size();
        bool track_active=false;
        for (const auto& effect:stage.track.effects) {
            if (stage.track.effectTimeMap && !stage.effect_times && effect.enabled && !effect.bypass)
                return std::unexpected("A mapped track effect requires its exact time");
            auto active=sequence_effect_active(effect,stage.effect_times,true);
            if (!active) return std::unexpected(active.error());
            track_active|=*active;
        }
        if (track_active) {
            // Track effects operate on the isolated, positioned track result,
            // including a transition, before that track's opacity and blend
            // mode are applied to the sequence below it. Retain the child
            // stages while clearing only this track's processing so the
            // recursive composition cannot apply the effects twice.
            if (group.size()>remaining.nodes)
                return std::unexpected("Sequence track effects exceed the composition work budget");
            remaining.nodes-=group.size();
            std::vector<SequenceFrameStage> stages;stages.reserve(group.size());
            std::vector<Node> isolated;isolated.reserve(group.size());
            for (const auto* part:group) {
                if (!part->stage || part->stage->track_id!=stage.track_id || part->stage->track!=stage.track ||
                    bool(part->stage->effect_times)!=bool(stage.effect_times) ||
                    (stage.effect_times && part->stage->effect_times->track!=stage.effect_times->track))
                    return std::unexpected("The sequence track effect inputs disagree");
                stages.push_back(*part->stage);
                auto& copy=stages.back();copy.track.effects.clear();copy.track.opacity=1;
                copy.track.blendMode="normal";
                isolated.push_back(*part);isolated.back().stage=&copy;
            }
            auto rendered=compose_nodes(request,sequence_id,isolated,nullptr,caption_index,remaining);
            if (!rendered) return std::unexpected(rendered.error());
            if (const auto filtered=apply_sequence_effects(*rendered,stage.track.effects,stage.effect_times,true,
                                                            remaining,request.cancelled);!filtered)
                return std::unexpected(filtered.error());
            const auto asset_id=stage.track_id+"-sequence-track-effects";
            document.assets.emplace_back(RasterAsset{asset_id,std::move(*rendered)});
            LayerProperties layer{stage.clip.properties.id,stage.clip.properties.name};
            layer.opacity=stage.track.opacity;layer.blendMode=*blend;
            document.layers.emplace_back(StaticBitmapLayer{std::move(layer),StaticSource{asset_id}});
            continue;
        }
        const bool transition=std::ranges::any_of(group,[](const Node* value){return value->transition.has_value();});
        if (transition) {
            if (group.size()>2 || !node->transition || group.size()>remaining.nodes)
                return std::unexpected("Invalid sequence transition contributions");
            remaining.nodes-=group.size();
            const auto identity=node->transition->id;const auto phase=node->transition->phase;
            if (identity.empty() || !std::isfinite(phase) || phase<0 || phase>1)
                return std::unexpected("Invalid sequence transition phase");
            std::optional<RasterLayer> outgoing,incoming;
            for (const auto* part:group) {
                if (!part->transition || part->transition->id!=identity || part->transition->phase!=phase ||
                    part->stage->track!=stage.track || part->stage->track_id!=stage.track_id)
                    return std::unexpected("The sequence transition endpoints disagree");
                auto& target=part->transition->incoming ? incoming : outgoing;
                if (target) return std::unexpected("A sequence transition has duplicate endpoints");
                auto isolated_stage=*part->stage;isolated_stage.track.opacity=1;isolated_stage.track.blendMode="normal";
                auto isolated=*part;isolated.stage=&isolated_stage;isolated.transition.reset();
                auto rendered=compose_nodes(request,sequence_id,std::vector<Node>{std::move(isolated)},nullptr,caption_index,remaining);
                if (!rendered) return std::unexpected(rendered.error());
                target=std::move(*rendered);
            }
            if (!outgoing || !incoming) {
                if (output>remaining.pixels) return std::unexpected("Sequence transition exceeds the composition memory budget");
                remaining.pixels-=std::size_t(output);
                auto blank=makeRasterLayer(width,height,0);
                if (!outgoing) outgoing=std::move(blank);else incoming=std::move(blank);
            }
            if (!blend_pixels(*outgoing,*incoming,phase,request.cancelled))
                return std::unexpected("Sequence transition pixels are incompatible or cancelled");
            const auto asset_id=stage.clip.properties.id+"-sequence-frame";
            document.assets.emplace_back(RasterAsset{asset_id,std::move(*outgoing)});
            LayerProperties layer{stage.clip.properties.id,stage.clip.properties.name};
            layer.opacity=stage.track.opacity;layer.blendMode=*blend;
            document.layers.emplace_back(StaticBitmapLayer{std::move(layer),StaticSource{asset_id}});
            continue;
        }
        if (group.size()!=1) return std::unexpected("Overlapping sequence clips require a transition");
        const auto opacity=stage.track.opacity*transform.opacity;
        if (!std::isfinite(opacity) || opacity<0 || opacity>1)
            return std::unexpected("Invalid sequence clip opacity");
        RasterLayer pixels;
        if (node->source_index) {
            const auto index=*node->source_index;
            if (index>=request.decoded.size() || !request.decoded[index] || !node->children.empty() ||
                !node->upper_children.empty() || node->child_frame || node->upper_child_frame)
                return std::unexpected("A decoded sequence source is unavailable");
            if (request.decoded[index]->pixels.size()>remaining.pixels)
                return std::unexpected("Sequence source copies exceed the composition budget");
            remaining.pixels-=request.decoded[index]->pixels.size();
            pixels=*request.decoded[index];
            if (node->blend_weight) {
                if (!node->upper_source_index || *node->upper_source_index>=request.decoded.size() ||
                    !request.decoded[*node->upper_source_index] || !node->sampling)
                    return std::unexpected("Sequence frame-blend sources are incomplete or incompatible");
                if (auto interpolated=interpolate_pixels(pixels,*request.decoded[*node->upper_source_index],
                        *node->blend_weight,*node->sampling,request,remaining);!interpolated)
                    return std::unexpected(interpolated.error());
            } else if (node->upper_source_index) {
                return std::unexpected("The sequence frame-blend phase is unavailable");
            }
        } else {
            const auto* nested=std::get_if<TimelineSequenceReference>(&stage.clip.properties.source);
            if (!nested || nested->kind!=TimelineStreamKind::Video)
                return std::unexpected("A nested sequence source is invalid");
            auto result=compose_nodes(request,nested->sequenceId,node->children,node->child_captions,caption_index,remaining);
            if (!result) return std::unexpected(result.error());
            pixels=std::move(*result);
            if (node->child_blend_weight) {
                if (!node->child_frame || !node->upper_child_frame || !node->child_sampling)
                    return std::unexpected("Nested sequence frame-blend inputs are incomplete");
                auto upper=compose_nodes(request,nested->sequenceId,node->upper_children,node->upper_child_captions,
                                         caption_index,remaining);
                if (!upper) return std::unexpected(upper.error());
                if (auto interpolated=interpolate_pixels(pixels,*upper,*node->child_blend_weight,
                        *node->child_sampling,request,remaining);!interpolated)
                    return std::unexpected(interpolated.error());
            } else if (node->upper_child_frame || !node->upper_children.empty()) {
                return std::unexpected("The nested sequence frame-blend phase is unavailable");
            }
        }
        if (const auto filtered=apply_sequence_effects(pixels,stage.clip.properties.effects,stage.effect_times,false,
                                                        remaining,request.cancelled);!filtered)
            return std::unexpected(filtered.error());
        if (const auto cropped=crop_pixels(pixels,stage.clip.crop,request.crop_units,request.cancelled);!cropped)
            return std::unexpected(std::string(cropped.error()));
        const auto asset_id=stage.clip.properties.id+"-sequence-frame";
        document.assets.emplace_back(RasterAsset{asset_id,std::move(pixels)});
        LayerProperties layer{stage.clip.properties.id,stage.clip.properties.name};layer.opacity=opacity;
        layer.blendMode=*blend;
        const auto radians=transform.rotationDegrees*std::numbers::pi/180.;
        const auto cosine=std::cos(radians),sine=std::sin(radians);
        const auto skew_x=request.skew_units==SequenceSkewUnits::degrees ?
            std::tan(transform.skew.x*std::numbers::pi/180.) : transform.skew.x;
        const auto skew_y=request.skew_units==SequenceSkewUnits::degrees ?
            std::tan(transform.skew.y*std::numbers::pi/180.) : transform.skew.y;
        layer.transform.m11=(cosine-sine*skew_y)*transform.scale.x;
        layer.transform.m12=(sine+cosine*skew_y)*transform.scale.x;
        layer.transform.m21=(cosine*skew_x-sine)*transform.scale.y;
        layer.transform.m22=(sine*skew_x+cosine)*transform.scale.y;
        layer.transform.translationX=transform.position.x-layer.transform.m11*transform.anchor.x-
                                     layer.transform.m21*transform.anchor.y;
        layer.transform.translationY=transform.position.y-layer.transform.m12*transform.anchor.x-
                                     layer.transform.m22*transform.anchor.y;
        const auto determinant=layer.transform.m11*layer.transform.m22-layer.transform.m12*layer.transform.m21;
        if (!std::isfinite(layer.transform.m11) || !std::isfinite(layer.transform.m12) ||
            !std::isfinite(layer.transform.m21) || !std::isfinite(layer.transform.m22) ||
            !std::isfinite(layer.transform.translationX) || !std::isfinite(layer.transform.translationY) ||
            !transform.scale.x || !transform.scale.y || !std::isfinite(skew_x) || !std::isfinite(skew_y) ||
            !std::isfinite(determinant) || determinant==0)
            return std::unexpected("The sequence clip transform is not renderable");
        document.layers.emplace_back(StaticBitmapLayer{std::move(layer),StaticSource{asset_id}});
    }
    auto rendered=renderFrame(document,0);
    if (!rendered.ok() || rendered.pixels.width!=width || rendered.pixels.height!=height ||
        rendered.pixels.pixels.size()!=output)
        return std::unexpected(rendered.message.empty() ? "Cannot compose the sequence frame" : rendered.message);
    if (const auto painted=paint_captions(rendered.pixels,sequence_id,captions,caption_index,request.track_order,
                                          remaining,request.cancelled);!painted)
        return std::unexpected(painted.error());
    return std::move(rendered.pixels);
}
}

std::expected<RasterLayer,std::string> composite_sequence_frame(const SequenceCompositeRequest& request) {
    const auto width=request.plan.extent.width,height=request.plan.extent.height;
    if (width<=0 || height<=0 || !request.maximum_output_pixels || !request.maximum_composition_pixels ||
        !request.maximum_nodes || std::uint64_t(width)*std::uint64_t(height)>request.maximum_output_pixels ||
        request.plan.sources.size()!=request.decoded.size() ||
        (request.crop_units!=SequenceCropUnits::pixels && request.crop_units!=SequenceCropUnits::percent) ||
        (request.skew_units!=SequenceSkewUnits::factor && request.skew_units!=SequenceSkewUnits::degrees) ||
        (request.track_order!=SequenceTrackOrder::first_is_bottom && request.track_order!=SequenceTrackOrder::first_is_top))
        return std::unexpected("Invalid sequence composition extent or budget");
    try {
        CompositionBudget remaining{request.maximum_composition_pixels,request.maximum_nodes,
            request.optical_flow ? request.optical_flow->maximum_comparisons : 0};
        CaptionIndex caption_index;
        const bool has_captions=!request.plan.captions.empty() ||
            std::ranges::any_of(request.plan.nested_frames,[](const auto& value){return !value.captions.empty();});
        if (has_captions) {
            if (request.caption_bitmaps.size()>remaining.nodes)
                return std::unexpected("Caption lookup exceeds the composition budget");
            remaining.nodes-=request.caption_bitmaps.size();
            for (const auto& bitmap:request.caption_bitmaps) {
                const std::string_view sequence=bitmap.sequence_id.empty() ? request.plan.sequence_id : bitmap.sequence_id;
                if (sequence.empty() || bitmap.track_id.empty() || bitmap.clip_id.empty() ||
                    !caption_index.emplace(CaptionKey{sequence,bitmap.track_id,bitmap.clip_id},&bitmap).second)
                    return std::unexpected("Invalid or duplicate caption raster identity");
            }
        }
        std::vector<Node> roots;
        // Nodes borrow only stable snapshots from the request. A path is
        // identified by sequence/clip at each level; child interpolation
        // chooses a distinct lower or upper subtree of that same clip.
        const auto find_node=[&](std::vector<Node>& siblings,const SequenceFrameStage& stage,
                                 const std::optional<SequenceFrameTransition>& legacy,std::size_t depth)
            -> std::expected<Node*,std::string> {
            auto transition=stage.transition;
            if (depth==0 && legacy) {
                if (transition && transition!=legacy) return std::unexpected("The root transition contributions disagree");
                transition=legacy;
            }
            auto previous=siblings.begin();
            for (;previous!=siblings.end();++previous) {
                if (!remaining.nodes) return std::unexpected("Sequence composition exceeds its work budget");
                --remaining.nodes;
                if (previous->stage->sequence_id==stage.sequence_id &&
                    previous->stage->clip.properties.id==stage.clip.properties.id) break;
            }
            if (previous==siblings.end()) {
                if (!remaining.nodes) return std::unexpected("Sequence composition exceeds its node budget");
                --remaining.nodes;siblings.emplace_back();
                auto& node=siblings.back();node.stage=&stage;node.transition=std::move(transition);return &node;
            }
            if (previous->stage->track_id!=stage.track_id || previous->stage->track!=stage.track ||
                previous->stage->clip!=stage.clip || previous->stage->transitions!=stage.transitions ||
                previous->stage->effect_times!=stage.effect_times ||
                previous->transition!=transition)
                return std::unexpected("The nested sequence path changed during planning");
            return &*previous;
        };
        const auto child_branch=[&](Node& node,const SequenceFrameStage& stage)
            -> std::expected<bool,std::string> {
            const auto* nested=std::get_if<TimelineSequenceReference>(&stage.clip.properties.source);
            if (!nested || nested->kind!=TimelineStreamKind::Video || node.source_index || node.upper_source_index)
                return std::unexpected("A nested sequence path is invalid");
            const bool interpolated=stage.child_interpolation.has_value();
            if (node.child_interpolated && *node.child_interpolated!=interpolated)
                return std::unexpected("A nested clip has inconsistent frame sampling");
            node.child_interpolated=interpolated;
            if (!interpolated) return false;
            const auto& sample=*stage.child_interpolation;
            const auto phase=blend_phase(sample);
            if (sample.clipId!=stage.clip.properties.id || !phase)
                return std::unexpected("The nested sequence interpolation cannot be represented safely");
            if (node.child_blend_weight && *node.child_blend_weight!=*phase)
                return std::unexpected("Nested frame interpolation phases disagree");
            if (node.child_sampling && *node.child_sampling!=sample.mode)
                return std::unexpected("Nested frame interpolation methods disagree");
            node.child_blend_weight=*phase;node.child_sampling=sample.mode;return sample.upper;
        };
        // A child may contain only captions or be fully transparent. Visits
        // create its parent node and identify its frame even without a leaf.
        for (const auto& visit:request.plan.nested_frames) {
            if (visit.path.empty()) return std::unexpected("A nested sequence visit has no clip path");
            auto* siblings=&roots;
            for (std::size_t depth=0;depth<visit.path.size();++depth) {
                const auto& stage=visit.path[depth];
                const auto* parent=depth ? std::get_if<TimelineSequenceReference>(&visit.path[depth-1].clip.properties.source) : nullptr;
                if ((depth==0 && stage.sequence_id!=request.plan.sequence_id) ||
                    (depth>0 && (!parent || stage.sequence_id!=parent->sequenceId)))
                    return std::unexpected("A nested sequence visit has an invalid parent");
                auto located=find_node(*siblings,stage,{},depth);if (!located) return std::unexpected(located.error());
                auto* node=*located;auto branch=child_branch(*node,stage);if (!branch) return std::unexpected(branch.error());
                const auto* nested=std::get_if<TimelineSequenceReference>(&stage.clip.properties.source);
                if (depth+1==visit.path.size()) {
                    if (!nested || nested->sequenceId!=visit.sequence_id)
                        return std::unexpected("A nested sequence visit names the wrong child");
                    auto& frame=*branch ? node->upper_child_frame : node->child_frame;
                    auto& captions=*branch ? node->upper_child_captions : node->child_captions;
                    if (frame) return std::unexpected("A nested sequence frame is duplicated");
                    frame=visit.frame;captions=&visit.captions;
                } else siblings=*branch ? &node->upper_children : &node->children;
            }
        }
        for (std::size_t index=0;index<request.plan.sources.size();++index) {
            const auto& source=request.plan.sources[index];
            if (source.path.empty() || !request.decoded[index]) return std::unexpected("Incomplete sequence source");
            const auto nested_interpolations=std::ranges::count_if(source.path,[](const auto& stage) {
                return stage.child_interpolation.has_value();
            });
            if (source.match.interpolationPath.size()<std::size_t(nested_interpolations) ||
                source.match.interpolationPath.size()>std::size_t(nested_interpolations)+1)
                return std::unexpected("Sequence frame interpolation metadata is incomplete");
            std::optional<double> phase;std::optional<TimelineVideoSampling> sampling;bool upper=false;
            if (source.match.interpolationPath.size()>std::size_t(nested_interpolations)) {
                const auto& interpolation=source.match.interpolationPath.back();
                if (interpolation.clipId!=source.path.back().clip.properties.id || !(phase=blend_phase(interpolation)) ||
                    source.match.sourceFrameIndex!=(interpolation.upper ? interpolation.upperFrameIndex : interpolation.lowerFrameIndex))
                    return std::unexpected("The sequence interpolation cannot be represented safely");
                sampling=interpolation.mode;upper=interpolation.upper;
            }
            auto* siblings=&roots;
            for (std::size_t depth=0;depth<source.path.size();++depth) {
                const auto& stage=source.path[depth];
                if (depth==0 && stage.sequence_id!=request.plan.sequence_id)
                    return std::unexpected("A sequence source has an invalid root");
                auto located=find_node(*siblings,stage,source.transition,depth);
                if (!located) return std::unexpected(located.error());
                auto* node=*located;
                if (depth+1==source.path.size()) {
                    if (stage.child_interpolation || !node->children.empty() || !node->upper_children.empty() ||
                        node->child_frame || node->upper_child_frame ||
                        (node->blend_weight && phase && *node->blend_weight!=*phase) ||
                        (node->sampling && sampling && *node->sampling!=*sampling) ||
                        (node->blend_weight.has_value()!=phase.has_value() && (node->source_index || node->upper_source_index)))
                        return std::unexpected("A sequence clip has ambiguous decoded sources");
                    node->blend_weight=phase;node->sampling=sampling;
                    auto& target=upper ? node->upper_source_index : node->source_index;
                    if (target) return std::unexpected("A sequence clip has duplicate decoded sources");
                    target=index;
                } else {
                    auto branch=child_branch(*node,stage);if (!branch) return std::unexpected(branch.error());
                    const auto* nested=std::get_if<TimelineSequenceReference>(&stage.clip.properties.source);
                    if (!nested || nested->sequenceId!=source.path[depth+1].sequence_id)
                        return std::unexpected("A nested sequence path is invalid");
                    siblings=*branch ? &node->upper_children : &node->children;
                }
            }
        }
        auto result=compose_nodes(request,request.plan.sequence_id,roots,&request.plan.captions,caption_index,remaining);
        if (!result) return result;
        if (result->width!=width || result->height!=height)
            return std::unexpected("The root sequence extent changed during composition");
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to compose the sequence frame");
    } catch (const std::length_error&) {
        return std::unexpected("The sequence frame exceeds a container limit");
    } catch (const std::exception& error) {
        return std::unexpected(std::string("Cannot compose the sequence frame: ")+error.what());
    }
}
} // namespace congregation::native
