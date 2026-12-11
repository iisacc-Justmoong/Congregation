#include <Application/SocietyContainerDialog.h>
#include <stdexcept>

// Inspect the actual chooser options without opening an operating-system UI.
int main()
{
    const auto options=congregation::native::society_container_dialog_options();
    if (options.mode!=ii::gui::FileDialogMode::directory || options.multiple || !options.filters.empty())
        throw std::runtime_error("Society recovery must select one ordinary directory");
}
