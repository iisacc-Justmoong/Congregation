#pragma once
#include "Tools/GradientSettings.h"
#include "Color/EditorColor.h"
#include "Canvas/SnapSolver.h"
#include "Canvas/ProofMode.h"
#include "Shared/PresentationList.h"
#include <LVUI>
#include <iiGUI>
#include <functional>
#include <charconv>
#include <stdexcept>
#include <string_view>
#include <utility>
#include "Tools/ToolSettings.h"
#include "Document/LayerCreation.h"
#include "Document/SelectedContent.h"
#include "Timeline/TimelineModel.h"
#include "Workspace/InspectorSegments.h"
#include "Workspace/SavedBrushList.h"
#include "Workspace/SavedPatternList.h"
#include "Workspace/SavedShapeList.h"
#include "Workspace/GenerationPanelState.h"
#include "Workspace/GlobalApplicationMenu.h"
#include <Agent/WorkspaceAgentClient.h>

namespace congregation::ui
{
enum class Action
{
    toggle_layer_visibility,
    close_notice,
    open_join,
    general_tab,
    profile_tab,
    members_tab,
    open_avatar,
    restore_license,
    dismiss_license,
    reconnect_society_container,
    choose_society_container,
    dismiss_society_onboarding,
    open_shapes,
    size_minus,
    size_plus,
    zoom_tool,
    presentation,
    eyedropper,
    remove_member,
    open_color,
    close_color,
    create_canvas,
    cancel_canvas,
    choose_profile,
    clear_profile,
    diamond,
    star,
    rectanglebubble,
    ellipsebubble,
    new_document,
    add_canvas,
    open,
    open_as,
    close_document,
    close_all_documents,
    close_other_documents,
    save_before_close,
    discard_before_close,
    cancel_close_document,
    confirm_document_replacement,
    cancel_document_replacement,
    save,
    save_as,
    save_copy_document,
    // Requests the owner's authorized, single-copy device workflow.
    print_one_copy,
    revert_document,
    export_document,
    undo,
    redo,
    toggle_last_state,
    purge_histories,
    confirm_purge_histories,
    cancel_purge_histories,
    select_all,
    // Start a bounded, owner-mediated semantic selection for the active frame.
    select_subject,
    select_sky,
    feather_selection,
    confirm_selection_feather,
    cancel_selection_feather,
    expand_selection,
    contract_selection,
    border_selection,
    smooth_selection,
    confirm_selection_resize,
    cancel_selection_resize,
    select_all_layers,
    group_layers,
    ungroup_layers,
    confirm_ungroup_discard,
    cancel_ungroup_discard,
    link_layers,
    select_linked_layers,
    grow_selection,
    select_similar,
    isolate_layers,
    find_layers,
    deselect_layers,
    clear_selection,
    reselect,
    invert_selection,
    toggle_quick_mask,
    apply_crop,
    crop_to_selection,
    image_reveal_all,
    image_duplicate,
    define_brush_preset,
    confirm_define_brush_preset,
    cancel_define_brush_preset,
    confirm_image_duplicate,
    cancel_image_duplicate,
    view_flip_horizontal,
    toggle_pattern_preview,
    toggle_pixel_aspect_correction,
    pixel_aspect_custom,
    pixel_aspect_delete,
    pixel_aspect_reset,
    pixel_aspect_catalog_apply,
    confirm_pixel_aspect_custom,
    cancel_pixel_aspect_custom,
    append_pixel_aspect_defaults,
    replace_pixel_aspect_defaults,
    cancel_pixel_aspect_reset,
    pixel_aspect_square,
    pixel_aspect_ntsc,
    pixel_aspect_pal,
    pixel_aspect_ntsc_wide,
    pixel_aspect_hdv,
    pixel_aspect_pal_wide,
    pixel_aspect_anamorphic,
    pixel_aspect_dvcpro,
    transform_fixed_180,
    transform_fixed_clockwise,
    transform_fixed_counterclockwise,
    transform_fixed_horizontal,
    transform_fixed_vertical,
    image_rotate_arbitrary,
    confirm_arbitrary_rotation,
    cancel_arbitrary_rotation,
    image_rotate_180,
    image_rotate_clockwise,
    image_rotate_counterclockwise,
    image_flip_horizontal,
    image_flip_vertical,
    image_auto_tone,
    image_auto_contrast,
    image_auto_color,
    filter_sharpen,
    filter_sharpen_more,
    filter_sharpen_edges,
    filter_clouds,
    filter_difference_clouds,
    filter_average,
    filter_blur,
    filter_blur_more,
    filter_despeckle,
    filter_facet,
    filter_fragment,
    filter_find_edges,
    filter_solarize,
    filter_ntsc_colors,
    cancel_crop,
    preferences,
    add_layer,
    open_new_layer_menu,
    duplicate_layer,
    delete_layer,
    flatten_image,
    merge_layers,
    merge_visible_layers,
    copy_layer_css,
    copy_layer_svg,
    quick_export_jpg,
    rename_layer_command,
    layer_arrange_front,
    layer_arrange_forward,
    layer_arrange_backward,
    layer_arrange_back,
    layer_align_top,
    layer_align_vertical_centers,
    layer_align_bottom,
    layer_align_left,
    layer_align_horizontal_centers,
    layer_align_right,
    layer_distribute_top,
    layer_distribute_vertical_centers,
    layer_distribute_bottom,
    layer_distribute_left,
    layer_distribute_horizontal_centers,
    layer_distribute_right,
    layer_distribute_horizontal_gaps,
    layer_distribute_vertical_gaps,
    create_layer_mask,
    layer_mask_reveal_all,
    layer_mask_hide_all,
    layer_mask_reveal_selection,
    layer_mask_hide_selection,
    layer_mask_from_transparency,
    layer_mask_delete,
    layer_mask_apply,
    layer_mask_disable,
    layer_mask_enable,
    vector_mask_reveal_all,
    vector_mask_hide_all,
    vector_mask_delete,
    vector_mask_disable,
    vector_mask_enable,
    create_clipping_mask,
    toggle_clipping_mask,
    delete_timeline_target,
    brush,
    eraser,
    line,
    rectangle,
    ellipse,
    triangle,
    fill,
    text,
    image,
    select,
    pan,
    zoom_in,
    zoom_out,
    zoom_100,
    zoom_200,
    view_print_size,
    view_actual_size,
    timeline_zoom_in,
    timeline_zoom_out,
    fit,
    fit_layer,
    fit_artboard,
    cut,
    clear_pixels,
    copy,
    paste,
    activate,
    forget_license,
    cancel_sign_in,
    open_society,
    profile,
    check_update,
    install_update,
    host_session,
    join_session,
    leave_session,
    invite,
    accept_invite,
    reject_invite,
    quit,
    save_tool_settings,
    choose_asset_library,
    choose_texture,
    insert_asset,
    open_asset_library,
    window_close,
    window_minimize,
    window_toggle_maximize,
    toggle_rulers,
    toggle_grid,
    // Window-local snapping preferences, separate from document history.
    toggle_snap,
    snap_to_grid,
    snap_to_document_bounds,
    snap_to_layers,
    snap_to_all,
    snap_to_none,
    // Toggle non-printing overlay visibility without modifying the document.
    toggle_extras,
    // Change only this window's selection-edge display preference.
    toggle_selection_edges,
    // Appended to preserve existing action values at native boundaries.
    define_pattern_preset,
    confirm_define_pattern_preset,
    cancel_define_pattern_preset,
    // Appended values preserve earlier native command identities.
    define_custom_shape_preset,
    confirm_define_custom_shape_preset,
    cancel_define_custom_shape_preset,
    rasterize_shape,
    // Appended to preserve earlier native command identities.
    purge_video_cache,
    rasterize_video,
    // Appended to preserve existing native command identities.
    rasterize_vector_mask,
    // Appended to preserve existing native command identities.
    purge_clipboard,
    // New values are appended so existing platform command IDs stay stable.
    purge_all,
    confirm_purge_all,
    cancel_purge_all,
    // Preserve all prior native command identities while adding matte actions.
    remove_black_matte,
    remove_white_matte,
    // Keep earlier native command identities stable when adding object masks.
    mask_all_objects,
    // Append to retain the numeric identities used by existing native menus.
    defringe_layer,
    // Keep existing native menu command identifiers stable.
    paste_in_place,
    paste_into,
    paste_outside,
    // Preserve the pre-existing merged-copy action when Copy targets a layer.
    copy_merged,
    // Append command identities so existing native menu bindings stay stable.
    image_adjust_invert,
    image_adjust_desaturate,
    image_adjust_equalize,
    equalize_selected_area,
    equalize_entire_layer,
    cancel_equalize,
    // Appended identities preserve the existing desktop command ABI.
    copy_layer_style_command,
    paste_layer_style_command,
    clear_layer_style_command,
    // Appended Boolean operations keep all earlier command identities stable.
    combine_shapes_union,
    combine_shapes_subtract,
    combine_shapes_intersect,
    combine_shapes_xor,
    // Preserve existing command identities while exposing the playhead action.
    new_blank_video_layer,
    // Keep earlier native action identities stable across all backends.
    insert_blank_video_frame,
    duplicate_video_frame,
    delete_video_frame,
    // Append the native file chooser action without renumbering existing IDs.
    new_video_layer_from_file,
    // Window-local timeline magnet; appending preserves existing command IDs.
    toggle_timeline_snap,
    // Navigation identities are appended so existing native actions remain stable.
    timeline_gap_next_sequence,
    timeline_gap_previous_sequence,
    timeline_gap_next_track,
    timeline_gap_previous_track,
    // Slice commands append identities without changing existing native IDs.
    new_layer_based_slice,
    clear_slices,
    toggle_slices,
    snap_to_slices,
    // Append without renumbering earlier native actions.
    crop_and_straighten_photos,
    // Window-local proof commands retain earlier native command identities.
    proof_working_cmyk,
    toggle_proof_colors,
    toggle_gamut_warning,
    // Sequence identities are appended to preserve all existing menu IDs.
    toggle_sequence_timeline,
    sequence_linked_selection,
    sequence_selection_follows,
    sequence_show_through,
    sequence_add_edit,
    sequence_add_edit_all,
    sequence_extend_edit,
    sequence_close_gap,
    sequence_lift,
    sequence_extract,
    sequence_make_subsequence,
    sequence_set_work_start,
    sequence_set_work_end,
    sequence_render_effects,
    sequence_render_work_area,
    sequence_render_selection,
    sequence_delete_render_files,
    sequence_delete_work_area_render_files,
    sequence_cancel_render,
    proof_protanopia,
    proof_deuteranopia,
    // Desktop 3D actions append stable identities without renumbering earlier commands.
    scene_3d_import,
    scene_3d_merge,
    scene_3d_group_all,
    scene_3d_group,
    scene_3d_ground,
    scene_3d_pack,
    scene_3d_render,
    scene_3d_rasterize,
    // Default transitions are independently undoable sequence operations.
    sequence_video_transition,
    sequence_audio_transition,
    sequence_default_transitions,
    sequence_render_audio,
    toggle_guides,
    toggle_guide_lock,
    clear_guides,
    clear_selected_guides,
    clear_artboard_guides,
    clear_canvas_guides,
    new_guides_from_shape,
    snap_to_guides,
    toggle_slice_lock,
    scene_3d_postcard,
    // Append to preserve existing native command identities.
    combine_shapes_merge_components,
    restore_video_frame,
    restore_all_video_frames,
    replace_video_footage,
    // Appended menu actions preserve all previously exposed numeric values.
    measurement_scale_default,
    measurement_scale_catalog_apply,
    vector_mask_current_path,
    scene_3d_make_work_path,
    toggle_target_path,
    script_delete_empty_layers,
    script_flatten_layer_effects,
    script_flatten_masks,
    scene_3d_select_paintable,
    toggle_layer_edges,
    toggle_pixel_grid,
    toggle_canvas_guides,
    toggle_artboard_guides,
    show_all_extras,
    show_no_extras,
    scene_3d_split_extrusion,
    script_browse,
    scene_3d_unify,
    scene_3d_extrude_layer,
    scene_3d_extrude_path,
    scene_3d_extrude_selection,
    scene_3d_tiled_painting,
    image_mode_grayscale,
    image_mode_rgb,
    image_mode_cmyk,
    image_mode_lab,
    image_mode_multichannel,
    image_depth_8,
    image_depth_16,
    image_depth_32,
    confirm_color_mode,
    cancel_color_mode,
    // New caption commands append stable native action identities.
    sequence_add_caption_track,
    sequence_next_caption,
    sequence_previous_caption,
    sequence_show_caption_tracks,
    sequence_hide_caption_tracks,
    sequence_show_targeted_caption_tracks,
    sequence_merge_captions,
    // A preset migration uses an explicitly selected previous data directory.
    migrate_presets,
    // A generated caption is inserted at the current sequence playhead.
    sequence_add_caption,
    sequence_split_caption,
    // Import an explicitly chosen note source and toggle its view overlay.
    import_document_notes,
    toggle_document_notes,
    toggle_artboard_names,
    toggle_smart_guides,
    toggle_count,
    // Append native command identities; existing platform IDs stay stable.
    rasterize_fill_content,
    rasterize_smart_object,
    rasterize_layer,
    rasterize_all_layers,
    layer_arrange_reverse,
    proof_cyan_plate,
    proof_magenta_plate,
    proof_yellow_plate,
    proof_black_plate,
    proof_cmy_plates,
    proof_legacy_mac_rgb,
    proof_internet_srgb,
    proof_monitor_rgb,
    rasterize_type
};
class EditorBackend
{
  public:
    EditorBackend();
    virtual ~EditorBackend() { lifetime_.reset(); }
    std::shared_ptr<native::ToolSettings> parameters = std::make_shared<native::ToolSettings>();
    std::shared_ptr<native::TimelineModel> timeline = std::make_shared<native::TimelineModel>();
    // Shared selection context; panels resolve the current object without owning the document.
    std::shared_ptr<native::SelectedContentContext> selected_content = std::make_shared<native::SelectedContentContext>();
    // Shared presentation and explicit commands for the designed Generation panel.
    std::shared_ptr<GenerationPanelState> generation = std::make_shared<GenerationPanelState>();
    ii::core::Observable<double> tool_button_extent{lvui::icon_button_defaults::extent};
    ii::core::Observable<std::string> preset{"Textured oil · Normal"}, selected_tool{"brush"}, inspected_tool{"brush"},
        document_info{"1536 × 1024 · RGB / 16-bit · sRGB"}, asset_root{""}, society_local_record{""};
    ii::core::Observable<std::int64_t> society_storage_revision{0};
    ii::core::Observable<int> option_tab{0};
    ii::core::Observable<bool> grid_visible{false}, rulers_visible{true};
    ii::core::Observable<native::CanvasSnapSettings> snap_settings{native::CanvasSnapSettings{}};
    // A window-local layer-list filter; it never changes document visibility.
    ii::core::Observable<bool> isolated_layer_filter{false};
    // Search state and focus requests belong to this window, not the document.
    ii::core::Observable<bool> layer_name_search_active{false};
    ii::core::Observable<std::string> layer_name_search_query{std::string{}};
    ii::core::Observable<std::int64_t> layer_name_search_focus{0};
    // The window owns only confirmation visibility; the application owns the
    // document ticket and resolves stale requests on the document thread.
    ii::core::Observable<bool> purge_histories_confirmation{false};
    // Presentation only; the owner holds the value-based Purge All ticket.
    ii::core::Observable<bool> purge_all_confirmation{false};
    // The application owns the pending session token and save effect; this
    // view model exposes only the current confirmation and user decisions.
    ii::core::Observable<bool> close_document_confirmation{false};
    ii::core::Observable<std::string> close_document_message{std::string{}};
    void save_document_before_close() { send(Action::save_before_close); }
    void discard_document_before_close() { send(Action::discard_before_close); }
    void cancel_document_close() { send(Action::cancel_close_document); }
    // Replacement authorizations are held by the application with the
    // original destination fingerprint; the view exposes only the question.
    ii::core::Observable<bool> replace_document_confirmation{false};
    ii::core::Observable<std::string> replace_document_message{std::string{}};
    void confirm_document_replace() { send(Action::confirm_document_replacement); }
    void cancel_document_replace() { send(Action::cancel_document_replacement); }
    // The owner retains and revalidates the group and history ticket; this
    // view model carries only the explicit decision about group properties.
    ii::core::Observable<bool> ungroup_discard_confirmation{false};
    void confirm_ungroup_discard() { send(Action::confirm_ungroup_discard); }
    void cancel_ungroup_discard() { send(Action::cancel_ungroup_discard); }
    // This view only presents the destructive conversion decision. The
    // window owns and revalidates the captured document and history ticket.
    ii::core::Observable<bool> color_mode_confirmation{false};
    ii::core::Observable<std::string> color_mode_confirmation_title{std::string("Convert to Grayscale?")};
    ii::core::Observable<std::string> color_mode_confirmation_message{
        std::string("Converting discards color information. You can undo this change.")};
    void confirm_color_mode() { send(Action::confirm_color_mode); }
    void cancel_color_mode() { send(Action::cancel_color_mode); }
    // The view only presents a decision. The application owns and validates
    // the detached document ticket before either choice can mutate pixels.
    ii::core::Observable<bool> equalize_selection_open{false};
    void equalize_selected_area() { send(Action::equalize_selected_area); }
    void equalize_entire_layer() { send(Action::equalize_entire_layer); }
    void cancel_equalize() { send(Action::cancel_equalize); }
    // The app supplies available decoder choices and owns their callbacks;
    // the view only displays the current generation of those choices.
    ii::core::Observable<std::vector<GlobalApplicationMenu::Entry>> open_as_formats{
        std::vector<GlobalApplicationMenu::Entry>{}};
    MenuContentLifetime open_as_menu_content;
    // The owner publishes real, selectable brush presets independently of design studies.
    std::shared_ptr<SavedBrushList> saved_brushes = std::make_shared<SavedBrushList>();
    // The view keeps only the requested name and an error; the document,
    // selection and catalog generation remain in the application owner.
    ii::core::Observable<bool> brush_preset_open{false};
    ii::core::Observable<std::string> brush_preset_name{std::string{}}, brush_preset_error{std::string{}};
    void set_brush_preset_name(std::string value) { brush_preset_name.set(std::move(value)); brush_preset_error.set(""); }
    void confirm_brush_preset() { send(Action::confirm_define_brush_preset); }
    void cancel_brush_preset() { send(Action::cancel_define_brush_preset); }
    // Pattern rows and name input are presentation state; the application
    // validates the catalog and document snapshots before doing any work.
    std::shared_ptr<SavedPatternList> saved_patterns = std::make_shared<SavedPatternList>();
    ii::core::Observable<bool> pattern_preset_open{false};
    ii::core::Observable<std::string> pattern_preset_name{std::string{}}, pattern_preset_error{std::string{}};
    void set_pattern_preset_name(std::string value) { pattern_preset_name.set(std::move(value)); pattern_preset_error.set(""); }
    void confirm_pattern_preset() { send(Action::confirm_define_pattern_preset); }
    void cancel_pattern_preset() { send(Action::cancel_define_pattern_preset); }
    // The view owns only simple input and row projections. The application
    // checks the selected vector, document revision and catalog generation.
    std::shared_ptr<SavedShapeList> saved_shapes = std::make_shared<SavedShapeList>();
    ii::core::Observable<bool> shape_preset_open{false};
    ii::core::Observable<std::string> shape_preset_name{std::string{}}, shape_preset_error{std::string{}};
    void set_shape_preset_name(std::string value) { shape_preset_name.set(std::move(value)); shape_preset_error.set(""); }
    void confirm_shape_preset() { send(Action::confirm_define_custom_shape_preset); }
    void cancel_shape_preset() { send(Action::cancel_define_custom_shape_preset); }
    // The app owns the source identity and revision; this view model retains
    // only simple user input while the duplicate request is pending.
    ii::core::Observable<bool> duplicate_dialog_open{false}, duplicate_merged{false};
    ii::core::Observable<std::string> duplicate_name{std::string{}}, duplicate_error{std::string{}};
    void set_duplicate_name(std::string value) { duplicate_name.set(std::move(value)); duplicate_error.set(""); }
    void set_duplicate_merged(bool value) { duplicate_merged.set(value); }
    void confirm_image_duplicate() { send(Action::confirm_image_duplicate); }
    void cancel_image_duplicate() { send(Action::cancel_image_duplicate); }
    // Only input and presentation live here. The application retains the
    // observed settings revision and commits changes after a checked write.
    ii::core::Observable<bool> pixel_ratio_custom_open{false}, pixel_ratio_reset_open{false};
    ii::core::Observable<std::string> pixel_ratio_name{std::string{}}, pixel_ratio_factor{"1"}, pixel_ratio_error{std::string{}};
    ii::core::Observable<std::vector<GlobalApplicationMenu::Entry>> pixel_ratio_delete_choices{
        std::vector<GlobalApplicationMenu::Entry>{}};
    MenuContentLifetime pixel_ratio_delete_content;
    void set_pixel_ratio_name(std::string value) { pixel_ratio_name.set(std::move(value)); pixel_ratio_error.set(""); }
    void set_pixel_ratio_factor(std::string value) { pixel_ratio_factor.set(std::move(value)); pixel_ratio_error.set(""); }
    void confirm_pixel_ratio() { send(Action::confirm_pixel_aspect_custom); }
    void cancel_pixel_ratio() { send(Action::cancel_pixel_aspect_custom); }
    void append_pixel_ratios() { send(Action::append_pixel_aspect_defaults); }
    void replace_pixel_ratios() { send(Action::replace_pixel_aspect_defaults); }
    void cancel_pixel_ratio_reset() { send(Action::cancel_pixel_aspect_reset); }
    // The view owns only temporary input; the application owns the revision
    // ticket and validates every confirmation on the document owner thread.
    ii::core::Observable<bool> arbitrary_rotation_open{false}, arbitrary_rotation_clockwise{true};
    ii::core::Observable<std::string> arbitrary_rotation_angle{"0"}, arbitrary_rotation_error{std::string{}};
    void set_arbitrary_rotation_angle(std::string value) {
        arbitrary_rotation_angle.set(std::move(value)); arbitrary_rotation_error.set("");
    }
    void choose_rotation_clockwise(bool value) { if (value) arbitrary_rotation_clockwise.set(true); }
    void choose_rotation_counterclockwise(bool value) { if (value) arbitrary_rotation_clockwise.set(false); }
    void confirm_rotation() { send(Action::confirm_arbitrary_rotation); }
    void cancel_rotation() { send(Action::cancel_arbitrary_rotation); }
    // Pending numeric input belongs to the view model. The application owns
    // and validates the selected document and pixel mask on confirmation.
    ii::core::Observable<bool> selection_feather_open{false};
    ii::core::Observable<std::string> selection_feather_radius{"1"}, selection_feather_error{std::string{}};
    void set_selection_feather_radius(std::string value) {
        selection_feather_radius.set(std::move(value)); selection_feather_error.set("");
    }
    void confirm_feather() { send(Action::confirm_selection_feather); }
    void cancel_feather() { send(Action::cancel_selection_feather); }
    // The owner validates the operation, document generation and numeric
    // input; the view model owns only the transient presentation values.
    ii::core::Observable<bool> selection_resize_open{false};
    ii::core::Observable<std::string> selection_resize_title{"Expand Selection"},
        selection_resize_radius{"1"}, selection_resize_error{std::string{}};
    // The existing single-number sheet serves selection and layer commands;
    // the owner supplies accessible labels for the currently pending request.
    ii::core::Observable<std::string> selection_resize_sheet_title{"Modify Selection"},
        selection_resize_input_accessibility{"Selection distance in pixels"};
    void set_selection_resize_radius(std::string value) {
        selection_resize_radius.set(std::move(value)); selection_resize_error.set("");
    }
    void confirm_selection_resize() { send(Action::confirm_selection_resize); }
    void cancel_selection_resize() { send(Action::cancel_selection_resize); }
    // Forward the user's primary choice; the application validates its ticket.
    void confirm_history_purge() { send(Action::confirm_purge_histories); }
    // Forward cancellation or dismissal without granting document access.
    void cancel_history_purge() { send(Action::cancel_purge_histories); }
    // The view reports the decision; it never owns or mutates purge targets.
    void confirm_all_purge() { send(Action::confirm_purge_all); }
    void cancel_all_purge() { send(Action::cancel_purge_all); }
    // Window-local master switch; individual overlay settings remain intact.
    ii::core::Observable<bool> extras_visible{true};
    // The selection owner controls the masks; this is a view-only preference.
    ii::core::Observable<bool> selection_edges_visible{true};
    // These window-owned overlay choices do not alter layer pixels or history.
    ii::core::Observable<bool> layer_edges_visible{false}, pixel_grid_visible{false};
    // Target path visibility is view-only and remains subordinate to Extras.
    ii::core::Observable<bool> target_path_visible{true};
    // Non-printing notes belong to the document; visibility belongs to a view.
    ii::core::Observable<bool> document_notes_visible{true};
    // Per-window non-printing labels and transient alignment hints.
    ii::core::Observable<bool> artboard_names_visible{true}, smart_guides_visible{true}, count_visible{true};
    // Slice overlay visibility belongs to this window, not the document.
    ii::core::Observable<bool> slices_visible{true};
    // Visibility and interaction locks belong to this window; coordinates
    // remain authored by the document and survive opening another view.
    ii::core::Observable<bool> guides_visible{true}, guides_locked{false}, slices_locked{false};
    // Scoped guide choices remain independent when the guide master is hidden.
    ii::core::Observable<bool> canvas_guides_visible{true}, artboard_guides_visible{true};
    // Window-local presentation state; it never changes the saved document.
    ii::core::Observable<bool> view_flipped{false};
    // A detached window preference; the document's pixels are not duplicated.
    ii::core::Observable<bool> pattern_preview{false};
    // Independent presentation preference: document pixel metadata is unchanged.
    ii::core::Observable<bool> pixel_aspect_correction{true};
    // Screen-proof switches belong to this window, never to the document.
    ii::core::Observable<bool> proof_colors{false}, gamut_warning{false};
    ii::core::Observable<native::ProofMode> proof_mode{native::ProofMode::working_cmyk};
    std::function<void(std::string)> tool_selected;
    std::function<void(native::NewLayerType)> new_layer_requested;
    std::function<void(std::filesystem::path)> asset_inserted;
    std::function<void(std::string)> builtin_asset_inserted;
    std::function<void(std::string, double)> layer_opacity_changed;
    std::function<void(std::string)> layer_mode_changed;
    std::function<void(int)> frame_rate_changed;
    std::function<void(std::string)> command;
    std::function<ii::core::Result<void>()> titlebar_drag;
    std::function<void(std::string)> agent_submit;
    std::function<void()> agent_present, agent_dismiss;
    // Open the selected global menu at its titlebar control.
    std::function<void(const std::string&)> global_menu_open;
    GlobalApplicationMenu global_menu;
    ii::core::Observable<std::vector<GlobalApplicationMenu::Entry>>& global_menu_heads = global_menu.heads;
    ii::core::Observable<std::vector<GlobalApplicationMenu::Entry>>& global_menu_rows = global_menu.rows;
    ii::core::Observable<std::vector<GlobalApplicationMenu::Entry>>& global_menu_active_rows = global_menu.active_rows;
    ii::core::Observable<bool>& global_menu_checked_rows = global_menu.checked_rows;
    ii::core::Observable<bool> global_menu_visible{false}, global_menu_compact{false};
    // Each menu owns its transient item generation independently in this window.
    MenuContentLifetime shape_menu_content, color_actions_content,
        new_layer_menu_content, layer_menu_content, avatar_menu_content;
    // Mount the selected category only for the opened popup generation.
    void global_menu_opened() { global_menu.opened(); }
    // Retire nested menu content before releasing the top-level item generation.
    void global_menu_closed() { global_menu.closed(); }
    // On compact windows, expose the same categories through a single button.
    void open_compact_global_menu() { global_menu.show_all(); if (global_menu_open) global_menu_open({}); }
    void set_parameter(native::ToolParameter, double);
    void set_parameter_normalized(native::ToolParameter, double);
    void step_parameter(native::ToolParameter, int);
    void reset_parameters();
    void sync_parameter_fields();
    void select_tool(std::string);
    void choose_tool_move() { select_tool("move"); }
    void choose_tool_rect_marquee() { select_tool("rect-marquee"); }
    void choose_tool_ellipse_marquee() { select_tool("ellipse-marquee"); }
    void choose_tool_lasso() { select_tool("lasso"); }
    void choose_tool_polygon_lasso() { select_tool("polygon-lasso"); }
    void choose_tool_magnetic_lasso() { select_tool("magnetic-lasso"); }
    void choose_tool_magic_wand() { select_tool("magic-wand"); }
    void choose_tool_crop() { select_tool("crop"); }
    void choose_tool_perspective_crop() { select_tool("perspective-crop"); }
    void choose_tool_color_picker() { select_tool("color-picker"); }
    void choose_tool_brush() { select_tool("brush"); }
    void choose_tool_pencil() { select_tool("pencil"); }
    void choose_tool_mixer_brush() { select_tool("mixer-brush"); }
    void choose_tool_dry_brush() { select_tool("dry-brush"); }
    void choose_tool_bristle_brush() { select_tool("bristle-brush"); }
    void choose_tool_eraser() { select_tool("eraser"); }
    void choose_tool_gradient() { select_tool("gradient"); }
    void choose_tool_paint_bucket() { select_tool("paint-bucket"); }
    void choose_tool_smudge() { select_tool("smudge"); }
    void choose_tool_clone_stamp() { select_tool("clone-stamp"); }
    void choose_tool_pattern_stamp() { select_tool("pattern-stamp"); }
    void choose_tool_healing_brush() { select_tool("healing-brush"); }
    void choose_tool_spot_heal() { select_tool("spot-heal"); }
    void choose_tool_blur() { select_tool("blur"); }
    void choose_tool_sharpen() { select_tool("sharpen"); }
    void choose_tool_dodge() { select_tool("dodge"); }
    void choose_tool_burn() { select_tool("burn"); }
    void choose_tool_sponge() { select_tool("sponge"); }
    void choose_tool_liquify() { select_tool("liquify"); }
    void choose_tool_warp() { select_tool("warp"); }
    void choose_tool_pen() { select_tool("pen"); }
    void choose_tool_curvature_pen() { select_tool("curvature-pen"); }
    void choose_tool_direct_select() { select_tool("direct-select"); }
    void choose_tool_add_anchor() { select_tool("add-anchor"); }
    void choose_tool_delete_anchor() { select_tool("delete-anchor"); }
    void choose_tool_rectangle() { select_tool("rectangle"); }
    void choose_tool_ellipse() { select_tool("ellipse"); }
    void choose_tool_polygon() { select_tool("polygon"); }
    void choose_tool_area_text() { select_tool("area-text"); }
    void choose_tool_path_text() { select_tool("path-text"); }
    void choose_tool_hand() { select_tool("hand"); }
    void choose_tool_rotate_view() { select_tool("rotate-view"); }
    void choose_tool_quick_mask() { select_tool("quick-mask"); }
    void choose_tool_imagezoomIn() { select_tool("imagezoomIn"); }
    void choose_tool_rulers() { select_tool("rulers"); }
    void choose_preset();
    void save_parameters() { send(Action::save_tool_settings); }
    ii::core::Observable<std::string> status{"Ready"}, notification_message{""}, title{"Untitled"}, tool{"Brush"},
        society_connection_status{"Automatic reconnection could not find a container."},
        zoom{"100%"}, account_status{"Open Society to check your Congregation license."}, text_value{"Text"}, session_address{""},
        display_name{"Guest"}, update_status{""}, account_email{"Not connected"}, agent_prompt{""}, agent_status{"Society workspace"}, agent_response{""},
        account_title{"Connect to Society"}, account_description{"Sign in to Society to verify your Congregation license."},
        account_button{"Open Society"}, account_guide{"Society verifies your iisacc account and license."},
        size_label{"2 px"}, flow_label{"100%"}, opacity_label{"100%"},
        hardness_label{"100%"}, spacing_label{"0.0 px"}, spacing_ratio_label{"15%"}, stabilizer_label{"0%"}, pressure_min_label{"0%"}, pressure_mid_label{"50%"}, pressure_max_label{"100%"};
    ii::core::Observable<bool> licensed{false}, needs_license{false}, can_activate{true}, signed_in{false}, signing_in{false},
        society_onboarding_open{false}, society_recovery_busy{false},
        start_recent{false}, discover{true}, pressure_enabled{true}, agent_busy{false},
        layer_controls{false}, chrome_visible{true}, custom_titlebar_visible{false}, native_titlebar_controls{false}, client_titlebar_controls{false}, general_visible{true}, profile_visible{false}, members_visible{false},
        start_new{true}, can_invite{false}, wand_contiguous{true}, wand_current_layer{false}, clone_aligned{true}, clone_current_layer{true},
        fill_contiguous{true}, fill_current_layer{false}, fill_target_current{false}, fill_preserve_alpha{false}, fill_antialias{false}, quick_mask_mode{false}, layer_mask_editing{false}, selection_antialias{true}, crop_destructive{false}, polygon_center{false}, polygon_fill{true}, polygon_outline{false};
    ii::core::Observable<double> brush_size{64}, opacity{1}, flow{.9}, hardness{.85}, spacing{.12},
        spacing_pixels{0}, stabilizer{.18}, pressure_min{0}, pressure_mid{.5}, pressure_max{1}, wand_tolerance{0}, fill_tolerance{0}, selection_feather{0}, magnetic_radius{12}, polygon_rotation{0}, polygon_stroke_width{1}, polygon_opacity{1};
    ii::core::Observable<double> brush_size_limit{native::ToolSettings::spec(native::ToolParameter::size).maximum};
    std::shared_ptr<native::GradientSettings> gradient_settings = std::make_shared<native::GradientSettings>();
    // LVUI consumes these independently of the presentation's widget library.
    std::shared_ptr<PresentationList> layer_source, member_source;
    ii::core::Observable<std::int64_t> layer_revision{0}, member_revision{0}, crop_aspect{0}, polygon_sides{5};
    ii::core::Observable<ii::gui::WidgetColor> current_color{{1, 1, 1, 1}};
    ii::core::Observable<std::shared_ptr<const ii::gui::RasterImage>> profile_avatar{};
    ii::core::Observable<std::shared_ptr<lvui::ColorSurfaceSource>> color_source{};
    ii::core::Observable<std::int64_t> color_revision{0};
    std::shared_ptr<EditorColor> color = std::make_shared<EditorColor>();
    void set_presentation_lists(std::shared_ptr<PresentationList> layers,
                                std::shared_ptr<PresentationList> members);
    void set_color_model(std::shared_ptr<EditorColor>);
    ii::core::Result<void> set_current_color(ii::gui::WidgetColor value) {
        auto model = color;
        return model->set_color(value);
    }
    void color_edited(ii::gui::WidgetColor) {
        auto model = color;
        if (auto result = model->publish_surface_edit(); !result)
            throw std::runtime_error(result.error().message);
    }
    void activate_layer(std::size_t, const lvui::ListEntry& value) { select_layer(value.key); }
    void activate_member(std::size_t, const lvui::ListEntry& value) { select_member(value.key); }
    std::function<void(Action)> perform;
    std::function<void(std::string)> selected, member_selected;
    // The timeline supplies its currently visible visual IDs and modifier
    // state; the application owns selection, anchor, and document lifetime.
    std::function<void(std::string, bool, bool, std::vector<std::string>)> layer_selection_requested;
    // A sequence view reports identities and selection intent; only its
    // window owner resolves linked clips and publishes the resulting state.
    std::function<void(std::string,std::string,bool)> sequence_clip_selection_requested;
    std::function<void(std::string,bool)> sequence_track_target_requested;
    // A drag captures an owner-managed document revision before any preview.
    // The view supplies geometry only; the owner validates and publishes.
    std::function<bool()> sequence_move_begin;
    std::function<std::optional<congregation::native::SequenceMovePreview>(double,double,double)> sequence_move_preview;
    std::function<void(double,double,double)> sequence_move_commit;
    // Optional track-aware path: old hosts can continue accepting only
    // same-track drags. Both identities are supplied by the view and must be
    // resolved and validated by the document owner before publication.
    std::function<std::optional<congregation::native::SequenceMovePreview>(double,double,double,std::string,std::string)> sequence_track_move_preview;
    std::function<void(double,double,double,std::string,std::string)> sequence_track_move_commit;
    std::function<void()> sequence_move_cancel;
    // Group identity is separate from its selected descendants. Callbacks
    // express owner-thread intent without granting the view document access.
    std::function<void(std::string)> group_selection_requested;
    // Extended row selection supplies modifiers and the visible row order;
    // the legacy single-group callback remains valid for existing hosts.
    std::function<void(std::string, bool, bool, std::vector<std::string>)> group_node_selection_requested;
    std::function<void(std::string, bool)> group_visibility_requested;
    ii::core::Observable<std::string> selected_group{std::string{}};
    // Logical group rows selected by this window, independent of the expanded
    // visual-layer projection used by the canvas. No document data is owned.
    ii::core::Observable<std::vector<std::string>> selected_group_ids{std::vector<std::string>{}};
    // Request selection of a specific layer's mask through the product model.
    std::function<void(std::string)> mask_selected;
    std::function<void(std::string, std::string)> renamed;
    std::function<void(std::string, std::string, std::string)> moved;
    std::function<void(std::string, bool)> checked;
    std::function<ii::core::Result<bool>(const ii::gui::WidgetInput&)> input;
    std::function<void(ii::gui::Rect)> resized;
    std::function<ii::core::Result<bool>(const ii::gui::WidgetInput&)> pressure_input;
    std::function<void()> preference_changed, name_changed, brush_changed;
    void send(Action value)
    {
        invoke(perform, value);
    }
    void general_tab() { send(Action::general_tab); }
    void profile_tab() { send(Action::profile_tab); }
    void members_tab() { send(Action::members_tab); }
    void restore_license() { send(Action::restore_license); }
    // The owning application handles this presentation-only request; the
    // view model neither grants access nor owns the license decision.
    void dismiss_license() { send(Action::dismiss_license); }
    void reconnect_society_container() { send(Action::reconnect_society_container); }
    void choose_society_container() { send(Action::choose_society_container); }
    void dismiss_society_onboarding() { send(Action::dismiss_society_onboarding); }
    void open_shapes() { send(Action::open_shapes); }
    ii::core::Result<bool> shape_arrow_input(const ii::gui::WidgetInput& e)
    {
        if(e.kind==ii::gui::WidgetInputKind::pointer_up){send(Action::open_shapes);return true;}
        return e.kind==ii::gui::WidgetInputKind::pointer_down;
    }
    void size_minus() { send(Action::size_minus); }
    void size_plus() { send(Action::size_plus); }
    void zoom_tool() { send(Action::zoom_tool); }
    void presentation() { send(Action::presentation); }
    ii::core::Result<bool> profile_input(const ii::gui::WidgetInput& e)
    {
        if(e.kind==ii::gui::WidgetInputKind::pointer_up) { send(Action::open_avatar); return true; }
        return false;
    }
    void eyedropper() { send(Action::eyedropper); }
    void toggle_layer_visibility() { send(Action::toggle_layer_visibility); }
    void close_notice() { send(Action::close_notice); }
    void remove_member() { send(Action::remove_member); }
    void select_member(std::string value)
    {
        invoke(member_selected, std::move(value));
    }
    void open_color() { send(Action::open_color); }
    void close_color() { send(Action::close_color); }
    void accept_color(ii::gui::WidgetColor) { send(Action::close_color); }
    void create_canvas() { send(Action::create_canvas); }
    void cancel_canvas() { send(Action::cancel_canvas); }
    void choose_profile() { send(Action::choose_profile); }
    void clear_profile() { send(Action::clear_profile); }
    void diamond() { send(Action::diamond); }
    void star() { send(Action::star); }
    void rectanglebubble() { send(Action::rectanglebubble); }
    void ellipsebubble() { send(Action::ellipsebubble); }
    void new_document() { send(Action::new_document); }
    void add_canvas() { send(Action::add_canvas); }
    void open_new_layer_menu() { send(Action::open_new_layer_menu); }
    void new_layer_raster() { invoke(new_layer_requested, native::NewLayerType::raster); }
    void new_layer_vector() { invoke(new_layer_requested, native::NewLayerType::vector); }
    void new_layer_animated_raster() { invoke(new_layer_requested, native::NewLayerType::animated_raster); }
    void new_layer_animated_vector() { invoke(new_layer_requested, native::NewLayerType::animated_vector); }
    void new_layer_video() { invoke(new_layer_requested, native::NewLayerType::video); }
    void new_layer_audio() { invoke(new_layer_requested, native::NewLayerType::audio); }
    void new_layer_segment() { invoke(new_layer_requested, native::NewLayerType::semantic_segment); }
    void new_layer_pose() { invoke(new_layer_requested, native::NewLayerType::pose); }
    void new_layer_depth() { invoke(new_layer_requested, native::NewLayerType::depth); }
    void new_layer_line_art() { invoke(new_layer_requested, native::NewLayerType::line_art); }
    void new_layer_canny() { invoke(new_layer_requested, native::NewLayerType::canny); }
    void new_layer_scribble() { invoke(new_layer_requested, native::NewLayerType::scribble); }
    void new_layer_mlsd() { invoke(new_layer_requested, native::NewLayerType::mlsd); }
    void new_layer_normal_map() { invoke(new_layer_requested, native::NewLayerType::normal_map); }
    void new_layer_shuffle() { invoke(new_layer_requested, native::NewLayerType::shuffle); }
    void new_layer_tile() { invoke(new_layer_requested, native::NewLayerType::tile); }
    void new_layer_reference() { invoke(new_layer_requested, native::NewLayerType::reference); }
    void new_layer_ip_adapter() { invoke(new_layer_requested, native::NewLayerType::ip_adapter); }
    void open() { send(Action::open); }
    void save() { send(Action::save); }
    void export_document() { send(Action::export_document); }
    void undo() { send(Action::undo); }
    void redo() { send(Action::redo); }
    void preferences() { send(Action::preferences); }
    void align_left() { invoke(command, std::string{"align-left"}); }
    void align_center() { invoke(command, std::string{"align-center"}); }
    void align_right() { invoke(command, std::string{"align-right"}); }
    void align_top() { invoke(command, std::string{"align-top"}); }
    void align_middle() { invoke(command, std::string{"align-middle"}); }
    void align_bottom() { invoke(command, std::string{"align-bottom"}); }
    void distribute_horizontal() { invoke(command, std::string{"distribute-horizontal"}); }
    void distribute_vertical() { invoke(command, std::string{"distribute-vertical"}); }
    void flip_horizontal() { invoke(command, std::string{"flip-horizontal"}); }
    void flip_vertical() { invoke(command, std::string{"flip-vertical"}); }
    void rotate_left() { invoke(command, std::string{"rotate-left"}); }
    void rotate_right() { invoke(command, std::string{"rotate-right"}); }
    void perspective_grid() { invoke(command, std::string{"perspective-grid"}); }
    void symmetry_paint() { auto callback = command; inspected_tool.set("symmetry-paint"); invoke(std::move(callback), std::string{"symmetry-paint"}); }
    void toggle_grid() { invoke(command, std::string{"grid"}); }
    void toggle_rulers() { invoke(command, std::string{"rulers"}); }
    void toggle_snap() { invoke(command, std::string{"snap"}); }
    void show_document_options() { option_tab.set(native::inspector_document); }
    [[nodiscard]] std::string timeline_status(const native::TimelinePosition& position) const {
        const auto seconds = position.rate > 0 ? double(position.frame) / position.rate : 0.0;
        return native::TimelineModel::format_time(seconds) + " / " + native::TimelineModel::format_time(position.duration);
    }
    void add_layer() { send(Action::add_layer); }
    void duplicate_layer() { send(Action::duplicate_layer); }
    void delete_layer() { send(Action::delete_layer); }
    // Route mask creation and selection through the document owner.
    void create_layer_mask() { send(Action::create_layer_mask); }
    // Toggle clipping for the selected layer from the timeline button.
    void toggle_clipping_mask() { send(Action::toggle_clipping_mask); }
    // Delete the selected mask or layer according to the active edit target.
    void delete_timeline_target() { send(Action::delete_timeline_target); }
    void brush() { send(Action::brush); }
    void eraser() { send(Action::eraser); }
    void line() { send(Action::line); }
    void rectangle() { send(Action::rectangle); }
    void ellipse() { send(Action::ellipse); }
    void triangle() { send(Action::triangle); }
    void fill() { send(Action::fill); }
    void text() { send(Action::text); }
    void image() { send(Action::image); }
    void select() { send(Action::select); }
    void pan() { send(Action::pan); }
    void zoom_in() { send(Action::zoom_in); }
    void zoom_out() { send(Action::zoom_out); }
    void fit() { send(Action::fit); }
    void activate() { send(Action::activate); }
    void forget_license() { send(Action::forget_license); }
    void open_society() { send(Action::open_society); }
    void cancel_sign_in() { send(Action::cancel_sign_in); }
    void profile() { send(Action::profile); }
    void titlebar_close() { send(Action::window_close); }
    void titlebar_minimize() { send(Action::window_minimize); }
    void titlebar_maximize() { send(Action::window_toggle_maximize); }
    ii::core::Result<bool> titlebar_input(const ii::gui::WidgetInput& event)
    {
        if(event.kind!=ii::gui::WidgetInputKind::pointer_down || event.device!=ii::gui::PointerDevice::mouse || !(event.buttons&1))
            return false;
        auto callback=titlebar_drag;
        if(!callback)return false;
        if(auto result=callback();!result)return std::unexpected(result.error());
        return true;
    }
    ii::core::Result<bool> titlebar_profile_input(const ii::gui::WidgetInput& event)
    {
        if(event.kind==ii::gui::WidgetInputKind::pointer_up) { profile(); return true; }
        return event.kind==ii::gui::WidgetInputKind::pointer_down;
    }
    void set_agent_prompt(std::string value) { agent_prompt.set(std::move(value)); }
    void submit_agent();
    void receive_agent_update(const congregation::WorkspaceAgentUpdate&, std::string_view submitted);
    void close_agent() { auto callback=agent_dismiss; if (callback) callback(); }
    void show_notifications() { status.set("Notifications are not available yet."); }
    void show_learning() { status.set("Learning resources are not available yet."); }
    void check_update() { send(Action::check_update); }
    void install_update() { send(Action::install_update); }
    void host_session() { send(Action::host_session); }
    void join_session() { send(Action::open_join); }
    void join_submit() { send(Action::join_session); }
    void leave_session() { send(Action::leave_session); }
    void invite() { send(Action::invite); }
    void accept_invite() { send(Action::accept_invite); }
    void reject_invite() { send(Action::reject_invite); }
    void quit() { send(Action::quit); }
    void select_layer(std::string key)
    {
        invoke(selected, std::move(key));
    }
    // The row's mask button selects the mask while retaining its owner layer.
    void select_layer_mask(std::string key)
    {
        invoke(mask_selected, std::move(key));
    }
    void rename_layer(std::string key, std::string text)
    {
        invoke(renamed, std::move(key), std::move(text));
    }
    void move_layer(std::string key, std::string parent, std::string before)
    {
        invoke(moved, std::move(key), std::move(parent), std::move(before));
    }
    void check_layer(std::string key, bool value)
    {
        invoke(checked, std::move(key), value);
    }
    ii::core::Result<bool> canvas_input(const ii::gui::WidgetInput& value)
    {
        auto callback = input;
        return callback ? callback(value) : ii::core::Result<bool>{false};
    }
    void canvas_resize(ii::gui::Rect value)
    {
        invoke(resized, value);
    }
    void set_text(std::string value) { text_value.set(std::move(value)); }
    void set_address(std::string value) { session_address.set(std::move(value)); }
    void set_name(std::string value)
    {
        display_name.set(std::move(value));
        invoke(name_changed);
    }
    ii::core::Result<bool> pressure_curve_input(const ii::gui::WidgetInput& e) {
        auto callback = pressure_input;
        return callback ? callback(e) : ii::core::Result<bool>{false};
    }
    void set_spacing_pixels(double value) { set_parameter(native::ToolParameter::absolute_spacing, value); }
    void set_flow(double value) { set_parameter(native::ToolParameter::flow, value * 100); }
    void set_hardness(double value) { set_parameter(native::ToolParameter::hardness, value * 100); }
    void set_spacing(double value) { set_parameter(native::ToolParameter::spacing, value * 100); }
    void set_stabilizer(double value) { set_parameter(native::ToolParameter::stabilization, value * 100); }
    void set_pressure_enabled(bool value)
    {
        set_parameter(native::ToolParameter::pressure_opacity_enabled, value ? 1 : 0);
    }
    void set_pressure_min(double value)
    {
        set_parameter(native::ToolParameter::pressure_curve_min, value);
    }
    void set_pressure_mid(double value)
    {
        set_parameter(native::ToolParameter::pressure_curve_mid, value);
    }
    void set_pressure_max(double value)
    {
        set_parameter(native::ToolParameter::pressure_curve_max, value);
    }
    void set_brush_size(double value) { set_parameter(native::ToolParameter::size, value); }
    void set_opacity(double value) { set_parameter(native::ToolParameter::opacity, value * 100); }
    void set_start_recent(bool value)
    {
        start_recent.set(value);
        start_new.set(!value);
        invoke(preference_changed);
    }
    void set_start_new(bool value) { if(value) set_start_recent(false); }
    void set_can_invite(bool value) { can_invite.set(value); invoke(preference_changed); }
    void set_discover(bool value)
    {
        discover.set(value);
        invoke(preference_changed);
    }

  private:
    void sync_parameter_field(native::ToolParameter);
    // Keep the callable alive when it replaces the viewmodel that owns it.
    template<class Callback, class... Args>
    static void invoke(Callback callback, Args&&... args) {
        if (callback) callback(std::forward<Args>(args)...);
    }
    ii::core::ObservableSubscription layer_source_subscription_, member_source_subscription_, tool_selection_subscription_;
    ii::core::ObservableSubscription color_subscription_;
    std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
    std::shared_ptr<int> lists_generation_, color_generation_;
};
} // namespace congregation::ui
