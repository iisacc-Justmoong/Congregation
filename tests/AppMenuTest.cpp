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

// Native menu callbacks can precede keyboard delivery to a focused text field.
static_assert(congregation::native::menu_action_respects_text_focus(Action::clear_selection),
              "Deselect must not alter the canvas while a text editor has focus");
static_assert(congregation::native::menu_action_respects_text_focus(Action::cut),
              "Cut must be routed to the focused text editor");
static_assert(congregation::native::menu_action_respects_text_focus(Action::clear_pixels),
              "Clear must not alter the canvas while a text editor has focus");
static_assert(congregation::native::menu_action_respects_text_focus(Action::purge_histories) &&
              !congregation::native::quick_mask_allows_action(Action::purge_histories),
              "Purging histories must respect text and Quick Mask editing");
static_assert(congregation::native::menu_action_respects_text_focus(Action::feather_selection) &&
              !congregation::native::quick_mask_allows_action(Action::feather_selection),
              "Selection feather must respect text and uncommitted Quick Mask input");
static_assert(congregation::native::menu_action_respects_text_focus(Action::expand_selection) &&
              congregation::native::menu_action_respects_text_focus(Action::contract_selection) &&
              !congregation::native::quick_mask_allows_action(Action::expand_selection) &&
              !congregation::native::quick_mask_allows_action(Action::contract_selection),
              "Selection resizing must preserve focused text and Quick Mask input");
static_assert(congregation::native::menu_action_respects_text_focus(Action::border_selection) &&
              congregation::native::menu_action_respects_text_focus(Action::smooth_selection) &&
              !congregation::native::quick_mask_allows_action(Action::border_selection) &&
              !congregation::native::quick_mask_allows_action(Action::smooth_selection),
              "Selection refinement must preserve focused text and Quick Mask input");
static_assert(congregation::native::menu_action_respects_text_focus(Action::save_copy_document) &&
              !congregation::native::quick_mask_allows_action(Action::save_copy_document),
              "Saving a copy must respect text and uncommitted Quick Mask edits");
static_assert(congregation::native::menu_action_respects_text_focus(Action::print_one_copy) &&
              !congregation::native::quick_mask_allows_action(Action::print_one_copy),
              "Printing must not interrupt focused text or uncommitted Quick Mask edits");
static_assert(congregation::native::quick_mask_allows_action(Action::view_flip_horizontal),
              "View reflection must be available while Quick Mask is idle");
static_assert(congregation::native::menu_action_respects_text_focus(Action::link_layers) &&
              congregation::native::menu_action_respects_text_focus(Action::select_linked_layers) &&
              !congregation::native::quick_mask_allows_action(Action::link_layers) &&
              !congregation::native::quick_mask_allows_action(Action::select_linked_layers),
              "Link editing and layer selection must not interrupt text or Quick Mask");
static_assert(congregation::native::menu_action_respects_text_focus(Action::group_layers) &&
              congregation::native::menu_action_respects_text_focus(Action::ungroup_layers) &&
              !congregation::native::quick_mask_allows_action(Action::group_layers) &&
              !congregation::native::quick_mask_allows_action(Action::ungroup_layers),
              "Grouping must not interrupt text or Quick Mask editing");
static_assert(congregation::native::quick_mask_allows_action(Action::toggle_pixel_aspect_correction),
              "Pixel aspect correction must be available while Quick Mask is idle");
static_assert(congregation::native::menu_action_respects_text_focus(Action::pixel_aspect_square) &&
              !congregation::native::quick_mask_allows_action(Action::pixel_aspect_square),
              "Document aspect presets must not interrupt text or Quick Mask edits");
static_assert(congregation::native::quick_mask_allows_action(Action::isolate_layers),
              "A view-only layer filter must not alter an uncommitted Quick Mask");
static_assert(congregation::native::quick_mask_allows_action(Action::find_layers),
              "Layer search must not alter an uncommitted Quick Mask");
static_assert(congregation::native::menu_action_respects_text_focus(Action::select_all_layers) &&
              !congregation::native::quick_mask_allows_action(Action::select_all_layers),
              "All Layers must preserve active text and Quick Mask editing");
static_assert(congregation::native::menu_action_respects_text_focus(Action::deselect_layers) &&
              !congregation::native::quick_mask_allows_action(Action::deselect_layers),
              "Layer deselection must preserve active text and Quick Mask editing");
static_assert(congregation::native::menu_action_respects_text_focus(Action::image_reveal_all) &&
              !congregation::native::quick_mask_allows_action(Action::image_reveal_all),
              "Reveal All must respect text and Quick Mask editing");
static_assert(congregation::native::menu_action_respects_text_focus(Action::layer_mask_reveal_all) &&
              congregation::native::menu_action_respects_text_focus(Action::layer_mask_delete) &&
              congregation::native::menu_action_respects_text_focus(Action::vector_mask_reveal_all) &&
              congregation::native::menu_action_respects_text_focus(Action::vector_mask_delete) &&
              !congregation::native::quick_mask_allows_action(Action::vector_mask_hide_all),
              "Mask commands must respect text and Quick Mask editing");
constexpr std::array mask_actions{
    Action::create_layer_mask, Action::layer_mask_reveal_all, Action::layer_mask_hide_all,
    Action::layer_mask_reveal_selection, Action::layer_mask_hide_selection, Action::layer_mask_delete,
    Action::layer_mask_disable, Action::layer_mask_enable, Action::vector_mask_reveal_all,
    Action::vector_mask_hide_all, Action::vector_mask_delete, Action::vector_mask_disable,
    Action::vector_mask_enable};
static_assert(std::ranges::all_of(mask_actions, [](Action action) {
    return congregation::native::menu_action_respects_text_focus(action) &&
           !congregation::native::quick_mask_allows_action(action);
}), "Every mask command must respect both focused text and uncommitted Quick Mask edits");
static_assert(congregation::native::menu_action_respects_text_focus(Action::flatten_image) &&
              !congregation::native::quick_mask_allows_action(Action::flatten_image),
              "Flatten must not replace a document during text or Quick Mask editing");
static_assert(congregation::native::menu_action_respects_text_focus(Action::merge_layers) &&
              !congregation::native::quick_mask_allows_action(Action::merge_layers),
              "Merge must not replace layers during text or Quick Mask editing");
static_assert(congregation::native::menu_action_respects_text_focus(Action::merge_visible_layers) &&
              !congregation::native::quick_mask_allows_action(Action::merge_visible_layers),
              "Visible merge must not replace layers during text or Quick Mask editing");
static_assert(congregation::native::menu_action_respects_text_focus(Action::image_auto_tone) &&
              !congregation::native::quick_mask_allows_action(Action::image_auto_tone) &&
              congregation::native::menu_action_respects_text_focus(Action::image_auto_contrast) &&
              !congregation::native::quick_mask_allows_action(Action::image_auto_contrast) &&
              congregation::native::menu_action_respects_text_focus(Action::image_auto_color) &&
              !congregation::native::quick_mask_allows_action(Action::image_auto_color),
              "Automatic image corrections must respect text and Quick Mask editing");
