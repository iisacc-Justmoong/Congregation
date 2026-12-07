#include "SequenceFrameComposite.h"
#include <iiGraphicAdjust>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <new>
#include <map>
#include <numbers>
#include <optional>
#include <stdexcept>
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
    std::vector<Node> children;
    std::optional<SequenceFrameTransition> transition;
};
struct CompositionBudget final {
    std::size_t pixels=0,nodes=0;
};

// These stable built-in identities name iiGraphicAdjust operations, not
// arbitrary third-party plugins. They run in authored order on a detached clip
// or track image. Animated, ranged or connected effects need a time-aware
// evaluator and are rejected instead of silently losing data.
std::expected<void,std::string> apply_sequence_effects(RasterLayer& pixels,const std::vector<TimelineEffect>& effects,
    CompositionBudget& remaining,const std::function<bool()>& cancelled) {
    const bool any=std::ranges::any_of(effects,[](const auto& effect){return effect.enabled && !effect.bypass;});
    if (!any) return {};
    if (pixels.pixels.size()>remaining.pixels/9)
        return std::unexpected("Sequence effects exceed the composition memory budget");
    remaining.pixels-=pixels.pixels.size()*9;
    auto image=iiGraphicAdjust::fromArgb32(std::size_t(pixels.width),std::size_t(pixels.height),pixels.pixels);
    if (!image) return std::unexpected(std::string(image.error().message));
    for (const auto& effect:effects) {
        if (!effect.enabled || effect.bypass) continue;
        if ((cancelled && cancelled()) || effect.activeRange || !effect.automation.empty() || !effect.inputIds.empty())
            return std::unexpected("The sequence effect needs time-aware evaluation or was cancelled");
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
            if (!std::isfinite(sigma) || sigma<0) return std::unexpected("Invalid Gaussian blur sigma");
            next=iiGraphicAdjust::filterGaussianBlur(image->view(),sigma);
        } else {
            if (!effect.parameters.empty()) return std::unexpected("Unexpected sequence effect parameters");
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
    if (value.mode!=iiSharedCanvas::TimelineVideoSampling::Blend || value.sourcePositionBezier ||
        !value.sourcePosition.denominator) return std::nullopt;
    const auto lower=exact_value(value.lowerSampleTime),upper=exact_value(value.upperSampleTime);
    const auto source=double(value.sourcePosition.numerator)/double(value.sourcePosition.denominator);
    if (!lower || !upper || !std::isfinite(source) || !(*upper>*lower)) return std::nullopt;
    const auto phase=(source-*lower)/(*upper-*lower);
    if (!std::isfinite(phase) || phase<0 || phase>1) return std::nullopt;
    return phase;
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

// An external orchestration function recursively composes nested sequence
// data. It reads only borrowed plan/rasters and charges each owned intermediate
// before allocation. Each nested sequence is isolated before its parent blend.
std::expected<RasterLayer,std::string> compose_nodes(const SequenceCompositeRequest& request,
    std::string_view sequence_id,const std::vector<Node>& nodes,CompositionBudget& remaining) {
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
        const auto active=[](const auto& effects) {
            return std::ranges::any_of(effects,[](const auto& effect){return effect.enabled && !effect.bypass;});
        };
        const auto blend=blend_mode(stage.track.blendMode);
        if (transform.blendMode!="normal" || !blend)
            return std::unexpected("Sequence clip blending requires full compositing");
        if (active(stage.track.effects)) {
            // Track effects operate on the isolated, positioned track result,
            // including a transition, before that track's opacity and blend
            // mode are applied to the sequence below it. Retain the child
            // stages while clearing only this track's processing so the
            // recursive composition cannot apply the effects twice.
            if (stage.track.effectTimeMap)
                return std::unexpected("Mapped track effects require time-aware evaluation");
            if (group.size()>remaining.nodes)
                return std::unexpected("Sequence track effects exceed the composition work budget");
            remaining.nodes-=group.size();
            std::vector<SequenceFrameStage> stages;stages.reserve(group.size());
            std::vector<Node> isolated;isolated.reserve(group.size());
            for (const auto* part:group) {
                if (!part->stage || part->stage->track_id!=stage.track_id || part->stage->track!=stage.track)
                    return std::unexpected("The sequence track effect inputs disagree");
                stages.push_back(*part->stage);
                auto& copy=stages.back();copy.track.effects.clear();copy.track.opacity=1;
                copy.track.blendMode="normal";
                isolated.push_back(*part);isolated.back().stage=&copy;
            }
            auto rendered=compose_nodes(request,sequence_id,isolated,remaining);
            if (!rendered) return std::unexpected(rendered.error());
            if (const auto filtered=apply_sequence_effects(*rendered,stage.track.effects,remaining,request.cancelled);!filtered)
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
                auto rendered=compose_nodes(request,sequence_id,std::vector<Node>{std::move(isolated)},remaining);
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
            if (index>=request.decoded.size() || !request.decoded[index] || !node->children.empty())
                return std::unexpected("A decoded sequence source is unavailable");
            if (request.decoded[index]->pixels.size()>remaining.pixels)
                return std::unexpected("Sequence source copies exceed the composition budget");
            remaining.pixels-=request.decoded[index]->pixels.size();
            pixels=*request.decoded[index];
            if (node->blend_weight) {
                if (!node->upper_source_index || *node->upper_source_index>=request.decoded.size() ||
                    !request.decoded[*node->upper_source_index] ||
                    !blend_pixels(pixels,*request.decoded[*node->upper_source_index],*node->blend_weight,request.cancelled))
                    return std::unexpected("Sequence frame-blend sources are incomplete or incompatible");
            } else if (node->upper_source_index) {
                return std::unexpected("The sequence frame-blend phase is unavailable");
            }
        } else {
            const auto* nested=std::get_if<TimelineSequenceReference>(&stage.clip.properties.source);
            if (!nested || nested->kind!=TimelineStreamKind::Video)
                return std::unexpected("A nested sequence source is invalid");
            auto result=compose_nodes(request,nested->sequenceId,node->children,remaining);
            if (!result) return std::unexpected(result.error());
            pixels=std::move(*result);
        }
        if (const auto filtered=apply_sequence_effects(pixels,stage.clip.properties.effects,remaining,request.cancelled);!filtered)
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
        CompositionBudget remaining{request.maximum_composition_pixels,request.maximum_nodes};
        std::vector<Node> roots;
        for (std::size_t index=0;index<request.plan.sources.size();++index) {
            const auto& source=request.plan.sources[index];
            if (source.path.empty() || !request.decoded[index] || source.match.interpolationPath.size()>1)
                return std::unexpected("Incomplete or multiply interpolated sequence sources require full compositing");
            std::optional<double> phase;
            bool upper=false;
            if (!source.match.interpolationPath.empty()) {
                const auto& interpolation=source.match.interpolationPath.front();
                if (interpolation.clipId!=source.path.back().clip.properties.id || !(phase=blend_phase(interpolation)) ||
                    source.match.sourceFrameIndex!=(interpolation.upper ? interpolation.upperFrameIndex : interpolation.lowerFrameIndex))
                    return std::unexpected("The sequence interpolation cannot be represented safely");
                upper=interpolation.upper;
            }
            auto* siblings=&roots;
            for (std::size_t depth=0;depth<source.path.size();++depth) {
                const auto& stage=source.path[depth];
                auto previous=siblings->begin();
                for (;previous!=siblings->end();++previous) {
                    if (!remaining.nodes) return std::unexpected("Sequence composition exceeds its work budget");
                    --remaining.nodes;
                    if (previous->stage->sequence_id==stage.sequence_id &&
                        previous->stage->clip.properties.id==stage.clip.properties.id) break;
                }
                Node* node=nullptr;
                if (previous==siblings->end()) {
                    if (!remaining.nodes) return std::unexpected("Sequence composition exceeds its node budget");
                    --remaining.nodes;siblings->push_back(Node{&stage,{},{},{},{},depth==0 ? source.transition : std::nullopt});
                    node=&siblings->back();
                } else {
                    node=&*previous;
                    if (node->stage->track_id!=stage.track_id || node->stage->track!=stage.track ||
                        node->stage->clip!=stage.clip || node->stage->transitions!=stage.transitions ||
                        (depth==0 && node->transition!=source.transition))
                        return std::unexpected("The nested sequence path changed during planning");
                }
                if (depth+1==source.path.size()) {
                    if (!node->children.empty() || (node->blend_weight && phase && *node->blend_weight!=*phase) ||
                        (node->blend_weight.has_value()!=phase.has_value() && (node->source_index || node->upper_source_index)))
                        return std::unexpected("A sequence clip has ambiguous decoded sources");
                    node->blend_weight=phase;
                    auto& target=upper ? node->upper_source_index : node->source_index;
                    if (target) return std::unexpected("A sequence clip has duplicate decoded sources");
                    target=index;
                } else {
                    const auto* nested=std::get_if<iiSharedCanvas::TimelineSequenceReference>(&stage.clip.properties.source);
                    if (node->source_index || node->upper_source_index || !nested || nested->sequenceId!=source.path[depth+1].sequence_id)
                        return std::unexpected("A nested sequence path is invalid");
                    siblings=&node->children;
                }
            }
        }
        auto result=compose_nodes(request,request.plan.sequence_id,roots,remaining);
        if (!result) return result;
        if (result->width!=width || result->height!=height)
            return std::unexpected("The root sequence extent changed during composition");
        // Bitmap identities are indexed once for the whole frame. A render
        // batch may supply images for other frames; only active captions are
        // painted. Reject duplicates rather than choosing an arbitrary image.
        using CaptionKey=std::pair<std::string_view,std::string_view>;
        std::map<CaptionKey,const SequenceCaptionBitmap*> caption_index;
        if (!request.plan.captions.empty()) {
            if (request.caption_bitmaps.size()>remaining.nodes)
                return std::unexpected("Caption lookup exceeds the composition budget");
            remaining.nodes-=request.caption_bitmaps.size();
            for (const auto& bitmap:request.caption_bitmaps) {
                if (bitmap.track_id.empty() || bitmap.clip_id.empty() ||
                    !caption_index.emplace(CaptionKey{bitmap.track_id,bitmap.clip_id},&bitmap).second)
                    return std::unexpected("Invalid or duplicate caption raster identity");
            }
        }
        const auto paint_caption=[&](const SequenceFrameCaption& caption) -> std::expected<void,std::string> {
            if (!remaining.nodes) return std::unexpected("Caption lookup exceeds the composition budget");
            --remaining.nodes;
            const auto found=caption_index.find(CaptionKey{caption.track_id,caption.clip.properties.id});
            const auto* bitmap=found==caption_index.end() ? nullptr : found->second;
            if (!bitmap || !bitmap->pixels) return std::unexpected("The active caption raster is unavailable");
            const auto& overlay=*bitmap->pixels;
            if (overlay.width<=0 || overlay.height<=0 || bitmap->x<0 || bitmap->y<0 ||
                std::int64_t(bitmap->x)+overlay.width>width || std::int64_t(bitmap->y)+overlay.height>height ||
                overlay.pixels.size()!=std::uint64_t(overlay.width)*std::uint64_t(overlay.height) ||
                overlay.pixels.size()>remaining.pixels)
                return std::unexpected("The caption raster is invalid or exceeds the composition budget");
            remaining.pixels-=overlay.pixels.size();
            // Source-over on straight-alpha sRGB pixels. Use widened integer
            // arithmetic so transparent foregrounds preserve the backdrop.
            for (int y=0;y<overlay.height;++y) {
                if (request.cancelled && request.cancelled()) return std::unexpected("Sequence frame composition was cancelled");
                for (int x=0;x<overlay.width;++x) {
                    const auto source=overlay.pixels[std::size_t(y)*std::size_t(overlay.width)+std::size_t(x)];
                    auto& dest=result->pixels[std::size_t(bitmap->y+y)*std::size_t(width)+std::size_t(bitmap->x+x)];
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
        // The selector groups captions in sequence track order. Reverse track
        // groups for first-is-top while preserving clip order within a track.
        const auto& captions=request.plan.captions;
        if (request.track_order==SequenceTrackOrder::first_is_bottom) {
            for (const auto& caption:captions)
                if (auto painted=paint_caption(caption);!painted) return std::unexpected(painted.error());
        } else {
            for (std::size_t end=captions.size();end>0;) {
                auto begin=end-1;
                while (begin>0 && captions[begin-1].track_id==captions[end-1].track_id) --begin;
                for (auto i=begin;i<end;++i)
                    if (auto painted=paint_caption(captions[i]);!painted) return std::unexpected(painted.error());
                end=begin;
            }
        }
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
