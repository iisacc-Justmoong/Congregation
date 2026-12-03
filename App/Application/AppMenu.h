#pragma once

#include "Workspace/EditorBackend.h"
#include "RulerCommands.h"
#include <iiGUI>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace congregation::native {

// Update a leaf in the owner-thread menu snapshot without replacing callbacks.
// Returns false for unknown IDs, separators and submenu containers.
[[nodiscard]] inline bool set_menu_checked(std::span<ii::gui::AppMenuItem> menu,
                                           std::string_view id, bool checked)
{
    for (auto& item : menu) {
        if (item.id == id && !item.separator && item.children.empty()) {
            item.checked = checked;
            return true;
        }
        if (set_menu_checked(item.children, id, checked)) return true;
    }
    return false;
}

// Text editors own their selection, clipboard and history. An application
// menu callback must not apply these commands to the artwork while an editor
// has focus; callers may instead forward supported text operations below.
[[nodiscard]] constexpr bool menu_action_respects_text_focus(ui::Action action) noexcept
{
    using ui::Action;
    return action == Action::undo || action == Action::redo || action == Action::toggle_last_state ||
           action == Action::select_all || action == Action::reselect || action == Action::copy ||
           action == Action::paste || action == Action::invert_selection;
}

// A native menu accelerator can arrive before the focused widget sees the
// key event. Convert text-editing commands into the widget protocol so the
// owning mount can deliver them without changing the canvas selection.
[[nodiscard]] inline std::optional<ii::gui::WidgetInput> text_input_for_menu_action(ui::Action action)
{
    if (action == ui::Action::select_all)
        return ii::gui::WidgetInput{.kind = ii::gui::WidgetInputKind::key_down,
                                    .key = ii::gui::WidgetKey::select_all};
    return std::nullopt;
}

