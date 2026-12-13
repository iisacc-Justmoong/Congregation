#include "ColorModeResources.h"
#include <iiJson/Json.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <variant>

namespace congregation::native {
namespace {
using ii::json::Value;
std::optional<std::uint64_t> whole(const Value& value) noexcept {
    if (const auto* p=std::get_if<std::uint64_t>(&value.storage())) return *p;
    if (const auto* p=std::get_if<std::int64_t>(&value.storage());p && *p>=0) return std::uint64_t(*p);
    return std::nullopt;
}
std::optional<double> number(const Value& value) noexcept {
    if (const auto* p=std::get_if<double>(&value.storage())) return *p;
    if (const auto v=whole(value)) return double(*v);
    return std::nullopt;
}
bool valid_id(std::string_view id) noexcept {
    return !id.empty() && id.size()<=128 && std::ranges::all_of(id,[](unsigned char c) {return c>=32 && c<127;});
}
}

std::expected<ColorModeResources,std::string>
make_color_mode_resources(std::string_view bytes,const ProofPreviewResources& proof)
{
    try {
        constexpr std::size_t maxInput=64U*1024U;
        if (bytes.empty() || bytes.size()>maxInput) return std::unexpected("Invalid color mode policy size");
        const auto parsed=ii::json::parse(bytes,{.input_bytes=maxInput,.output_bytes=maxInput});
        if (!parsed) return std::unexpected("Invalid color mode policy JSON");
        const auto object=parsed->get<Value::Object>();
        if (!object || object->get().size()!=10) return std::unexpected("Unsupported color mode policy schema");
        const auto version=parsed->find("version"),gamma=parsed->find("gray_gamma"),gray=parsed->find("gray_profile_id"),
            lab=parsed->find("lab_profile_id"),assets=parsed->find("maximum_assets"),pixels=parsed->find("maximum_pixels"),
            memory=parsed->find("maximum_bytes"),references=parsed->find("maximum_reference_checks"),
            linearRgb=parsed->find("linear_rgb_profile_id"),linearGray=parsed->find("linear_gray_profile_id");
        if (!version || !gamma || !gray || !lab || !assets || !pixels || !memory || !references || !linearRgb || !linearGray || whole(version->get())!=1)
            return std::unexpected("Incomplete color mode policy");
        const auto g=number(gamma->get());const auto a=whole(assets->get()),p=whole(pixels->get()),
            m=whole(memory->get()),r=whole(references->get());
        const auto grayId=gray->get().get<std::string>(),labId=lab->get().get<std::string>();
        const auto linearRgbId=linearRgb->get().get<std::string>(),linearGrayId=linearGray->get().get<std::string>();
        if (!g || !std::isfinite(*g) || *g<0.1 || *g>10 || !a || !*a || *a>65536 ||
            !p || !*p || *p>256ULL*1024*1024 || !m || !*m || *m>1024ULL*1024*1024 ||
            !r || !*r || *r>1000000000ULL || *a>std::numeric_limits<std::size_t>::max() ||
            *p>std::numeric_limits<std::size_t>::max() || *m>std::numeric_limits<std::size_t>::max() ||
            *r>std::numeric_limits<std::size_t>::max() || !grayId || !labId ||
            !linearRgbId || !linearGrayId || !valid_id(grayId->get()) || !valid_id(labId->get()) ||
            !valid_id(linearRgbId->get()) || !valid_id(linearGrayId->get()) || grayId->get()==labId->get() ||
            linearRgbId->get()==linearGrayId->get() || linearRgbId->get()==grayId->get() ||
            linearRgbId->get()==labId->get() || linearGrayId->get()==grayId->get() || linearGrayId->get()==labId->get())
            return std::unexpected("Invalid color mode policy values");
        const auto maxProfile=proof.policy.maximum_profile_bytes;
        auto grayProfile=iiColorManager::BuiltinColorProfileFactory{}.execute(
            {iiColorManager::BuiltinProfileKind::GrayGamma,grayId->get(),*g,maxProfile});
        auto labProfile=iiColorManager::BuiltinColorProfileFactory{}.execute(
            {iiColorManager::BuiltinProfileKind::LabD50,labId->get(),*g,maxProfile});
        auto linearRgbProfile=iiColorManager::BuiltinColorProfileFactory{}.execute(
            {iiColorManager::BuiltinProfileKind::LinearSrgb,linearRgbId->get(),1.0,maxProfile});
        auto linearGrayProfile=iiColorManager::BuiltinColorProfileFactory{}.execute(
            {iiColorManager::BuiltinProfileKind::GrayGamma,linearGrayId->get(),1.0,maxProfile});
        if (!grayProfile || !labProfile || !linearRgbProfile || !linearGrayProfile)
            return std::unexpected("Cannot initialize the working color profiles");
        return ColorModeResources{proof.settings.source_profile,std::move(*grayProfile),proof.settings.proof_profile,
            std::move(*labProfile),std::move(*linearRgbProfile),std::move(*linearGrayProfile),
            {std::size_t(*a),std::size_t(*p),std::size_t(*m),std::size_t(*r)}};
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory for color mode resources");}
      catch (...) {return std::unexpected("Cannot initialize color mode resources");}
}

std::expected<iiSharedCanvas::DocumentColorEncoding,std::string>
color_mode_encoding(const iiSharedCanvas::Document& document,iiSharedCanvas::DocumentColorModel model,
                    iiSharedCanvas::DocumentSampleDepth depth,const ColorModeResources& resources)
{
    using namespace iiSharedCanvas;
    const iiColorManager::ProfileData* profile=nullptr;
    switch (model) {
    case DocumentColorModel::Rgb:profile=&resources.rgb;break;
    case DocumentColorModel::Gray:profile=&resources.gray;break;
    case DocumentColorModel::Cmyk:profile=&resources.cmyk;break;
    case DocumentColorModel::Lab:profile=&resources.lab;break;
    default:return std::unexpected("Unsupported color mode");
    }
    if ((depth!=DocumentSampleDepth::U8 && depth!=DocumentSampleDepth::U16 && depth!=DocumentSampleDepth::F32) ||
        (depth==DocumentSampleDepth::F32 && model!=DocumentColorModel::Gray && model!=DocumentColorModel::Rgb))
        return std::unexpected("The selected color mode does not support this bit depth");
    if (depth==DocumentSampleDepth::F32)
        profile=model==DocumentColorModel::Rgb ? &resources.linear_rgb : &resources.linear_gray;
    DocumentColorEncoding result;
    result.model=model;result.depth=depth;
    if (document.colorEncoding) {
        result.intent=document.colorEncoding->intent;
        result.blackPointCompensation=document.colorEncoding->blackPointCompensation;
        result.preview=document.colorEncoding->preview;
    } else result.preview={resources.rgb.id,resources.rgb.bytes};
    result.working=document.colorEncoding && document.colorEncoding->model==model &&
        ((document.colorEncoding->depth==DocumentSampleDepth::F32)==(depth==DocumentSampleDepth::F32))
        ? document.colorEncoding->working : DocumentColorProfile{profile->id,profile->bytes};
    return result;
}
} // namespace congregation::native
