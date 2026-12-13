#include "PrintCupsDeviceJob.h"
#include "PrintCupsDefaults.h"
#include "PrintCupsPagePolicy.h"
#include "PrintCupsPrinter.h"
#include <exception>
#include <new>

namespace congregation::native {
CupsOneCopyResult execute_cups_device_one_copy(const CupsDeviceOneCopyRequest& request) {
    using Status=CupsSubmissionStatus;
    if (!request.allow_device_access || !request.authorize_submission || !request.maximum_pixels ||
        !request.maximum_pdf_bytes || request.region.extent.width<=0 || request.region.extent.height<=0)
        return {Status::invalid,0,"An authorized bounded CUPS request is required"};
    const auto stopped=[&request] { return request.stop_requested && request.stop_requested->load(std::memory_order_relaxed); };
    if (stopped()) return {Status::rejected,0,"Printing was cancelled before submission"};
    try {
        auto server=connect_cups_server(request.server);
        if (!server) return {Status::invalid,0,server.error()};
        if (stopped()) return {Status::rejected,0,"Printing was cancelled before submission"};
        auto printer=open_cups_printer({server->connection(),request.printer_name,request.printer_instance,
                                        request.use_default_printer,request.server.timeout_ms});
        if (!printer) return {Status::invalid,0,printer.error()};
        if (stopped()) return {Status::rejected,0,"Printing was cancelled before submission"};
        const auto defaults=read_cups_job_defaults({printer->connection(),printer->destination(),printer->information(),true});
        if (!defaults) return {Status::invalid,0,defaults.error()};
        // The optional duplex lookup is a read against the same destination.
        // A one-sided job can proceed without it; duplex requires exact media.
        const auto duplex=query_cups_duplex_media({printer->connection(),printer->destination(),
                                                    printer->information(),printer->media(),true});
        const auto policy=plan_cups_page_policy({printer->media(),duplex ? &*duplex : nullptr,*defaults,
            printer->options(),request.fallback_orientation,request.fallback_sides});
        if (!policy) return {Status::invalid,0,policy.error()};
        if (stopped()) return {Status::rejected,0,"Printing was cancelled before submission"};
        const PrintPagePlanRequest page{request.region.extent,request.document.pixelAspectRatio,policy->paper,
            policy->margins,policy->orientation,request.scaling,request.percent,request.physical_image_mm};
        const CupsOneCopyRequest job{request.document,request.frame,request.region,page,request.opaque_matte_argb,
            request.maximum_pixels,request.maximum_pdf_bytes,&request.profile,printer->connection(),printer->destination(),
            printer->information(),policy->options,request.title,true,true,request.stop_requested};
        // The inner adapter reports acceptance or uncertainty without retry.
        // All handles remain owned here until after its returned value exists.
        return execute_cups_one_copy(job);
    } catch (const std::bad_alloc&) {
        return {Status::invalid,0,"Insufficient memory to prepare the CUPS device job"};
    } catch (const std::exception&) {
        return {Status::invalid,0,"Cannot prepare the CUPS device job"};
    }
}
} // namespace congregation::native
