#pragma once
#include "PrintWindowsRaster.h"
#include <expected>
#include <string>
#include <string_view>

namespace congregation::native {
// The caller uniquely owns a configured printer DC. Moving transfers that
// ownership; destruction releases only this DC, never the printer or a job.
// Accessors expose immutable data and do not invoke another execution object.
class WindowsPrinterDevice final {
  public:
    WindowsPrinterDevice(const WindowsPrinterDevice&)=delete;
    WindowsPrinterDevice& operator=(const WindowsPrinterDevice&)=delete;
    WindowsPrinterDevice(WindowsPrinterDevice&&) noexcept;
    WindowsPrinterDevice& operator=(WindowsPrinterDevice&&)=delete;
    ~WindowsPrinterDevice();
    [[nodiscard]] void* device() const noexcept { return device_; }
    [[nodiscard]] bool one_copy_confirmed() const noexcept { return device_!=nullptr; }
    [[nodiscard]] const std::wstring& name() const noexcept { return name_; }
    [[nodiscard]] const WindowsPrintMetrics& metrics() const noexcept { return metrics_; }
    [[nodiscard]] ii::print::Size paper() const noexcept { return paper_; }
    [[nodiscard]] ii::print::Margins margins() const noexcept { return margins_; }
  private:
    WindowsPrinterDevice()=default;
    friend std::expected<WindowsPrinterDevice,std::string_view> open_windows_printer(std::wstring_view);
    std::wstring name_;
    void* device_=nullptr;
    WindowsPrintMetrics metrics_{};
    ii::print::Size paper_{};
    ii::print::Margins margins_{};
};

// The caller separately grants this read-only operating-system query. No
// dialog is shown and no job is created; the result is detached data.
struct WindowsDefaultPrinterRequest final { bool allow_system_query = false; };
[[nodiscard]] std::expected<std::wstring,std::string_view>
default_windows_printer(const WindowsDefaultPrinterRequest&);
// Open the specifically named printer, preserve its driver settings, and ask
// the driver to normalize exactly one copy. If that cannot be confirmed or
// physical metrics are invalid, all temporary handles are released and the
// request fails without submitting a document. The owner serializes use of the
// returned DC and controls its lifetime and any later job cancellation.
[[nodiscard]] std::expected<WindowsPrinterDevice,std::string_view> open_windows_printer(std::wstring_view);
} // namespace congregation::native
