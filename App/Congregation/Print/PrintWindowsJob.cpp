#include "PrintWindowsJob.h"
#include <exception>
#include <new>

namespace congregation::native {
WindowsSubmissionResult execute_windows_one_copy(const WindowsOneCopyRequest& request) {
    using Status=WindowsSubmissionStatus;
    if (!request.authorize_submission || !request.device_layout_verified || !request.one_copy_confirmed ||
        !request.device || !request.maximum_pixels || !request.maximum_raster_bytes ||
        request.region.extent!=request.page.extent ||
        request.document.pixelAspectRatio!=request.page.pixel_aspect)
        return {Status::invalid,0,false,"An authorized matching device and page plan are required"};
    const auto stopped=[&request] { return request.stop_requested && request.stop_requested->load(std::memory_order_relaxed); };
    if (stopped()) return {Status::invalid,0,false,"Printing was cancelled before submission"};
    try {
        const auto ticket=plan_print_page(request.page);
        if (!ticket) return {Status::invalid,0,false,ticket.error()};
        const auto frame=prepare_print_frame({request.document,request.frame,request.region,*ticket,
            request.opaque_matte_argb,request.maximum_pixels,PrintColorPolicy::printer_managed_srgb});
        if (!frame) return {Status::invalid,0,false,"Cannot prepare the print frame"};
        if (stopped()) return {Status::invalid,0,false,"Printing was cancelled before submission"};
        const auto raster=prepare_windows_print_raster({*frame,request.metrics,request.maximum_raster_bytes});
        if (!raster) return {Status::invalid,0,false,"Cannot prepare the printer raster"};
        if (stopped()) return {Status::invalid,0,false,"Printing was cancelled before submission"};
        const WindowsSubmitRequest submission{request.device,request.title,*raster,request.metrics,request.one_copy_confirmed,
                                              request.stop_requested};
        if (!valid_windows_submission(submission)) return {Status::invalid,0,false,"Invalid printer submission"};
        // This adapter call is the only device effect. Its result owns no
        // allocation, so an uncertain job ID cannot be lost after submission.
        return submit_windows_raster(submission);
    } catch (const std::bad_alloc&) {
        return {Status::invalid,0,false,"Insufficient memory to prepare the Windows print job"};
    } catch (const std::exception&) {
        return {Status::invalid,0,false,"Cannot prepare the Windows print job"};
    }
}
} // namespace congregation::native
