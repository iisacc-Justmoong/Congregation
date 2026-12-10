#include "ProofPreviewPolicy.h"
#include <iiJson/Json.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <optional>
#include <variant>

namespace congregation::native {
namespace {
using ii::json::Value;

// Counts must remain exact across both 32- and 64-bit desktop builds.
std::optional<std::uint64_t> whole(const Value& value) noexcept {
    if (const auto* p=std::get_if<std::uint64_t>(&value.storage())) return *p;
    if (const auto* p=std::get_if<std::int64_t>(&value.storage());p && *p>=0) return std::uint64_t(*p);
    return std::nullopt;
}
std::optional<double> number(const Value& value) noexcept {
    if (const auto* p=std::get_if<double>(&value.storage())) return *p;
    if (const auto* p=std::get_if<std::uint64_t>(&value.storage())) return double(*p);
    if (const auto* p=std::get_if<std::int64_t>(&value.storage())) return double(*p);
    return std::nullopt;
}
std::optional<std::array<double,9>> matrix(const Value& value) noexcept {
    const auto values=value.get<Value::Array>();
    if (!values || values->get().size()!=9) return std::nullopt;
    std::array<double,9> output{};
    for (std::size_t i=0;i<output.size();++i) {
        const auto entry=number(values->get()[i]);
        if (!entry || !std::isfinite(*entry)) return std::nullopt;
        output[i]=*entry;
    }
    return output;
}
// Restrict resource names to portable ASCII basenames. In particular, Windows
// drive paths, separators, traversal and control characters cannot escape the
// explicitly supplied resource directory on any supported desktop platform.
bool basename(std::string_view name) noexcept {
    return !name.empty() && name.size()<=255 && name!="." && name!=".." &&
        std::ranges::all_of(name,[](unsigned char c) {
            return (c>='a' && c<='z') || (c>='A' && c<='Z') ||
                   (c>='0' && c<='9') || c=='.' || c=='_' || c=='-';
        });
}
std::optional<iiColorManager::RenderingIntent> intent(std::string_view value) noexcept {
    using I=iiColorManager::RenderingIntent;
    if (value=="perceptual") return I::Perceptual;
    if (value=="relative_colorimetric") return I::RelativeColorimetric;
    if (value=="saturation") return I::Saturation;
    if (value=="absolute_colorimetric") return I::AbsoluteColorimetric;
    return std::nullopt;
}
}
std::expected<ProofPreviewPolicy,std::string_view> parse_proof_preview_policy(std::string_view bytes) {
    constexpr std::size_t max_input=64*1024;
    constexpr std::uint64_t max_tile_pixels=16ull*1024*1024,max_profile_bytes=16ull*1024*1024;
    if (bytes.empty() || bytes.size()>max_input) return std::unexpected("Invalid proof policy size");
    try {
        auto parsed=ii::json::parse(bytes,{.input_bytes=max_input,.output_bytes=max_input});
        if (!parsed) return std::unexpected("Invalid proof policy JSON");
        const auto object=parsed->get<Value::Object>();
        if (!object || (object->get().size()!=14 && object->get().size()!=15))
            return std::unexpected("Unsupported proof policy schema");
        const auto version=parsed->find("version"),source=parsed->find("source_profile"),
            display=parsed->find("display_profile"),proof=parsed->find("proof_profile"),
            label=parsed->find("proof_label"),color=parsed->find("warning_argb"),
            opacity=parsed->find("warning_opacity"),pixels=parsed->find("maximum_tile_pixels"),
            profile_bytes=parsed->find("maximum_profile_bytes"),display_intent=parsed->find("display_intent"),
            proof_intent=parsed->find("proof_intent"),bpc=parsed->find("black_point_compensation"),
            protanopia=parsed->find("protanopia_matrix"),deuteranopia=parsed->find("deuteranopia_matrix");
        if (!version || !source || !display || !proof || !label || !color || !opacity || !pixels ||
            !profile_bytes || !display_intent || !proof_intent || !bpc || !protanopia || !deuteranopia || whole(version->get())!=1)
            return std::unexpected("Incomplete or unsupported proof policy");
        const auto s=source->get().get<std::string>(),d=display->get().get<std::string>(),
            p=proof->get().get<std::string>(),l=label->get().get<std::string>(),
            di=display_intent->get().get<std::string>(),pi=proof_intent->get().get<std::string>();
        const auto black=bpc->get().get<bool>();
        const auto c=whole(color->get()),px=whole(pixels->get()),pb=whole(profile_bytes->get());
        const auto o=number(opacity->get());
        const auto protan=matrix(protanopia->get()),deutan=matrix(deuteranopia->get());
        const auto gamma_field=parsed->find("legacy_mac_gamma");
        const auto gamma=gamma_field ? number(gamma_field->get()) : std::optional<double>{};
        if (!s || !d || !p || !l || !di || !pi || !black || !c || !o || !px || !pb ||
            !basename(s->get()) || !basename(d->get()) || !basename(p->get()) || l->get().empty() || l->get().size()>255 ||
            !std::ranges::all_of(l->get(),[](unsigned char ch){return ch>=32 && ch!=127;}) ||
            *c>std::numeric_limits<std::uint32_t>::max() || (*c>>24)!=255 || !std::isfinite(*o) || *o<0 || *o>1 ||
            !protan || !deutan || !*px || *px>max_tile_pixels || !*pb || *pb>max_profile_bytes ||
            *px>std::numeric_limits<std::size_t>::max() || *pb>std::numeric_limits<std::size_t>::max() ||
            (object->get().size()==15 && (!gamma || !std::isfinite(*gamma) || *gamma<=0 || *gamma>10)))
            return std::unexpected("Invalid proof policy values or work limits");
        const auto display_mode=intent(di->get()),proof_mode=intent(pi->get());
        if (!display_mode || !proof_mode) return std::unexpected("Unsupported proof rendering intent");
        return ProofPreviewPolicy{s->get(),d->get(),p->get(),l->get(),std::uint32_t(*c),*o,
            std::size_t(*px),std::size_t(*pb),*display_mode,*proof_mode,black->get(),*protan,*deutan,gamma.value_or(0.)};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to parse proof policy");
    } catch (...) {
        return std::unexpected("Cannot parse proof policy");
    }
}
} // namespace congregation::native
