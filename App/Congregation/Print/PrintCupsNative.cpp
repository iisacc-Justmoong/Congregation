#include "PrintCupsNative.h"
#include <cups/cups.h>
#include <algorithm>
#include <cstring>

namespace congregation::native {
CupsSubmissionResult submit_cups_pdf(const CupsSubmitRequest& request) noexcept {
    using Status = CupsSubmissionStatus;
    constexpr std::size_t chunk_size = 64 * 1024;
    const auto prepared = prepare_cups_submission(request);
    if (!prepared) return {Status::invalid,0,prepared.error()};
    const auto stopped=[&request] { return request.stop_requested && request.stop_requested->load(std::memory_order_relaxed); };
    if (stopped()) return {Status::rejected,0,"Printing was cancelled before submission"};
    auto* connection=static_cast<http_t*>(request.connection);
    auto* destination=static_cast<cups_dest_t*>(request.destination);
    auto* information=static_cast<cups_dinfo_t*>(request.information);
    // Capability information is a borrowed snapshot. Missing or malformed
    // attributes are unknown rather than an invented PDF capability.
    auto* attribute=cupsFindDestSupported(connection,destination,information,"document-format");
    if (!attribute || ippGetValueTag(attribute)!=IPP_TAG_MIMETYPE || ippGetCount(attribute)<=0)
        return {Status::uncertain,0,"Cannot determine PDF support"};
    bool supported=false;
    for (int index=0;index<ippGetCount(attribute);++index) {
        const auto* value=ippGetString(attribute,index,nullptr);
        if (value && std::strcmp(value,CUPS_FORMAT_PDF)==0) { supported=true; break; }
    }
    if (!supported) return {Status::rejected,0,"Printer does not accept PDF"};

    // CUPS owns the temporary option array until freed. A failure before job
    // creation cannot change the caller's document or printer configuration.
    cups_option_t* options=nullptr;
    int count=0;
    for (const auto& option : *prepared) {
        const int next=cupsAddOption(option.name.c_str(),option.value.c_str(),count,&options);
        if (next!=count+1) {
            cupsFreeOptions(count,options);
            return {Status::invalid,0,"Cannot prepare CUPS options"};
        }
        count=next;
    }
    if (stopped()) {
        cupsFreeOptions(count,options);
        return {Status::rejected,0,"Printing was cancelled before submission"};
    }
    int id=0;
    const auto created=cupsCreateDestJob(connection,destination,information,&id,request.title.c_str(),count,options);
    cupsFreeOptions(count,options);
    // A substituted option cannot prove one-copy settings were preserved;
    // a failed transport may have created a server job, so do not retry it.
    if (created!=IPP_STATUS_OK || id<=0)
        return {Status::uncertain,std::max(id,0),"Job creation outcome is uncertain"};
    if (stopped()) return {Status::uncertain,id,"Printing stopped after job creation"};
    if (cupsStartDestDocument(connection,destination,information,id,request.title.c_str(),
                              CUPS_FORMAT_PDF,0,nullptr,1)!=HTTP_STATUS_CONTINUE)
        return {Status::uncertain,id,"Document start outcome is uncertain"};
    for (std::size_t offset=0;offset<request.pdf.size();) {
        if (stopped()) return {Status::uncertain,id,"Printing stopped during document transfer"};
        const auto length=std::min(chunk_size,request.pdf.size()-offset);
        if (cupsWriteRequestData(connection,reinterpret_cast<const char*>(request.pdf.data()+offset),length)!=HTTP_STATUS_CONTINUE)
            return {Status::uncertain,id,"Document transfer outcome is uncertain"};
        offset+=length;
    }
    if (stopped()) return {Status::uncertain,id,"Printing stopped before document completion"};
    if (cupsFinishDestDocument(connection,destination,information)!=IPP_STATUS_OK)
        return {Status::uncertain,id,"Document completion outcome is uncertain"};
    return {Status::accepted,id,"Printer accepted one document"};
}
} // namespace congregation::native
