#include <Application/AppMenu.h>
#include <Application/MenuShortcuts.h>
#include <Workspace/GlobalApplicationMenu.h>
#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <set>

namespace {

using congregation::ui::Action;

// Describe a separator, a command, or a submenu with one current command.
struct ExpectedRow {
    std::string_view title;
    std::string_view key;
    bool alt = false;
    bool shift = false;
    bool meta = true;
    bool control = false;
    std::optional<Action> action;
    std::string_view child_title;
};

// Validate placement and shortcut hints, then exercise only implemented commands.
void check_menu(const ii::gui::AppMenuItem& menu, std::span<const ExpectedRow> expected, Action& invoked)
{
    const auto& rows = menu.children;
    if (rows.size() != expected.size())
        throw std::runtime_error(menu.title + " menu has the wrong number of rows");
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const auto& spec = expected[i];
        const auto& row = rows[i];
        if (row.separator != spec.title.empty() || row.title != spec.title)
            throw std::runtime_error(menu.title + " menu has an unexpected row at " + std::to_string(i));
        if (row.separator) continue;
        const auto* command = &row;
        if (!spec.child_title.empty()) {
            if (!row.enabled || row.triggered || row.shortcut || row.children.size() != 1 ||
                row.children.front().title != spec.child_title)
                throw std::runtime_error(row.title + " has an incorrect submenu");
            command = &row.children.front();
        }
        if (bool(command->shortcut) != !spec.key.empty() ||
            (command->shortcut && (command->shortcut->key != spec.key || command->shortcut->meta != spec.meta ||
                                   command->shortcut->control != spec.control || command->shortcut->alt != spec.alt ||
                                   command->shortcut->shift != spec.shift)))
            throw std::runtime_error(command->title + " has an incorrect shortcut");
        if (!command->children.empty() || command->enabled != spec.action.has_value() ||
            bool(command->triggered) != spec.action.has_value())
            throw std::runtime_error(command->title + " has an incorrect command state");
        if (spec.action) {
            invoked = *spec.action == Action::quit ? Action::open : Action::quit;
            command->triggered();
            if (invoked != *spec.action)
                throw std::runtime_error(command->title + " dispatches the wrong action");
        }
    }
}

constexpr std::string_view unavailable = "No commands available";

constexpr ExpectedRow file_rows[]{
    {.title="New document…", .key="n", .action=Action::new_document},
    {.title="Add canvas…", .action=Action::add_canvas},
    {.title="Open…", .key="o", .action=Action::open},
    {.title="Open As…", .key="o", .alt=true, .shift=true},
    {.title="Open Recent", .child_title=unavailable}, {},
    {.title="Close", .key="w"},
    {.title="Close All", .key="w", .alt=true},
    {.title="Close Others", .key="p", .alt=true},
    {.title="Save", .key="s", .action=Action::save},
    {.title="Save As…", .key="s", .shift=true, .action=Action::save_as},
    {.title="Save a Copy…", .key="s", .alt=true},
    {.title="Revert", .key="\uF70F", .meta=false}, {},
    {.title="Export", .action=Action::export_document, .child_title="Export…"}, {},
    {.title="Place Embedded…", .action=Action::image}, {"Place Linked…"}, {},
    {.title="Automate", .child_title=unavailable},
    {.title="Scripts", .child_title=unavailable},
    {.title="Import", .child_title=unavailable}, {},
    {.title="File Info…", .key="i", .alt=true, .shift=true}, {},
    {.title="Print…", .key="p"},
    {.title="Print One Copy", .key="p", .alt=true, .shift=true},
#if !defined(__APPLE__)
    {}, {.title="Quit Congregation", .key="q", .action=Action::quit},
#endif
};

