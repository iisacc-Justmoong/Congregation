#include <Print/PrintCupsDefaults.h>
#include <cups/cups.h>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace congregation::native;
// All fake attributes belong to this caller-owned device. Link-time symbols
// inspect only these values and never contact a CUPS service or printer.
struct Attribute { ipp_tag_t tag=IPP_TAG_NOVALUE;int count=1,value=0;const char* text[2]{}; };
struct Device { int queries=0;bool absent=false;Attribute orientation,number,sides,scaling,sheets; };
extern "C" {
ipp_attribute_t* cupsFindDestDefault(http_t* connection,cups_dest_t*,cups_dinfo_t*,const char* name) {
    auto& d=*reinterpret_cast<Device*>(connection);++d.queries;if (d.absent) return nullptr;
    Attribute* value=nullptr;
    if (!std::strcmp(name,"orientation-requested")) value=&d.orientation;
    else if (!std::strcmp(name,"number-up")) value=&d.number;
    else if (!std::strcmp(name,"sides")) value=&d.sides;
    else if (!std::strcmp(name,"print-scaling")) value=&d.scaling;
    else if (!std::strcmp(name,"job-sheets")) value=&d.sheets;
    return reinterpret_cast<ipp_attribute_t*>(value);
}
ipp_tag_t ippGetValueTag(ipp_attribute_t* value) { return reinterpret_cast<Attribute*>(value)->tag; }
int ippGetCount(ipp_attribute_t* value) { return reinterpret_cast<Attribute*>(value)->count; }
int ippGetInteger(ipp_attribute_t* value,int) { return reinterpret_cast<Attribute*>(value)->value; }
const char* ippGetString(ipp_attribute_t* value,int index,const char**) { return reinterpret_cast<Attribute*>(value)->text[index]; }
}
namespace { void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); } }
int main() try {
    Device device;int destination=1,information=2;
    CupsJobDefaultsRequest request{&device,&destination,&information,false};
    check(!read_cups_job_defaults(request) && device.queries==0,"An unauthorized capability query was performed");
    request.allow_read=true;device.absent=true;
    auto empty=read_cups_job_defaults(request);
    check(empty && !empty->orientation_requested && !empty->number_up && !empty->sides &&
          !empty->print_scaling && empty->job_sheets.empty(),"Undeclared defaults were invented");
    device.absent=false;
    device.orientation={IPP_TAG_ENUM,1,4,{}};device.number={IPP_TAG_INTEGER,1,1,{}};
    device.sides={IPP_TAG_KEYWORD,1,0,{"two-sided-long-edge",nullptr}};
    device.scaling={IPP_TAG_KEYWORD,1,0,{"auto",nullptr}};
    device.sheets={IPP_TAG_NAME,2,0,{"none","none"}};
    const auto values=read_cups_job_defaults(request);
    check(values && values->orientation_requested==4 && values->number_up==1 &&
          values->sides=="two-sided-long-edge" && values->print_scaling=="auto" &&
          values->job_sheets.size()==2 && values->job_sheets[1]=="none",
          "Destination defaults were not captured exactly");
    device.orientation.tag=IPP_TAG_UNKNOWN;
    check(!read_cups_job_defaults(request),"An unknown device default was treated as absent");
    device.orientation.tag=IPP_TAG_ENUM;device.number.value=0;
    check(!read_cups_job_defaults(request),"An invalid number-up default was accepted");
    device.number.value=1;device.scaling.tag=IPP_TAG_INTEGER;
    check(!read_cups_job_defaults(request),"A malformed scaling default was accepted");
    device.scaling.tag=IPP_TAG_KEYWORD;std::string too_long(129,'x');device.scaling.text[0]=too_long.c_str();
    check(!read_cups_job_defaults(request),"An oversized printer setting was accepted");
    std::cout << "PRINT_CUPS_DEFAULTS_FAKE_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
