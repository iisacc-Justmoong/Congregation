#include "TextCutRouting.h"

namespace congregation::native {
ii::core::Result<bool> route_text_cut(
    const ii::gui::WidgetSnapshot& editor,
    const std::function<ii::core::Result<void>(const ii::gui::ClipboardContent&)>& write,
    const std::function<ii::core::Result<void>(const ii::gui::WidgetInput&)>& deliver)
{
    if (!write || !deliver)
        return ii::core::fail(ii::core::ErrorCode::invalid_argument, "Text cut requires clipboard and input ports");
    auto prepared = ii::gui::NativeTextEditActionSink{}.execute(editor, ii::gui::EditAction::cut, nullptr);
    if (!prepared) return std::unexpected(prepared.error());
    if (!*prepared) return false;
    const auto& plan = **prepared;
    if (plan.clipboard_write) {
        auto written = write(*plan.clipboard_write);
        if (!written) return std::unexpected(written.error());
    }
    if (plan.input) {
        auto delivered = deliver(*plan.input);
        if (!delivered) return std::unexpected(delivered.error());
    }
    return true;
}
} // namespace congregation::native
