#include "PrintCupsJob.h"
#include "PrintPdf.h"
#include <exception>
#include <new>

namespace congregation::native {
CupsOneCopyResult execute_cups_one_copy(const CupsOneCopyRequest& request) {
    using Status=CupsSubmissionStatus;
    if (!request.authorize_submission || !request.device_layout_verified || !request.connection ||
        !request.destination || !request.information || !request.verified_srgb_profile ||
        !request.maximum_pixels || !request.maximum_pdf_bytes ||
        request.region.extent!=request.page.extent ||
        request.document.pixelAspectRatio!=request.page.pixel_aspect)
        return {Status::invalid,0,"An authorized matching device and page plan are required"};
    const auto stopped=[&request] { return request.stop_requested && request.stop_requested->load(std::memory_order_relaxed); };
    if (stopped()) return {Status::rejected,0,"Printing was cancelled before submission"};
    try {
        const auto ticket=plan_print_page(request.page);
        if (!ticket) return {Status::invalid,0,ticket.error()};
        const auto frame=prepare_print_frame({request.document,request.frame,request.region,*ticket,
            request.opaque_matte_argb,request.maximum_pixels,PrintColorPolicy::printer_managed_srgb});
        if (!frame) return {Status::invalid,0,"Cannot prepare the print frame"};
        if (stopped()) return {Status::rejected,0,"Printing was cancelled before submission"};
        const auto pdf=encode_print_pdf({*frame,request.verified_srgb_profile->bytes(),request.maximum_pdf_bytes});
        if (!pdf) return {Status::invalid,0,"Cannot encode the color-managed print PDF"};
        if (stopped()) return {Status::rejected,0,"Printing was cancelled before submission"};
        const CupsSubmitRequest submission{request.connection,request.destination,request.information,
            request.title,*pdf,request.options,request.maximum_pdf_bytes,request.stop_requested};
        const auto checked=prepare_cups_submission(submission);
        if (!checked) return {Status::invalid,0,checked.error()};
        // Only this external orchestration boundary can cause device effects.
        // The adapter receives one immutable PDF and never retries a job.
        const auto outcome=submit_cups_pdf(submission);
        return {outcome.status,outcome.job_id,outcome.message};
    } catch (const std::bad_alloc&) {
        return {Status::invalid,0,"Insufficient memory to prepare the CUPS print job"};
    } catch (const std::exception&) {
        return {Status::invalid,0,"Cannot prepare the CUPS print job"};
    }
}
} // namespace congregation::native
