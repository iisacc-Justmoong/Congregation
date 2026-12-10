#pragma once
#include <expected>
#include <string>
#include <string_view>

namespace congregation::native {
enum class CupsServerEncryption { if_requested, never, required, always };
// Detached settings and a caller-selected connection timeout. The caller owns
// configuration policy and explicitly supplies the values for each connection.
struct CupsServerSettings final {
    std::string host;
    int port;
    CupsServerEncryption encryption;
    int timeout_ms;
};
// The owner separately grants access to the process's CUPS client defaults.
// The timeout is copied into the detached result and used for a later call.
struct CupsServerDefaultsRequest final { int timeout_ms; bool allow_system_query = false; };
// Unique ownership of one explicitly opened CUPS server connection. Moving
// transfers the handle; destruction closes it and never submits a print job.
class CupsServerConnection final {
  public:
    CupsServerConnection(const CupsServerConnection&)=delete;
    CupsServerConnection& operator=(const CupsServerConnection&)=delete;
    CupsServerConnection(CupsServerConnection&&) noexcept;
    CupsServerConnection& operator=(CupsServerConnection&&)=delete;
    ~CupsServerConnection();
    [[nodiscard]] void* connection() const noexcept { return connection_; }
  private:
    CupsServerConnection()=default;
    friend std::expected<CupsServerConnection,std::string_view> connect_cups_server(const CupsServerSettings&);
    void* connection_=nullptr;
};

// Explicitly read the current CUPS client defaults without opening a server or
// creating a job. A denied or invalid request performs no system query.
[[nodiscard]] std::expected<CupsServerSettings,std::string_view>
cups_server_defaults(const CupsServerDefaultsRequest&);
// Connect using only the supplied settings and apply the same timeout to each
// subsequent read and write. The external owner schedules blocking operations.
[[nodiscard]] std::expected<CupsServerConnection,std::string_view> connect_cups_server(const CupsServerSettings&);
} // namespace congregation::native