static_assert(congregation::native::menu_action_respects_text_focus(Action::filter_sharpen) &&
              congregation::native::menu_action_respects_text_focus(Action::filter_sharpen_more) &&
              congregation::native::menu_action_respects_text_focus(Action::filter_sharpen_edges) &&
              !congregation::native::quick_mask_allows_action(Action::filter_sharpen) &&
              !congregation::native::quick_mask_allows_action(Action::filter_sharpen_more) &&
              !congregation::native::quick_mask_allows_action(Action::filter_sharpen_edges),
              "Sharpen filters must respect focused text and Quick Mask editing");
constexpr std::array immediate_filter_actions{
    Action::filter_average, Action::filter_blur, Action::filter_blur_more, Action::filter_despeckle,
    Action::filter_facet, Action::filter_fragment, Action::filter_find_edges,
    Action::filter_solarize, Action::filter_ntsc_colors};
static_assert(std::ranges::all_of(immediate_filter_actions, [](Action action) {
    return congregation::native::menu_action_respects_text_focus(action) &&
           !congregation::native::quick_mask_allows_action(action);
}), "Immediate filters must preserve focused text and Quick Mask editing");
static_assert(congregation::native::menu_action_respects_text_focus(Action::copy_layer_css) &&
              !congregation::native::quick_mask_allows_action(Action::copy_layer_css),
              "CSS copying must respect text and Quick Mask editing");
static_assert(congregation::native::menu_action_respects_text_focus(Action::copy_layer_svg) &&
              !congregation::native::quick_mask_allows_action(Action::copy_layer_svg),
              "SVG copying must respect text and Quick Mask editing");
static_assert(congregation::native::menu_action_respects_text_focus(Action::quick_export_jpg) &&
              !congregation::native::quick_mask_allows_action(Action::quick_export_jpg),
              "Quick export must preserve focused text and Quick Mask editing");
