#include <Print/PrintInvocation.h>
#include <Print/PrintCupsDeviceJob.h>
#include <Print/PrintProfile.h>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
int queries=0,submissions=0;
bool uncertain=false;
void check(bool condition,const char* text) { if (!condition) throw std::runtime_error(text); }
}
namespace congregation::native {
std::expected<CupsServerSettings,std::string_view> cups_server_defaults(const CupsServerDefaultsRequest& request) {
    check(request.allow_system_query && request.timeout_ms==10000,"Server query lacks authority or timeout");
    ++queries;return CupsServerSettings{"fake-server",631,CupsServerEncryption::required,request.timeout_ms};
}
CupsOneCopyResult execute_cups_device_one_copy(const CupsDeviceOneCopyRequest& request) {
    ++submissions;
    check(request.allow_device_access && request.authorize_submission,"Device lacks explicit authorization");
    check(request.printer_name=="chosen" && !request.use_default_printer && request.title=="Artwork",
          "Printer or title did not survive orchestration");
    check(request.server.host=="fake-server" && request.region.extent==CanvasExtent{4,2} &&
          request.profile.sha256()=="224ca87021706fbf04a06c748f8e050c6966a0bb62f04d8bd27efc1912392c2d" &&
          !request.profile.bytes().empty(),
          "Document, profile or server did not survive orchestration");
    return {uncertain ? CupsSubmissionStatus::uncertain : CupsSubmissionStatus::accepted,42,
            uncertain ? "Submission outcome is unknown" : "Accepted by spooler"};
}
}
int main(int argc,char** argv) try {
    check(argc==3,"Expected explicit defaults and profile fixtures");
    auto read=[](const char* path) { std::ifstream in(path,std::ios::binary);return std::string(std::istreambuf_iterator<char>(in),{}); };
    const auto defaults=parse_print_defaults(read(argv[1]));check(bool(defaults),"Cannot load print defaults");
    const auto profile=read(argv[2]);
    const auto bytes=std::span(reinterpret_cast<const std::uint8_t*>(profile.data()),profile.size());
    Document document;document.extent={4,2};
    DesktopPrintRequest request{document,0,{{0,0},{4,2}},*defaults,bytes,"chosen","Artwork",true,true};
    { auto denied=request;denied.authorize_submission=false;check(execute_desktop_print(denied).status==DesktopPrintStatus::invalid,"Unauthorized print was accepted"); }
    { auto denied=request;denied.allow_system_defaults=false;check(execute_desktop_print(denied).status==DesktopPrintStatus::invalid,"Unauthorized server query was accepted"); }
    { auto bad=request;bad.frame=1;check(execute_desktop_print(bad).status==DesktopPrintStatus::invalid,"Invalid frame was accepted"); }
    { auto bad=request;bad.profile_bytes=bytes.first(12);check(execute_desktop_print(bad).status==DesktopPrintStatus::invalid,"Untrusted profile was accepted"); }
    std::atomic_bool stop=true;
    { auto cancelled=request;cancelled.stop_requested=&stop;check(execute_desktop_print(cancelled).status==DesktopPrintStatus::rejected,"Pre-submission cancellation was lost"); }
    check(queries==0 && submissions==0,"Rejected input reached a printer");
    auto accepted=execute_desktop_print(request);
    check(accepted.status==DesktopPrintStatus::accepted && accepted.job_id==42 && queries==1 && submissions==1,
          "One-copy request was not submitted exactly once");
    uncertain=true;auto result=execute_desktop_print(request);
    check(result.status==DesktopPrintStatus::uncertain && result.job_id==42 && queries==2 && submissions==2,
          "Uncertain result lost its job identity or retried");
    std::cout << "PRINT_INVOCATION_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
