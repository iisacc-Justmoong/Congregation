#include <Print/PrintCupsDeviceJob.h>
#include <cups/cups.h>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <sys/socket.h>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
// This entire device is test-owned data. The CUPS symbols below never connect
// to a service and never retain pointers after the orchestration returns.
struct Attribute { ipp_tag_t tag;int count,number;const char* values[2]; };
struct Device {
    cups_dest_t destination{};cups_option_t saved[2]{};
    Attribute orientation{IPP_TAG_ENUM,1,3,{}},number{IPP_TAG_INTEGER,1,1,{}},
        sides{IPP_TAG_KEYWORD,1,0,{"one-sided",nullptr}},scaling{IPP_TAG_KEYWORD,1,0,{"auto",nullptr}},
        sheets{IPP_TAG_NAME,1,0,{"none",nullptr}},format{IPP_TAG_MIMETYPE,1,0,{"application/pdf",nullptr}};
    int connections=0,closes=0,timeouts=0,destinations=0,infos=0,creates=0,starts=0,writes=0,finishes=0;
    bool fail_connect=false,fail_start=false,no_duplex=false,copy=false,media=false,orientation_set=false,sides_set=false,
         number_set=false,scale_set=false,sheets_set=false;
    std::string orientation_value,sides_value;
    std::vector<std::uint8_t> pdf;
};
static Device& device(http_t* value) { return *reinterpret_cast<Device*>(value); }
static Device& device(cups_dest_t* value) { return *reinterpret_cast<Device*>(value); }
extern "C" {
http_t* httpConnect2(const char* host,int port,http_addrlist_t*,int family,http_encryption_t,int,int timeout,int*) {
    auto* d=reinterpret_cast<Device*>(std::strtoull(host,nullptr,10));++d->connections;
    return d->fail_connect || port!=631 || family!=AF_UNSPEC || timeout!=5000 ? nullptr : reinterpret_cast<http_t*>(d);
}
void httpClose(http_t* value) { ++device(value).closes; }
void httpSetTimeout(http_t* value,double seconds,http_timeout_cb_t callback,void* context) {
    if (seconds==5.0 && !callback && !context) ++device(value).timeouts;
}
cups_dest_t* cupsGetNamedDest(http_t* connection,const char*,const char*) {
    auto& d=device(connection);++d.destinations;return &d.destination;
}
void cupsFreeDests(int,cups_dest_t* value) { (void)value; }
http_t* cupsConnectDest(cups_dest_t* destination,unsigned,int,int*,char* resource,size_t size,cups_dest_cb_t,void*) {
    if (size) resource[0]='\0';return reinterpret_cast<http_t*>(&device(destination));
}
cups_dinfo_t* cupsCopyDestInfo(http_t* connection,cups_dest_t*) { ++device(connection).infos;return reinterpret_cast<cups_dinfo_t*>(connection); }
void cupsFreeDestInfo(cups_dinfo_t*) {}
const char* cupsGetOption(const char* name,int count,cups_option_t* options) {
    for (int i=0;i<count;++i) if (!std::strcmp(name,options[i].name)) return options[i].value;return nullptr;
}
int cupsGetDestMediaDefault(http_t*,cups_dest_t*,cups_dinfo_t*,unsigned,cups_size_t* media) {
    *media={};std::strcpy(media->media,"iso_a4_210x297mm");media->width=21000;media->length=29700;
    media->left=500;media->top=600;media->right=700;media->bottom=800;return 1;
}
int cupsGetDestMediaByName(http_t* connection,cups_dest_t* destination,cups_dinfo_t* information,const char*,unsigned flags,cups_size_t* media) {
    if (!(flags&CUPS_MEDIA_FLAGS_EXACT)) return 0;
    if ((flags&CUPS_MEDIA_FLAGS_DUPLEX) && device(connection).no_duplex) return 0;
    const int result=cupsGetDestMediaDefault(connection,destination,information,flags,media);
    if (flags&CUPS_MEDIA_FLAGS_DUPLEX) media->bottom=1100;return result;
}
ipp_attribute_t* cupsFindDestDefault(http_t* connection,cups_dest_t*,cups_dinfo_t*,const char* name) {
    auto& d=device(connection);Attribute* a=nullptr;
    if (!std::strcmp(name,"orientation-requested")) a=&d.orientation;
    else if (!std::strcmp(name,"number-up")) a=&d.number;
    else if (!std::strcmp(name,"sides")) a=&d.sides;
    else if (!std::strcmp(name,"print-scaling")) a=&d.scaling;
    else if (!std::strcmp(name,"job-sheets")) a=&d.sheets;
    return reinterpret_cast<ipp_attribute_t*>(a);
}
ipp_attribute_t* cupsFindDestSupported(http_t* connection,cups_dest_t*,cups_dinfo_t*,const char* name) {
    return std::strcmp(name,"document-format") ? nullptr : reinterpret_cast<ipp_attribute_t*>(&device(connection).format);
}
ipp_tag_t ippGetValueTag(ipp_attribute_t* value) { return reinterpret_cast<Attribute*>(value)->tag; }
int ippGetCount(ipp_attribute_t* value) { return reinterpret_cast<Attribute*>(value)->count; }
int ippGetInteger(ipp_attribute_t* value,int) { return reinterpret_cast<Attribute*>(value)->number; }
const char* ippGetString(ipp_attribute_t* value,int index,const char**) { return reinterpret_cast<Attribute*>(value)->values[index]; }
int cupsAddOption(const char* name,const char* value,int count,cups_option_t** options) {
    auto* next=static_cast<cups_option_t*>(std::realloc(*options,std::size_t(count+1)*sizeof(cups_option_t)));
    if (!next) return count;*options=next;next[count].name=::strdup(name);next[count].value=::strdup(value);
    if (!next[count].name || !next[count].value) std::abort();return count+1;
}
void cupsFreeOptions(int count,cups_option_t* options) {
    for (int i=0;i<count;++i) { std::free(options[i].name);std::free(options[i].value); }std::free(options);
}
ipp_status_t cupsCreateDestJob(http_t* connection,cups_dest_t*,cups_dinfo_t*,int* id,const char*,int count,cups_option_t* options) {
    auto& d=device(connection);++d.creates;*id=77;
    for (int i=0;i<count;++i) {
        const std::string_view n=options[i].name,v=options[i].value;
        if (n=="copies" && v=="1") d.copy=true;
        if (n=="media" && v=="iso_a4_210x297mm") d.media=true;
        if (n=="orientation-requested") { d.orientation_value=v;d.orientation_set=(v=="3"); }
        if (n=="sides") { d.sides_value=v;d.sides_set=(v=="one-sided"); }
        if (n=="number-up" && v=="1") d.number_set=true;
        if (n=="print-scaling" && v=="none") d.scale_set=true;
        if (n=="job-sheets" && v=="none") d.sheets_set=true;
    }
    return IPP_STATUS_OK;
}
http_status_t cupsStartDestDocument(http_t* connection,cups_dest_t*,cups_dinfo_t*,int,const char*,const char*,int,cups_option_t*,int) {
    auto& d=device(connection);++d.starts;return d.fail_start ? HTTP_STATUS_ERROR : HTTP_STATUS_CONTINUE;
}
http_status_t cupsWriteRequestData(http_t* connection,const char* bytes,size_t count) {
    auto& d=device(connection);++d.writes;d.pdf.insert(d.pdf.end(),bytes,bytes+count);return HTTP_STATUS_CONTINUE;
}
ipp_status_t cupsFinishDestDocument(http_t* connection,cups_dest_t*,cups_dinfo_t*) { ++device(connection).finishes;return IPP_STATUS_OK; }
}
namespace { void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); } }
int main(int argc,char** argv) try {
    check(argc==2,"Missing explicit profile fixture");std::ifstream stream(argv[1],std::ios::binary);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(stream),{}};
    constexpr auto hash="224ca87021706fbf04a06c748f8e050c6966a0bb62f04d8bd27efc1912392c2d";
    const auto profile=verify_print_profile({bytes,"srgb",hash,bytes.size()});check(bool(profile),"Cannot verify sRGB fixture");
    Document document;document.extent={4,2};auto pixels=makeRasterLayer(4,2,0xff336699);
    document.assets.emplace_back(RasterAsset{"image",std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"layer","Print"},StaticSource{"image"}});
    const auto original=encodeIisc(document);check(original.ok(),"Cannot encode fixture");
    Device d;char name[]="fake",copies[]="copies",nine[]="9",info[]="printer-info",description[]="Test";
    d.destination.name=name;d.destination.num_options=2;d.destination.options=d.saved;d.saved[0]={copies,nine};d.saved[1]={info,description};
    CupsDeviceOneCopyRequest request{document,0,{{0,0},{4,2}},*profile,
        {std::to_string(reinterpret_cast<std::uintptr_t>(&d)),631,CupsServerEncryption::required,5000},
        "","",true,"Document",ii::print::Scaling::fit,100,std::nullopt,0xffffffffU,8,1U<<20,3,"one-sided",true,true};
    auto result=execute_cups_device_one_copy(request);
    if (result.status!=CupsSubmissionStatus::accepted || !d.copy || !d.media || !d.orientation_set ||
        !d.sides_set || !d.number_set || !d.scale_set || !d.sheets_set)
        std::cerr << "status=" << int(result.status) << " message=" << result.message << " created=" << d.creates
                  << " copy=" << d.copy << " media=" << d.media << " orientation=" << d.orientation_set
                  << " sides=" << d.sides_set << " number=" << d.number_set << " scaling=" << d.scale_set
                  << " sheets=" << d.sheets_set << '\n';
    check(result.status==CupsSubmissionStatus::accepted && result.job_id==77 && d.connections==1 && d.destinations==1 &&
          d.infos==1 && d.creates==1 && d.starts==1 && d.writes>0 && d.finishes==1 && d.closes==2 && d.timeouts==2 &&
          d.copy && d.media && d.orientation_set && d.sides_set && d.number_set && d.scale_set && d.sheets_set &&
          d.pdf.size()>5 && std::equal(d.pdf.begin(),d.pdf.begin()+5,"%PDF-"),
          "The selected printer did not receive one complete, explicitly planned PDF");
    check(encodeIisc(document).bytes==original.bytes && !std::strcmp(d.saved[0].value,"9"),
          "The device job changed the source document or saved settings");
    Device landscape;landscape.destination.name=name;landscape.orientation.number=4;
    landscape.sides.values[0]="two-sided-long-edge";
    auto wide=request;wide.server.host=std::to_string(reinterpret_cast<std::uintptr_t>(&landscape));
    result=execute_cups_device_one_copy(wide);
    const std::string wide_pdf(landscape.pdf.begin(),landscape.pdf.end());
    check(result.status==CupsSubmissionStatus::accepted && landscape.creates==1 && landscape.copy &&
          landscape.orientation_value=="4" && landscape.sides_value=="two-sided-long-edge" &&
          wide_pdf.find("/MediaBox [0 0 841.")!=std::string::npos,
          "Landscape duplex defaults did not reach the page and device together");
    Device unsupported;unsupported.destination.name=name;unsupported.sides.values[0]="two-sided-long-edge";
    unsupported.no_duplex=true;auto cannot_duplex=request;
    cannot_duplex.server.host=std::to_string(reinterpret_cast<std::uintptr_t>(&unsupported));
    check(execute_cups_device_one_copy(cannot_duplex).status==CupsSubmissionStatus::invalid &&
          unsupported.creates==0 && unsupported.closes==2,
          "A duplex request without matching paper reached the device");
    Device imposed;imposed.destination.name=name;imposed.number.number=2;auto unsupported_pages=request;
    unsupported_pages.server.host=std::to_string(reinterpret_cast<std::uintptr_t>(&imposed));
    check(execute_cups_device_one_copy(unsupported_pages).status==CupsSubmissionStatus::invalid && imposed.creates==0,
          "An unsupported page imposition created a job");
    Device denied;auto blocked=request;blocked.server.host=std::to_string(reinterpret_cast<std::uintptr_t>(&denied));blocked.allow_device_access=false;
    check(execute_cups_device_one_copy(blocked).status==CupsSubmissionStatus::invalid && denied.connections==0,
          "An unauthorized request reached the server");
    std::atomic_bool stop{true};blocked.allow_device_access=true;blocked.stop_requested=&stop;
    check(execute_cups_device_one_copy(blocked).status==CupsSubmissionStatus::rejected && denied.connections==0,
          "A cancelled request reached the server");
    Device uncertain;uncertain.destination.name=name;uncertain.fail_start=true;
    auto other=request;other.server.host=std::to_string(reinterpret_cast<std::uintptr_t>(&uncertain));
    result=execute_cups_device_one_copy(other);
    check(result.status==CupsSubmissionStatus::uncertain && result.job_id==77 && uncertain.creates==1 &&
          uncertain.starts==1 && uncertain.writes==0 && uncertain.closes==2,
          "An uncertain job was retried or lost its ID or handles");
    std::cout << "PRINT_CUPS_DEVICE_JOB_FAKE_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
