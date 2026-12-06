#include <Print/PrintWindowsDeviceJob.h>
#include <windows.h>
#include <atomic>
#include <cstdlib>
#include <cwchar>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
// Link-time Win32 symbols use only the caller-owned fake device. No spooler,
// window, operating-system printer or persistent setting is accessed.
struct Device {
    int opens=0,closes=0,deletes=0,starts=0,pages=0,draws=0,ends=0,aborts=0,icm=0;
    bool ignore_copies=false,fail_draw=false,abort_ok=true,image_valid=false;
    std::atomic_bool* cancel_after_page=nullptr;
};
static Device* parse(const wchar_t* name) { return reinterpret_cast<Device*>(std::wcstoull(name,nullptr,10)); }
static Device& dev(HDC handle) { return *static_cast<Device*>(handle); }
extern "C" {
BOOL GetDefaultPrinterW(LPWSTR,DWORD*) { return 0; }
BOOL OpenPrinterW(LPWSTR name,HANDLE* output,void*) { auto* d=parse(name);if (!d) return 0;++d->opens;*output=d;return 1; }
BOOL ClosePrinter(HANDLE handle) { ++static_cast<Device*>(handle)->closes;return 1; }
LONG DocumentPropertiesW(HWND,HANDLE handle,LPWSTR,DEVMODEW* output,DEVMODEW* input,DWORD flags) {
    if (!flags) return sizeof(DEVMODEW);
    auto& d=*static_cast<Device*>(handle);
    if (!input) { *output={sizeof(DEVMODEW),0,DM_COPIES,9};return IDOK; }
    const auto previous=*input;*output=previous;if (d.ignore_copies) output->dmCopies=9;return IDOK;
}
HDC CreateDCW(const wchar_t*,const wchar_t* name,const wchar_t*,const DEVMODEW* mode) {
    return mode && mode->dmCopies==1 ? parse(name) : nullptr;
}
BOOL DeleteDC(HDC handle) { ++dev(handle).deletes;return 1; }
int GetDeviceCaps(HDC,int field) {
    switch(field) { case PHYSICALWIDTH:return 2100;case PHYSICALHEIGHT:return 2970;
        case HORZRES:return 1900;case VERTRES:return 2770;case PHYSICALOFFSETX:return 100;case PHYSICALOFFSETY:return 100;
        case LOGPIXELSX:return 254;case LOGPIXELSY:return 254;case RASTERCAPS:return RC_STRETCHDIB;default:return 0; }
}
int StartDocW(HDC handle,const DOCINFOW*) { ++dev(handle).starts;return 51; }
int StartPage(HDC handle) { auto& d=dev(handle);++d.pages;
    if (d.cancel_after_page) d.cancel_after_page->store(true,std::memory_order_relaxed);return 1; }
int SetICMMode(HDC handle,int mode) { ++dev(handle).icm;return mode==ICM_ON ? ICM_ON : 0; }
int SaveDC(HDC) { return 7; }
int IntersectClipRect(HDC,int,int,int,int) { return 2; }
int SetStretchBltMode(HDC,int) { return 1; }
int SetBrushOrgEx(HDC,int,int,void*) { return 1; }
int StretchDIBits(HDC handle,int,int,int,int,int,int,int,int,const void* pixels,const BITMAPINFO* info,unsigned,DWORD) {
    auto& d=dev(handle);++d.draws;const auto* p=static_cast<const std::uint8_t*>(pixels);
    d.image_valid=p && p[0]==127 && p[1]==127 && p[2]==255 && info->bmiHeader.biSize==sizeof(BITMAPV5HEADER) &&
        reinterpret_cast<const BITMAPV5HEADER*>(info)->bV5CSType==LCS_sRGB;
    return d.fail_draw ? GDI_ERROR : 2;
}
int RestoreDC(HDC,int id) { return id==7; }
int EndPage(HDC) { return 1; }
int EndDoc(HDC handle) { ++dev(handle).ends;return 1; }
int AbortDoc(HDC handle) { auto& d=dev(handle);++d.aborts;return d.abort_ok ? 1 : 0; }
}
namespace { void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); } }
int main() try {
    Document document;document.extent={4,2};auto pixels=makeRasterLayer(4,2,0xff0044aaU);pixels.pixels[0]=0x80ff0000U;
    document.assets.emplace_back(RasterAsset{"image",std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"layer","Print"},StaticSource{"image"}});
    const auto original=encodeIisc(document);check(original.ok(),"Cannot encode fixture");
    Device ok;
    WindowsDeviceOneCopyRequest request{document,0,{{0,0},{4,2}},
        std::to_wstring(reinterpret_cast<std::uintptr_t>(&ok)),L"Document",ii::print::Scaling::fit,100,
        std::nullopt,0xffffffffU,8,32,true,true};
    auto result=execute_windows_device_one_copy(request);
    check(result.status==WindowsSubmissionStatus::accepted && result.job_id==51 && !result.cleanup_attempted &&
          ok.opens==1 && ok.closes==1 && ok.deletes==1 && ok.starts==1 && ok.pages==1 && ok.draws==1 &&
          ok.icm==1 && ok.ends==1 && ok.aborts==0 && ok.image_valid,
          "The selected Windows printer did not receive one color-managed page");
    check(encodeIisc(document).bytes==original.bytes,"The device job changed the document");
    Device denied;auto blocked=request;blocked.printer_name=std::to_wstring(reinterpret_cast<std::uintptr_t>(&denied));blocked.allow_device_access=false;
    check(execute_windows_device_one_copy(blocked).status==WindowsSubmissionStatus::invalid && denied.opens==0,
          "An unauthorized request opened a printer");
    Device uncertain;uncertain.fail_draw=true;auto failed=request;
    failed.printer_name=std::to_wstring(reinterpret_cast<std::uintptr_t>(&uncertain));
    result=execute_windows_device_one_copy(failed);
    check(result.status==WindowsSubmissionStatus::uncertain && result.job_id==51 && result.cleanup_attempted &&
          result.cleanup_succeeded && uncertain.starts==1 && uncertain.draws==1 && uncertain.aborts==1 &&
          uncertain.ends==0 && uncertain.deletes==1,
          "An uncertain job was retried, lost its ID or skipped cleanup");
    std::atomic_bool stop{false};Device interrupted;interrupted.cancel_after_page=&stop;auto cancelled=request;
    cancelled.printer_name=std::to_wstring(reinterpret_cast<std::uintptr_t>(&interrupted));cancelled.stop_requested=&stop;
    result=execute_windows_device_one_copy(cancelled);
    check(result.status==WindowsSubmissionStatus::uncertain && result.job_id==51 && result.cleanup_attempted &&
          interrupted.starts==1 && interrupted.pages==1 && interrupted.draws==0 && interrupted.aborts==1,
          "Interrupted printing did not stop and clean up exactly once");
    Device failed_cleanup;failed_cleanup.fail_draw=true;failed_cleanup.abort_ok=false;auto unresolved=request;
    unresolved.printer_name=std::to_wstring(reinterpret_cast<std::uintptr_t>(&failed_cleanup));
    result=execute_windows_device_one_copy(unresolved);
    check(result.status==WindowsSubmissionStatus::uncertain && result.job_id==51 && result.cleanup_attempted &&
          !result.cleanup_succeeded && failed_cleanup.aborts==1 && failed_cleanup.deletes==1,
          "A failed cleanup was hidden or retried");
    Device unconfirmed;unconfirmed.ignore_copies=true;auto unsupported=request;
    unsupported.printer_name=std::to_wstring(reinterpret_cast<std::uintptr_t>(&unconfirmed));
    check(execute_windows_device_one_copy(unsupported).status==WindowsSubmissionStatus::invalid &&
          unconfirmed.opens==1 && unconfirmed.closes==1 && unconfirmed.starts==0,
          "Unconfirmed copy settings created a printer job");
    std::cout << "PRINT_WINDOWS_DEVICE_JOB_FAKE_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
