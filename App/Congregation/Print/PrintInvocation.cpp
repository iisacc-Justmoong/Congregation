#include "PrintInvocation.h"
#if defined(_WIN32)
#include "PrintWindowsDeviceJob.h"
#include <windows.h>
#else
#include "PrintCupsDeviceJob.h"
#include "PrintProfile.h"
#endif
#include <exception>
#include <limits>

namespace congregation::native {
namespace {
#if defined(_WIN32)
// Convert caller-owned UTF-8 without replacement characters; a malformed
// printer identity must never silently select a different device.
std::expected<std::wstring,std::string_view> wide_utf8(std::string_view value) {
    if (value.size()>std::size_t(std::numeric_limits<int>::max())) return std::unexpected("Print text is too long");
    if (value.empty()) return std::wstring{};
    const int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),nullptr,0);
    if (!count) return std::unexpected("Print text is not valid UTF-8");
    std::wstring result(std::size_t(count),L'\0');
    if (MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),result.data(),count)!=count)
        return std::unexpected("Cannot convert print text");
    return result;
}
#endif
}
DesktopPrintResult execute_desktop_print(const DesktopPrintRequest& request) {
    using namespace iiSharedCanvas;
    using Status=DesktopPrintStatus;
    if (!request.allow_system_defaults || !request.authorize_submission || request.title.empty() ||
        request.title.size()>1024 || request.title.find('\0')!=std::string::npos ||
        request.printer_name.size()>1024 || request.printer_name.find('\0')!=std::string::npos ||
        request.document.canvasMode!=CanvasMode::Finite || request.frame>=request.document.timeline.frameCount ||
        request.region.extent.width<=0 || request.region.extent.height<=0 || !request.defaults.maximum_pixels)
        return {Status::invalid,0,"Invalid or unauthorized print request"};
    const auto canvas=canvasRegion(request.document);
    const auto right=std::int64_t(request.region.origin.x)+request.region.extent.width;
    const auto bottom=std::int64_t(request.region.origin.y)+request.region.extent.height;
    if (request.region.origin.x<canvas.origin.x || request.region.origin.y<canvas.origin.y ||
        right>std::int64_t(canvas.origin.x)+canvas.extent.width ||
        bottom>std::int64_t(canvas.origin.y)+canvas.extent.height ||
        std::uint64_t(request.region.extent.width)*std::uint64_t(request.region.extent.height)>request.defaults.maximum_pixels)
        return {Status::invalid,0,"The print region is outside the canvas or exceeds its budget"};
    if (request.stop_requested && request.stop_requested->load(std::memory_order_relaxed))
        return {Status::rejected,0,"Printing was cancelled before submission"};
    try {
#if defined(_WIN32)
        auto name=request.printer_name.empty() ? default_windows_printer({true}) : wide_utf8(request.printer_name);
        if (!name) return {Status::invalid,0,name.error()};
        auto title=wide_utf8(request.title);
        if (!title) return {Status::invalid,0,title.error()};
        const WindowsDeviceOneCopyRequest job{request.document,request.frame,request.region,std::move(*name),
            std::move(*title),request.defaults.scaling,request.defaults.percent,std::nullopt,
            request.defaults.opaque_matte_argb,request.defaults.maximum_pixels,request.defaults.maximum_raster_bytes,
            true,true,request.stop_requested};
        const auto result=execute_windows_device_one_copy(job);
        return {result.status==WindowsSubmissionStatus::accepted ? Status::accepted :
                result.status==WindowsSubmissionStatus::uncertain ? Status::uncertain : Status::invalid,
                result.job_id,result.message};
#else
        const auto profile=verify_print_profile({request.profile_bytes,request.defaults.profile_name,
                                                  request.defaults.profile_sha256,4U*1024U*1024U});
        if (!profile) return {Status::invalid,0,profile.error()};
        const auto server=cups_server_defaults({request.defaults.timeout_ms,true});
        if (!server) return {Status::invalid,0,server.error()};
        const CupsDeviceOneCopyRequest job{request.document,request.frame,request.region,*profile,*server,
            request.printer_name,{},request.printer_name.empty(),request.title,request.defaults.scaling,
            request.defaults.percent,std::nullopt,request.defaults.opaque_matte_argb,request.defaults.maximum_pixels,
            request.defaults.maximum_pdf_bytes,request.defaults.fallback_orientation,request.defaults.fallback_sides,
            true,true,request.stop_requested};
        const auto result=execute_cups_device_one_copy(job);
        return {result.status==CupsSubmissionStatus::accepted ? Status::accepted :
                result.status==CupsSubmissionStatus::uncertain ? Status::uncertain :
                result.status==CupsSubmissionStatus::rejected ? Status::rejected : Status::invalid,
                result.job_id,result.message};
#endif
    } catch (const std::exception&) {
        return {Status::invalid,0,"Cannot prepare the print request"};
    }
}
} // namespace congregation::native