constexpr ExpectedRow edit_rows[]{
    {.title="Undo", .key="z", .action=Action::undo},
    {.title="Redo", .key="z", .shift=true, .action=Action::redo},
    {.title="Toggle Last State", .key="z", .alt=true, .action=Action::toggle_last_state}, {},
    {.title="Fade…", .key="f", .shift=true}, {},
    {.title="Cut", .key="x"},
    {.title="Copy", .action=Action::copy},
    {.title="Copy Merged", .action=Action::copy},
    {.title="Paste", .action=Action::paste},
    {.title="Paste Special", .child_title=unavailable}, {"Clear"}, {},
    {.title="Search", .key="f"}, {"Check Spelling…"}, {"Find and Replace Text…"}, {},
    {.title="Fill…", .key="\uF708", .shift=true, .meta=false}, {"Stroke…"}, {"Content-Aware Fill…"}, {},
    {.title="Content-Aware Scale", .key="c", .alt=true, .shift=true},
    {"Puppet Warp"}, {"Perspective Warp"}, {.title="Free Transform", .key="t"},
    {.title="Transform", .child_title=unavailable},
    {"Auto-Align Layers…"}, {"Auto-Blend Layers…"}, {"Sky Replacement…"}, {},
    {"Define Brush Preset…"}, {"Define Pattern…"}, {"Define Custom Shape…"}, {},
    {.title="Purge", .child_title=unavailable}, {},
    {.title="Presets", .child_title=unavailable}, {},
    {.title="Color Settings…", .key="k", .shift=true}, {"Assign Profile…"}, {"Convert to Profile…"}, {},
    {.title="Keyboard Shortcuts…", .key="k", .alt=true, .shift=true},
    {.title="Menus…", .key="m", .alt=true, .shift=true}, {"Toolbar…"},
    {.title="Preferences", .key=",", .action=Action::preferences, .child_title="Preferences…"},
};

constexpr ExpectedRow select_rows[]{
    {.title="All", .key="a", .action=Action::select_all},
    {.title="Deselect", .key="d", .action=Action::clear_selection},
    {.title="Reselect", .key="d", .shift=true, .action=Action::reselect},
    {.title="Inverse", .key="i", .shift=true, .action=Action::invert_selection}, {},
    {.title="All Layers", .key="a", .alt=true}, {"Deselect Layers"},
    {.title="Find Layers", .key="f", .alt=true, .shift=true}, {"Isolate Layers"}, {},
    {"Color Range…"}, {"Focus Area…"}, {"Subject"}, {"Sky"}, {},
    {.title="Select and Mask…", .key="r", .alt=true},
    {.title="Modify", .child_title=unavailable}, {},
    {"Grow"}, {"Similar"}, {}, {"Transform Selection"}, {},
    {.title="Edit in Quick Mask Mode", .action=Action::toggle_quick_mask}, {},
    {"Load Selection…"}, {"Save Selection…"}, {}, {"New 3D Extrusion"},
};

constexpr ExpectedRow view_rows[]{
    {.title="Proof Setup", .child_title=unavailable},
    {.title="Proof Colors", .key="y"},
    {.title="Gamut Warning", .key="y", .shift=true},
    {.title="Pixel Aspect Ratio", .child_title=unavailable},
    {"Pixel Aspect Ratio Correction"}, {"32-bit Preview Options…"}, {},
    {.title="Zoom In", .key="+", .action=Action::zoom_in},
    {.title="Zoom Out", .key="-", .action=Action::zoom_out},
    {.title="Fit on Screen", .key="0", .action=Action::fit},
    {"Fit Layer on Screen"}, {"Fit Artboard on Screen"},
    {.title="100%", .key="1", .action=Action::zoom_100},
    {.title="200%", .action=Action::zoom_200},
    {"Print Size"}, {"Actual Size"}, {"Flip Horizontal"}, {"Pattern Preview"}, {},
    {.title="Screen Mode", .action=Action::presentation, .child_title="Presentation"}, {},
    {.title="Extras", .key="h", .meta=false, .control=true},
    {.title="Show", .key="'", .action=Action::toggle_grid, .child_title="Grid"}, {},
    {.title="Rulers", .key="r", .action=Action::toggle_rulers}, {},
    {.title="Snap", .key=";", .shift=true}, {.title="Snap To", .child_title=unavailable}, {},
    {.title="Guides", .child_title=unavailable}, {},
    {"Lock Slices"}, {"Clear Slices"},
};

