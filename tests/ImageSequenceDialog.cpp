#include <Application/VideoImportDialog.h>
#include <algorithm>
#include <stdexcept>
#include <string_view>
namespace {
void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
}
// The chooser description is a detached value; this test opens no dialog.
int main() {
    const auto options=congregation::native::video_import_dialog_options("/chosen");
    check(options.mode==ii::gui::FileDialogMode::open && options.multiple && options.initial_directory=="/chosen",
          "The video picker does not accept an explicit image sequence");
    check(!options.filters.empty(),"The video picker has no formats");
    const auto& visible=options.filters.front().extensions;
    for (const std::string_view ext : {"mp4","mov","mkv","png","jpg","webp","tiff"})
        check(std::ranges::find(visible,ext)!=visible.end(),"A supported video or image type is hidden");
}
