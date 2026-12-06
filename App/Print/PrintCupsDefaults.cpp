#include "PrintCupsDefaults.h"
#include <cups/cups.h>
#include <cstring>
#include <new>
#include <utility>

namespace congregation::native {
namespace {
// The CUPS information object owns each returned attribute. Helpers copy the
// values immediately, reject malformed tags and retain no borrowed pointer.
std::expected<std::optional<int>,std::string_view> integer_default(
    http_t* connection,cups_dest_t* destination,cups_dinfo_t* information,const char* name,ipp_tag_t tag) {
    auto* attribute=cupsFindDestDefault(connection,destination,information,name);
    if (!attribute || ippGetValueTag(attribute)==IPP_TAG_NOVALUE) return std::optional<int>{};
    if (ippGetValueTag(attribute)!=tag || ippGetCount(attribute)!=1)
        return std::unexpected("Malformed CUPS numeric default");
    return std::optional<int>{ippGetInteger(attribute,0)};
}
std::expected<std::optional<std::string>,std::string_view> keyword_default(
    http_t* connection,cups_dest_t* destination,cups_dinfo_t* information,const char* name) {
    auto* attribute=cupsFindDestDefault(connection,destination,information,name);
    if (!attribute || ippGetValueTag(attribute)==IPP_TAG_NOVALUE) return std::optional<std::string>{};
    if (ippGetValueTag(attribute)!=IPP_TAG_KEYWORD || ippGetCount(attribute)!=1)
        return std::unexpected("Malformed CUPS keyword default");
    const auto* value=ippGetString(attribute,0,nullptr);
    if (!value) return std::unexpected("Missing CUPS keyword default");
    const auto length=::strnlen(value,129);
    if (!length || length>128) return std::unexpected("Invalid CUPS keyword default");
    return std::optional<std::string>{std::string(value,length)};
}
}
std::expected<CupsJobDefaults,std::string_view>
read_cups_job_defaults(const CupsJobDefaultsRequest& request) {
    if (!request.allow_read || !request.connection || !request.destination || !request.information)
        return std::unexpected("An authorized CUPS destination is required");
    auto* connection=static_cast<http_t*>(request.connection);
    auto* destination=static_cast<cups_dest_t*>(request.destination);
    auto* information=static_cast<cups_dinfo_t*>(request.information);
    try {
        auto orientation=integer_default(connection,destination,information,"orientation-requested",IPP_TAG_ENUM);
        auto number=integer_default(connection,destination,information,"number-up",IPP_TAG_INTEGER);
        auto sides=keyword_default(connection,destination,information,"sides");
        auto scaling=keyword_default(connection,destination,information,"print-scaling");
        if (!orientation || !number || !sides || !scaling)
            return std::unexpected("Cannot read valid CUPS job defaults");
        if ((*orientation && (**orientation<3 || **orientation>7)) ||
            (*number && (**number<1 || **number>256)))
            return std::unexpected("Unsupported CUPS numeric default");
        if (*sides && **sides!="one-sided" && **sides!="two-sided-long-edge" && **sides!="two-sided-short-edge")
            return std::unexpected("Unsupported CUPS sides default");
        if (*scaling && **scaling!="auto" && **scaling!="auto-fit" && **scaling!="fill" &&
            **scaling!="fit" && **scaling!="none")
            return std::unexpected("Unsupported CUPS scaling default");
        CupsJobDefaults result;
        result.orientation_requested=*orientation;result.number_up=*number;
        result.sides=std::move(*sides);result.print_scaling=std::move(*scaling);
        auto* sheets=cupsFindDestDefault(connection,destination,information,"job-sheets");
        if (sheets && ippGetValueTag(sheets)!=IPP_TAG_NOVALUE) {
            const auto tag=ippGetValueTag(sheets);
            const int count=ippGetCount(sheets);
            if ((tag!=IPP_TAG_NAME && tag!=IPP_TAG_KEYWORD) || count<1 || count>2)
                return std::unexpected("Malformed CUPS job-sheets default");
            for (int index=0;index<count;++index) {
                const auto* value=ippGetString(sheets,index,nullptr);
                if (!value) return std::unexpected("Missing CUPS job-sheets default");
                const auto length=::strnlen(value,129);
                if (!length || length>128) return std::unexpected("Invalid CUPS job-sheets default");
                result.job_sheets.emplace_back(value,length);
            }
        }
        return result;
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to read CUPS job defaults");
    }
}
} // namespace congregation::native
