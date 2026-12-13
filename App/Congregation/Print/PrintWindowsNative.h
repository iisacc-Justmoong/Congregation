#pragma once
#include "PrintWindowsSubmit.h"

namespace congregation::native {
// Submit through the caller-owned, already configured Windows printer DC.
// The adapter does not select or open a default printer. It checks that the
// DC still matches the detached page and reports uncertain failures with the
// job ID and cleanup responsibility retained by the caller.
[[nodiscard]] WindowsSubmissionResult submit_windows_raster(const WindowsSubmitRequest&) noexcept;
} // namespace congregation::native