// The platform owns the macOS application menu; this list contains only
// application-provided menus, shared by native desktop hosts.
inline std::vector<ii::gui::AppMenuItem> application_menu(std::function<void(ui::Action)> dispatch)
{
    using ui::Action;
    using ii::gui::AppMenuItem;
    using ii::gui::AppShortcut;
    auto item = [dispatch](std::string id, std::string title, Action action, std::string key = {}, bool shift = false, bool alt = false) {
        ii::gui::AppMenuItem result{.id = std::move(id), .title = std::move(title)};
        if (!key.empty()) result.shortcut = ii::gui::AppShortcut{.key = std::move(key), .alt = alt, .shift = shift};
        result.triggered = [dispatch, action] { if (dispatch) dispatch(action); };
        return result;
    };
    // A pending command can display a shortcut hint and has no action to dispatch.
    const auto pending_command = [](std::string id, std::string title, std::optional<AppShortcut> shortcut = {}) {
        return AppMenuItem{.id = std::move(id), .title = std::move(title), .enabled = false,
                           .shortcut = std::move(shortcut)};
    };
    // Timeline shortcuts use bare characters and are dispatched by the
    // focused widget route rather than as native global key equivalents.
    const auto timeline_item = [&item](std::string id, std::string title, Action action, std::string key) {
        auto result = item(std::move(id), std::move(title), action);
        result.shortcut = AppShortcut{.key = std::move(key), .meta = false};
        return result;
    };
    // Native hosts build submenus from rows with children. Show an inactive
    // status row while the submenu's commands are pending.
    const auto pending_submenu = [&pending_command](std::string id, std::string title) {
        auto status = pending_command(id + "-unavailable", "No commands available");
        return AppMenuItem{.id = std::move(id), .title = std::move(title), .children = {std::move(status)}};
    };
    const AppMenuItem separator{.separator = true};
    const auto rulers = rulers_command();
    std::vector<ii::gui::AppMenuItem> menus{
        {.id="file", .title="File", .children={
            item("new", "New document…", Action::new_document, "n"),
            item("add-canvas", "Add canvas…", Action::add_canvas),
            item("open", "Open…", Action::open, "o"),
            pending_command("open-as", "Open As…", AppShortcut{.key="o", .alt=true, .shift=true}),
            pending_submenu("open-recent", "Open Recent"),
            separator,
            pending_command("close", "Close", AppShortcut{.key="w"}),
            pending_command("close-all", "Close All", AppShortcut{.key="w", .alt=true}),
            pending_command("close-others", "Close Others", AppShortcut{.key="p", .alt=true}),
            item("save", "Save", Action::save, "s"),
            item("save-as", "Save As…", Action::save_as, "s", true),
            pending_command("save-copy", "Save a Copy…", AppShortcut{.key="s", .alt=true}),
            // The macOS native menu uses the F12 function-key character for this hint.
            pending_command("revert", "Revert", AppShortcut{.key="\uF70F", .meta=false}),
            separator,
            {.id="export-menu", .title="Export", .children={
                item("export", "Export…", Action::export_document),
            }},
            separator,
            item("place-embedded", "Place Embedded…", Action::image),
            pending_command("place-linked", "Place Linked…"),
            separator,
            pending_submenu("automate", "Automate"),
            pending_submenu("scripts", "Scripts"),
            pending_submenu("import", "Import"),
            separator,
            pending_command("file-info", "File Info…", AppShortcut{.key="i", .alt=true, .shift=true}),
            separator,
            pending_command("print", "Print…", AppShortcut{.key="p"}),
            pending_command("print-one-copy", "Print One Copy", AppShortcut{.key="p", .alt=true, .shift=true}),
        }},
        {.id="edit", .title="Edit", .children={
            item("undo", "Undo", Action::undo, "z"),
            item("redo", "Redo", Action::redo, "z", true),
            item("toggle-last-state", "Toggle Last State", Action::toggle_last_state, "z", false, true),
            separator,
            pending_command("fade", "Fade…", AppShortcut{.key="f", .shift=true}),
            separator,
            pending_command("cut", "Cut", AppShortcut{.key="x"}),
            // Clipboard keys are handled by the focused text or canvas input path.
            item("copy", "Copy", Action::copy),
            item("copy-merged", "Copy Merged", Action::copy),
            item("paste", "Paste", Action::paste),
            pending_submenu("paste-special", "Paste Special"),
            pending_command("clear", "Clear"),
            separator,
            pending_command("search", "Search", AppShortcut{.key="f"}),
            pending_command("check-spelling", "Check Spelling…"),
            pending_command("find-replace-text", "Find and Replace Text…"),
            separator,
            // The macOS menu hint uses the F5 function-key character.
            pending_command("fill", "Fill…", AppShortcut{.key="\uF708", .shift=true, .meta=false}),
            pending_command("stroke", "Stroke…"),
            pending_command("content-aware-fill", "Content-Aware Fill…"),
            separator,
            pending_command("content-aware-scale", "Content-Aware Scale", AppShortcut{.key="c", .alt=true, .shift=true}),
            pending_command("puppet-warp", "Puppet Warp"),
            pending_command("perspective-warp", "Perspective Warp"),
            pending_command("free-transform", "Free Transform", AppShortcut{.key="t"}),
            pending_submenu("transform", "Transform"),
            pending_command("auto-align-layers", "Auto-Align Layers…"),
            pending_command("auto-blend-layers", "Auto-Blend Layers…"),
            pending_command("sky-replacement", "Sky Replacement…"),
            separator,
            pending_command("define-brush-preset", "Define Brush Preset…"),
            pending_command("define-pattern", "Define Pattern…"),
            pending_command("define-custom-shape", "Define Custom Shape…"),
            separator,
            pending_submenu("purge", "Purge"),
            separator,
            pending_submenu("presets", "Presets"),
            separator,
            pending_command("color-settings", "Color Settings…", AppShortcut{.key="k", .shift=true}),
            pending_command("assign-profile", "Assign Profile…"),
            pending_command("convert-profile", "Convert to Profile…"),
            separator,
            pending_command("keyboard-shortcuts", "Keyboard Shortcuts…", AppShortcut{.key="k", .alt=true, .shift=true}),
            pending_command("menus", "Menus…", AppShortcut{.key="m", .alt=true, .shift=true}),
            pending_command("edit-toolbar", "Toolbar…"),
            {.id="preferences-menu", .title="Preferences", .children={
                item("preferences", "Preferences…", Action::preferences, ","),
            }},
        }},
        {.id="selection", .title="Select", .children={
            item("select-all", "All", Action::select_all, "a"),
            item("deselect", "Deselect", Action::clear_selection, "d"),
            item("reselect", "Reselect", Action::reselect, "d", true),
            item("invert-selection", "Inverse", Action::invert_selection, "i", true),
            separator,
            pending_command("select-all-layers", "All Layers", AppShortcut{.key="a", .alt=true}),
            pending_command("deselect-layers", "Deselect Layers"),
            pending_command("find-layers", "Find Layers", AppShortcut{.key="f", .alt=true, .shift=true}),
            pending_command("isolate-layers", "Isolate Layers"),
            separator,
            pending_command("select-color-range", "Color Range…"),
            pending_command("select-focus-area", "Focus Area…"),
            pending_command("select-subject", "Subject"),
            pending_command("select-sky", "Sky"),
            separator,
            pending_command("select-and-mask", "Select and Mask…", AppShortcut{.key="r", .alt=true}),
            pending_submenu("modify-selection", "Modify"),
            separator,
            pending_command("grow-selection", "Grow"),
            pending_command("select-similar", "Similar"),
            separator,
            pending_command("transform-selection", "Transform Selection"),
            separator,
            // The tool input handler receives Q only outside text editing.
            item("quick-mask-mode", "Edit in Quick Mask Mode", Action::toggle_quick_mask),
            separator,
            pending_command("load-selection", "Load Selection…"),
            pending_command("save-selection", "Save Selection…"),
            separator,
            pending_command("new-3d-extrusion", "New 3D Extrusion"),
        }},
        {.id="view", .title="View", .children={
            pending_submenu("view-proof-setup", "Proof Setup"),
            pending_command("view-proof-colors", "Proof Colors", AppShortcut{.key="y"}),
            pending_command("view-gamut-warning", "Gamut Warning", AppShortcut{.key="y", .shift=true}),
            pending_submenu("view-pixel-aspect-ratio", "Pixel Aspect Ratio"),
            pending_command("view-pixel-aspect-correction", "Pixel Aspect Ratio Correction"),
            pending_command("view-32-bit-preview", "32-bit Preview Options…"),
            separator,
            item("zoom-in", "Zoom In", Action::zoom_in, "+"),
            item("zoom-out", "Zoom Out", Action::zoom_out, "-"),
            item("fit", "Fit on Screen", Action::fit, "0"),
            pending_command("view-fit-layer", "Fit Layer on Screen"),
            pending_command("view-fit-artboard", "Fit Artboard on Screen"),
            item("view-zoom-100", "100%", Action::zoom_100, "1"),
            item("view-zoom-200", "200%", Action::zoom_200),
            pending_command("view-print-size", "Print Size"),
            pending_command("view-actual-size", "Actual Size"),
            pending_command("view-flip-horizontal", "Flip Horizontal"),
            pending_command("view-pattern-preview", "Pattern Preview"),
            separator,
            {.id="view-screen-mode", .title="Screen Mode", .children={
                item("view-presentation", "Presentation", Action::presentation),
            }},
            separator,
            // Control+H leaves the standard macOS Command+H app shortcut available.
            pending_command("view-extras", "Extras", AppShortcut{.key="h", .control=true, .meta=false}),
            {.id="view-show", .title="Show", .children={
                item("view-show-grid", "Grid", Action::toggle_grid, "'"),
            }},
            separator,
            item(rulers.id, rulers.title, Action::toggle_rulers, rulers.shortcuts.front().key),
            separator,
            pending_command("view-snap", "Snap", AppShortcut{.key=";", .shift=true}),
            pending_submenu("view-snap-to", "Snap To"),
            separator,
            pending_submenu("view-guides", "Guides"),
            separator,
            pending_command("view-lock-slices", "Lock Slices"),
            pending_command("view-clear-slices", "Clear Slices"),
        }},
        {.id="layer", .title="Layer", .children={
            {.id="layer-new", .title="New", .children={
                item("new-layer", "New Layer", Action::add_layer),
            }},
            pending_command("copy-css", "Copy CSS"),
            pending_command("copy-svg", "Copy SVG"),
            item("duplicate-layer", "Duplicate Layer", Action::duplicate_layer),
            {.id="layer-delete", .title="Delete", .children={
                item("delete-layer", "Delete Layer", Action::delete_layer),
            }},
            separator,
            pending_command("layer-quick-export", "Quick Export as JPG", AppShortcut{.key="'", .shift=true}),
            pending_command("layer-export-as", "Export As…", AppShortcut{.key="'", .alt=true, .shift=true}),
            separator,
            pending_command("rename-layer", "Rename Layer…"),
            pending_submenu("layer-style", "Layer Style"),
            separator,
            pending_submenu("new-fill-layer", "New Fill Layer"),
            pending_submenu("new-adjustment-layer", "New Adjustment Layer"),
            pending_command("layer-content-options", "Layer Content Options…"),
            separator,
            pending_submenu("layer-mask", "Layer Mask"),
            pending_submenu("vector-mask", "Vector Mask"),
            item("create-clipping-mask", "Create Clipping Mask", Action::create_clipping_mask, "g", false, true),
            pending_command("mask-all-objects", "Mask All Objects"),
            separator,
            pending_submenu("video-layers", "Video Layers"),
            pending_submenu("rasterize", "Rasterize"),
            separator,
            pending_command("new-layer-based-slice", "New Layer-Based Slice"),
            separator,
            pending_command("group-layers", "Group Layers", AppShortcut{.key="g"}),
            pending_command("ungroup-layers", "Ungroup Layers", AppShortcut{.key="g", .shift=true}),
            // Command/Ctrl with a comma is already the Preferences shortcut.
            item("layer-visibility", "Toggle Layer Visibility", Action::toggle_layer_visibility),
            separator,
            pending_submenu("arrange-layers", "Arrange"),
            pending_submenu("combine-shapes", "Combine Shapes"),
            separator,
            pending_submenu("align-layers", "Align"),
            pending_submenu("distribute-layers", "Distribute"),
            separator,
            pending_command("lock-layers", "Lock Layers…", AppShortcut{.key="/"}),
            separator,
            pending_command("link-layers", "Link Layers"),
            pending_command("select-linked-layers", "Select Linked Layers"),
            separator,
            pending_command("merge-layers", "Merge Layers", AppShortcut{.key="e"}),
            pending_command("merge-visible", "Merge Visible", AppShortcut{.key="e", .shift=true}),
            pending_command("flatten-image", "Flatten Image"),
            separator,
            pending_submenu("matting", "Matting"),
        }},
        {.id="image", .title="Image", .children={
            pending_submenu("image-mode", "Mode"),
            separator,
            pending_submenu("image-adjustments", "Adjustments"),
            separator,
            pending_command("auto-tone", "Auto Tone", AppShortcut{.key="l", .shift=true}),
            pending_command("auto-contrast", "Auto Contrast", AppShortcut{.key="l", .alt=true, .shift=true}),
            pending_command("auto-color", "Auto Color", AppShortcut{.key="b", .shift=true}),
            separator,
            pending_command("image-size", "Image Size…", AppShortcut{.key="i", .alt=true}),
            pending_command("canvas-size", "Canvas Size…", AppShortcut{.key="c", .alt=true}),
            pending_submenu("image-rotation", "Image Rotation"),
            pending_command("crop-image", "Crop"),
            pending_command("trim-image", "Trim…"),
            pending_command("reveal-all", "Reveal All"),
            separator,
            pending_command("duplicate-image", "Duplicate…"),
            pending_command("apply-image", "Apply Image…"),
            pending_command("calculations", "Calculations…"),
            separator,
            pending_submenu("image-variables", "Variables"),
            pending_command("apply-data-set", "Apply Data Set…"),
            separator,
            pending_command("trap", "Trap…"),
            separator,
            pending_submenu("image-analysis", "Analysis"),
            separator,
            item("place-image", "Place image…", Action::image),
            item("line", "Draw line", Action::line),
        }},
        // Pending sequence commands retain their reference shortcuts as disabled hints.
        {.id="sequence", .title="Sequence", .children={
            pending_command("sequence-settings", "Sequence Settings…"), separator,
            pending_command("sequence-render-effects", "Render Effects in Work Area", AppShortcut{.key="\r", .meta=false}),
            pending_command("sequence-render-range", "Render Entire Work Area"),
            pending_command("sequence-render-selection", "Render Selection"),
            pending_command("sequence-render-audio", "Render Audio"),
            pending_command("sequence-delete-render-files", "Delete Render Files"),
            pending_command("sequence-delete-render-range", "Delete Work Area Render Files"), separator,
            pending_command("sequence-match-frame", "Match Frame", AppShortcut{.key="f", .meta=false}),
            pending_command("sequence-reverse-match-frame", "Reverse Match Frame", AppShortcut{.key="r", .shift=true, .meta=false}), separator,
            pending_command("sequence-add-edit", "Add Edit", AppShortcut{.key="k"}),
            pending_command("sequence-add-edit-all", "Add Edit to All Tracks", AppShortcut{.key="k", .shift=true}),
            pending_command("sequence-trim-edit", "Trim Edit", AppShortcut{.key="t", .shift=true, .meta=false}),
            pending_command("sequence-extend-edit", "Extend Selected Edit to Playhead", AppShortcut{.key="e", .meta=false}), separator,
            pending_command("sequence-video-transition", "Apply Video Transition", AppShortcut{.key="d"}),
            pending_command("sequence-audio-transition", "Apply Audio Transition", AppShortcut{.key="d", .shift=true}),
            pending_command("sequence-default-transitions", "Apply Default Transitions to Selection", AppShortcut{.key="d", .shift=true, .meta=false}), separator,
            pending_command("sequence-lift", "Lift", AppShortcut{.key=";", .meta=false}),
            pending_command("sequence-extract", "Extract", AppShortcut{.key="'", .meta=false}), separator,
            timeline_item("sequence-zoom-in", "Zoom In", Action::timeline_zoom_in, "="),
            timeline_item("sequence-zoom-out", "Zoom Out", Action::timeline_zoom_out, "-"), separator,
            pending_command("sequence-close-gap", "Close Gap"), pending_submenu("sequence-go-to-gap", "Go to Gap"), separator,
            pending_command("sequence-snap", "Snap in Timeline", AppShortcut{.key="s", .meta=false}),
            pending_command("sequence-linked-selection", "Linked Selection"),
            pending_command("sequence-selection-follows", "Selection Follows Playhead"),
            pending_command("sequence-show-through-edits", "Show Through Edits"), separator,
            pending_command("sequence-normalize-mix", "Normalize Mix Track…"), separator,
            pending_command("sequence-make-subsequence", "Make Subsequence", AppShortcut{.key="u", .shift=true, .meta=false}), separator,
            pending_command("sequence-auto-reframe", "Auto Reframe Sequence…"),
            pending_command("sequence-transcribe", "Transcribe Sequence…"),
            pending_command("sequence-simplify", "Simplify Sequence…"), separator,
            pending_command("sequence-add-tracks", "Add Tracks…"),
            pending_command("sequence-delete-tracks", "Delete Tracks…"), separator,
            pending_submenu("sequence-captions", "Captions"),
        }},
        {.id="filter", .title="Filter", .children={
            pending_command("filter-gaussian-blur", "Gaussian Blur", AppShortcut{.key="f", .alt=true}),
            separator,
            pending_command("generative-filter", "Generative filter"),
            separator,
            pending_command("filter-gallery", "Filter Gallery…"),
            pending_command("filter-adaptive-wide-angle", "Adaptive Wide Angle…", AppShortcut{.key="a", .alt=true, .shift=true}),
            // Command/Ctrl with Shift+R toggles vertical symmetry in the editor.
            pending_command("filter-lens-correction", "Lens Correction…"),
            pending_command("filter-liquify", "Liquify…", AppShortcut{.key="x", .shift=true}),
            pending_command("filter-vanishing-point", "Vanishing Point…", AppShortcut{.key="v", .alt=true}),
            separator,
            pending_submenu("filter-3d", "3D"),
            pending_submenu("filter-noise", "Noise"),
            pending_submenu("filter-render", "Render"),
            pending_submenu("filter-video", "Video"),
            pending_submenu("filter-sharpen", "Sharpen"),
            pending_submenu("filter-stylize", "Stylize"),
            pending_submenu("filter-distort", "Distort"),
            pending_submenu("filter-pixelate", "Pixelate"),
            pending_submenu("filter-blur", "Blur"),
            pending_submenu("filter-blur-gallery", "Blur Gallery"),
            pending_submenu("filter-other", "Other"),
        }},
        {.id="3d", .title="3D", .children={
            pending_command("3d-layer-from-file", "New 3D Layer from File…"),
            pending_command("3d-merge-layers", "Merge 3D Layers"),
            pending_command("3d-export-layer", "Export 3D Layer…"),
            pending_submenu("3d-spherical-panorama", "Spherical Panorama"),
            separator,
            pending_command("3d-download-content", "Download Content…"),
            separator,
            pending_command("3d-extrude-layer", "New 3D Extrusion from Selected Layer"),
            pending_command("3d-extrude-path", "New 3D Extrusion from Selected Path"),
            pending_command("3d-extrude-selection", "New 3D Extrusion from Current Selection"),
            pending_submenu("3d-mesh-from-layer", "New Mesh from Layer"),
            separator,
            pending_command("3d-group-objects", "Group Objects"),
            pending_command("3d-group-scene-objects", "Group All Objects in Scene"),
            pending_command("3d-move-to-ground-plane", "Move Objects to Ground Plane"),
            pending_command("3d-pack-on-ground-plane", "Pack Objects on Ground Plane"),
            separator,
            pending_command("3d-tiled-painting", "New Tiled Painting from Layer"),
            pending_command("3d-generate-uvs", "Generate UVs…"),
            pending_command("3d-paint-falloff", "Paint Falloff…"),
            pending_submenu("3d-paint-system", "Paint System"),
            pending_submenu("3d-paint-on-target-texture", "Paint on Target Texture"),
            pending_command("3d-select-paintable-areas", "Select Paintable Areas"),
            pending_submenu("3d-painting-overlay", "Create Painting Overlay"),
            separator,
            pending_command("3d-split-extrusion", "Split Extrusion"),
            pending_command("3d-apply-cross-section", "Apply Cross Section to Scene"),
            pending_command("3d-unify-scene-for-printing", "Unify Scene for 3D Printing"),
            pending_command("3d-simplify-mesh", "Simplify Mesh…"),
            pending_command("3d-layer-to-work-path", "Make Work Path from 3D Layer"),
            separator,
            pending_command("3d-render-layer", "Render 3D Layer", AppShortcut{.key="r", .alt=true, .shift=true}),
            pending_command("3d-render-document", "Render Document to File…"),
            pending_command("3d-sketch-current-brush", "Sketch with Current Brush"),
            separator,
            pending_command("3d-print-settings", "3D Print Settings…"),
            pending_command("3d-print", "3D Print…"),
        }},
        {.id="window", .title="Window", .children={item("presentation", "Presentation", Action::presentation)}},
        {.id="help", .title="Help", .children={{.id="help-unavailable", .title="Help unavailable", .enabled=false}}}
    };
#if !defined(__APPLE__)
    auto& file = menus.front().children;
    file.push_back(separator);
    file.push_back(item("quit", "Quit Congregation", Action::quit, "q"));
#endif
    return menus;
}
} // namespace congregation::native
