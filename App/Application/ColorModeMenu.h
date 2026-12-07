#pragma once
#include "Workspace/EditorBackend.h"
#include <Document/ColorEncoding.h>
#include <iiGUI>
#include <algorithm>
#include <functional>
#include <optional>
#include <span>

namespace congregation::native {
// Immutable menu projection; no callback owns a document or color profile.
struct ColorModeMenuState final {
    bool available=false;
    iiSharedCanvas::DocumentColorModel model=iiSharedCanvas::DocumentColorModel::Rgb;
    iiSharedCanvas::DocumentSampleDepth depth=iiSharedCanvas::DocumentSampleDepth::U8;
    bool operator==(const ColorModeMenuState&) const = default;
};

inline void configure_color_mode_menu(std::span<ii::gui::AppMenuItem> menu,
    const std::function<void(ui::Action)>& dispatch,ColorModeMenuState state)
{
    using M=iiSharedCanvas::DocumentColorModel;
    using D=iiSharedCanvas::DocumentSampleDepth;
    for (auto& parent:menu) {
        if (parent.id!="image-mode" || parent.separator) {
            if (!parent.children.empty()) configure_color_mode_menu(parent.children,dispatch,state);
            continue;
        }
        const auto placeholder=std::ranges::find(parent.children,"image-mode-unavailable",&ii::gui::AppMenuItem::id);
        if (placeholder!=parent.children.end()) {
            parent.children.erase(placeholder);
            parent.children.push_back({.id="image-mode-bitmap",.title="Bitmap…",.enabled=false});
            parent.children.push_back({.id="image-mode-grayscale",.title="Grayscale",.enabled=false});
            parent.children.push_back({.id="image-mode-duotone",.title="Duotone…",.enabled=false});
            parent.children.push_back({.id="image-mode-indexed",.title="Indexed Color…",.enabled=false});
            parent.children.push_back({.id="image-mode-rgb",.title="RGB Color",.enabled=false});
            parent.children.push_back({.id="image-mode-cmyk",.title="CMYK Color",.enabled=false});
            parent.children.push_back({.id="image-mode-lab",.title="Lab Color",.enabled=false});
            parent.children.push_back({.id="image-mode-multichannel",.title="Multichannel",.enabled=false});
            parent.children.push_back({.separator=true});
            parent.children.push_back({.id="image-depth-8",.title="8 Bits/Channel",.enabled=false});
            parent.children.push_back({.id="image-depth-16",.title="16 Bits/Channel",.enabled=false});
            parent.children.push_back({.id="image-depth-32",.title="32 Bits/Channel",.enabled=false});
        }
        for (auto& item:parent.children) {
            std::optional<ui::Action> action;
            bool checked=false,compatible=true;
            if (item.id=="image-mode-grayscale") {action=ui::Action::image_mode_grayscale;checked=state.model==M::Gray;}
            else if (item.id=="image-mode-rgb") {action=ui::Action::image_mode_rgb;checked=state.model==M::Rgb;}
            else if (item.id=="image-mode-cmyk") {action=ui::Action::image_mode_cmyk;checked=state.model==M::Cmyk;compatible=state.depth!=D::F32;}
            else if (item.id=="image-mode-lab") {action=ui::Action::image_mode_lab;checked=state.model==M::Lab;compatible=state.depth!=D::F32;}
            else if (item.id=="image-mode-multichannel") {action=ui::Action::image_mode_multichannel;checked=state.model==M::Multichannel;compatible=state.depth!=D::F32;}
            else if (item.id=="image-depth-8") {action=ui::Action::image_depth_8;checked=state.depth==D::U8;compatible=state.depth!=D::F32;}
            else if (item.id=="image-depth-16") {action=ui::Action::image_depth_16;checked=state.depth==D::U16;compatible=state.depth!=D::F32;}
            else if (item.id=="image-depth-32") {action=ui::Action::image_depth_32;checked=state.depth==D::F32;compatible=state.model==M::Gray || state.model==M::Rgb;}
            if (!action) continue;
            item.checked=checked;item.enabled=state.available && compatible && bool(dispatch);
            item.triggered=item.enabled ? std::function<void()>{[dispatch,value=*action] {dispatch(value);}} : std::function<void()>{};
        }
    }
}
} // namespace congregation::native
