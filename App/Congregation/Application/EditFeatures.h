#pragma once

namespace congregation::native {
// Report the actual linked artwork build's video-import capability. This
// compile-time query owns no state, performs no I/O and is safe on any thread.
[[nodiscard]] bool edit_video_import_available() noexcept;
}
