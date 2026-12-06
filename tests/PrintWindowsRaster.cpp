#include <Print/PrintWindowsRaster.h>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
namespace { void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); } }
int main() try {
    ii::print::LayoutResult layout;
    layout.paper = {100,200};
    ii::print::Sheet sheet;
    sheet.placements.push_back({0,10,20,30,40,1,5,10,80,160,false});
    layout.sheets.push_back(sheet);
    PreparedPrintFrame frame{layout,{2,1},{255,0,0,255,0,0,255,255}};
    WindowsPrintMetrics metrics{1000,2000,800,1600,100,200};
    WindowsRasterRequest request{frame,metrics,8};
    const auto output = WindowsRasterPreparation{}.execute(request);
    check(bool(output) && output->extent == frame.extent && output->top_down &&
          output->bgrx == std::vector<std::uint8_t>{0,0,255,0,255,0,0,0},
          "Windows raster preparation changed pixel order or orientation");
    check(output->destination == WindowsPrintRect{0,0,300,400} &&
          output->clip == WindowsPrintRect{0,0,750,1500},
          "Physical placement did not respect printer offsets and printable bounds");
    request.maximum_bytes=7;
    check(!prepare_windows_print_raster(request), "An over-budget print raster was accepted");
    request.maximum_bytes=8;
    request.metrics.printable_width=901;
    check(!prepare_windows_print_raster(request), "A printable region outside the physical page was accepted");
    request.metrics=metrics;
    frame.rgba.back()=128;
    check(!prepare_windows_print_raster(request), "A nonopaque print raster was accepted");
    frame.rgba.back()=255;
    frame.layout.sheets.front().placements.front().x=200;
    check(!prepare_windows_print_raster(request), "An image entirely outside the printable clip was accepted");
    frame.layout.sheets.front().placements.front().x=10;
    frame.layout.paper.width=std::numeric_limits<double>::quiet_NaN();
    check(!prepare_windows_print_raster(request), "Invalid physical paper dimensions were accepted");
    std::cout << "PRINT_WINDOWS_RASTER_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