constexpr ExpectedRow layer_rows[]{
    {.title="New", .action=Action::add_layer, .child_title="New Layer"},
    {"Copy CSS"}, {"Copy SVG"}, {.title="Duplicate Layer", .action=Action::duplicate_layer},
    {.title="Delete", .action=Action::delete_layer, .child_title="Delete Layer"}, {},
    {.title="Quick Export as JPG", .key="'", .shift=true},
    {.title="Export As…", .key="'", .alt=true, .shift=true}, {},
    {"Rename Layer…"}, {.title="Layer Style", .child_title=unavailable}, {},
    {.title="New Fill Layer", .child_title=unavailable},
    {.title="New Adjustment Layer", .child_title=unavailable}, {"Layer Content Options…"}, {},
    {.title="Layer Mask", .child_title=unavailable}, {.title="Vector Mask", .child_title=unavailable},
    {.title="Create Clipping Mask", .key="g", .alt=true, .action=Action::create_clipping_mask}, {"Mask All Objects"}, {},
    {.title="Video Layers", .child_title=unavailable}, {.title="Rasterize", .child_title=unavailable}, {},
    {"New Layer-Based Slice"}, {},
    {.title="Group Layers", .key="g"}, {.title="Ungroup Layers", .key="g", .shift=true},
    {.title="Toggle Layer Visibility", .action=Action::toggle_layer_visibility}, {},
    {.title="Arrange", .child_title=unavailable}, {.title="Combine Shapes", .child_title=unavailable}, {},
    {.title="Align", .child_title=unavailable}, {.title="Distribute", .child_title=unavailable}, {},
    {.title="Lock Layers…", .key="/"}, {},
    {"Link Layers"}, {"Select Linked Layers"}, {},
    {.title="Merge Layers", .key="e"}, {.title="Merge Visible", .key="e", .shift=true}, {"Flatten Image"}, {},
    {.title="Matting", .child_title=unavailable},
};

constexpr ExpectedRow sequence_rows[]{
    {"Sequence Settings…"}, {},
    {.title="Render Effects in Work Area", .key="\r", .meta=false},
    {"Render Entire Work Area"}, {"Render Selection"}, {"Render Audio"},
    {"Delete Render Files"}, {"Delete Work Area Render Files"}, {},
    {.title="Match Frame", .key="f", .meta=false},
    {.title="Reverse Match Frame", .key="r", .shift=true, .meta=false}, {},
    {.title="Add Edit", .key="k"}, {.title="Add Edit to All Tracks", .key="k", .shift=true},
    {.title="Trim Edit", .key="t", .shift=true, .meta=false},
    {.title="Extend Selected Edit to Playhead", .key="e", .meta=false}, {},
    {.title="Apply Video Transition", .key="d"}, {.title="Apply Audio Transition", .key="d", .shift=true},
    {.title="Apply Default Transitions to Selection", .key="d", .shift=true, .meta=false}, {},
    {.title="Lift", .key=";", .meta=false}, {.title="Extract", .key="'", .meta=false}, {},
    {.title="Zoom In", .key="=", .meta=false, .action=Action::timeline_zoom_in},
    {.title="Zoom Out", .key="-", .meta=false, .action=Action::timeline_zoom_out}, {},
    {"Close Gap"}, {.title="Go to Gap", .child_title=unavailable}, {},
    {.title="Snap in Timeline", .key="s", .meta=false}, {"Linked Selection"},
    {"Selection Follows Playhead"}, {"Show Through Edits"}, {},
    {"Normalize Mix Track…"}, {}, {.title="Make Subsequence", .key="u", .shift=true, .meta=false}, {},
    {"Auto Reframe Sequence…"}, {"Transcribe Sequence…"}, {"Simplify Sequence…"}, {},
    {"Add Tracks…"}, {"Delete Tracks…"}, {}, {.title="Captions", .child_title=unavailable},
};

