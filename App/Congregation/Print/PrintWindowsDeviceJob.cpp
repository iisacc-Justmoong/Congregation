#include "PrintWindowsDeviceJob.h"
#include "PrintWindowsCleanup.h"
#include <exception>
#include <new>

namespace congregation::native {
WindowsDeviceOneCopyResult execute_windows_device_one_copy(const WindowsDeviceOneCopyRequest& request) {
    using Status=WindowsSubmissionStatus;
    if (!request.allow_device_access || !request.authorize_submission || !request.maximum_pixels ||
        !request.maximum_raster_bytes || request.region.extent.width<=0 || request.region.extent.height<=0)
        return {Status::invalid,0,false,false,"An authorized bounded Windows print request is required"};
    const auto stopped=[&request] { return request.stop_requested && request.stop_requested->load(std::memory_order_relaxed); };
    if (stopped()) return {Status::invalid,0,false,false,"Printing was cancelled before submission"};
    try {
        auto printer=open_windows_printer(request.printer_name);
        if (!printer) return {Status::invalid,0,false,false,printer.error()};
        if (stopped()) return {Status::invalid,0,false,false,"Printing was cancelled before submission"};
        const auto paper=printer->paper();
        const auto orientation=paper.width<=paper.height ? ii::print::Orientation::portrait : ii::print::Orientation::landscape;
        const PrintPagePlanRequest page{request.region.extent,request.document.pixelAspectRatio,paper,printer->margins(),
            orientation,request.scaling,request.percent,request.physical_image_mm};
        const WindowsOneCopyRequest job{request.document,request.frame,request.region,page,request.opaque_matte_argb,
            request.maximum_pixels,request.maximum_raster_bytes,printer->device(),printer->metrics(),request.title,
            printer->one_copy_confirmed(),true,true,request.stop_requested};
        const auto outcome=execute_windows_one_copy(job);
        if (outcome.device_needs_cleanup) {
            // Do not classify an abort as proof that no page was printed.
            const auto cleanup=cleanup_windows_print({printer->device(),true});
            return {outcome.status,outcome.job_id,cleanup.attempted,cleanup.succeeded,outcome.message};
        }
        return {outcome.status,outcome.job_id,false,false,outcome.message};
    } catch (const std::bad_alloc&) {
        return {Status::invalid,0,false,false,"Insufficient memory to prepare the Windows device job"};
    } catch (const std::exception&) {
        return {Status::invalid,0,false,false,"Cannot prepare the Windows device job"};
    }
}
} // namespace congregation::native
