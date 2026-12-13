#pragma once

#include <iiGUI>

namespace congregation::native {
// Describe a single directory selection without opening a window or accessing
// the filesystem. The recovery worker validates the selected container later.
[[nodiscard]] inline ii::gui::FileDialogOptions society_container_dialog_options()
{
    ii::gui::FileDialogOptions options;
    options.mode=ii::gui::FileDialogMode::directory;
    options.title="Choose an existing Society container";
    return options;
}
} // namespace congregation::native
