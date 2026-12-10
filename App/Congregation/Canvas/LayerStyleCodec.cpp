#include "LayerStyleCodec.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace congregation::native {
namespace {
using namespace iiSharedCanvas;
static_assert(sizeof(double)==sizeof(std::uint64_t) && std::numeric_limits<double>::is_iec559);
bool valid(const CopiedLayerStyle& value) {
    const auto unit=[](double x){return std::isfinite(x) && x>=0 && x<=1;};
    const auto range=[&](const BlendIfRange& r){return unit(r.black) && unit(r.blackFade) && unit(r.whiteFade) &&
        unit(r.white) && r.black<=r.blackFade && r.blackFade<=r.whiteFade && r.whiteFade<=r.white;};
    if (!unit(value.opacity) || !unit(value.fill_opacity) || value.blend_mode==RasterBlendMode::DestinationOut ||
        static_cast<unsigned>(value.blend_mode)>static_cast<unsigned>(RasterBlendMode::Dissolve) ||
        !validateLayerStyleStack(value.effects).empty()) return false;
    if (value.pass_through && (value.opacity!=1 || value.fill_opacity!=1 ||
        value.blend_mode!=RasterBlendMode::SourceOver || !value.blend_clipped_as_group || value.blend_if ||
        !value.effects.effects.empty())) return false;
    return !value.blend_if || (static_cast<unsigned>(value.blend_if->channel)<=static_cast<unsigned>(BlendIfChannel::Blue) &&
        range(value.blend_if->source) && range(value.blend_if->backdrop));
}
struct Writer final {
    std::vector<std::uint8_t> data;
    void byte(std::uint8_t value) {data.push_back(value);}
    void u32(std::uint32_t value) {for (int i=0;i<4;++i) byte(std::uint8_t(value>>(8*i)));}
    void real(double value) {const auto bits=std::bit_cast<std::uint64_t>(value);
        for (int i=0;i<8;++i) byte(std::uint8_t(bits>>(8*i)));}
    void range(const BlendIfRange& value) {real(value.black);real(value.blackFade);real(value.whiteFade);real(value.white);}
};
struct Reader final {
    std::span<const std::uint8_t> data;
    std::uint8_t byte() {if (data.empty()) throw std::invalid_argument("Truncated layer style");
        const auto value=data.front();data=data.subspan(1);return value;}
    std::uint32_t u32() {std::uint32_t value=0;for(int i=0;i<4;++i)value|=std::uint32_t(byte())<<(8*i);return value;}
    double real() {std::uint64_t value=0;for(int i=0;i<8;++i)value|=std::uint64_t(byte())<<(8*i);
        return std::bit_cast<double>(value);}
    BlendIfRange range() {return {real(),real(),real(),real()};}
};
}
std::expected<std::vector<std::uint8_t>,std::string> encode_layer_style(const CopiedLayerStyle& value) {
    try {
        if (!valid(value)) return std::unexpected("The layer style contains invalid values");
        Writer out;out.data.reserve(128+value.effects.effects.size()*40);
        for (auto c:std::array<std::uint8_t,5>{'C','G','L','S',static_cast<std::uint8_t>(value.pass_through ? 2 : 1)}) out.byte(c);
        out.real(value.opacity);out.byte(static_cast<std::uint8_t>(value.blend_mode));out.real(value.fill_opacity);
        out.byte(value.blend_clipped_as_group ? 1 : 0);out.byte(value.blend_if ? 1 : 0);
        if (value.blend_if) {out.byte(static_cast<std::uint8_t>(value.blend_if->channel));
            out.range(value.blend_if->source);out.range(value.blend_if->backdrop);}
        out.u32(static_cast<std::uint32_t>(value.effects.effects.size()));
        for (const auto& effect:value.effects.effects) {
            out.byte(static_cast<std::uint8_t>(effect.kind));out.byte(effect.enabled ? 1 : 0);out.u32(effect.color);
            out.real(effect.opacity);out.real(effect.radius);out.real(effect.offsetX);out.real(effect.offsetY);
        }
        return std::move(out.data);
    } catch (const std::exception& error) {return std::unexpected(std::string("Cannot encode layer style: ")+error.what());}
}
std::expected<CopiedLayerStyle,std::string> decode_layer_style(std::span<const std::uint8_t> bytes) {
    try {
        if (bytes.size()>4096) return std::unexpected("The layer style exceeds its byte budget");
        Reader input{bytes};for (auto expected:std::array<std::uint8_t,4>{'C','G','L','S'})
            if (input.byte()!=expected) return std::unexpected("Unsupported layer style clipboard format");
        const auto version=input.byte();
        if (version!=1 && version!=2) return std::unexpected("Unsupported layer style clipboard format");
        CopiedLayerStyle value;value.pass_through=version==2;value.opacity=input.real();
        const auto blend=input.byte();
        if (blend>static_cast<unsigned>(RasterBlendMode::Dissolve)) return std::unexpected("Invalid layer blend mode");
        value.blend_mode=static_cast<RasterBlendMode>(blend);value.fill_opacity=input.real();
        const auto clipped=input.byte(),has_blend_if=input.byte();
        if (clipped>1 || has_blend_if>1) return std::unexpected("Invalid layer style flags");
        value.blend_clipped_as_group=clipped!=0;
        if (has_blend_if) {const auto channel=input.byte();
            if (channel>static_cast<unsigned>(BlendIfChannel::Blue)) return std::unexpected("Invalid Blend If channel");
            value.blend_if=BlendIf{static_cast<BlendIfChannel>(channel),input.range(),input.range()};}
        const auto count=input.u32();if (count>64) return std::unexpected("Too many layer style effects");
        value.effects.effects.reserve(count);
        for (std::uint32_t i=0;i<count;++i) {
            const auto kind=input.byte(),enabled=input.byte();
            if (kind>static_cast<unsigned>(LayerStyleKind::Bevel) || enabled>1) return std::unexpected("Invalid layer style effect");
            value.effects.effects.push_back({static_cast<LayerStyleKind>(kind),bool(enabled),input.u32(),
                input.real(),input.real(),input.real(),input.real()});
        }
        if (!input.data.empty() || !valid(value)) return std::unexpected("Invalid or trailing layer style data");
        return value;
    } catch (const std::exception& error) {return std::unexpected(std::string("Cannot decode layer style: ")+error.what());}
}
} // namespace congregation::native
