#pragma once

namespace congregation::native {
// This is an explicit abort authority over a caller-owned printer DC. The
// handle must remain alive and exclusively owned throughout the call.
struct WindowsPrintCleanupRequest final { void* device;bool authorize_abort; };
struct WindowsPrintCleanupResult final { bool attempted;bool succeeded; };
// Request one abort without retry. Success only reports the driver's response;
// it does not prove that no paper was already printed or accepted by a spooler.
[[nodiscard]] WindowsPrintCleanupResult cleanup_windows_print(const WindowsPrintCleanupRequest&) noexcept;
} // namespace congregation::native