constexpr ExpectedRow image_rows[]{
    {.title="Mode", .child_title=unavailable}, {},
    {.title="Adjustments", .child_title=unavailable}, {},
    {.title="Auto Tone", .key="l", .shift=true},
    {.title="Auto Contrast", .key="l", .alt=true, .shift=true},
    {.title="Auto Color", .key="b", .shift=true}, {},
    {.title="Image Size…", .key="i", .alt=true},
    {.title="Canvas Size…", .key="c", .alt=true},
    {.title="Image Rotation", .child_title=unavailable}, {"Crop"}, {"Trim…"}, {"Reveal All"}, {},
    {"Duplicate…"}, {"Apply Image…"}, {"Calculations…"}, {},
    {.title="Variables", .child_title=unavailable}, {"Apply Data Set…"}, {},
    {"Trap…"}, {}, {.title="Analysis", .child_title=unavailable}, {},
    {.title="Place image…", .action=Action::image}, {.title="Draw line", .action=Action::line},
};

constexpr ExpectedRow filter_rows[]{
    {.title="Gaussian Blur", .key="f", .alt=true}, {},
    {"Generative filter"}, {},
    {"Filter Gallery…"},
    {.title="Adaptive Wide Angle…", .key="a", .alt=true, .shift=true},
    {"Lens Correction…"}, {.title="Liquify…", .key="x", .shift=true},
    {.title="Vanishing Point…", .key="v", .alt=true}, {},
    {.title="3D", .child_title=unavailable}, {.title="Noise", .child_title=unavailable},
    {.title="Render", .child_title=unavailable}, {.title="Video", .child_title=unavailable},
    {.title="Sharpen", .child_title=unavailable}, {.title="Stylize", .child_title=unavailable},
    {.title="Distort", .child_title=unavailable}, {.title="Pixelate", .child_title=unavailable},
    {.title="Blur", .child_title=unavailable}, {.title="Blur Gallery", .child_title=unavailable},
    {.title="Other", .child_title=unavailable},
};

constexpr ExpectedRow three_d_rows[]{
    {"New 3D Layer from File…"}, {"Merge 3D Layers"}, {"Export 3D Layer…"},
    {.title="Spherical Panorama", .child_title=unavailable}, {},
    {"Download Content…"}, {},
    {"New 3D Extrusion from Selected Layer"},
    {"New 3D Extrusion from Selected Path"},
    {"New 3D Extrusion from Current Selection"},
    {.title="New Mesh from Layer", .child_title=unavailable}, {},
    {"Group Objects"}, {"Group All Objects in Scene"},
    {"Move Objects to Ground Plane"}, {"Pack Objects on Ground Plane"}, {},
    {"New Tiled Painting from Layer"}, {"Generate UVs…"}, {"Paint Falloff…"},
    {.title="Paint System", .child_title=unavailable},
    {.title="Paint on Target Texture", .child_title=unavailable},
    {"Select Paintable Areas"},
    {.title="Create Painting Overlay", .child_title=unavailable}, {},
    {"Split Extrusion"}, {"Apply Cross Section to Scene"}, {"Unify Scene for 3D Printing"},
    {"Simplify Mesh…"}, {"Make Work Path from 3D Layer"}, {},
    {.title="Render 3D Layer", .key="r", .alt=true, .shift=true},
    {"Render Document to File…"}, {"Sketch with Current Brush"}, {},
    {"3D Print Settings…"}, {"3D Print…"},
};

} // namespace

