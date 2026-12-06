#include "PrintWindowsPrinter.h"
#include <windows.h>
#include <winspool.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <new>
#include <utility>
#include <vector>

namespace congregation::native {
namespace {
// Local guards own only handles opened during this call. They run on every
// failure path; ownership of the DC is explicitly transferred on success.
struct PrinterGuard final { HANDLE value=nullptr;~PrinterGuard() { if (value) ClosePrinter(value); } };
struct DcGuard final { HDC value=nullptr;~DcGuard() { if (value) DeleteDC(value); } };
}
WindowsPrinterDevice::WindowsPrinterDevice(WindowsPrinterDevice&& other) noexcept
    : name_(std::move(other.name_)),device_(std::exchange(other.device_,nullptr)),metrics_(other.metrics_),
      paper_(other.paper_),margins_(other.margins_) {}
WindowsPrinterDevice::~WindowsPrinterDevice() { if (device_) DeleteDC(static_cast<HDC>(device_)); }

std::expected<std::wstring,std::string_view> default_windows_printer(const WindowsDefaultPrinterRequest& request) {
    if (!request.allow_system_query) return std::unexpected("Default printer query was not authorized");
    try {
        DWORD size=0;
        (void)GetDefaultPrinterW(nullptr,&size);
        if (!size || size>32768) return std::unexpected("No default Windows printer is available");
        std::vector<wchar_t> name(size);
        if (!GetDefaultPrinterW(name.data(),&size) || !size || size>name.size())
            return std::unexpected("Cannot read the default Windows printer");
        // The second system call may report fewer characters than the first
        // allocation. Never accept a terminator outside its returned range.
        const auto limit=name.begin()+size;
        const auto end=std::find(name.begin(),limit,L'\0');
        if (end==name.begin() || end==limit) return std::unexpected("Invalid default printer name");
        return std::wstring(name.begin(),end);
    } catch (const std::bad_alloc&) { return std::unexpected("Insufficient memory to read the default printer"); }
}

std::expected<WindowsPrinterDevice,std::string_view> open_windows_printer(std::wstring_view requested) {
    if (requested.empty() || requested.size()>32767 || requested.find(L'\0')!=std::wstring_view::npos)
        return std::unexpected("Invalid Windows printer name");
    try {
        std::wstring name(requested);
        PrinterGuard printer;
        if (!OpenPrinterW(name.data(),&printer.value,nullptr) || !printer.value)
            return std::unexpected("Cannot open the selected Windows printer");
        const LONG bytes=DocumentPropertiesW(nullptr,printer.value,name.data(),nullptr,nullptr,0);
        if (bytes<static_cast<LONG>(sizeof(DEVMODEW)) || bytes>1024*1024)
            return std::unexpected("Invalid Windows printer settings size");
        // max_align_t storage provides alignment for DEVMODEW and retains the
        // complete driver-private tail returned by DocumentPropertiesW.
        std::vector<std::max_align_t> storage((std::size_t(bytes)+sizeof(std::max_align_t)-1)/sizeof(std::max_align_t));
        auto* mode=reinterpret_cast<DEVMODEW*>(storage.data());
        if (DocumentPropertiesW(nullptr,printer.value,name.data(),mode,nullptr,DM_OUT_BUFFER)!=IDOK ||
            mode->dmSize<sizeof(DEVMODEW) || std::size_t(mode->dmSize)+mode->dmDriverExtra>std::size_t(bytes))
            return std::unexpected("Cannot read valid Windows printer settings");
        mode->dmFields|=DM_COPIES;mode->dmCopies=1;
        if (DocumentPropertiesW(nullptr,printer.value,name.data(),mode,mode,DM_IN_BUFFER|DM_OUT_BUFFER)!=IDOK ||
            mode->dmSize<sizeof(DEVMODEW) || std::size_t(mode->dmSize)+mode->dmDriverExtra>std::size_t(bytes) ||
            !(mode->dmFields&DM_COPIES) || mode->dmCopies!=1)
            return std::unexpected("The printer did not confirm exactly one copy");
        DcGuard dc{CreateDCW(L"WINSPOOL",name.c_str(),nullptr,mode)};
        if (!dc.value) return std::unexpected("Cannot create the configured Windows printer device");
        const WindowsPrintMetrics metrics{GetDeviceCaps(dc.value,PHYSICALWIDTH),GetDeviceCaps(dc.value,PHYSICALHEIGHT),
            GetDeviceCaps(dc.value,HORZRES),GetDeviceCaps(dc.value,VERTRES),
            GetDeviceCaps(dc.value,PHYSICALOFFSETX),GetDeviceCaps(dc.value,PHYSICALOFFSETY)};
        const int dpi_x=GetDeviceCaps(dc.value,LOGPIXELSX),dpi_y=GetDeviceCaps(dc.value,LOGPIXELSY);
        if (metrics.physical_width<=0 || metrics.physical_height<=0 || metrics.printable_width<=0 ||
            metrics.printable_height<=0 || metrics.offset_x<0 || metrics.offset_y<0 || dpi_x<=0 || dpi_y<=0 ||
            std::int64_t(metrics.offset_x)+metrics.printable_width>metrics.physical_width ||
            std::int64_t(metrics.offset_y)+metrics.printable_height>metrics.physical_height ||
            !(GetDeviceCaps(dc.value,RASTERCAPS)&RC_STRETCHDIB))
            return std::unexpected("The Windows printer has unsupported physical geometry or raster output");
        const double x=25.4/dpi_x,y=25.4/dpi_y;
        WindowsPrinterDevice result;
        result.name_=std::move(name);result.metrics_=metrics;
        result.paper_={metrics.physical_width*x,metrics.physical_height*y};
        result.margins_={metrics.offset_x*x,metrics.offset_y*y,
            (metrics.physical_width-metrics.offset_x-metrics.printable_width)*x,
            (metrics.physical_height-metrics.offset_y-metrics.printable_height)*y};
        result.device_=std::exchange(dc.value,nullptr);
        return result;
    } catch (const std::bad_alloc&) { return std::unexpected("Insufficient memory to open the Windows printer"); }
}
} // namespace congregation::native
