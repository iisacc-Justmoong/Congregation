#include <Print/PrintWindowsPrinter.h>
#include <windows.h>
#include <cmath>
#include <cstdlib>
#include <cwchar>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

using namespace congregation::native;
// Each fake name encodes the address of the test-owned device; no global
// device, native printer or print service participates in these tests.
struct Device { int closes=0,deletes=0,creates=0;bool ignore_copies=false,bad_metrics=false; };
static Device* parse(const wchar_t* value) { return reinterpret_cast<Device*>(std::wcstoull(value,nullptr,10)); }
extern "C" {
BOOL GetDefaultPrinterW(LPWSTR output,DWORD* size) {
    constexpr wchar_t value[]=L"fixture";const DWORD need=sizeof(value)/sizeof(value[0]);
    if (!output || *size<need) { *size=need;return 0; }
    std::wmemcpy(output,value,need);*size=need;return 1;
}
BOOL OpenPrinterW(LPWSTR name,HANDLE* output,void*) { *output=parse(name);return *output!=nullptr; }
BOOL ClosePrinter(HANDLE handle) { ++static_cast<Device*>(handle)->closes;return 1; }
LONG DocumentPropertiesW(HWND,HANDLE handle,LPWSTR,DEVMODEW* output,DEVMODEW* input,DWORD flags) {
    if (!flags) return sizeof(DEVMODEW);
    auto& d=*static_cast<Device*>(handle);
    if (!input) { *output={sizeof(DEVMODEW),0,DM_COPIES,9};return IDOK; }
    const auto value=*input;*output=value;
    if (d.ignore_copies) output->dmCopies=9;
    return IDOK;
}
HDC CreateDCW(const wchar_t*,const wchar_t* name,const wchar_t*,const DEVMODEW* mode) {
    auto* d=parse(name);++d->creates;return mode && mode->dmCopies==1 ? d : nullptr;
}
BOOL DeleteDC(HDC dc) { ++static_cast<Device*>(dc)->deletes;return 1; }
int GetDeviceCaps(HDC dc,int field) {
    const auto& d=*static_cast<Device*>(dc);
    switch(field) { case PHYSICALWIDTH:return d.bad_metrics ? 0 : 1000;case PHYSICALHEIGHT:return 2000;
        case HORZRES:return 800;case VERTRES:return 1600;case PHYSICALOFFSETX:return 100;case PHYSICALOFFSETY:return 200;
        case LOGPIXELSX:return 100;case LOGPIXELSY:return 200;case RASTERCAPS:return RC_STRETCHDIB;default:return 0; }
}
}
namespace { void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); } }
int main() try {
    check(!default_windows_printer({false}),"A default-printer query lacked explicit system authority");
    const auto current=default_windows_printer({true});
    check(current && *current==L"fixture","The explicit default-printer query lost its name");
    Device ok;const auto name=std::to_wstring(reinterpret_cast<std::uintptr_t>(&ok));
    {
        auto opened=open_windows_printer(name);
        check(opened && opened->device() && opened->one_copy_confirmed() && opened->name()==name &&
              opened->metrics().physical_width==1000 && opened->metrics().printable_width==800 &&
              std::abs(opened->paper().width-254.0)<.001 && std::abs(opened->paper().height-254.0)<.001 &&
              std::abs(opened->margins().left-25.4)<.001 && std::abs(opened->margins().top-25.4)<.001 && ok.closes==1,
              "The named printer did not preserve settings, one copy, or physical geometry");
        auto moved=std::move(*opened);
        check(moved.device()!=nullptr && opened->device()==nullptr,"Printer DC ownership was duplicated");
    }
    check(ok.deletes==1,"The owned printer DC was not released exactly once");
    Device ignored;ignored.ignore_copies=true;
    check(!open_windows_printer(std::to_wstring(reinterpret_cast<std::uintptr_t>(&ignored))) &&
          ignored.closes==1 && ignored.creates==0,"A driver that ignored one copy created a device");
    Device bad;bad.bad_metrics=true;
    check(!open_windows_printer(std::to_wstring(reinterpret_cast<std::uintptr_t>(&bad))) &&
          bad.closes==1 && bad.deletes==1,"An invalid device leaked its handles");
    std::cout << "PRINT_WINDOWS_PRINTER_FAKE_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
