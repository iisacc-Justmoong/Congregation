#include "PrintWindowsNative.h"
#include <windows.h>

namespace congregation::native {
WindowsSubmissionResult submit_windows_raster(const WindowsSubmitRequest& request) noexcept {
    using Status=WindowsSubmissionStatus;
    if (!valid_windows_submission(request)) return {Status::invalid,0,false,"Invalid Windows print request"};
    const auto stopped=[&request] { return request.stop_requested && request.stop_requested->load(std::memory_order_relaxed); };
    if (stopped()) return {Status::invalid,0,false,"Printing was cancelled before submission"};
    const auto dc=static_cast<HDC>(request.device);
    const auto& m=request.metrics;
    if (GetDeviceCaps(dc,PHYSICALWIDTH)!=m.physical_width || GetDeviceCaps(dc,PHYSICALHEIGHT)!=m.physical_height ||
        GetDeviceCaps(dc,HORZRES)!=m.printable_width || GetDeviceCaps(dc,VERTRES)!=m.printable_height ||
        GetDeviceCaps(dc,PHYSICALOFFSETX)!=m.offset_x || GetDeviceCaps(dc,PHYSICALOFFSETY)!=m.offset_y)
        return {Status::invalid,0,false,"Printer geometry changed; prepare the page again"};
    DOCINFOW info{};info.cbSize=sizeof(info);info.lpszDocName=request.title.c_str();
    const int id=StartDocW(dc,&info);
    if (id<=0) return {Status::uncertain,0,true,"Printer job creation outcome is uncertain"};
    if (stopped()) return {Status::uncertain,id,true,"Printing stopped after job creation"};
    if (StartPage(dc)<=0) return {Status::uncertain,id,true,"Printer page start is uncertain"};
    if (stopped()) return {Status::uncertain,id,true,"Printing stopped after page start"};
    // StartPage resets the device context's color-management state. Enable it
    // after that reset; failure must never fall through to unmanaged output.
    if (!SetICMMode(dc,ICM_ON)) return {Status::uncertain,id,true,"Cannot enable printer color management"};
    const auto& image=request.raster;
    const int saved=SaveDC(dc);
    if (!saved) return {Status::uncertain,id,true,"Cannot save the printer drawing state"};
    bool drawn=false;
    const int clip=IntersectClipRect(dc,image.clip.left,image.clip.top,image.clip.right,image.clip.bottom);
    if (!stopped() && clip!=ERROR && clip!=NULLREGION && SetStretchBltMode(dc,HALFTONE) && SetBrushOrgEx(dc,0,0,nullptr)) {
        // A version-five DIB describes its source color space independently
        // of the caller's DC; the driver receives explicitly tagged sRGB.
        BITMAPV5HEADER bitmap{};
        bitmap.bV5Size=sizeof(bitmap);
        bitmap.bV5Width=image.extent.width;
        bitmap.bV5Height=-image.extent.height;
        bitmap.bV5Planes=1;
        bitmap.bV5BitCount=32;
        bitmap.bV5Compression=BI_RGB;
        bitmap.bV5SizeImage=static_cast<DWORD>(image.bgrx.size());
        bitmap.bV5CSType=LCS_sRGB;
        const int lines=StretchDIBits(dc,image.destination.left,image.destination.top,
            image.destination.right-image.destination.left,image.destination.bottom-image.destination.top,
            0,0,image.extent.width,image.extent.height,image.bgrx.data(),
            reinterpret_cast<const BITMAPINFO*>(&bitmap),DIB_RGB_COLORS,SRCCOPY);
        drawn=lines>0 && lines!=GDI_ERROR;
    }
    const bool restored=RestoreDC(dc,saved)!=0;
    if (!drawn || !restored) return {Status::uncertain,id,true,"Printer image transfer is uncertain"};
    if (stopped()) return {Status::uncertain,id,true,"Printing stopped after image transfer"};
    if (EndPage(dc)<=0) return {Status::uncertain,id,true,"Printer page completion is uncertain"};
    if (stopped()) return {Status::uncertain,id,true,"Printing stopped before job completion"};
    if (EndDoc(dc)<=0) return {Status::uncertain,id,true,"Printer job completion is uncertain"};
    return {Status::accepted,id,false,"Printer accepted one document"};
}
} // namespace congregation::native
