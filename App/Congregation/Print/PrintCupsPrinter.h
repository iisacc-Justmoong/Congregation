#pragma once
#include "PrintCupsSubmit.h"
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace congregation::native {
// CUPS reports physical media in hundredths of a millimeter. These values and
// device options are detached snapshots; the application decides orientation,
// layout and color policy before authorizing a separate print submission.
struct CupsMediaSnapshot final {
    std::string name;
    int width=0,length=0,left=0,top=0,right=0,bottom=0;
};
struct CupsOpenRequest final {
    void* server;
    std::string name,instance;
    bool use_default;
    int timeout_ms;
};
// A duplex query borrows one previously captured media value and the selected
// destination's live handles. The owner explicitly grants the read and keeps
// all data alive and serialized while the potentially blocking query runs.
struct CupsDuplexMediaRequest final {
    void* connection;
    void* destination;
    void* information;
    const CupsMediaSnapshot& current;
    bool allow_read;
};

// Unique ownership of the destination, its connection and capability data.
// A move transfers all handles; destruction closes only those handles and
// never submits or cancels a job. Callers serialize use of the connection.
class CupsPrinterDevice final {
  public:
    CupsPrinterDevice(const CupsPrinterDevice&)=delete;
    CupsPrinterDevice& operator=(const CupsPrinterDevice&)=delete;
    CupsPrinterDevice(CupsPrinterDevice&&) noexcept;
    CupsPrinterDevice& operator=(CupsPrinterDevice&&)=delete;
    ~CupsPrinterDevice();
    [[nodiscard]] void* connection() const noexcept { return connection_; }
    [[nodiscard]] void* destination() const noexcept { return destination_; }
    [[nodiscard]] void* information() const noexcept { return information_; }
    [[nodiscard]] const std::string& name() const noexcept { return name_; }
    [[nodiscard]] const std::string& instance() const noexcept { return instance_; }
    [[nodiscard]] const std::vector<CupsOption>& options() const noexcept { return options_; }
    [[nodiscard]] const CupsMediaSnapshot& media() const noexcept { return media_; }
  private:
    CupsPrinterDevice()=default;
    friend std::expected<CupsPrinterDevice,std::string_view> open_cups_printer(const CupsOpenRequest&);
    void* destination_=nullptr;
    void* connection_=nullptr;
    void* information_=nullptr;
    std::string name_,instance_;
    std::vector<CupsOption> options_;
    CupsMediaSnapshot media_;
};

// Resolve a default or explicitly named destination using a caller-owned
// server connection, then capture its settings and selected media. This is a
// bounded, potentially blocking device query and must be scheduled externally.
// Failures release all acquired handles and do not create a print job.
[[nodiscard]] std::expected<CupsPrinterDevice,std::string_view> open_cups_printer(const CupsOpenRequest&);
// Look up the exact selected paper in its duplex configuration. A different
// paper size, unsupported duplex or malformed margins fails atomically; the
// original media and destination settings are never modified.
[[nodiscard]] std::expected<CupsMediaSnapshot,std::string_view>
query_cups_duplex_media(const CupsDuplexMediaRequest&);
} // namespace congregation::native
