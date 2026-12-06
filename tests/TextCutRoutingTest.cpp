#include <Application/TextCutRouting.h>
#include <stdexcept>
#include <string>
#include <vector>

using namespace congregation::native;

int main()
{
    ii::gui::WidgetSnapshot editor{};
    editor.kind = ii::gui::WidgetKind::input_field;
    editor.id = "field";
    editor.text = "A😀BC";
    editor.focused = true;
    editor.text_input = true;
    editor.text_selection = {1, 2}; // The emoji occupies two UTF-16 code units.
    std::vector<std::string> calls;
    const auto rejected = route_text_cut(editor,
        [&](const ii::gui::ClipboardContent& content) -> ii::core::Result<void> {
            if (content.text != "😀") throw std::runtime_error("incorrect Unicode clipboard text");
            calls.emplace_back("write");
            return ii::core::fail(ii::core::ErrorCode::failed, "clipboard unavailable");
        },
        [&](const ii::gui::WidgetInput&) -> ii::core::Result<void> {
            calls.emplace_back("edit"); return {};
        });
    if (rejected || calls != std::vector<std::string>{"write"})
        throw std::runtime_error("clipboard failure must prevent the text edit");
    calls.clear();
    const auto accepted = route_text_cut(editor,
        [&](const ii::gui::ClipboardContent& content) -> ii::core::Result<void> {
            if (content.text != "😀") throw std::runtime_error("incorrect Unicode clipboard text");
            calls.emplace_back("write"); return {};
        },
        [&](const ii::gui::WidgetInput& input) -> ii::core::Result<void> {
            if (input.target != "field" || input.kind != ii::gui::WidgetInputKind::text || !input.text_service)
                throw std::runtime_error("text cut did not retain its protected target");
            calls.emplace_back("edit"); return {};
        });
    if (!accepted || !*accepted || calls != std::vector<std::string>({"write", "edit"}))
        throw std::runtime_error("text cut must write before editing");
    calls.clear();
    editor.password = true;
    const auto protected_target = route_text_cut(editor,
        [&](const ii::gui::ClipboardContent&) -> ii::core::Result<void> { calls.emplace_back("write"); return {}; },
        [&](const ii::gui::WidgetInput&) -> ii::core::Result<void> { calls.emplace_back("edit"); return {}; });
    if (!protected_target || *protected_target || !calls.empty())
        throw std::runtime_error("protected text must not be cut or copied");
}