static_assert(congregation::native::delete_key_action(true) == Action::clear_pixels &&
              congregation::native::delete_key_action(false) == Action::delete_layer,
              "Delete must distinguish selected pixels from a selected layer");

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
    bool multi_child = false;
    bool disabled = false;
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
        if (spec.multi_child) {
            if (!row.enabled || row.triggered || row.shortcut || row.children.empty())
                throw std::runtime_error(row.title + " has an incorrect submenu");
            continue;
        }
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
        if (!command->children.empty() || command->enabled != (spec.action.has_value() && !spec.disabled) ||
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

// A selected group counts as one layout target even when its model owns
// several descendant rows; a reference selection enables alignment only.
static_assert(!congregation::native::layer_layout_menu_state(3, false, false, true).align);
static_assert(congregation::native::layer_layout_menu_state(3, true, false, true).align);
static_assert(!congregation::native::layer_layout_menu_state(3, true, false, true).distribute);

constexpr ExpectedRow file_rows[]{
    {.title="New document…", .key="n", .action=Action::new_document},
    {.title="Add canvas…", .action=Action::add_canvas},
    {.title="Open…", .key="o", .action=Action::open},
    {.title="Open As…", .key="o", .alt=true, .shift=true, .action=Action::open_as},
    {.title="Open Recent", .child_title=unavailable}, {},
    {.title="Close", .key="w", .action=Action::close_document},
    {.title="Close All", .key="w", .alt=true, .action=Action::close_all_documents},
    {.title="Close Others", .key="p", .alt=true, .action=Action::close_other_documents},
    {.title="Save", .key="s", .action=Action::save},
    {.title="Save As…", .key="s", .shift=true, .action=Action::save_as},
    {.title="Save a Copy…", .key="s", .alt=true, .action=Action::save_copy_document},
#if defined(__APPLE__)
    {.title="Revert", .key="\uF70F", .meta=false, .action=Action::revert_document}, {},
#else
    {.title="Revert", .key="F12", .meta=false, .action=Action::revert_document}, {},
#endif
    {.title="Export", .action=Action::export_document, .child_title="Export…"}, {},
    {.title="Place Embedded…", .action=Action::image}, {"Place Linked…"}, {},
    {.title="Automate", .child_title="Crop and Straighten Photos"},
    {.title="Scripts", .multi_child=true},
    {.title="Import", .multi_child=true}, {},
    {.title="File Info…", .key="i", .alt=true, .shift=true}, {},
    {.title="Print…", .key="p"},
    {.title="Print One Copy", .key="p", .alt=true, .shift=true, .action=Action::print_one_copy},
#if !defined(__APPLE__)
    {}, {.title="Quit Congregation", .key="q", .action=Action::quit},
#endif
};

constexpr ExpectedRow edit_rows[]{
    {.title="Undo", .key="z", .action=Action::undo},
    {.title="Redo", .key="z", .shift=true, .action=Action::redo},
    {.title="Toggle Last State", .key="z", .alt=true, .action=Action::toggle_last_state}, {},
    {.title="Fade…", .key="f", .shift=true}, {},
    {.title="Cut", .key="x", .action=Action::cut},
    {.title="Copy", .action=Action::copy},
    {.title="Copy Merged", .action=Action::copy},
    {.title="Paste", .action=Action::paste},
    {.title="Paste Special", .child_title=unavailable}, {.title="Clear", .action=Action::clear_pixels}, {},
    {.title="Search", .key="f"}, {"Check Spelling…"}, {"Find and Replace Text…"}, {},
    {.title="Fill…", .key="\uF708", .shift=true, .meta=false}, {"Stroke…"}, {"Content-Aware Fill…"}, {},
    {.title="Content-Aware Scale", .key="c", .alt=true, .shift=true},
    {"Puppet Warp"}, {"Perspective Warp"}, {.title="Free Transform", .key="t"},
    {.title="Transform", .multi_child=true},
    {"Auto-Align Layers…"}, {"Auto-Blend Layers…"}, {"Sky Replacement…"}, {},
    {.title="Define Brush Preset…", .action=Action::define_brush_preset},
    {.title="Define Pattern…", .action=Action::define_pattern_preset}, {"Define Custom Shape…"}, {},
    {.title="Purge", .multi_child=true}, {},
    {.title="Presets", .multi_child=true}, {},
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
    {.title="All Layers", .key="a", .alt=true, .action=Action::select_all_layers}, {.title="Deselect Layers", .action=Action::deselect_layers},
#if CONGREGATION_LAYER_NAME_FILTER
    {.title="Find Layers", .key="f", .alt=true, .shift=true, .action=Action::find_layers},
#else
    {.title="Find Layers", .key="f", .alt=true, .shift=true},
#endif
    {.title="Isolate Layers", .action=Action::isolate_layers}, {},
    {"Color Range…"}, {"Focus Area…"}, {"Subject"}, {"Sky"}, {},
    {.title="Select and Mask…", .key="r", .alt=true},
    {.title="Modify", .multi_child=true}, {},
    {.title="Grow", .action=Action::grow_selection}, {.title="Similar", .action=Action::select_similar}, {}, {"Transform Selection"}, {},
    {.title="Edit in Quick Mask Mode", .action=Action::toggle_quick_mask}, {},
    {"Load Selection…"}, {"Save Selection…"}, {}, {"New 3D Extrusion"},
};

constexpr ExpectedRow view_rows[]{
    {.title="Proof Setup", .child_title=unavailable},
    {.title="Proof Colors", .key="y"},
    {.title="Gamut Warning", .key="y", .shift=true},
    {.title="Pixel Aspect Ratio", .multi_child=true},
    {.title="Pixel Aspect Ratio Correction", .action=Action::toggle_pixel_aspect_correction}, {"32-bit Preview Options…"}, {},
    {.title="Zoom In", .key="+", .action=Action::zoom_in},
    {.title="Zoom Out", .key="-", .action=Action::zoom_out},
    {.title="Fit on Screen", .key="0", .action=Action::fit},
    {.title="Fit Layer on Screen", .action=Action::fit_layer},
    {.title="Fit Artboard on Screen", .action=Action::fit_artboard},
    {.title="100%", .key="1", .action=Action::zoom_100},
    {.title="200%", .action=Action::zoom_200},
    {.title="Print Size", .action=Action::view_print_size},
    {.title="Actual Size", .action=Action::view_actual_size},
    {.title="Flip Horizontal", .action=Action::view_flip_horizontal},
    {.title="Pattern Preview", .action=Action::toggle_pattern_preview}, {},
    {.title="Screen Mode", .action=Action::presentation, .child_title="Presentation"}, {},
    {.title="Extras", .key="h", .meta=false, .control=true, .action=Action::toggle_extras},
    {.title="Show", .multi_child=true}, {},
    {.title="Rulers", .key="r", .action=Action::toggle_rulers}, {},
    {.title="Snap", .key=";", .shift=true, .action=Action::toggle_snap}, {.title="Snap To", .multi_child=true}, {},
    {.title="Guides", .multi_child=true}, {},
    {"Lock Slices"}, {"Clear Slices"},
};

constexpr ExpectedRow layer_rows[]{
    {.title="New", .action=Action::add_layer, .child_title="New Layer"},
    {.title="Copy CSS", .action=Action::copy_layer_css}, {.title="Copy SVG", .action=Action::copy_layer_svg},
    {.title="Duplicate Layer", .action=Action::duplicate_layer},
    {.title="Delete", .action=Action::delete_layer, .child_title="Delete Layer"}, {},
    {.title="Quick Export as JPG", .key="'", .shift=true, .action=Action::quick_export_jpg},
    {.title="Export As…", .key="'", .alt=true, .shift=true}, {},
    {.title="Rename Layer…", .action=Action::rename_layer_command}, {.title="Layer Style", .child_title=unavailable}, {},
    {.title="New Fill Layer", .child_title=unavailable},
    {.title="New Adjustment Layer", .child_title=unavailable}, {"Layer Content Options…"}, {},
    {.title="Layer Mask", .multi_child=true}, {.title="Vector Mask", .multi_child=true},
    {.title="Create Clipping Mask", .key="g", .alt=true, .action=Action::create_clipping_mask}, {"Mask All Objects"}, {},
    {.title="Video Layers", .child_title=unavailable}, {.title="Rasterize", .child_title=unavailable}, {},
    {"New Layer-Based Slice"}, {},
    {.title="Group Layers", .key="g", .action=Action::group_layers},
    {.title="Ungroup Layers", .key="g", .shift=true, .action=Action::ungroup_layers},
    {.title="Toggle Layer Visibility", .action=Action::toggle_layer_visibility}, {},
    {.title="Arrange", .multi_child=true}, {.title="Combine Shapes", .child_title=unavailable}, {},
    {.title="Align", .multi_child=true}, {.title="Distribute", .multi_child=true}, {},
    {.title="Lock Layers…", .key="/"}, {},
    {.title="Link Layers", .action=Action::link_layers},
    {.title="Select Linked Layers", .action=Action::select_linked_layers}, {},
    {.title="Merge Layers", .key="e", .action=Action::merge_layers},
    {.title="Merge Visible", .key="e", .shift=true, .action=Action::merge_visible_layers},
    {.title="Flatten Image", .action=Action::flatten_image}, {},
    {.title="Matting", .child_title=unavailable},
};

constexpr ExpectedRow sequence_rows[]{
    {"Sequence Timeline"}, {},
    {"Sequence Settings…"}, {},
    {.title="Render Effects in Work Area", .key="\r", .meta=false},
    {"Render Entire Work Area"}, {"Render Selection"}, {"Render Audio"}, {"Cancel Sequence Render"},
    {"Delete Render Files"}, {"Delete Work Area Render Files"}, {},
    {.title="Match Frame", .key="f", .meta=false},
    {.title="Reverse Match Frame", .key="r", .shift=true, .meta=false}, {},
    {.title="Add Edit", .key="k"}, {.title="Add Edit to All Tracks", .key="k", .shift=true},
    {.title="Trim Edit", .key="t", .shift=true, .meta=false},
    {.title="Extend Selected Edit to Playhead", .key="e", .meta=false}, {},
    {.title="Apply Video Transition", .key="d"}, {.title="Apply Audio Transition", .key="d", .shift=true},
    {.title="Apply Default Transitions to Selection", .key="d", .shift=true, .meta=false}, {},
    {.title="Lift", .key=";", .meta=false}, {.title="Extract", .key="'", .meta=false},
    {"Set Work Area Start"}, {"Set Work Area End"}, {},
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
    {.title="Auto Tone", .key="l", .shift=true, .action=Action::image_auto_tone},
    {.title="Auto Contrast", .key="l", .alt=true, .shift=true, .action=Action::image_auto_contrast},
    {.title="Auto Color", .key="b", .shift=true, .action=Action::image_auto_color}, {},
    {.title="Image Size…", .key="i", .alt=true},
    {.title="Canvas Size…", .key="c", .alt=true},
    {.title="Image Rotation", .multi_child=true}, {.title="Crop", .action=Action::crop_to_selection}, {"Trim…"}, {.title="Reveal All", .action=Action::image_reveal_all}, {},
    {.title="Duplicate…", .action=Action::image_duplicate}, {"Apply Image…"}, {"Calculations…"}, {},
    {.title="Variables", .child_title=unavailable}, {"Apply Data Set…"}, {},
    {"Trap…"}, {}, {.title="Analysis", .multi_child=true}, {},
    {.title="Place image…", .action=Action::image}, {.title="Draw line", .action=Action::line},
};

constexpr ExpectedRow filter_rows[]{
    {.title="Gaussian Blur", .key="f", .alt=true}, {},
    {"Generative filter"}, {},
    {"Filter Gallery…"},
    {.title="Adaptive Wide Angle…", .key="a", .alt=true, .shift=true},
    {"Lens Correction…"}, {.title="Liquify…", .key="x", .shift=true},
    {.title="Vanishing Point…", .key="v", .alt=true}, {},
    {.title="3D", .child_title=unavailable}, {.title="Noise", .multi_child=true},
    {.title="Render", .multi_child=true}, {.title="Video", .multi_child=true},
    {.title="Sharpen", .multi_child=true}, {.title="Stylize", .multi_child=true},
    {.title="Distort", .child_title=unavailable}, {.title="Pixelate", .multi_child=true},
    {.title="Blur", .multi_child=true}, {.title="Blur Gallery", .child_title=unavailable},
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
    {.title="Select 3D Objects", .child_title=unavailable},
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
    const auto text_clear = congregation::native::text_input_for_menu_action(Action::clear_pixels);
    if (!text_select || text_select->kind != ii::gui::WidgetInputKind::key_down ||
        text_select->key != ii::gui::WidgetKey::select_all ||
        !text_clear || text_clear->key != ii::gui::WidgetKey::delete_forward ||
        congregation::native::text_input_for_menu_action(Action::zoom_100) ||
        !congregation::native::menu_action_respects_text_focus(Action::toggle_last_state) ||
        !congregation::native::menu_action_respects_text_focus(Action::grow_selection) ||
        !congregation::native::menu_action_respects_text_focus(Action::select_similar) ||
        congregation::native::menu_action_respects_text_focus(Action::zoom_100))
        throw std::runtime_error("Focused text must retain selection and history commands without blocking zoom");
    // Quick Mask owns its local history; view-only zooms must not disturb that
    // session, while document selection and layer changes remain prohibited.
    for (const auto action : {Action::undo, Action::redo, Action::toggle_last_state,
                              Action::zoom_in, Action::zoom_out, Action::zoom_100,
                              Action::zoom_200, Action::fit, Action::fit_layer, Action::fit_artboard, Action::timeline_zoom_in,
                              Action::timeline_zoom_out})
        if (!congregation::native::quick_mask_allows_action(action))
            throw std::runtime_error("Quick Mask blocked an allowed history or view command");
    for (const auto action : {Action::select_all, Action::clear_selection, Action::reselect,
                              Action::invert_selection, Action::grow_selection, Action::select_similar, Action::cut, Action::clear_pixels,
                              Action::add_layer, Action::delete_layer})
        if (congregation::native::quick_mask_allows_action(action))
            throw std::runtime_error("Quick Mask allowed a document or selection edit");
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
    // Report every top-level mismatch together so a changed menu contract does
    // not hide later regressions behind the first failed row.
    const std::array<std::span<const ExpectedRow>, 9> specifications{
        file_rows, edit_rows, select_rows, view_rows, layer_rows, image_rows,
        sequence_rows, filter_rows, three_d_rows};
    std::string mismatches;
    for (std::size_t section = 0; section < specifications.size(); ++section) {
        const auto& rows = menu[section].children;
        const auto specs = specifications[section];
        if (rows.size() != specs.size()) {
            mismatches += menu[section].title + ":row-count[";
            for (const auto& row : rows) mismatches += (row.separator ? "<separator>" : row.title) + std::string("|");
            mismatches += "]; ";
            continue;
        }
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const auto& row = rows[i]; const auto& spec = specs[i];
            bool mismatch = row.separator != spec.title.empty() || row.title != spec.title;
            if (!mismatch && !row.separator && !spec.multi_child) {
                const auto* command = &row;
                if (!spec.child_title.empty()) {
                    mismatch = !row.enabled || row.triggered || row.shortcut || row.children.size() != 1 ||
                               row.children.front().title != spec.child_title;
                    if (!mismatch) command = &row.children.front();
                }
                if (!mismatch) mismatch = !command->children.empty() ||
                    command->enabled != spec.action.has_value() || bool(command->triggered) != spec.action.has_value();
            }
            if (mismatch) mismatches += menu[section].title + ":" + row.title + "; ";
        }
    }
    if (!mismatches.empty()) throw std::runtime_error("Menu contract mismatches: " + mismatches);
    check_menu(menu[0], file_rows, invoked);
    // These submenus now expose individual commands while no document is
    // selected. Check their full order and keep implemented callbacks present
    // but disabled until their owner enables the corresponding operation.
    const auto check_file_submenu = [&](std::string_view id,
                                        std::span<const std::string_view> titles,
                                        std::span<const std::size_t> callbacks) {
        const auto found = std::find_if(menu[0].children.begin(), menu[0].children.end(),
                                       [&](const auto& row) { return row.id == id; });
        if (found == menu[0].children.end() || found->children.size() != titles.size())
            throw std::runtime_error("File submenu has an unexpected size");
        for (std::size_t i = 0; i < titles.size(); ++i) {
            const auto& row = found->children[i];
            const bool separator = titles[i].empty();
            const bool callback = std::ranges::find(callbacks, i) != callbacks.end();
            if (row.separator != separator || (!separator &&
                (row.title != titles[i] || row.enabled || bool(row.triggered) != callback || !row.children.empty())))
                throw std::runtime_error("File submenu has an unexpected command or state");
        }
    };
    constexpr std::array<std::string_view, 12> scripts{
        "Delete All Empty Layers", "Flatten All Layer Effects", "Flatten All Masks", "",
        "Image Processor…", "Layer Comps to Files…", "Layer Comps to PDF…", "Export Layers to Files…",
        "Script Events Manager…", "Load Files into Stack…", "Statistics…", "Browse…"};
    constexpr std::array<std::size_t, 4> script_callbacks{0, 1, 2, 11};
    check_file_submenu("scripts", scripts, script_callbacks);
    constexpr std::array<std::string_view, 4> imports{"Notes…", "Variable Data Sets…", "Video Frames to Layers…", "WIA Support…"};
    constexpr std::array<std::size_t, 1> import_callbacks{0};
    check_file_submenu("import", imports, import_callbacks);
    check_menu(menu[1], edit_rows, invoked);
    const auto presets = std::find_if(menu[1].children.begin(), menu[1].children.end(),
                                      [](const auto& row) { return row.id == "presets"; });
    if (presets == menu[1].children.end()) throw std::runtime_error("Presets submenu is missing");
    constexpr ExpectedRow preset_rows[]{
        {"Preset Manager…"}, {"Export/Import Presets…"},
        {.title="Migrate Presets…", .action=Action::migrate_presets}};
    check_menu(*presets, preset_rows, invoked);
    check_menu(menu[2], select_rows, invoked);
    const auto modify = std::find_if(menu[2].children.begin(), menu[2].children.end(),
                                     [](const auto& row) { return row.id == "modify-selection"; });
    if (modify == menu[2].children.end()) throw std::runtime_error("Modify selection submenu is missing");
    constexpr ExpectedRow modify_rows[]{
        {.title="Border…", .action=Action::border_selection}, {.title="Smooth…", .action=Action::smooth_selection},
        {.title="Expand…", .action=Action::expand_selection},
        {.title="Contract…", .action=Action::contract_selection},
#if defined(__APPLE__)
        {.title="Feather…", .key="\uF709", .shift=true, .meta=false, .action=Action::feather_selection},
#else
        {.title="Feather…", .key="F6", .shift=true, .meta=false, .action=Action::feather_selection},
#endif
    };
    check_menu(*modify, modify_rows, invoked);
    const auto feather = std::find_if(modify->children.begin(), modify->children.end(),
                                      [](const auto& row) { return row.id == "select-modify-feather"; });
    if (feather == modify->children.end() ||
        !congregation::native::set_menu_command_state(menu,"select-modify-feather","Feather…",false) ||
        feather->enabled || !feather->triggered ||
        !congregation::native::set_menu_command_state(menu,"select-modify-feather","Feather…",true) || !feather->enabled)
        throw std::runtime_error("Feather availability must preserve its menu callback");
    check_menu(menu[3], view_rows, invoked);
    const auto guides = std::find_if(menu[3].children.begin(), menu[3].children.end(),
                                     [](const auto& row) { return row.id == "view-guides"; });
    if (guides == menu[3].children.end()) throw std::runtime_error("Guides submenu is missing");
    constexpr ExpectedRow guide_rows[]{
        {"Edit Selected Guides…"}, {.title="Lock Guides", .key=";", .alt=true},
        {"Clear Guides"}, {"Clear Selected Guides"}, {"Clear Selected Artboard Guides"},
        {"Clear Canvas Guides"}, {"New Guide…"}, {"New Guide Layout…"}, {"New Guides From Shape"}};
    check_menu(*guides, guide_rows, invoked);
    auto& view_rows_actual = menu[3].children;
    const auto aspect = std::find_if(view_rows_actual.begin(), view_rows_actual.end(),
                                     [](const auto& row) { return row.id == "view-pixel-aspect-ratio"; });
    if (aspect == view_rows_actual.end()) throw std::runtime_error("Pixel aspect submenu missing");
    constexpr ExpectedRow aspect_rows[]{
        {.title="Custom Pixel Aspect Ratio…", .action=Action::pixel_aspect_custom},
        {.title="Delete Pixel Aspect Ratio…", .action=Action::pixel_aspect_delete},
        {.title="Reset Pixel Aspect Ratios…", .action=Action::pixel_aspect_reset}, {},
        {.title="Square (1.0)", .action=Action::pixel_aspect_square},
        {.title="D1/DV NTSC (0.91)", .action=Action::pixel_aspect_ntsc},
        {.title="D1/DV PAL (1.09)", .action=Action::pixel_aspect_pal},
        {.title="D1/DV NTSC Widescreen (1.21)", .action=Action::pixel_aspect_ntsc_wide},
        {.title="HDV 1080/DVCPRO HD 720 (1.33)", .action=Action::pixel_aspect_hdv},
        {.title="D1/DV PAL Widescreen (1.46)", .action=Action::pixel_aspect_pal_wide},
        {.title="Anamorphic 2:1 (2.0)", .action=Action::pixel_aspect_anamorphic},
        {.title="DVCPRO HD 1080 (1.5)", .action=Action::pixel_aspect_dvcpro},
    };
    check_menu(*aspect, aspect_rows, invoked);
    using iiSharedCanvas::DocumentPixelAspectRatio;
    if (congregation::native::pixel_aspect_ratio_for_action(Action::pixel_aspect_ntsc) != DocumentPixelAspectRatio{10,11} ||
        congregation::native::pixel_aspect_ratio_for_action(Action::pixel_aspect_pal) != DocumentPixelAspectRatio{768,702} ||
        congregation::native::pixel_aspect_ratio_for_action(Action::pixel_aspect_ntsc_wide) != DocumentPixelAspectRatio{40,33} ||
        congregation::native::pixel_aspect_ratio_for_action(Action::pixel_aspect_pal_wide) != DocumentPixelAspectRatio{1024,702} ||
        congregation::native::pixel_aspect_ratio_for_action(Action::quit))
        throw std::runtime_error("Pixel aspect presets lost their exact broadcast ratios");
    congregation::native::set_pixel_aspect_menu_checked(menu, {256,234});
    if (!aspect->children[6].checked || aspect->children[4].checked)
        throw std::runtime_error("Equivalent rational values did not select the PAL preset");
    congregation::native::set_pixel_aspect_menu_checked(menu, {7,9});
    if (std::ranges::any_of(aspect->children, [](const auto& row) { return row.checked; }))
        throw std::runtime_error("Custom ratios must not falsely select a preset");
    const auto show = std::find_if(view_rows_actual.begin(), view_rows_actual.end(),
                                   [](const auto& row) { return row.id == "view-show"; });
    if (show == view_rows_actual.end())
        throw std::runtime_error("Show submenu missing");
    const auto grid = std::find_if(show->children.begin(), show->children.end(),
                                   [](const auto& row) { return row.id == "view-show-grid"; });
    if (grid == show->children.end() || grid->checked ||
        !congregation::native::set_menu_checked(menu, "view-show-grid", true) ||
        !grid->checked ||
        !congregation::native::set_menu_checked(menu, "view-show-grid", false) ||
        grid->checked ||
        congregation::native::set_menu_checked(menu, "missing-grid", true))
        throw std::runtime_error("Grid checked state must follow the authoritative menu tree");
    constexpr ExpectedRow show_rows[]{
        {.title="Layer Edges", .action=Action::toggle_layer_edges},
        {.title="Selection Edges", .action=Action::toggle_selection_edges},
        {.title="Target Path", .action=Action::toggle_target_path},
        {.title="Notes", .action=Action::toggle_document_notes},
        {.title="Count", .action=Action::toggle_count},
        {.title="Grid", .key="'", .action=Action::toggle_grid},
        {.title="Pixel Grid", .action=Action::toggle_pixel_grid},
        {.title="Guides", .key=";"},
        {.title="Canvas Guides", .action=Action::toggle_canvas_guides},
        {.title="Artboard Guides", .action=Action::toggle_artboard_guides},
        {.title="Artboard Names", .action=Action::toggle_artboard_names},
        {.title="Smart Guides", .action=Action::toggle_smart_guides},
        {"Slices"}, {},
        {.title="All", .action=Action::show_all_extras},
        {.title="None", .action=Action::show_no_extras},
    };
    check_menu(*show, show_rows, invoked);
    if (show->children[1].id != "view-show-selection-edges" || !show->children[1].checked ||
        !show->children[1].triggered)
        throw std::runtime_error("Selection Edges menu is missing its checked command");
    if (!congregation::native::set_menu_checked(menu, "view-show-selection-edges", false) ||
        show->children[1].checked ||
        !congregation::native::set_menu_checked(menu, "view-show-selection-edges", true) ||
        !show->children[1].checked)
        throw std::runtime_error("Selection Edges check state did not follow its menu model");
    invoked = Action::quit;
    show->children[1].triggered();
    if (invoked != Action::toggle_selection_edges)
        throw std::runtime_error("Selection Edges dispatched a different action");
    const auto flip = std::find_if(view_rows_actual.begin(), view_rows_actual.end(),
                                   [](const auto& row) { return row.id == "view-flip-horizontal"; });
    if (flip == view_rows_actual.end() || flip->checked ||
        !congregation::native::set_menu_checked(menu, "view-flip-horizontal", true) || !flip->checked ||
        !congregation::native::set_menu_checked(menu, "view-flip-horizontal", false) || flip->checked)
        throw std::runtime_error("View flip checked state must follow the authoritative menu tree");
    const auto extras = std::find_if(view_rows_actual.begin(), view_rows_actual.end(),
                                     [](const auto& row) { return row.id == "view-extras"; });
    if (extras == view_rows_actual.end() || !extras->checked ||
        !congregation::native::set_menu_checked(menu, "view-extras", false) || extras->checked ||
        !congregation::native::set_menu_checked(menu, "view-extras", true) || !extras->checked)
        throw std::runtime_error("Extras checked state must follow the authoritative menu tree");
    auto& select_rows_actual = menu[2].children;
    const auto isolate = std::find_if(select_rows_actual.begin(), select_rows_actual.end(),
                                      [](const auto& row) { return row.id == "isolate-layers"; });
    if (isolate == select_rows_actual.end() || isolate->checked ||
        !congregation::native::set_menu_checked(menu, "isolate-layers", true) || !isolate->checked ||
        !congregation::native::set_menu_checked(menu, "isolate-layers", false) || isolate->checked)
        throw std::runtime_error("Isolation checked state must follow the authoritative menu tree");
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
    const auto align = std::find_if(menu[4].children.begin(), menu[4].children.end(),
                                    [](const auto& row) { return row.id == "align-layers"; });
    const auto distribute = std::find_if(menu[4].children.begin(), menu[4].children.end(),
                                         [](const auto& row) { return row.id == "distribute-layers"; });
    if (align == menu[4].children.end() || distribute == menu[4].children.end())
        throw std::runtime_error("Layer layout submenus are missing");
    constexpr ExpectedRow align_rows[]{
        {.title="Top Edges", .action=Action::layer_align_top},
        {.title="Vertical Centers", .action=Action::layer_align_vertical_centers},
        {.title="Bottom Edges", .action=Action::layer_align_bottom},
        {.title="Left Edges", .action=Action::layer_align_left},
        {.title="Horizontal Centers", .action=Action::layer_align_horizontal_centers},
        {.title="Right Edges", .action=Action::layer_align_right},
    };
    constexpr ExpectedRow distribute_rows[]{
        {.title="Top Edges", .action=Action::layer_distribute_top},
        {.title="Vertical Centers", .action=Action::layer_distribute_vertical_centers},
        {.title="Bottom Edges", .action=Action::layer_distribute_bottom},
        {.title="Left Edges", .action=Action::layer_distribute_left},
        {.title="Horizontal Centers", .action=Action::layer_distribute_horizontal_centers},
        {.title="Right Edges", .action=Action::layer_distribute_right},
        {.title="Horizontally", .action=Action::layer_distribute_horizontal_gaps},
        {.title="Vertically", .action=Action::layer_distribute_vertical_gaps},
    };
    check_menu(*align, align_rows, invoked);
    check_menu(*distribute, distribute_rows, invoked);
    congregation::native::set_layer_layout_menu_state(
        menu, congregation::native::layer_layout_menu_state(1, true, false));
    if (!align->children.front().enabled || distribute->children.front().enabled ||
        !align->children.front().triggered)
        throw std::runtime_error("A single layer with a pixel selection must enable only alignment");
    congregation::native::set_layer_layout_menu_state(
        menu, congregation::native::layer_layout_menu_state(2, false, true));
    if (align->children.front().enabled || distribute->children.front().enabled)
        throw std::runtime_error("Layer layout must be unavailable for a selected mask target");
    if (!congregation::native::menu_action_respects_text_focus(Action::layer_align_left) ||
        congregation::native::quick_mask_allows_action(Action::layer_align_left) ||
        !congregation::native::menu_action_respects_text_focus(Action::layer_distribute_right) ||
        congregation::native::quick_mask_allows_action(Action::layer_distribute_right))
        throw std::runtime_error("Layer layout must respect text and Quick Mask editing");
    const auto link = std::find_if(menu[4].children.begin(), menu[4].children.end(),
                                   [](const auto& row) { return row.id == "link-layers"; });
    if (link == menu[4].children.end() ||
        !congregation::native::set_menu_command_state(menu, "link-layers", "Unlink Layers", true) ||
        link->title != "Unlink Layers" || !link->enabled ||
        !congregation::native::set_menu_command_state(menu, "link-layers", "Link Layers", false) ||
        link->title != "Link Layers" || link->enabled || !link->triggered)
        throw std::runtime_error("Link command title and availability were not published on the menu tree");
    if (congregation::native::quick_mask_allows_action(Action::rename_layer_command) ||
        !congregation::native::menu_action_respects_text_focus(Action::rename_layer_command))
        throw std::runtime_error("Rename must respect Quick Mask and active text input");
    if (congregation::native::quick_mask_allows_action(Action::layer_mask_reveal_all) ||
        congregation::native::quick_mask_allows_action(Action::layer_mask_from_transparency) ||
        congregation::native::quick_mask_allows_action(Action::layer_mask_delete) ||
        congregation::native::quick_mask_allows_action(Action::layer_mask_apply) ||
        congregation::native::quick_mask_allows_action(Action::layer_mask_disable))
        throw std::runtime_error("Quick Mask must own the uncommitted mask state");
    const auto layer_mask = std::find_if(menu[4].children.begin(), menu[4].children.end(),
                                         [](const auto& row) { return row.id == "layer-mask"; });
    if (layer_mask == menu[4].children.end()) throw std::runtime_error("Layer Mask submenu missing");
    constexpr ExpectedRow mask_rows[]{
        {.title="Reveal All", .action=Action::layer_mask_reveal_all},
        {.title="Hide All", .action=Action::layer_mask_hide_all},
        {.title="Reveal Selection", .action=Action::layer_mask_reveal_selection},
        {.title="Hide Selection", .action=Action::layer_mask_hide_selection},
        {.title="From Transparency", .action=Action::layer_mask_from_transparency}, {},
        {.title="Delete", .action=Action::layer_mask_delete},
        {.title="Apply", .action=Action::layer_mask_apply},
        {.title="Disable", .action=Action::layer_mask_disable},
        {.title="Enable", .action=Action::layer_mask_enable},
    };
    check_menu(*layer_mask, mask_rows, invoked);
    const auto transform = std::find_if(menu[1].children.begin(), menu[1].children.end(),
                                       [](const auto& item) { return item.id == "transform"; });
    if (transform == menu[1].children.end()) throw std::runtime_error("Transform submenu is missing");
    constexpr ExpectedRow transform_rows[]{
        {"Scale"}, {"Rotate"}, {"Skew"}, {"Distort"}, {"Perspective"}, {"Warp"}, {},
        {.title="Rotate 180°", .action=Action::transform_fixed_180},
        {.title="Rotate 90° Clockwise", .action=Action::transform_fixed_clockwise},
        {.title="Rotate 90° Counter Clockwise", .action=Action::transform_fixed_counterclockwise}, {},
        {.title="Flip Horizontal", .action=Action::transform_fixed_horizontal},
        {.title="Flip Vertical", .action=Action::transform_fixed_vertical},
    };
    check_menu(*transform, transform_rows, invoked);
    const auto purge = std::find_if(menu[1].children.begin(), menu[1].children.end(),
                                    [](const auto& item) { return item.id == "purge"; });
    if (purge == menu[1].children.end()) throw std::runtime_error("Purge submenu is missing");
    constexpr ExpectedRow purge_rows[]{
        {.title="Undo", .action=Action::purge_histories}, {"Clipboard"}, {.title="Histories", .action=Action::purge_histories},
        {"All"}, {"Video Cache"},
    };
    check_menu(*purge, purge_rows, invoked);
    const auto vector_mask = std::find_if(menu[4].children.begin(), menu[4].children.end(),
                                          [](const auto& row) { return row.id == "vector-mask"; });
    if (vector_mask == menu[4].children.end()) throw std::runtime_error("Vector Mask submenu missing");
    constexpr ExpectedRow vector_rows[]{
        {.title="Reveal All", .action=Action::vector_mask_reveal_all},
        {.title="Hide All", .action=Action::vector_mask_hide_all},
        {.title="Current Path", .action=Action::vector_mask_current_path, .disabled=true}, {},
        {.title="Delete", .action=Action::vector_mask_delete},
        {.title="Disable", .action=Action::vector_mask_disable},
        {.title="Enable", .action=Action::vector_mask_enable},
    };
    check_menu(*vector_mask, vector_rows, invoked);
    const auto arrange = std::find_if(menu[4].children.begin(), menu[4].children.end(),
                                      [](const auto& row) { return row.id == "arrange-layers"; });
    if (arrange == menu[4].children.end()) throw std::runtime_error("Arrange submenu missing");
    constexpr ExpectedRow arrange_rows[]{
        {.title="Bring to Front", .key="]", .shift=true, .action=Action::layer_arrange_front},
        {.title="Bring Forward", .key="]", .action=Action::layer_arrange_forward},
        {.title="Send Backward", .key="[", .action=Action::layer_arrange_backward},
        {.title="Send to Back", .key="[", .shift=true, .action=Action::layer_arrange_back},
        {.title="Reverse", .action=Action::layer_arrange_reverse},
    };
    check_menu(*arrange, arrange_rows, invoked);
    check_menu(menu[5], image_rows, invoked);
    const auto analysis = std::find_if(menu[5].children.begin(), menu[5].children.end(),
                                       [](const auto& row) { return row.id == "image-analysis"; });
    if (analysis == menu[5].children.end() || analysis->children.size() != 4 ||
        analysis->children[0].title != "Set Measurement Scale" ||
        analysis->children[1].title != "Select Data Points" ||
        analysis->children[2].title != "Record Measurements" ||
        analysis->children[3].title != "Place Scale Marker…" ||
        analysis->children[0].children.size() != 2 || analysis->children[1].children.size() != 1 ||
        analysis->children[0].children[0].title != "Default (1 Pixel = 1 Pixel)" ||
        analysis->children[0].children[0].enabled || !analysis->children[0].children[0].triggered ||
        analysis->children[0].children[1].title != "Custom…" ||
        analysis->children[1].children[0].title != "Custom…" ||
        analysis->children[2].enabled || analysis->children[3].enabled)
        throw std::runtime_error("Analysis submenu structure or command state changed");
    const auto rotation = std::find_if(menu[5].children.begin(), menu[5].children.end(),
                                       [](const auto& row) { return row.id == "image-rotation"; });
    if (rotation == menu[5].children.end()) throw std::runtime_error("Image Rotation submenu missing");
    constexpr ExpectedRow rotation_rows[]{
        {.title="180°", .action=Action::image_rotate_180},
        {.title="90° Clockwise", .action=Action::image_rotate_clockwise},
        {.title="90° Counter Clockwise", .action=Action::image_rotate_counterclockwise},
        {.title="Arbitrary…", .action=Action::image_rotate_arbitrary}, {},
        {.title="Flip Canvas Horizontal", .action=Action::image_flip_horizontal},
        {.title="Flip Canvas Vertical", .action=Action::image_flip_vertical},
    };
    check_menu(*rotation, rotation_rows, invoked);
    if (congregation::native::quick_mask_allows_action(Action::image_rotate_clockwise) ||
        !congregation::native::menu_action_respects_text_focus(Action::image_rotate_clockwise))
        throw std::runtime_error("Image rotation must respect Quick Mask and text input");
    if (congregation::native::quick_mask_allows_action(Action::crop_to_selection) ||
        !congregation::native::menu_action_respects_text_focus(Action::crop_to_selection))
        throw std::runtime_error("Selection crop must respect Quick Mask and active text input");
    check_menu(menu[6], sequence_rows, invoked);
    check_menu(menu[7], filter_rows, invoked);
    const auto sharpen = std::find_if(menu[7].children.begin(), menu[7].children.end(),
                                      [](const auto& row) { return row.id == "filter-sharpen"; });
    if (sharpen == menu[7].children.end()) throw std::runtime_error("Sharpen submenu missing");
    constexpr ExpectedRow sharpen_rows[]{
        {.title="Sharpen", .action=Action::filter_sharpen},
        {.title="Sharpen More", .action=Action::filter_sharpen_more},
        {.title="Sharpen Edges", .action=Action::filter_sharpen_edges}, {},
        {"Smart Sharpen…"}, {"Unsharp Mask…"},
    };
    check_menu(*sharpen, sharpen_rows, invoked);
    const auto filter_submenu = [&](std::string_view id) -> const auto& {
        const auto found = std::find_if(menu[7].children.begin(), menu[7].children.end(),
                                        [&](const auto& row) { return row.id == id; });
        if (found == menu[7].children.end()) throw std::runtime_error("Filter submenu missing");
        return *found;
    };
    constexpr ExpectedRow blur_rows[]{
        {.title="Average", .action=Action::filter_average}, {.title="Blur", .action=Action::filter_blur},
        {.title="Blur More", .action=Action::filter_blur_more}, {"Box Blur…"}, {"Gaussian Blur…"},
        {"Lens Blur…"}, {"Motion Blur…"}, {"Radial Blur…"}, {"Shape Blur…"}, {"Smart Blur…"}, {"Surface Blur…"},
    };
    constexpr ExpectedRow noise_rows[]{
        {"Add Noise…"}, {.title="Despeckle", .action=Action::filter_despeckle},
        {"Dust & Scratches…"}, {"Median…"}, {"Reduce Noise…"},
    };
    constexpr ExpectedRow pixelate_rows[]{
        {"Color Halftone…"}, {"Crystallize…"}, {.title="Facet", .action=Action::filter_facet},
        {.title="Fragment", .action=Action::filter_fragment}, {"Mezzotint…"}, {"Mosaic…"}, {"Pointillize…"},
    };
    constexpr ExpectedRow stylize_rows[]{
        {"Diffuse…"}, {"Emboss…"}, {"Extrude…"}, {.title="Find Edges", .action=Action::filter_find_edges},
        {"Oil Paint…"}, {.title="Solarize", .action=Action::filter_solarize}, {"Tiles…"}, {"Trace Contour…"}, {"Wind…"},
    };
    constexpr ExpectedRow video_rows[]{{"De-Interlace…"}, {.title="NTSC Colors", .action=Action::filter_ntsc_colors}};
    constexpr ExpectedRow render_rows[]{
        {.title="Clouds", .action=Action::filter_clouds},
        {.title="Difference Clouds", .action=Action::filter_difference_clouds},
        {"Fibers…"}, {"Lens Flare…"}, {"Lighting Effects…"},
    };
    check_menu(filter_submenu("filter-blur"), blur_rows, invoked);
    check_menu(filter_submenu("filter-noise"), noise_rows, invoked);
    check_menu(filter_submenu("filter-pixelate"), pixelate_rows, invoked);
    check_menu(filter_submenu("filter-stylize"), stylize_rows, invoked);
    check_menu(filter_submenu("filter-video"), video_rows, invoked);
    check_menu(filter_submenu("filter-render"), render_rows, invoked);
    if (congregation::native::quick_mask_allows_action(Action::filter_clouds) ||
        congregation::native::quick_mask_allows_action(Action::filter_difference_clouds) ||
        !congregation::native::menu_action_respects_text_focus(Action::filter_clouds) ||
        !congregation::native::menu_action_respects_text_focus(Action::filter_difference_clouds))
        throw std::runtime_error("Cloud filters must respect focused text and Quick Mask editing");
    check_menu(menu[8], three_d_rows, invoked);
    // A Wayland host has no native application-menu accelerator. It resolves
    // enabled menu leaves from the same tree that is rendered by LVUI.
    const auto text_safe_commands = congregation::native::text_safe_menu_shortcuts();
    const auto resolve = [&](std::string key, bool shift=false, bool alt=false, bool text=false) {
        return congregation::native::resolve_menu_shortcut(menu,
            {.kind=ii::gui::WidgetInputKind::key_down, .key=ii::gui::WidgetKey::character,
             .shift=shift, .text=std::move(key), .control=true, .alt=alt, .text_input_active=text},
            ii::gui::HostBackend::wayland, text_safe_commands);
    };
    auto front_key=resolve("}", true);
    if (front_key.status!=congregation::native::MenuShortcutStatus::matched ||
        front_key.id!="layer-arrange-front")
        throw std::runtime_error("Shift+Control+] did not resolve Bring to Front");
    auto back_key=resolve("{", true);
    if (back_key.status!=congregation::native::MenuShortcutStatus::matched ||
        back_key.id!="layer-arrange-back")
        throw std::runtime_error("Shift+Control+[ did not resolve Send to Back");
    if (resolve("]", false, false, true).status!=congregation::native::MenuShortcutStatus::not_found)
        throw std::runtime_error("Layer arrangement captured an active text editor");
    auto search_key = resolve("F", true, true, true);
#if CONGREGATION_LAYER_NAME_FILTER
    if (search_key.status != congregation::native::MenuShortcutStatus::matched ||
        search_key.id != "find-layers" || !search_key.action)
        throw std::runtime_error("Wayland did not route Find Layers while text has focus");
    invoked = Action::quit;
    search_key.action();
    if (invoked != Action::find_layers)
        throw std::runtime_error("Wayland layer search shortcut dispatched the wrong action");
#else
    if (search_key.status != congregation::native::MenuShortcutStatus::not_found || search_key.action)
        throw std::runtime_error("An unavailable layer search exposed a shortcut");
#endif
    auto wayland_menu=congregation::native::application_menu([&](Action action){invoked=action;}, ii::gui::HostBackend::wayland);
    const ii::gui::WidgetInput f12{.kind=ii::gui::WidgetInputKind::key_down,
                                  .key=ii::gui::WidgetKey::character,.text="F12"};
    auto revert_key=congregation::native::resolve_menu_shortcut(wayland_menu,f12,ii::gui::HostBackend::wayland);
    if(revert_key.status!=congregation::native::MenuShortcutStatus::matched||revert_key.id!="revert")
        throw std::runtime_error("Wayland F12 did not resolve Revert");
    revert_key.action();
    if(invoked!=Action::revert_document)throw std::runtime_error("F12 dispatched the wrong command");
    auto text_f12=f12;text_f12.text_input_active=true;
    if(congregation::native::resolve_menu_shortcut(wayland_menu,text_f12,ii::gui::HostBackend::wayland).status!=
       congregation::native::MenuShortcutStatus::not_found)
        throw std::runtime_error("Revert captured an active text editor");
    for (const auto platform : {ii::gui::HostBackend::cocoa, ii::gui::HostBackend::win32,
                                ii::gui::HostBackend::x11, ii::gui::HostBackend::wayland}) {
        const auto desktop_menu=congregation::native::application_menu([&](Action action){invoked=action;},platform);
        const auto print=std::ranges::find(desktop_menu.front().children,std::string_view{"print-one-copy"},
                                           &ii::gui::AppMenuItem::id);
        if (print==desktop_menu.front().children.end() || !print->enabled || !print->triggered)
            throw std::runtime_error("Print One Copy is unavailable on a desktop menu");
        invoked=Action::quit;print->triggered();
        if (invoked!=Action::print_one_copy) throw std::runtime_error("Print menu dispatched a different action");
        const ii::gui::WidgetInput shortcut{.kind=ii::gui::WidgetInputKind::key_down,
            .key=ii::gui::WidgetKey::character,.shift=true,
            .text=platform==ii::gui::HostBackend::cocoa ? "\uF709" : "F6"};
        auto resolved=congregation::native::resolve_menu_shortcut(desktop_menu,shortcut,platform);
        if (resolved.status!=congregation::native::MenuShortcutStatus::matched || resolved.id!="select-modify-feather")
            throw std::runtime_error("Shift+F6 did not resolve Feather on a desktop platform");
        invoked=Action::quit;resolved.action();
        if (invoked!=Action::feather_selection) throw std::runtime_error("Shift+F6 dispatched a different action");
        auto focused=shortcut;focused.text_input_active=true;
        if (congregation::native::resolve_menu_shortcut(desktop_menu,focused,platform).status!=
            congregation::native::MenuShortcutStatus::not_found)
            throw std::runtime_error("Feather shortcut captured a focused text editor");
        ii::gui::WidgetInput open_as_key{.kind=ii::gui::WidgetInputKind::key_down,
            .key=ii::gui::WidgetKey::character,.shift=true,.text="o"};
        open_as_key.alt=true;
        open_as_key.meta=platform==ii::gui::HostBackend::cocoa;
        open_as_key.control=platform!=ii::gui::HostBackend::cocoa;
        auto open_as=congregation::native::resolve_menu_shortcut(desktop_menu,open_as_key,platform);
        if (open_as.status!=congregation::native::MenuShortcutStatus::matched || open_as.id!="open-as" || !open_as.action)
            throw std::runtime_error("Open As shortcut did not resolve on a desktop platform");
        invoked=Action::quit;open_as.action();
        if (invoked!=Action::open_as) throw std::runtime_error("Open As shortcut dispatched a different action");
    }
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
    const auto no_focus_permission=congregation::native::resolve_menu_shortcut(menu,
        {.kind=ii::gui::WidgetInputKind::key_down,.key=ii::gui::WidgetKey::character,
         .text="'",.control=true,.text_input_active=true},ii::gui::HostBackend::wayland);
    if (no_focus_permission.status!=congregation::native::MenuShortcutStatus::not_found)
        throw std::runtime_error("Text-safe commands must be explicitly permitted by the caller");
    const auto extras_key=resolve("h",false,false,true);
    if (extras_key.status!=congregation::native::MenuShortcutStatus::matched || extras_key.id!="view-extras")
        throw std::runtime_error("Control+H did not resolve Extras during text editing");
    invoked=Action::quit;extras_key.action();
    if (invoked!=Action::toggle_extras)
        throw std::runtime_error("The Extras shortcut dispatched a different command");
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
