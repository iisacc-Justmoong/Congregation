#include <Print/PrintCupsNative.h>
#include <cups/cups.h>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

// These link-time CUPS fakes operate on caller-owned data encoded in the
// borrowed connection. No system printer, spooler or persistent file is used.
struct Device {
    bool attribute = true, pdf_supported = true, one_copy = false;
    ipp_status_t create_result = IPP_STATUS_OK, finish_result = IPP_STATUS_OK;
    http_status_t start_result = HTTP_STATUS_CONTINUE, write_result = HTTP_STATUS_CONTINUE;
    int creates = 0, starts = 0, writes = 0, finishes = 0;
    std::atomic_bool* cancel_after_write = nullptr;
    std::vector<std::uint8_t> received;
};
static Device& device(http_t* connection) { return *reinterpret_cast<Device*>(connection); }
extern "C" {
ipp_attribute_t* cupsFindDestSupported(http_t* http, cups_dest_t*, cups_dinfo_t*, const char* option) {
    if (std::strcmp(option,"document-format") || !device(http).attribute) return nullptr;
    return reinterpret_cast<ipp_attribute_t*>(http);
}
ipp_tag_t ippGetValueTag(ipp_attribute_t*) { return IPP_TAG_MIMETYPE; }
int ippGetCount(ipp_attribute_t*) { return 1; }
const char* ippGetString(ipp_attribute_t* attribute, int, const char**) {
    return device(reinterpret_cast<http_t*>(attribute)).pdf_supported ? "application/pdf" : "image/jpeg";
}
int cupsAddOption(const char* name, const char* value, int count, cups_option_t** options) {
    auto* grown = static_cast<cups_option_t*>(std::realloc(*options, std::size_t(count+1)*sizeof(cups_option_t)));
    if (!grown) return count;
    *options=grown; grown[count].name=::strdup(name); grown[count].value=::strdup(value);
    if (!grown[count].name || !grown[count].value) std::abort();
    return count+1;
}
void cupsFreeOptions(int count, cups_option_t* options) {
    for (int i=0;i<count;++i) { std::free(options[i].name); std::free(options[i].value); }
    std::free(options);
}
ipp_status_t cupsCreateDestJob(http_t* http, cups_dest_t*, cups_dinfo_t*, int* id,
                               const char*, int count, cups_option_t* options) {
    auto& d=device(http); ++d.creates; *id=77;
    for (int i=0;i<count;++i)
        if (!std::strcmp(options[i].name,"copies") && !std::strcmp(options[i].value,"1")) d.one_copy=true;
    return d.create_result;
}
http_status_t cupsStartDestDocument(http_t* http, cups_dest_t*, cups_dinfo_t*, int,
                                    const char*, const char* format, int count, cups_option_t*, int last) {
    auto& d=device(http); ++d.starts;
    return !std::strcmp(format,"application/pdf") && count==0 && last==1 ? d.start_result : HTTP_STATUS_ERROR;
}
http_status_t cupsWriteRequestData(http_t* http, const char* bytes, size_t length) {
    auto& d=device(http); ++d.writes; d.received.insert(d.received.end(),bytes,bytes+length);
    if (d.cancel_after_write) d.cancel_after_write->store(true,std::memory_order_relaxed);
    return d.write_result;
}
ipp_status_t cupsFinishDestDocument(http_t* http, cups_dest_t*, cups_dinfo_t*) {
    auto& d=device(http); ++d.finishes; return d.finish_result;
}
}
namespace { void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); } }
int main() try {
    using namespace congregation::native;
    std::vector<std::uint8_t> pdf(150000,'x');std::copy_n("%PDF-1.4",8,pdf.begin());
    const std::vector<CupsOption> options{{"copies","9"},{"media","a4"}};
    int destination=1, info=2;
    const auto run = [&](Device& d) {
        return submit_cups_pdf({&d,&destination,&info,"One copy",pdf,options,pdf.size()});
    };
    Device ok;
    auto result=run(ok);
    check(result.status==CupsSubmissionStatus::accepted && result.job_id==77 && ok.one_copy &&
          ok.creates==1 && ok.starts==1 && ok.writes==3 && ok.finishes==1 && ok.received==pdf,
          "Native CUPS binding did not preserve the one-copy job");
    Device substituted; substituted.create_result=IPP_STATUS_OK_IGNORED_OR_SUBSTITUTED;
    result=run(substituted);
    check(result.status==CupsSubmissionStatus::uncertain && result.job_id==77 && substituted.starts==0,
          "Substituted printer settings were accepted or a document was sent");
    Device missing; missing.attribute=false; result=run(missing);
    check(result.status==CupsSubmissionStatus::uncertain && missing.creates==0,
          "Missing capabilities were interpreted as PDF support");
    Device unsupported; unsupported.pdf_supported=false; result=run(unsupported);
    check(result.status==CupsSubmissionStatus::rejected && unsupported.creates==0,
          "Unsupported PDF data reached the spooler");
    Device finish; finish.finish_result=IPP_STATUS_OK_IGNORED_OR_SUBSTITUTED; result=run(finish);
    check(result.status==CupsSubmissionStatus::uncertain && result.job_id==77 && finish.creates==1,
          "An ambiguous finish was reported as successful or retried");
    Device transfer; transfer.write_result=HTTP_STATUS_ERROR; result=run(transfer);
    check(result.status==CupsSubmissionStatus::uncertain && result.job_id==77 && transfer.creates==1 &&
          transfer.writes==1 && transfer.finishes==0, "A failed transfer was retried or finalized");
    std::atomic_bool stop{true};Device cancelled_before;
    CupsSubmitRequest cancelled_request{&cancelled_before,&destination,&info,"One copy",pdf,options,pdf.size(),&stop};
    result=submit_cups_pdf(cancelled_request);
    check(result.status==CupsSubmissionStatus::rejected && cancelled_before.creates==0,
          "A cancelled job was created");
    stop.store(false,std::memory_order_relaxed);Device interrupted;interrupted.cancel_after_write=&stop;
    cancelled_request.connection=&interrupted;result=submit_cups_pdf(cancelled_request);
    check(result.status==CupsSubmissionStatus::uncertain && result.job_id==77 && interrupted.creates==1 &&
          interrupted.writes==1 && interrupted.finishes==0,"Interrupted transfer was retried or lost its job identity");
    std::cout << "PRINT_CUPS_NATIVE_FAKE_OK\n";
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
