#include <Print/PrintCupsPrinter.h>
#include <cups/cups.h>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <utility>

using namespace congregation::native;
// The explicit server handle points at this test-owned destination. The
// link-time CUPS symbols below never access a native server or printer.
struct Device { cups_dest_t dest{};cups_option_t options[4]{};int connects=0,infos=0,defaults=0,named=0,timeouts=0;
    int frees_dest=0,frees_info=0,closes=0;bool invalid_media=false,no_duplex=false; };
static Device& device(cups_dest_t* destination) { return *reinterpret_cast<Device*>(destination); }
extern "C" {
cups_dest_t* cupsGetNamedDest(http_t* server,const char*,const char*) { return &reinterpret_cast<Device*>(server)->dest; }
void cupsFreeDests(int,cups_dest_t* destination) { ++device(destination).frees_dest; }
http_t* cupsConnectDest(cups_dest_t* destination,unsigned,int,int*,char* resource,size_t length,cups_dest_cb_t,void*) {
    auto& d=device(destination);++d.connects;if (length) resource[0]='\0';return reinterpret_cast<http_t*>(&d);
}
cups_dinfo_t* cupsCopyDestInfo(http_t* connection,cups_dest_t*) {
    auto& d=*reinterpret_cast<Device*>(connection);++d.infos;return reinterpret_cast<cups_dinfo_t*>(&d);
}
void cupsFreeDestInfo(cups_dinfo_t* info) { ++reinterpret_cast<Device*>(info)->frees_info; }
void httpClose(http_t* connection) { ++reinterpret_cast<Device*>(connection)->closes; }
void httpSetTimeout(http_t* connection,double seconds,http_timeout_cb_t callback,void* context) {
    if (seconds==5.0 && !callback && !context) ++reinterpret_cast<Device*>(connection)->timeouts;
}
const char* cupsGetOption(const char* name,int count,cups_option_t* options) {
    for (int i=0;i<count;++i) if (!std::strcmp(name,options[i].name)) return options[i].value;return nullptr;
}
int cupsGetDestMediaDefault(http_t*,cups_dest_t* destination,cups_dinfo_t*,unsigned,cups_size_t* media) {
    auto& d=device(destination);++d.defaults;*media={};std::strcpy(media->media,"iso_a4_210x297mm");
    media->width=d.invalid_media ? 0 : 21000;media->length=29700;media->left=500;media->right=600;media->top=700;media->bottom=800;
    return 1;
}
int cupsGetDestMediaByName(http_t* c,cups_dest_t* destination,cups_dinfo_t* info,const char* name,unsigned flags,cups_size_t* media) {
    auto& d=device(destination);++d.named;if (!(flags&CUPS_MEDIA_FLAGS_EXACT)) return 0;
    if ((flags&CUPS_MEDIA_FLAGS_DUPLEX) && d.no_duplex) return 0;
    if (!std::strcmp(name,"na_letter_8.5x11in")) {
        *media={};std::strcpy(media->media,name);media->width=21590;media->length=27940;
        media->left=500;media->right=600;media->top=700;media->bottom=800;return 1;
    }
    if (std::strcmp(name,"iso_a4_210x297mm")) return 0;
    const auto result=cupsGetDestMediaDefault(c,destination,info,flags,media);
    if (result && (flags&CUPS_MEDIA_FLAGS_DUPLEX)) media->bottom=1100;
    return result;
}
}
namespace { void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); } }
int main() try {
    Device d;char name[]="printer",option[]="copies",value[]="9";
    d.dest.name=name;d.dest.num_options=1;d.dest.options=d.options;d.options[0]={option,value};
    {
        auto opened=open_cups_printer({&d,"","",true,5000});
        check(opened && opened->name()=="printer" && opened->connection() && opened->destination() && opened->information() &&
              opened->options().size()==1 && opened->options()[0].value=="9" && opened->media().width==21000 &&
              opened->media().top==700 && d.defaults==1 && d.timeouts==1,
              "Default CUPS device snapshot lost settings, geometry or its read/write timeout");
        const auto denied=query_cups_duplex_media({opened->connection(),opened->destination(),opened->information(),opened->media(),false});
        check(!denied && d.named==0,"An unauthorized duplex media query was performed");
        const auto duplex=query_cups_duplex_media({opened->connection(),opened->destination(),opened->information(),opened->media(),true});
        check(duplex && duplex->width==21000 && duplex->bottom==1100 && opened->media().bottom==800,
              "The exact duplex margins were not captured independently");
        auto moved=std::move(*opened);
        check(moved.connection() && !opened->connection(),"CUPS handle ownership was duplicated");
    }
    check(d.frees_dest==1 && d.frees_info==1 && d.closes==1,"CUPS resources were not released exactly once");
    Device unsupported;unsupported.dest.name=name;unsupported.no_duplex=true;
    { auto opened=open_cups_printer({&unsupported,"","",true,5000});
      check(opened && !query_cups_duplex_media({opened->connection(),opened->destination(),opened->information(),opened->media(),true}),
            "Unsupported duplex media was silently replaced"); }
    Device chosen;char name2[]="other",media_name[]="media",media_value[]="iso_a4_210x297mm";
    chosen.dest.name=name2;chosen.dest.num_options=1;chosen.dest.options=chosen.options;chosen.options[0]={media_name,media_value};
    { auto opened=open_cups_printer({&chosen,"other","",false,5000});
      check(opened && chosen.named==1,"A saved paper choice was replaced by the device default"); }
    Device description;char info_key[]="printer-info",info_value[]="Office printer";
    char location_key[]="printer-location",empty_value[]="",resolution_key[]="printer-resolution",resolution[]="600dpi";
    description.dest.name=name;description.dest.num_options=3;description.dest.options=description.options;
    description.options[0]={info_key,info_value};description.options[1]={location_key,empty_value};
    description.options[2]={resolution_key,resolution};
    { auto opened=open_cups_printer({&description,"","",true,5000});
      check(opened && opened->options().size()==1 && opened->options()[0].name=="printer-resolution",
            "Printer description attributes were treated as job settings"); }
    Device legacy;char legacy_name[]="PageSize",legacy_value[]="A4";
    legacy.dest.name=name;legacy.dest.num_options=1;legacy.dest.options=legacy.options;legacy.options[0]={legacy_name,legacy_value};
    { auto opened=open_cups_printer({&legacy,"","",true,5000});
      check(opened && legacy.named==1 && opened->media().width==21000,
            "A saved legacy page size was replaced by the device default"); }
    Device agreeing;
    agreeing.dest.name=name;agreeing.dest.num_options=2;agreeing.dest.options=agreeing.options;
    agreeing.options[0]={media_name,media_value};agreeing.options[1]={legacy_name,legacy_value};
    { auto opened=open_cups_printer({&agreeing,"","",true,5000});
      check(opened && agreeing.named==2 && opened->media().width==21000,
            "Equivalent standard and legacy paper settings were rejected"); }
    Device conflict;char letter[]="na_letter_8.5x11in";
    conflict.dest.name=name;conflict.dest.num_options=2;conflict.dest.options=conflict.options;
    conflict.options[0]={media_name,letter};conflict.options[1]={legacy_name,legacy_value};
    check(!open_cups_printer({&conflict,"","",true,5000}),
          "Conflicting standard and legacy paper settings were accepted");
    Device unknown;char unknown_value[]="UnknownPaper";
    unknown.dest.name=name;unknown.dest.num_options=1;unknown.dest.options=unknown.options;unknown.options[0]={legacy_name,unknown_value};
    check(!open_cups_printer({&unknown,"","",true,5000}),
          "An unknown saved page size was replaced by the device default");
    Device bad;bad.dest.name=name;bad.invalid_media=true;
    check(!open_cups_printer({&bad,"","",true,5000}) && bad.frees_dest==1 && bad.frees_info==1 && bad.closes==1,
          "Invalid media geometry leaked CUPS resources");
    Device invalid;invalid.dest.name=name;
    check(!open_cups_printer({&invalid,"","",true,0}) && invalid.connects==0,
          "An invalid timeout contacted a print destination");
    std::cout << "PRINT_CUPS_PRINTER_FAKE_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
