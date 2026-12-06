#include <Application/MainWindow.h>
namespace ii::gui { struct TextInputRevision; }
#include <iiGUI/WidgetState.h>
#include <algorithm>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
void check(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
template<class T> T take(ii::core::Result<T> value) {
    if(!value) { if(value.error().cause) std::rethrow_exception(value.error().cause); throw std::runtime_error(value.error().message); }
    return std::move(*value);
}
void good(ii::core::Result<void> value) {
    if(!value) { if(value.error().cause) std::rethrow_exception(value.error().cause); throw std::runtime_error(value.error().message); }
}
ii::gui::Widget widget(const std::shared_ptr<ii::gui::detail::WidgetState>& tree,std::string_view suffix) {
    const auto nodes=take(tree->snapshots());
    const auto found=std::ranges::find_if(nodes,[&](const auto& node){return node.id.ends_with(suffix);});
    if(found==nodes.end()) throw std::runtime_error("confirmation widget missing: "+std::string(suffix));
    return take(tree->find(found->id));
}
}
int main(int argc,char** argv) try {
    check(argc==2,"view resources required");
    auto tree=std::make_shared<ii::gui::detail::WidgetState>([](ii::runtime::Task task){task();});
    auto host=take(tree->content_host({},"host",{1200,720}));
    congregation::native::MainWindow window; window.set_assets(argv[1]);
    congregation::ui::EditorBackend* model=nullptr;
    auto action=congregation::ui::Action::quit;
    good(host.set_content([&](auto& builder){
        return window.build_content(builder,{},[&](auto& scope){
            model=&scope.backend_0;
            model->perform=[&](auto value) { action=value; model->close_document_confirmation.set(false);
                                             model->replace_document_confirmation.set(false); };
        });
    }));
    check(model!=nullptr,"main window did not bind its view model");
    model->licensed.set(true); model->needs_license.set(false);
    using congregation::ui::Action;
    for(const auto& item : {std::pair{".action-0",Action::save_before_close},
                            std::pair{".action-1",Action::discard_before_close},
                            std::pair{".action-2",Action::cancel_close_document}}) {
        model->close_document_message.set("Save changes to test.iisc before closing?");
        model->close_document_confirmation.set(true);
        (void)take(tree->drawing_snapshot({1200,720}));
        check(take(widget(tree,"/close-document-confirmation").snapshot()).opened,"close confirmation did not open");
        action=Action::quit;
        good(widget(tree,std::string("/close-document-confirmation")+item.first).activate());
        check(action==item.second,"close confirmation delivered the wrong decision");
    }
    for(const auto& item : {std::pair{".action-0",Action::confirm_document_replacement},
                            std::pair{".action-1",Action::cancel_document_replacement}}) {
        model->replace_document_message.set("Replace test.iisc?");
        model->replace_document_confirmation.set(true);
        (void)take(tree->drawing_snapshot({1200,720}));
        check(take(widget(tree,"/replace-document-confirmation").snapshot()).opened,"replacement confirmation did not open");
        action=Action::quit;
        good(widget(tree,std::string("/replace-document-confirmation")+item.first).activate());
        check(action==item.second,"replacement confirmation delivered the wrong decision");
    }
    auto choice=std::make_shared<congregation::ui::GlobalApplicationMenuEntry>();
    choice->id="png"; choice->label="PNG";
    std::string selected;
    choice->command=[&] { selected="png"; };
    model->open_as_formats.set({choice});
    good(widget(tree,"/open-as-format-menu").open_at(40,60));
    (void)take(tree->drawing_snapshot({1200,720}));
    good(widget(tree,"/open-as-format-choice").activate());
    check(selected=="png","open-as format selection did not deliver its selected format");
    model->duplicate_name.set("복사본");
    model->duplicate_merged.set(false);
    model->duplicate_dialog_open.set(true);
    (void)take(tree->drawing_snapshot({1200,720}));
    check(take(widget(tree,"/duplicate-dialog").snapshot()).opened,"duplicate dialog did not open");
    good(widget(tree,"/duplicate-merged").activate());
    check(model->duplicate_merged.get(),"duplicate merge option was not bound");
    action=Action::quit;
    good(widget(tree,"/duplicate-confirm").activate());
    check(action==Action::confirm_image_duplicate,"duplicate confirmation did not reach the owner");
    action=Action::quit;
    good(widget(tree,"/duplicate-cancel").activate());
    check(action==Action::cancel_image_duplicate,"duplicate cancellation did not reach the owner");
    model->duplicate_dialog_open.set(false);
    model->pattern_preset_name.set("반복 무늬"); model->pattern_preset_open.set(true);
    (void)take(tree->drawing_snapshot({1200,720}));
    check(take(widget(tree,"/pattern-preset-sheet").snapshot()).opened,"pattern name sheet did not open");
    action=Action::quit;
    good(widget(tree,"/pattern-preset-confirm").activate());
    check(action==Action::confirm_define_pattern_preset,"pattern confirmation did not reach the owner");
    action=Action::quit;
    good(widget(tree,"/pattern-preset-cancel").activate());
    check(action==Action::cancel_define_pattern_preset,"pattern cancellation did not reach the owner");
    model->pattern_preset_open.set(false);
    model->shape_preset_name.set("나의 도형"); model->shape_preset_open.set(true);
    (void)take(tree->drawing_snapshot({1200,720}));
    check(take(widget(tree,"/shape-preset-sheet").snapshot()).opened,"shape name sheet did not open");
    action=Action::quit;
    good(widget(tree,"/shape-preset-confirm").activate());
    check(action==Action::confirm_define_custom_shape_preset,"shape confirmation did not reach the owner");
    action=Action::quit;
    good(widget(tree,"/shape-preset-cancel").activate());
    check(action==Action::cancel_define_custom_shape_preset,"shape cancellation did not reach the owner");
    model->shape_preset_open.set(false);
    // The same number sheet is used by selection and layer commands. Its
    // owner-provided labels must update visually and for assistive technology.
    model->selection_resize_sheet_title.set("Defringe");
    model->selection_resize_input_accessibility.set("Defringe width in pixels");
    model->selection_resize_title.set("Width");
    model->selection_resize_radius.set("2");
    model->selection_resize_open.set(true);
    const auto defringe_drawing=take(tree->drawing_snapshot({1200,720}));
    const auto defringe_sheet=take(widget(tree,"/selection-resize-sheet").snapshot());
    const auto defringe_input=take(widget(tree,"/selection-resize-radius").snapshot());
    const auto shows=[&](std::string_view value) {
        const auto in=[&](const auto& texts) { return std::ranges::any_of(texts,[&](const auto& text) { return text.text==value; }); };
        return in(defringe_drawing.texts) || std::ranges::any_of(defringe_drawing.overlays,[&](const auto& overlay) { return in(overlay.texts); });
    };
    check(defringe_sheet.opened && defringe_sheet.accessibility_name=="Defringe" &&
          defringe_input.accessibility_name=="Defringe width in pixels" && shows("Defringe") && shows("Width"),
          "the defringe sheet did not expose its current title and input purpose");
    action=Action::quit;
    good(widget(tree,"/selection-resize-confirm").activate());
    check(action==Action::confirm_selection_resize,"defringe confirmation did not reach the owner");
    model->selection_resize_open.set(false);
    model->pixel_ratio_name.set("작업용"); model->pixel_ratio_factor.set("1.25");
    model->pixel_ratio_custom_open.set(true);
    (void)take(tree->drawing_snapshot({1200,720}));
    check(take(widget(tree,"/pixel-ratio-custom-sheet").snapshot()).opened,"pixel ratio sheet did not open");
    action=Action::quit;
    good(widget(tree,"/pixel-ratio-confirm").activate());
    check(action==Action::confirm_pixel_aspect_custom,"pixel ratio confirmation did not reach the owner");
    action=Action::quit;
    good(widget(tree,"/pixel-ratio-cancel").activate());
    check(action==Action::cancel_pixel_aspect_custom,"pixel ratio cancellation did not reach the owner");
    model->pixel_ratio_custom_open.set(false);
    for(const auto& item : {std::pair{".action-0",Action::append_pixel_aspect_defaults},
                            std::pair{".action-1",Action::replace_pixel_aspect_defaults},
                            std::pair{".action-2",Action::cancel_pixel_aspect_reset}}) {
        model->pixel_ratio_reset_open.set(true);
        (void)take(tree->drawing_snapshot({1200,720}));
        check(take(widget(tree,"/pixel-ratio-reset-confirmation").snapshot()).opened,"pixel ratio reset did not open");
        action=Action::quit;
        good(widget(tree,std::string("/pixel-ratio-reset-confirmation")+item.first).activate());
        check(action==item.second,"pixel ratio reset delivered the wrong decision");
        model->pixel_ratio_reset_open.set(false);
    }
    for(const auto& item : {std::pair{".action-0",Action::confirm_purge_histories},
                            std::pair{".action-1",Action::cancel_purge_histories}}) {
        model->purge_histories_confirmation.set(true);
        const auto drawing=take(tree->drawing_snapshot({1200,720}));
        check(take(widget(tree,"/purge-histories-confirmation").snapshot()).opened,
              "multi-document history confirmation did not open");
        const auto contains=[&](std::string_view value) {
            const auto in=[&](const auto& texts) { return std::ranges::any_of(texts,[&](const auto& text) { return text.text==value; }); };
            return in(drawing.texts) || std::ranges::any_of(drawing.overlays,[&](const auto& overlay) { return in(overlay.texts); });
        };
        check(contains("Purge Undo and Histories?") &&
              contains("Undo and redo histories for all open documents will be permanently removed."),
              "purge confirmation did not state the shared history scope");
        action=Action::quit;
        good(widget(tree,std::string("/purge-histories-confirmation")+item.first).activate());
        check(action==item.second,"history confirmation delivered the wrong decision");
        model->purge_histories_confirmation.set(false);
    }
    for(const auto& item : {std::pair{".action-0",Action::confirm_purge_all},
                            std::pair{".action-1",Action::cancel_purge_all}}) {
        model->purge_all_confirmation.set(true);
        const auto drawing=take(tree->drawing_snapshot({1200,720}));
        check(take(widget(tree,"/purge-all-confirmation").snapshot()).opened,
              "Purge All confirmation did not open");
        const auto contains=[&](std::string_view value) {
            const auto in=[&](const auto& texts) { return std::ranges::any_of(texts,[&](const auto& text) { return text.text==value; }); };
            return in(drawing.texts) || std::ranges::any_of(drawing.overlays,[&](const auto& overlay) { return in(overlay.texts); });
        };
        check(contains("Purge All?") &&
              contains("Undo and redo histories for all open documents will be permanently removed. Copied image and video preview caches will also be cleared."),
              "Purge All confirmation did not state its complete scope");
        action=Action::quit;
        good(widget(tree,std::string("/purge-all-confirmation")+item.first).activate());
        check(action==item.second,"Purge All confirmation delivered the wrong decision");
        model->purge_all_confirmation.set(false);
    }
    choice=std::make_shared<congregation::ui::GlobalApplicationMenuEntry>();
    choice->id="custom"; choice->label="작업용"; selected.clear();
    choice->command=[&] { selected="custom"; };
    model->pixel_ratio_delete_choices.set({choice});
    good(widget(tree,"/pixel-ratio-delete-menu").open_at(40,60));
    (void)take(tree->drawing_snapshot({1200,720}));
    good(widget(tree,"/pixel-ratio-delete-choice").activate());
    check(selected=="custom","pixel ratio deletion did not deliver its chosen identity");
    std::cout<<"DOCUMENT_CONFIRM_VIEW_OK\n"; return 0;
} catch(const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
