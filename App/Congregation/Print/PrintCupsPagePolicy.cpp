#include "PrintCupsPagePolicy.h"
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <new>
#include <optional>
#include <set>
#include <string>

namespace congregation::native {
namespace {
// Normalize option tokens without using the user's process locale. Original
// option strings remain owned by the caller and are never edited.
std::string ascii_lower(std::string_view input) {
    std::string result(input);
    for (auto& c:result) if (c>='A' && c<='Z') c=char(c-'A'+'a');
    return result;
}
std::optional<int> integer(std::string_view value) noexcept {
    int output=0;const auto result=std::from_chars(value.data(),value.data()+value.size(),output);
    if (value.empty() || result.ec!=std::errc{} || result.ptr!=value.data()+value.size()) return std::nullopt;
    return output;
}
bool valid_sides(std::string_view value) noexcept {
    return value=="one-sided" || value=="two-sided-long-edge" || value=="two-sided-short-edge";
}
bool disabled(std::string_view value) noexcept {
    return value=="false" || value=="off" || value=="no" || value=="0";
}
bool valid_media(const CupsMediaSnapshot& media) noexcept {
    return !media.name.empty() && media.name.size()<=1023 && media.name.find('\0')==std::string::npos &&
        media.width>0 && media.length>0 && media.width<=media.length && media.left>=0 && media.top>=0 &&
        media.right>=0 && media.bottom>=0 && std::int64_t(media.left)+media.right<media.width &&
        std::int64_t(media.top)+media.bottom<media.length;
}
}
std::expected<CupsPagePolicy,std::string_view>
plan_cups_page_policy(const CupsPagePolicyRequest& request) {
    if (!valid_media(request.media) || request.fallback_orientation<3 || request.fallback_orientation>6 ||
        !valid_sides(request.fallback_sides) || request.user_options.size()>256)
        return std::unexpected("Invalid CUPS page policy input");
    try {
        std::set<std::string> names;
        std::optional<int> orientation,alias_orientation,number;
        std::optional<std::string> sides,ppd_sides,scaling,sheets;
        std::vector<CupsOption> options;
        options.reserve(request.user_options.size()+1);
        for (const auto& option:request.user_options) {
            if (option.name.empty() || option.name.size()>128 || option.value.empty() || option.value.size()>4096 ||
                option.name.find('\0')!=std::string::npos || option.value.find('\0')!=std::string::npos)
                return std::unexpected("Invalid CUPS job option");
            const auto key=ascii_lower(option.name),value=ascii_lower(option.value);
            if (!names.insert(key).second) return std::unexpected("Duplicate CUPS job option");
            if (key=="orientation-requested") {
                orientation=integer(value);
                if (!orientation || *orientation<3 || *orientation>7)
                    return std::unexpected("Unsupported CUPS orientation");
            } else if (key=="landscape") {
                if (value=="true" || value=="yes" || value=="on" || value=="1") alias_orientation=4;
                else if (disabled(value)) alias_orientation=3;
                else return std::unexpected("Unsupported CUPS landscape setting");
            } else if (key=="sides") {
                if (!valid_sides(value)) return std::unexpected("Unsupported CUPS sides setting");
                sides=value;
            } else if (key=="duplex") {
                if (value=="none" || value=="simplex") ppd_sides="one-sided";
                else if (value=="duplexnotumble") ppd_sides="two-sided-long-edge";
                else if (value=="duplextumble") ppd_sides="two-sided-short-edge";
                else return std::unexpected("Unsupported CUPS duplex setting");
            } else if (key=="number-up") {
                number=integer(value);
                if (!number || *number!=1) return std::unexpected("CUPS page imposition is not supported");
            } else if (key=="print-scaling") {
                scaling=value;
                // This app already lays out the image on an exact-size PDF
                // page. Its job option is normalized below to prevent the
                // spooler from applying a second scaling pass.
                continue;
            } else if (key=="job-sheets") {
                sheets=value;
            } else if (key=="page-ranges") {
                if (value!="1" && value!="1-1" && value!="all")
                    return std::unexpected("CUPS page ranges are not supported");
            } else if (key=="page-set") {
                if (value!="all" && value!="odd") return std::unexpected("CUPS page set excludes this page");
            } else if (key=="fit-to-page" || key=="fitplot" || key=="booklet") {
                if (!disabled(value)) return std::unexpected("CUPS page transformation is not supported");
                continue;
            } else if (key=="media-col" || key=="scaling" || key=="page-border" || key=="booklet-signature" ||
                       key=="page-left" || key=="page-right" || key=="page-top" || key=="page-bottom" ||
                       key=="media-left-margin" || key=="media-right-margin" || key=="media-top-margin" ||
                       key=="media-bottom-margin") {
                return std::unexpected("CUPS page transformation is not supported");
            }
            options.push_back(option);
        }
        if (orientation && alias_orientation && *orientation!=*alias_orientation)
            return std::unexpected("Conflicting CUPS orientation settings");
        if (sides && ppd_sides && *sides!=*ppd_sides)
            return std::unexpected("Conflicting CUPS duplex settings");
        const int chosen_orientation=orientation.value_or(alias_orientation.value_or(
            request.defaults.orientation_requested.value_or(request.fallback_orientation)));
        if (chosen_orientation<3 || chosen_orientation>7)
            return std::unexpected("Unsupported CUPS orientation default");
        const int applied_orientation=chosen_orientation==7 ? request.fallback_orientation : chosen_orientation;
        const auto chosen_sides=sides.value_or(ppd_sides.value_or(
            request.defaults.sides.value_or(std::string(request.fallback_sides))));
        if (!valid_sides(chosen_sides)) return std::unexpected("Unsupported CUPS sides default");
        if (!number && request.defaults.number_up && *request.defaults.number_up!=1)
            return std::unexpected("CUPS page imposition is not supported");
        const auto chosen_scaling=scaling.value_or(request.defaults.print_scaling.value_or("auto"));
        if (chosen_scaling!="auto" && chosen_scaling!="none")
            return std::unexpected("CUPS scaling cannot be preserved by this page plan");
        if (sheets) {
            if (*sheets!="none" && *sheets!="none,none")
                return std::unexpected("CUPS banner sheets are not supported");
        } else {
            for (const auto& value:request.defaults.job_sheets)
                if (ascii_lower(value)!="none") return std::unexpected("CUPS banner sheets are not supported");
        }
        const CupsMediaSnapshot* media=&request.media;
        if (chosen_sides!="one-sided") {
            media=request.duplex_media;
            if (!media || !valid_media(*media) || media->width!=request.media.width || media->length!=request.media.length)
                return std::unexpected("Exact duplex media geometry is required");
        }
        const double w=media->width/100.0,h=media->length/100.0;
        const double l=media->left/100.0,t=media->top/100.0,r=media->right/100.0,b=media->bottom/100.0;
        CupsPagePolicy result;
        if (applied_orientation==3) {
            result.paper={w,h};result.margins={l,t,r,b};result.orientation=ii::print::Orientation::portrait;
        } else if (applied_orientation==4) {
            result.paper={h,w};result.margins={b,l,t,r};result.orientation=ii::print::Orientation::landscape;
        } else if (applied_orientation==5) {
            result.paper={h,w};result.margins={t,r,b,l};result.orientation=ii::print::Orientation::landscape;
        } else {
            result.paper={w,h};result.margins={r,b,l,t};result.orientation=ii::print::Orientation::portrait;
        }
        // Freeze the resolved defaults into this job so later printer changes
        // cannot silently invalidate the geometry used to construct the PDF.
        if (!names.contains("media") && !names.contains("pagesize")) options.push_back({"media",media->name});
        if (!orientation && !alias_orientation)
            options.push_back({"orientation-requested",std::to_string(chosen_orientation)});
        if (!sides && !ppd_sides) options.push_back({"sides",chosen_sides});
        if (!number) options.push_back({"number-up","1"});
        if (!sheets) options.push_back({"job-sheets","none"});
        if (options.size()>255) return std::unexpected("Too many CUPS job options");
        options.push_back({"print-scaling","none"});result.options=std::move(options);
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to plan CUPS output");
    }
}
} // namespace congregation::native
