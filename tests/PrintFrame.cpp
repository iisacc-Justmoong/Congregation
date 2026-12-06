#include <Print/PrintFrame.h>
#include <iiSharedCanvas>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
}
int main() try {
    Document document;
    document.extent = {4, 2};
    auto pixels = makeRasterLayer(4, 2, 0xff0044aaU);
    pixels.pixels[0] = 0x80ff0000U;
    pixels.pixels[1] = 0x00010203U;
    document.assets.emplace_back(RasterAsset{"print-pixels", std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"print-layer", "Print"}, StaticSource{"print-pixels"}});
    auto encoded = encodeIisc(document);
    check(encoded.ok(), "Cannot encode the print fixture");
    ii::print::Ticket ticket;
    ticket.paper = {210, 297}; ticket.margins = {10,10,10,10};
    ticket.pages = {{40,20}}; ticket.copies = 4;
    PrintFrameRequest request{document, 0, {{0,0},{4,2}}, ticket, 0xffffffffU, 8,
                              PrintColorPolicy::printer_managed_srgb};
    const auto planned = PrintFramePreparation{}.execute(request);
    check(planned && planned->layout.error == ii::print::Error::none && planned->layout.sheets.size() == 1 &&
              planned->layout.sheets.front().placements.size() == 1 && planned->layout.sheets.front().copy == 0,
          "One-copy printing did not produce exactly one physical sheet");
    check(planned->extent == CanvasExtent{4,2} && planned->rgba.size() == 32 &&
              planned->rgba[0] == 255 && planned->rgba[1] == 127 && planned->rgba[2] == 127 && planned->rgba[3] == 255 &&
              planned->rgba[4] == 255 && planned->rgba[5] == 255 && planned->rgba[6] == 255 && planned->rgba[7] == 255,
          "Transparent source pixels were not composited onto the explicit media matte");
    const auto unchanged = encodeIisc(document);
    check(unchanged.ok() && unchanged.bytes == encoded.bytes, "Print planning changed the borrowed document");
    request.maximum_pixels = 7;
    check(!prepare_print_frame(request), "An over-budget frame was accepted");
    request.maximum_pixels = 8;
    request.region = {{-1,0},{4,2}};
    check(!prepare_print_frame(request), "An out-of-canvas print region was accepted");
    request.region = {{0,0},{4,2}};
    request.frame = 1;
    check(!prepare_print_frame(request), "An invalid frame was accepted");
    request.frame = 0;
    request.opaque_matte_argb = 0x80ffffffU;
    check(!prepare_print_frame(request), "A transparent paper matte was accepted");
    request.opaque_matte_argb = 0xffffffffU;
    request.ticket.pages.push_back({20,20});
    check(!prepare_print_frame(request), "A multi-page ticket was accepted for one image");
    request.ticket.pages.pop_back();
    request.ticket.paper.width = std::numeric_limits<double>::quiet_NaN();
    check(!prepare_print_frame(request), "An invalid device ticket was accepted");
    check(encodeIisc(document).bytes == encoded.bytes, "A failed print request modified the source");
    std::cout << "PRINT_FRAME_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
