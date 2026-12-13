#include "ObjectInstanceResources.h"
#include <iiFileProvider>
#include <iiJson>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <utility>
#include <variant>

namespace congregation::native {
namespace {
using ii::json::Value;
constexpr std::size_t maximum_manifest_bytes=64U*1024U;
const Value* field(const Value& value,std::string_view key) {
    const auto found=value.find(key); return found ? &found->get() : nullptr;
}
std::optional<std::string> text(const Value* value) {
    if (!value) return std::nullopt;
    const auto found=value->get<std::string>(); return found ? std::optional<std::string>{found->get()} : std::nullopt;
}
std::optional<std::uint64_t> whole(const Value* value) {
    if (!value) return std::nullopt;
    if (const auto* n=std::get_if<std::uint64_t>(&value->storage())) return *n;
    if (const auto* n=std::get_if<std::int64_t>(&value->storage()); n && *n>=0) return std::uint64_t(*n);
    return std::nullopt;
}
std::optional<double> number(const Value* value) {
    if (!value) return std::nullopt;
    if (const auto* n=std::get_if<double>(&value->storage())) return *n;
    if (const auto* n=std::get_if<std::uint64_t>(&value->storage())) return double(*n);
    if (const auto* n=std::get_if<std::int64_t>(&value->storage())) return double(*n);
    return std::nullopt;
}
std::optional<bool> boolean(const Value* value) {
    if (!value) return std::nullopt;
    if (const auto* b=std::get_if<bool>(&value->storage())) return *b;
    return std::nullopt;
}
bool safe_name(std::string_view name,std::size_t maximum) {
    return !name.empty() && name.size()<=maximum && name!="." && name!=".." &&
        std::ranges::all_of(name,[](unsigned char c) {
            return (c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
                   c=='.' || c=='_' || c=='-';
        });
}
bool digest_text(std::string_view value) {
    return value.size()==64 && std::ranges::all_of(value,[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
}
std::optional<float> real(const Value* value,double minimum,double maximum,bool exclusive_min=false) {
    const auto n=number(value);
    if (!n || !std::isfinite(*n) || (exclusive_min ? *n<=minimum : *n<minimum) || *n>maximum ||
        std::abs(*n)>std::numeric_limits<float>::max()) return std::nullopt;
    const auto result=static_cast<float>(*n);
    if (exclusive_min && result<=minimum) return std::nullopt;
    return result;
}
std::optional<std::array<float,3>> triple(const Value* value,bool positive) {
    if (!value) return std::nullopt;
    const auto a=value->get<Value::Array>();
    if (!a || a->get().size()!=3) return std::nullopt;
    std::array<float,3> out{};
    for (std::size_t i=0;i<3;++i) {
        auto n=real(&a->get()[i],positive?0:-1e6,1e6,positive);
        if (!n) return std::nullopt;
        out[i]=*n;
    }
    return out;
}
}

std::expected<ObjectInstanceResources,std::string>
parse_object_instance_manifest(std::string_view bytes,const std::filesystem::path& directory) {
    using namespace ii::visual::vision;
    if (!directory.is_absolute() || bytes.empty() || bytes.size()>maximum_manifest_bytes)
        return std::unexpected("The object model location or manifest size is invalid");
    try {
        const auto parsed=ii::json::parse(bytes,{.input_bytes=maximum_manifest_bytes,.output_bytes=maximum_manifest_bytes});
        if (!parsed || whole(field(*parsed,"schema"))!=1 || text(field(*parsed,"runtime"))!="ncnn-cpu")
            return std::unexpected("The object model manifest schema is invalid");
        const auto* parameters=field(*parsed,"parameters"); const auto* weights=field(*parsed,"weights");
        if (!parameters || !weights) return std::unexpected("The object model files are missing");
        auto graph=text(field(*parameters,"path")), weight=text(field(*weights,"path"));
        auto graph_hash=text(field(*parameters,"sha256")), weight_hash=text(field(*weights,"sha256"));
        auto input=text(field(*parsed,"input")), proto=text(field(*parsed,"prototype"));
        auto location=text(field(*parsed,"location")), coefficients=text(field(*parsed,"coefficients"));
        auto probabilities=text(field(*parsed,"probabilities"));
        if (!graph || !weight || !graph_hash || !weight_hash || !input || !proto || !location || !coefficients || !probabilities ||
            !safe_name(*graph,128) || !safe_name(*weight,128) || *graph==*weight ||
            !digest_text(*graph_hash) || !digest_text(*weight_hash) ||
            !safe_name(*input,255) || !safe_name(*proto,255) || !safe_name(*location,255) ||
            !safe_name(*coefficients,255) || !safe_name(*probabilities,255))
            return std::unexpected("The object model file or tensor identities are invalid");
        const auto* dimensions=field(*parsed,"input_size");
        if (!dimensions) return std::unexpected("The object model dimensions are invalid");
        auto dims=dimensions->get<Value::Array>();
        if (!dims || dims->get().size()!=2) return std::unexpected("The object model dimensions are invalid");
        const auto width=whole(&dims->get()[0]),height=whole(&dims->get()[1]);
        const auto means=triple(field(*parsed,"mean"),false),deviations=triple(field(*parsed,"standard_deviation"),true);
        const auto threads=whole(field(*parsed,"threads"));
        const auto* background=field(*parsed,"transparent_background");
        if (!background) return std::unexpected("The object model background is invalid");
        auto colors=background->get<Value::Array>();
        if (!width || !height || !*width || !*height || *width>8192 || *height>8192 || !means || !deviations ||
            !threads || !*threads || *threads>64 || !colors || colors->get().size()!=3)
            return std::unexpected("The object model preprocessing is invalid");
        YolactNcnnModel model; model.parameters=directory / *graph; model.weights=directory / *weight;
        model.input_blob=*input; model.prototype_blob=*proto; model.location_blob=*location;
        model.coefficients_blob=*coefficients; model.probabilities_blob=*probabilities;
        model.mean=*means; model.standard_deviation=*deviations; model.threads=unsigned(*threads);
        for (std::size_t i=0;i<3;++i) {
            const auto c=whole(&colors->get()[i]);
            if (!c || *c>255) return std::unexpected("The object model background is invalid");
            model.transparent_background[i]=std::uint8_t(*c);
        }
        auto& options=model.decoder; options.input_width=std::uint32_t(*width); options.input_height=std::uint32_t(*height);
        const auto* levels_field=field(*parsed,"levels"); const auto* ratios_field=field(*parsed,"aspect_ratios");
        if (!levels_field || !ratios_field) return std::unexpected("The object model anchors are invalid");
        auto levels=levels_field->get<Value::Array>();
        auto ratios=ratios_field->get<Value::Array>();
        if (!levels || levels->get().empty() || levels->get().size()>16 || !ratios || ratios->get().empty() || ratios->get().size()>16)
            return std::unexpected("The object model anchors are invalid");
        for (const auto& entry:levels->get()) {
            auto row=entry.get<Value::Array>();
            if (!row || row->get().size()!=3) return std::unexpected("An object model anchor level is invalid");
            const auto columns=whole(&row->get()[0]),rows=whole(&row->get()[1]);
            const auto scale=real(&row->get()[2],0,8192,true);
            if (!columns || !rows || !*columns || !*rows || *columns>8192 || *rows>8192 || !scale)
                return std::unexpected("An object model anchor level is invalid");
            options.levels.push_back({std::uint32_t(*columns),std::uint32_t(*rows),*scale});
        }
        for (const auto& entry:ratios->get()) {
            auto ratio=real(&entry,0,1024,true); if (!ratio) return std::unexpected("An object model aspect ratio is invalid");
            options.aspect_ratios.push_back(*ratio);
        }
        const auto center=real(field(*parsed,"center_variance"),0,10,true),size=real(field(*parsed,"size_variance"),0,10,true);
        const auto score=real(field(*parsed,"score_threshold"),0,1),iou=real(field(*parsed,"iou_threshold"),0,1);
        const auto threshold=real(field(*parsed,"mask_threshold"),0,1);
        const auto square=boolean(field(*parsed,"square_anchors"));
        const auto objects=whole(field(*parsed,"max_objects")),comparisons=whole(field(*parsed,"maximum_comparisons"));
        const auto work=whole(field(*parsed,"maximum_mask_work"));
        if (!center || !size || !score || !iou || !threshold || !square || !objects || !comparisons || !work ||
            !*objects || *objects>10000 || !*comparisons || *comparisons>100000000 || !*work || *work>1000000000)
            return std::unexpected("The object model decoder limits are invalid");
        options.center_variance=*center;options.size_variance=*size;options.score_threshold=*score;
        options.iou_threshold=*iou;options.mask_threshold=*threshold;options.square_anchors=*square;
        options.max_objects=std::size_t(*objects);options.maximum_comparisons=std::size_t(*comparisons);
        options.maximum_mask_work=std::size_t(*work);
        return ObjectInstanceResources{std::move(model),std::move(*graph_hash),std::move(*weight_hash)};
    } catch (const std::exception&) {return std::unexpected("The object model manifest could not be parsed");}
}

std::expected<ObjectInstanceResources,std::string>
load_object_instance_resources(const std::filesystem::path& directory,std::size_t maximum_model_bytes) {
    if (!directory.is_absolute() || !maximum_model_bytes)
        return std::unexpected("The object model location or work limit is invalid");
    try {
        const auto bytes=iiFileProvider::native::File::read(directory/"model.json",maximum_manifest_bytes);
        auto resources=parse_object_instance_manifest(bytes,directory);
        if (!resources) return std::unexpected(resources.error());
        auto remaining=maximum_model_bytes;
        for (const auto& [path,hash]:{std::pair{&resources->model.parameters,&resources->parameter_sha256},
                                     std::pair{&resources->model.weights,&resources->weights_sha256}}) {
            const auto content=iiFileProvider::native::File::read(*path,remaining);
            if (content.empty() || content.size()>remaining || iiFileProvider::native::sha256(content)!=*hash)
                return std::unexpected("An object model file is corrupt or exceeds its work limit");
            remaining-=content.size();
        }
        return resources;
    } catch (const std::exception&) {return std::unexpected("The object model resources could not be read");}
}
} // namespace congregation::native
