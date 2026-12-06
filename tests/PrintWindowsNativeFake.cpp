#include <Print/PrintWindowsNative.h>
#include <windows.h>
#include <atomic>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
// The explicit fake DC points at this caller-owned test data. These test
// symbols never open a device or call an operating-system print service.
struct Device { WindowsPrintMetrics metrics{1000,2000,800,1600,100,200};std::vector<int> calls;
    int start=39;bool draw=true,end=true,icm=true;bool image_valid=false;std::atomic_bool* cancel_after_page=nullptr; };
static Device& device(HDC dc) { return *static_cast<Device*>(dc); }
extern "C" {
int GetDeviceCaps(HDC dc,int field) {
    const auto& m=device(dc).metrics;
    switch(field) { case PHYSICALWIDTH:return m.physical_width;case PHYSICALHEIGHT:return m.physical_height;
        case HORZRES:return m.printable_width;case VERTRES:return m.printable_height;
        case PHYSICALOFFSETX:return m.offset_x;case PHYSICALOFFSETY:return m.offset_y;default:return 0; }
}
int StartDocW(HDC dc,const DOCINFOW*) { auto& d=device(dc);d.calls.push_back(1);return d.start; }
int StartPage(HDC dc) { auto& d=device(dc);d.calls.push_back(2);
    if (d.cancel_after_page) d.cancel_after_page->store(true,std::memory_order_relaxed);return 1; }
int SetICMMode(HDC dc,int mode) { auto& d=device(dc);d.calls.push_back(11);return mode==ICM_ON && d.icm ? ICM_ON : 0; }
int SaveDC(HDC dc) { device(dc).calls.push_back(3);return 7; }
int IntersectClipRect(HDC dc,int,int,int,int) { device(dc).calls.push_back(4);return 2; }
int SetStretchBltMode(HDC dc,int) { device(dc).calls.push_back(5);return 1; }
int SetBrushOrgEx(HDC dc,int,int,void*) { device(dc).calls.push_back(6);return 1; }
int StretchDIBits(HDC dc,int,int,int,int,int,int,int,int,const void* data,const BITMAPINFO* info,unsigned,DWORD) {
    auto& d=device(dc);d.calls.push_back(7);
    d.image_valid=data && info->bmiHeader.biSize==sizeof(BITMAPV5HEADER) &&
        info->bmiHeader.biHeight==-1 && info->bmiHeader.biWidth==2 && info->bmiHeader.biBitCount==32 &&
        reinterpret_cast<const BITMAPV5HEADER*>(info)->bV5CSType==LCS_sRGB;
    return d.draw ? 1 : GDI_ERROR;
}
int RestoreDC(HDC dc,int id) { device(dc).calls.push_back(8);return id==7; }
int EndPage(HDC dc) { device(dc).calls.push_back(9);return 1; }
int EndDoc(HDC dc) { auto& d=device(dc);d.calls.push_back(10);return d.end ? 1 : 0; }
}
namespace { void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); } }
int main() try {
    WindowsPrintRaster raster{{2,1},{0,0,255,0,255,0,0,0},{0,0,300,400},{0,0,750,1500},true};
    Device ok;WindowsSubmitRequest request{&ok,L"One copy",raster,ok.metrics,true};
    auto result=submit_windows_raster(request);
    check(result.status==WindowsSubmissionStatus::accepted && result.job_id==39 && !result.device_needs_cleanup &&
          ok.image_valid && ok.calls==std::vector<int>{1,2,11,3,4,5,6,7,8,9,10},"The sRGB one-copy device sequence was not preserved");
    Device changed;changed.metrics.physical_width=1001;auto stale=request;stale.device=&changed;
    result=submit_windows_raster(stale);
    check(result.status==WindowsSubmissionStatus::invalid && changed.calls.empty(),"Changed geometry created a job");
    Device failed;failed.draw=false;auto interrupted=request;interrupted.device=&failed;
    result=submit_windows_raster(interrupted);
    check(result.status==WindowsSubmissionStatus::uncertain && result.job_id==39 && result.device_needs_cleanup &&
          failed.calls==std::vector<int>{1,2,11,3,4,5,6,7,8},"A failed image transfer was retried or finalized");
    Device finish;finish.end=false;auto incomplete=request;incomplete.device=&finish;
    result=submit_windows_raster(incomplete);
    check(result.status==WindowsSubmissionStatus::uncertain && result.job_id==39 && result.device_needs_cleanup &&
          finish.calls==std::vector<int>{1,2,11,3,4,5,6,7,8,9,10},"An uncertain finish was reported as complete");
    Device no_color;no_color.icm=false;auto color_request=request;color_request.device=&no_color;
    result=submit_windows_raster(color_request);
    check(result.status==WindowsSubmissionStatus::uncertain && result.job_id==39 && result.device_needs_cleanup &&
          no_color.calls==std::vector<int>{1,2,11},"Unmanaged color was submitted or retried");
    Device unchecked;auto invalid=request;invalid.device=&unchecked;invalid.one_copy_confirmed=false;
    result=submit_windows_raster(invalid);
    check(result.status==WindowsSubmissionStatus::invalid && unchecked.calls.empty(),"Unverified copies reached the printer");
    std::atomic_bool stop{true};Device cancelled;auto cancelled_request=request;
    cancelled_request.device=&cancelled;cancelled_request.stop_requested=&stop;
    result=submit_windows_raster(cancelled_request);
    check(result.status==WindowsSubmissionStatus::invalid && cancelled.calls.empty(),"A cancelled job reached the printer");
    stop.store(false,std::memory_order_relaxed);Device cancelled_page;cancelled_page.cancel_after_page=&stop;
    cancelled_request.device=&cancelled_page;result=submit_windows_raster(cancelled_request);
    check(result.status==WindowsSubmissionStatus::uncertain && result.job_id==39 && result.device_needs_cleanup &&
          cancelled_page.calls==std::vector<int>{1,2},"An interrupted page was retried or lost its job identity");
    std::cout << "PRINT_WINDOWS_NATIVE_FAKE_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