int main()
{
    using congregation::ui::Action;
    const auto text_select = congregation::native::text_input_for_menu_action(Action::select_all);
    if (!text_select || text_select->kind != ii::gui::WidgetInputKind::key_down ||
        text_select->key != ii::gui::WidgetKey::select_all ||
        congregation::native::text_input_for_menu_action(Action::zoom_100) ||
        !congregation::native::menu_action_respects_text_focus(Action::toggle_last_state) ||
        congregation::native::menu_action_respects_text_focus(Action::zoom_100))
        throw std::runtime_error("Focused text must retain selection and history commands without blocking zoom");
    Action invoked = Action::quit;
    ii::command::Registry registry;
    if (!congregation::native::register_rulers_command(registry)) throw std::runtime_error("cannot register Rulers");
    ii::command::Result menu_resolution;
    auto menu = congregation::native::application_menu([&](Action action) {
        invoked = action;
        if (action == Action::toggle_rulers) menu_resolution = congregation::native::resolve_rulers_menu(registry, true);
    });
    constexpr std::array<std::string_view, 11> expected{
        "File", "Edit", "Select", "View", "Layer", "Image", "Sequence", "Filter", "3D", "Window", "Help"};
    if (menu.size() != expected.size()) throw std::runtime_error("incorrect menu count");
    for (std::size_t i = 0; i < expected.size(); ++i)
        if (menu[i].title != expected[i] || menu[i].children.empty())
            throw std::runtime_error("incorrect menu order or content");
    check_menu(menu[0], file_rows, invoked);
    check_menu(menu[1], edit_rows, invoked);
    check_menu(menu[2], select_rows, invoked);
    check_menu(menu[3], view_rows, invoked);
    auto& view_rows_actual = menu[3].children;
    const auto show = std::find_if(view_rows_actual.begin(), view_rows_actual.end(),
                                   [](const auto& row) { return row.id == "view-show"; });
    if (show == view_rows_actual.end() || show->children.size() != 1 || show->children.front().checked ||
        !congregation::native::set_menu_checked(menu, "view-show-grid", true) ||
        !show->children.front().checked ||
        !congregation::native::set_menu_checked(menu, "view-show-grid", false) ||
        show->children.front().checked ||
        congregation::native::set_menu_checked(menu, "missing-grid", true))
        throw std::runtime_error("Grid checked state must follow the authoritative menu tree");
    const auto ruler_row = std::find_if(menu[3].children.begin(), menu[3].children.end(), [](const auto& row) {
        return row.id == congregation::native::rulers_command().id;
    });
    if (ruler_row == menu[3].children.end() || !ruler_row->triggered) throw std::runtime_error("Rulers menu identity missing");
    ruler_row->triggered();
    ii::gui::WidgetInput ruler_key{.kind=ii::gui::WidgetInputKind::key_down, .key=ii::gui::WidgetKey::character, .text="r", .meta=true};
    const auto key_resolution = congregation::native::resolve_rulers_shortcut(registry, ruler_key, true);
    if (menu_resolution.status != ii::command::Status::ok || key_resolution.status != ii::command::Status::ok ||
        menu_resolution.matches.front().command_id != key_resolution.matches.front().command_id ||
        menu_resolution.matches.front().target != key_resolution.matches.front().target)
        throw std::runtime_error("Rulers menu and shortcut must resolve to the same registry command and target");
    check_menu(menu[4], layer_rows, invoked);
    check_menu(menu[5], image_rows, invoked);
    check_menu(menu[6], sequence_rows, invoked);
    check_menu(menu[7], filter_rows, invoked);
    check_menu(menu[8], three_d_rows, invoked);
    // A Wayland host has no native application-menu accelerator. It resolves
    // enabled menu leaves from the same tree that is rendered by LVUI.
    const auto resolve = [&](std::string key, bool shift=false, bool alt=false, bool text=false) {
        return congregation::native::resolve_menu_shortcut(menu,
            {.kind=ii::gui::WidgetInputKind::key_down, .key=ii::gui::WidgetKey::character,
             .shift=shift, .text=std::move(key), .control=true, .alt=alt, .text_input_active=text},
            ii::gui::HostBackend::wayland);
    };
    auto fit_key=resolve("0");
    if (fit_key.status!=congregation::native::MenuShortcutStatus::matched || fit_key.id!="fit" || !fit_key.action)
        throw std::runtime_error("Wayland did not resolve Fit on Screen from the menu tree");
    invoked=Action::quit;fit_key.action();
    if (invoked!=Action::fit) throw std::runtime_error("Wayland shortcut dispatched a different menu action");
    auto reselect_key=resolve("D",true);
    if (reselect_key.status!=congregation::native::MenuShortcutStatus::matched || reselect_key.id!="reselect")
        throw std::runtime_error("Shift+Control+D did not resolve Reselect");
    const auto save_as_key=resolve("S",true);
    if (save_as_key.status!=congregation::native::MenuShortcutStatus::matched || save_as_key.id!="save-as")
        throw std::runtime_error("Shift+Control+S did not resolve Save As");
    const auto zoom_key=resolve("+",true);
    if (zoom_key.status!=congregation::native::MenuShortcutStatus::matched || zoom_key.id!="zoom-in")
        throw std::runtime_error("The shifted plus key did not resolve Zoom In");
    auto clipping_key=resolve("g",false,true);
    if (clipping_key.status!=congregation::native::MenuShortcutStatus::matched || clipping_key.id!="create-clipping-mask")
        throw std::runtime_error("Control+Alt+G did not resolve the clipping command");
    auto toggle_key=resolve("z",false,true);
    if (toggle_key.status!=congregation::native::MenuShortcutStatus::matched || toggle_key.id!="toggle-last-state")
        throw std::runtime_error("Control+Alt+Z did not resolve Toggle Last State");
    invoked=Action::quit;toggle_key.action();
    if (invoked!=Action::toggle_last_state || resolve("z",false,true,true).status!=congregation::native::MenuShortcutStatus::not_found)
        throw std::runtime_error("Toggle Last State shortcut failed to dispatch or captured text input");
    auto grid_key=resolve("'");
    if (grid_key.status!=congregation::native::MenuShortcutStatus::matched || grid_key.id!="view-show-grid")
        throw std::runtime_error("Control+apostrophe did not resolve the grid command");
    invoked=Action::quit;grid_key.action();
    if (invoked!=Action::toggle_grid)
        throw std::runtime_error("The grid shortcut dispatched a different command");
    const auto focused_grid_key=resolve("'",false,false,true);
    if (focused_grid_key.status!=congregation::native::MenuShortcutStatus::matched ||
        focused_grid_key.id!="view-show-grid" || !focused_grid_key.action)
        throw std::runtime_error("The grid shortcut must remain available during text editing");
    invoked=Action::quit;focused_grid_key.action();
    if (invoked!=Action::toggle_grid)
        throw std::runtime_error("The focused grid shortcut dispatched a different command");
    if (resolve("a",false,false,true).status!=congregation::native::MenuShortcutStatus::not_found ||
        resolve("p").status!=congregation::native::MenuShortcutStatus::not_found)
        throw std::runtime_error("Text focus or a pending menu command captured a shortcut");
    std::vector<ii::gui::AppMenuItem> conflicts{{.id="one",.title="One",.shortcut=ii::gui::AppShortcut{.key="a"},.triggered=[]{}},
                                                {.id="two",.title="Two",.shortcut=ii::gui::AppShortcut{.key="a"},.triggered=[] {}}};
    auto conflict=congregation::native::resolve_menu_shortcut(conflicts,
        {.kind=ii::gui::WidgetInputKind::key_down,.key=ii::gui::WidgetKey::character,.text="a",.control=true},
        ii::gui::HostBackend::wayland);
    if (conflict.status!=congregation::native::MenuShortcutStatus::conflict || conflict.action)
        throw std::runtime_error("Conflicting menu shortcuts must not dispatch an arbitrary command");
    std::vector<ii::gui::AppMenuItem> focused_conflicts{
        {.id="view-show-grid",.title="Grid",.shortcut=ii::gui::AppShortcut{.key="'"},.triggered=[]{}},
        {.id="other",.title="Other",.shortcut=ii::gui::AppShortcut{.key="'"},.triggered=[] {}}};
    const auto focused_conflict=congregation::native::resolve_menu_shortcut(focused_conflicts,
        {.kind=ii::gui::WidgetInputKind::key_down,.key=ii::gui::WidgetKey::character,
         .text="'",.control=true,.text_input_active=true},ii::gui::HostBackend::wayland);
    if (focused_conflict.status!=congregation::native::MenuShortcutStatus::conflict || focused_conflict.action)
        throw std::runtime_error("A grid shortcut conflict must never dispatch while editing text");
    std::vector<ii::gui::AppMenuItem> blocked{{.id="blocked",.title="Blocked",.enabled=false,.children={
        {.id="child",.title="Child",.shortcut=ii::gui::AppShortcut{.key="a"},.triggered=[] {}}}}};
    const auto blocked_key=congregation::native::resolve_menu_shortcut(blocked,
        {.kind=ii::gui::WidgetInputKind::key_down,.key=ii::gui::WidgetKey::character,.text="a",.control=true},
        ii::gui::HostBackend::wayland);
    if (blocked_key.status!=congregation::native::MenuShortcutStatus::not_found)
        throw std::runtime_error("A disabled submenu exposed a child accelerator");
    const auto apple_key=congregation::native::resolve_menu_shortcut(menu,
        {.kind=ii::gui::WidgetInputKind::key_down,.key=ii::gui::WidgetKey::character,.text="0",.meta=true},
        ii::gui::HostBackend::cocoa);
    if (apple_key.status!=congregation::native::MenuShortcutStatus::matched || apple_key.id!="fit")
        throw std::runtime_error("The platform command modifier was mapped incorrectly");
    const auto release=congregation::native::resolve_menu_shortcut(menu,
        {.kind=ii::gui::WidgetInputKind::key_up,.key=ii::gui::WidgetKey::character,.text="0",.control=true},
        ii::gui::HostBackend::wayland);
    if (release.status!=congregation::native::MenuShortcutStatus::not_found)
        throw std::runtime_error("A key release must not invoke a menu command");
    const auto timeline_key=congregation::native::resolve_menu_shortcut(menu,
        {.kind=ii::gui::WidgetInputKind::key_down,.key=ii::gui::WidgetKey::character,.text="="},
        ii::gui::HostBackend::wayland);
    if (timeline_key.status!=congregation::native::MenuShortcutStatus::matched || timeline_key.id!="sequence-zoom-in")
        throw std::runtime_error("The unmodified timeline zoom key must resolve outside text editing");
    const auto text_key=congregation::native::resolve_menu_shortcut(menu,
        {.kind=ii::gui::WidgetInputKind::key_down,.key=ii::gui::WidgetKey::character,.text="=",.text_input_active=true},
        ii::gui::HostBackend::wayland);
    if (text_key.status!=congregation::native::MenuShortcutStatus::not_found)
        throw std::runtime_error("Timeline zoom must not capture a text editing key");
    const auto native_menu = congregation::native::menu_without_unmodified_native_shortcuts(menu);
    const auto& native_sequence = native_menu[6].children;
    const auto native_zoom = std::ranges::find(native_sequence, "sequence-zoom-in", &ii::gui::AppMenuItem::id);
    const auto native_revert = std::ranges::find(native_menu[0].children, "revert", &ii::gui::AppMenuItem::id);
    if (native_zoom == native_sequence.end() || native_zoom->shortcut || !native_zoom->triggered ||
        !native_menu[0].children.front().shortcut || native_revert == native_menu[0].children.end() ||
        !native_revert->shortcut)
        throw std::runtime_error("Native menus must leave bare keys to focused text while retaining their actions and modified keys");
    if (menu.back().children[0].enabled)
        throw std::runtime_error("Unavailable commands must be disabled");
    congregation::ui::GlobalApplicationMenu projection;
    projection.replace(menu);
    auto verifyKeys=[](const auto& self,const auto& rows) -> void {
        std::set<std::string> keys;
        for (const auto& row:rows) {
            if (!keys.insert(row->id).second) throw std::runtime_error("A global menu contains duplicate row keys");
            self(self,row->children);
        }
    };
    verifyKeys(verifyKeys,projection.heads.get());
}
