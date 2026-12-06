#include "PrintWindowsCleanup.h"
#include <windows.h>

namespace congregation::native {
WindowsPrintCleanupResult cleanup_windows_print(const WindowsPrintCleanupRequest& request) noexcept {
    if (!request.authorize_abort || !request.device) return {false,false};
    return {true,AbortDoc(static_cast<HDC>(request.device))>0};
}
} // namespace congregation::native
