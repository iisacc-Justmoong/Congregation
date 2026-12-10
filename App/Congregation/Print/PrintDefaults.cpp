#include "PrintDefaults.h"
#include "Canvas/CanvasDefinition.h"
#include <iiJson>
#include <algorithm>
#include <limits>
#include <new>
#include <optional>
#include <variant>

namespace congregation::native {
namespace {
using ii::json::Value;
// Reject fractional, negative and oversized numbers before converting them to
// platform sizes. The helper borrows only immutable parsed JSON data.
std::optional<std::uint64_t> whole(const Value& value) noexcept {
    if (const auto* number=std::get_if<std::uint64_t>(&value.storage())) return *number;
    if (const auto* number=std::get_if<std::int64_t>(&value.storage());number && *number>=0)
        return static_cast<std::uint64_t>(*number);
    return std::nullopt;
}
}
std::expected<PrintDefaults,std::string_view>
parse_print_defaults(std::string_view bytes) {
    constexpr std::size_t max_input=64*1024;
    if (bytes.empty() || bytes.size()>max_input) return std::unexpected("Invalid print defaults size");
    try {
        const auto parsed=ii::json::parse(bytes,{.input_bytes=max_input,.output_bytes=max_input});
        if (!parsed) return std::unexpected("Invalid print defaults JSON");
        const auto object=parsed->get<Value::Object>();
        if (!object || object->get().size()!=13) return std::unexpected("Unsupported print defaults schema");
        const auto version=parsed->find("version"),scaling=parsed->find("scaling"),percent=parsed->find("percent"),
            matte=parsed->find("matte_argb"),pixels=parsed->find("maximum_pixels"),raster=parsed->find("maximum_raster_bytes"),
            pdf=parsed->find("maximum_pdf_bytes"),snapshot=parsed->find("maximum_snapshot_bytes"),timeout=parsed->find("timeout_ms"),
            orientation=parsed->find("fallback_orientation"),sides=parsed->find("fallback_sides"),
            profile=parsed->find("profile_name"),hash=parsed->find("profile_sha256");
        if (!version || !scaling || !percent || !matte || !pixels || !raster || !pdf || !snapshot || !timeout ||
            !orientation || !sides || !profile || !hash || whole(version->get())!=1)
            return std::unexpected("Incomplete or unsupported print defaults");
        const auto mode=scaling->get().get<std::string>(),side=sides->get().get<std::string>(),
            name=profile->get().get<std::string>(),digest=hash->get().get<std::string>();
        const auto pct=whole(percent->get()),color=whole(matte->get()),px=whole(pixels->get()),
            rb=whole(raster->get()),pb=whole(pdf->get()),sb=whole(snapshot->get()),
            ms=whole(timeout->get()),orient=whole(orientation->get());
        if (!mode || !side || !name || !digest || !pct || !color || !px || !rb || !pb || !sb || !ms || !orient ||
            mode->get()!="fit" || *pct<1 || *pct>10000 || *color>std::numeric_limits<std::uint32_t>::max() ||
            (*color>>24)!=255 || !*px || *px>CanvasMaximumPixels || *rb<*px*4 ||
            *rb>std::numeric_limits<std::size_t>::max() || *pb<1024 ||
            *pb>std::numeric_limits<std::size_t>::max() || !*sb || *sb>std::numeric_limits<std::size_t>::max() ||
            !*ms || *ms>120000 || *orient<3 || *orient>6 ||
            (side->get()!="one-sided" && side->get()!="two-sided-long-edge" && side->get()!="two-sided-short-edge"))
            return std::unexpected("Invalid print defaults values or limits");
        const auto& basename=name->get();const auto& sha=digest->get();
        if (basename.empty() || basename.size()>255 || basename=="." || basename==".." ||
            basename.find('/')!=std::string::npos || basename.find('\\')!=std::string::npos ||
            basename.find('\0')!=std::string::npos || sha.size()!=64 ||
            !std::all_of(sha.begin(),sha.end(),[](char c) { return (c>='0' && c<='9') || (c>='a' && c<='f'); }))
            return std::unexpected("Invalid print profile resource identity");
        return PrintDefaults{ii::print::Scaling::fit,static_cast<double>(*pct),static_cast<std::uint32_t>(*color),
            *px,static_cast<std::size_t>(*rb),static_cast<std::size_t>(*pb),*sb,static_cast<int>(*ms),
            static_cast<int>(*orient),side->get(),basename,sha};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to parse print defaults");
    } catch (...) {
        return std::unexpected("Cannot parse print defaults");
    }
}
} // namespace congregation::native
