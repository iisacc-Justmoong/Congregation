#include "PrintCupsPrinter.h"
#include <cups/cups.h>
#include <cups/pwg.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <new>
#include <utility>

namespace congregation::native {
namespace {
// CUPS owns the original NUL-terminated text. Bounds prevent excessive
// copied metadata; this helper never retains the original pointer.
std::expected<std::string,std::string_view> text(const char* value,std::size_t maximum,bool required) {
    if (!value) return required ? std::expected<std::string,std::string_view>(std::unexpected("Missing CUPS text"))
                                : std::expected<std::string,std::string_view>(std::string{});
    const auto length=::strnlen(value,maximum+1);
    if (length>maximum || (required && !length)) return std::unexpected("Invalid CUPS text");
    return std::string(value,length);
}
// CUPS mixes destination descriptions with saved job options. Discard only
// documented read-only attributes, retaining real settings such as
// printer-resolution. The comparison is ASCII-only and owns no state.
bool destination_metadata(std::string_view name) noexcept {
    const auto lower=[](char c) { return c>='A' && c<='Z' ? char(c-'A'+'a') : c; };
    const auto matches=[&](std::string_view value) {
        return name.size()==value.size() && std::equal(name.begin(),name.end(),value.begin(),
            [&](char a,char b) { return lower(a)==b; });
    };
    const auto starts=[&](std::string_view value) {
        return name.size()>=value.size() && std::equal(value.begin(),value.end(),name.begin(),
            [&](char a,char b) { return a==lower(b); });
    };
    constexpr std::array names{"auth-info-required","device-uri","printer-info","printer-location",
        "printer-is-accepting-jobs","printer-is-shared","printer-make-and-model","printer-state",
        "printer-type","printer-uri-supported","printer-uuid","printer-commands"};
    return starts("marker-") || starts("printer-state-") ||
           std::any_of(names.begin(),names.end(),matches);
}
}
CupsPrinterDevice::CupsPrinterDevice(CupsPrinterDevice&& other) noexcept
    : destination_(std::exchange(other.destination_,nullptr)),connection_(std::exchange(other.connection_,nullptr)),
      information_(std::exchange(other.information_,nullptr)),name_(std::move(other.name_)),
      instance_(std::move(other.instance_)),options_(std::move(other.options_)),media_(std::move(other.media_)) {}
CupsPrinterDevice::~CupsPrinterDevice() {
    if (information_) cupsFreeDestInfo(static_cast<cups_dinfo_t*>(information_));
    if (connection_) httpClose(static_cast<http_t*>(connection_));
    if (destination_) cupsFreeDests(1,static_cast<cups_dest_t*>(destination_));
}
std::expected<CupsPrinterDevice,std::string_view> open_cups_printer(const CupsOpenRequest& request) {
    if (!request.server || request.timeout_ms<=0 || request.timeout_ms>120000 ||
        request.name.size()>1024 || request.instance.size()>1024 || request.name.find('\0')!=std::string::npos ||
        request.instance.find('\0')!=std::string::npos ||
        (request.use_default && (!request.name.empty() || !request.instance.empty())) ||
        (!request.use_default && request.name.empty()))
        return std::unexpected("Invalid CUPS destination request");
    try {
        CupsPrinterDevice result;
        auto* destination=cupsGetNamedDest(static_cast<http_t*>(request.server),
            request.use_default ? nullptr : request.name.c_str(),request.instance.empty() ? nullptr : request.instance.c_str());
        if (!destination) return std::unexpected("The selected CUPS destination is unavailable");
        result.destination_=destination;
        const auto name=text(destination->name,1024,true),instance=text(destination->instance,1024,false);
        if (!name || !instance || destination->num_options<0 || destination->num_options>256 ||
            (destination->num_options && !destination->options))
            return std::unexpected("Invalid CUPS destination metadata");
        result.name_=*name;result.instance_=*instance;
        result.options_.reserve(static_cast<std::size_t>(destination->num_options));
        for (int index=0;index<destination->num_options;++index) {
            const auto key=text(destination->options[index].name,128,true);
            if (!key) return std::unexpected("Invalid CUPS printer setting");
            if (destination_metadata(*key)) continue;
            const auto value=text(destination->options[index].value,4096,true);
            if (!value) return std::unexpected("Invalid CUPS printer setting");
            result.options_.push_back({*key,*value});
        }
        std::array<char,2048> resource{};
        auto* connection=cupsConnectDest(destination,CUPS_DEST_FLAGS_NONE,request.timeout_ms,nullptr,
                                         resource.data(),resource.size(),nullptr,nullptr);
        if (!connection) return std::unexpected("Cannot connect to the selected CUPS destination");
        result.connection_=connection;
        // Bound subsequent capability and document IO independently of the
        // initial destination connection timeout; no callback is retained.
        httpSetTimeout(connection,request.timeout_ms/1000.0,nullptr,nullptr);
        auto* information=cupsCopyDestInfo(connection,destination);
        if (!information) return std::unexpected("Cannot read CUPS destination capabilities");
        result.information_=information;
        // Collection-valued media needs a dedicated parser; failing here avoids
        // accidentally printing on a different paper than the saved choice.
        if (cupsGetOption("media-col",destination->num_options,destination->options))
            return std::unexpected("CUPS media collection settings are not supported yet");
        const auto* selected=cupsGetOption("media",destination->num_options,destination->options);
        const auto* legacy=cupsGetOption("PageSize",destination->num_options,destination->options);
        const pwg_media_t* mapped=nullptr;
        if (legacy && *legacy) {
            mapped=pwgMediaForPPD(legacy);
            if (!mapped || !mapped->pwg || !*mapped->pwg)
                return std::unexpected("Cannot resolve the saved CUPS page size");
        }
        cups_size_t media{};
        const auto* primary=selected && *selected ? selected : mapped ? mapped->pwg : nullptr;
        const int found=primary
            ? cupsGetDestMediaByName(connection,destination,information,primary,CUPS_MEDIA_FLAGS_EXACT,&media)
            : cupsGetDestMediaDefault(connection,destination,information,CUPS_MEDIA_FLAGS_DEFAULT,&media);
        if (found && selected && *selected && mapped) {
            cups_size_t other{};
            if (!cupsGetDestMediaByName(connection,destination,information,mapped->pwg,CUPS_MEDIA_FLAGS_EXACT,&other) ||
                media.width!=other.width || media.length!=other.length || media.left!=other.left ||
                media.right!=other.right || media.top!=other.top || media.bottom!=other.bottom)
                return std::unexpected("Saved CUPS media and page size settings disagree");
        }
        const auto end=std::find(std::begin(media.media),std::end(media.media),'\0');
        if (!found || end==std::begin(media.media) || end==std::end(media.media) || media.width<=0 || media.length<=0 ||
            media.left<0 || media.top<0 || media.right<0 || media.bottom<0 ||
            std::int64_t(media.left)+media.right>=media.width || std::int64_t(media.top)+media.bottom>=media.length)
            return std::unexpected("CUPS media geometry is invalid or unavailable");
        result.media_={std::string(std::begin(media.media),end),media.width,media.length,
                       media.left,media.top,media.right,media.bottom};
        return result;
    } catch (const std::bad_alloc&) { return std::unexpected("Insufficient memory to inspect the CUPS printer"); }
}
std::expected<CupsMediaSnapshot,std::string_view> query_cups_duplex_media(const CupsDuplexMediaRequest& request) {
    const auto& current=request.current;
    if (!request.allow_read || !request.connection || !request.destination || !request.information ||
        current.name.empty() || current.name.size()>1023 || current.name.find('\0')!=std::string::npos ||
        current.width<=0 || current.length<=0)
        return std::unexpected("An authorized CUPS media request is required");
    cups_size_t media{};
    const int found=cupsGetDestMediaByName(static_cast<http_t*>(request.connection),
        static_cast<cups_dest_t*>(request.destination),static_cast<cups_dinfo_t*>(request.information),
        current.name.c_str(),CUPS_MEDIA_FLAGS_EXACT|CUPS_MEDIA_FLAGS_DUPLEX,&media);
    const auto end=std::find(std::begin(media.media),std::end(media.media),'\0');
    if (!found || end==std::begin(media.media) || end==std::end(media.media) ||
        media.width!=current.width || media.length!=current.length || media.left<0 || media.top<0 ||
        media.right<0 || media.bottom<0 || std::int64_t(media.left)+media.right>=media.width ||
        std::int64_t(media.top)+media.bottom>=media.length)
        return std::unexpected("The selected paper has no valid exact duplex geometry");
    try {
        return CupsMediaSnapshot{std::string(std::begin(media.media),end),media.width,media.length,
                                 media.left,media.top,media.right,media.bottom};
    } catch (const std::bad_alloc&) {
        return std::unexpected("Insufficient memory to inspect duplex media");
    }
}
} // namespace congregation::native
