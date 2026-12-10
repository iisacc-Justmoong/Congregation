#include "PrintCupsServer.h"
#include <cups/cups.h>
#include <cstring>
#include <new>
#include <sys/socket.h>
#include <utility>

namespace congregation::native {
namespace {
// Map the detached policy to CUPS explicitly; unknown enum values are not
// silently converted into an insecure fallback.
std::expected<http_encryption_t,std::string_view> encryption(CupsServerEncryption value) noexcept {
    switch (value) {
    case CupsServerEncryption::if_requested:return HTTP_ENCRYPTION_IF_REQUESTED;
    case CupsServerEncryption::never:return HTTP_ENCRYPTION_NEVER;
    case CupsServerEncryption::required:return HTTP_ENCRYPTION_REQUIRED;
    case CupsServerEncryption::always:return HTTP_ENCRYPTION_ALWAYS;
    }
    return std::unexpected("Unknown CUPS encryption policy");
}
}
CupsServerConnection::CupsServerConnection(CupsServerConnection&& other) noexcept
    : connection_(std::exchange(other.connection_,nullptr)) {}
CupsServerConnection::~CupsServerConnection() { if (connection_) httpClose(static_cast<http_t*>(connection_)); }

std::expected<CupsServerSettings,std::string_view> cups_server_defaults(const CupsServerDefaultsRequest& request) {
    if (!request.allow_system_query) return std::unexpected("CUPS defaults query was not authorized");
    const int timeout_ms=request.timeout_ms;
    if (timeout_ms<=0 || timeout_ms>120000) return std::unexpected("Invalid CUPS connection timeout");
    const char* host=cupsServer();
    const int port=ippPort();
    if (!host || !*host || ::strnlen(host,1025)>1024 || port<=0 || port>65535)
        return std::unexpected("Invalid CUPS system server settings");
    CupsServerEncryption policy;
    switch (cupsEncryption()) {
    case HTTP_ENCRYPTION_IF_REQUESTED:policy=CupsServerEncryption::if_requested;break;
    case HTTP_ENCRYPTION_NEVER:policy=CupsServerEncryption::never;break;
    case HTTP_ENCRYPTION_REQUIRED:policy=CupsServerEncryption::required;break;
    case HTTP_ENCRYPTION_ALWAYS:policy=CupsServerEncryption::always;break;
    default:return std::unexpected("Unknown CUPS system encryption policy");
    }
    try { return CupsServerSettings{host,port,policy,timeout_ms}; }
    catch (const std::bad_alloc&) { return std::unexpected("Insufficient memory to read CUPS settings"); }
}

std::expected<CupsServerConnection,std::string_view> connect_cups_server(const CupsServerSettings& settings) {
    const auto policy=encryption(settings.encryption);
    if (!policy || settings.host.empty() || settings.host.size()>1024 || settings.host.find('\0')!=std::string::npos ||
        settings.port<=0 || settings.port>65535 || settings.timeout_ms<=0 || settings.timeout_ms>120000)
        return std::unexpected("Invalid CUPS server settings");
    auto* connection=httpConnect2(settings.host.c_str(),settings.port,nullptr,AF_UNSPEC,*policy,1,settings.timeout_ms,nullptr);
    if (!connection) return std::unexpected("Cannot connect to the CUPS server");
    // Connection timeout alone does not bound subsequent reads or writes.
    // No callback or retained caller data is installed on the HTTP object.
    httpSetTimeout(connection,settings.timeout_ms/1000.0,nullptr,nullptr);
    CupsServerConnection result;result.connection_=connection;return result;
}
} // namespace congregation::native
