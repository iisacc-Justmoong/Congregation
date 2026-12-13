#pragma once
#include "PrintFrame.h"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <vector>

namespace congregation::native {
// Explicit measurements from one configured Windows printer device context.
// Printable offsets and dimensions use device pixels and refer to the same
// oriented physical sheet as the already prepared iiPrint layout.
struct WindowsPrintMetrics final {
    int physical_width, physical_height, printable_width, printable_height, offset_x, offset_y;
};
// Integer device coordinates are relative to the printable origin. Right and
// bottom are exclusive, matching the Windows GDI clipping convention.
struct WindowsPrintRect final {
    int left, top, right, bottom;
    bool operator==(const WindowsPrintRect&) const = default;
};
// The immutable frame and device metrics are borrowed only during this call.
// The caller controls the maximum additional image allocation and any device.
struct WindowsRasterRequest final {
    const PreparedPrintFrame& frame;
    WindowsPrintMetrics metrics;
    std::size_t maximum_bytes;
};
// Detached, top-down BGRX pixels for a 32-bit BI_RGB DIB. The destination can
// extend outside the printable surface; clip is already intersected with it.
struct WindowsPrintRaster final {
    iiSharedCanvas::CanvasExtent extent;
    std::vector<std::uint8_t> bgrx;
    WindowsPrintRect destination, clip;
    bool top_down = true;
};

// Compute printer pixel placement and a detached DIB without opening a
// printer, touching a document, or submitting a job. Invalid or excessive
// inputs fail without partial output; the caller serializes its snapshots.
[[nodiscard]] std::expected<WindowsPrintRaster, std::string>
prepare_windows_print_raster(const WindowsRasterRequest&);

// Stateless single-entry API; independent input snapshots may be processed
// concurrently, and no borrowed data is retained after execute returns.
class WindowsRasterPreparation final {
  public:
    [[nodiscard]] std::expected<WindowsPrintRaster, std::string>
    execute(const WindowsRasterRequest&) const;
};
} // namespace congregation::native
