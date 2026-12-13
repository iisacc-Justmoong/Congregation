#pragma once

#include "Workspace/EditorBackend.h"
#include "PixelAspectCommands.h"
#include "LayerAlignmentMenu.h"
#include "LayerStyleCommands.h"
#include "RulerCommands.h"
#include "ColorModeMenu.h"
#include <iiGUI>
#include <algorithm>
#include <array>
#include <functional>
#include <iterator>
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

// Update a command's visible title and availability while preserving its
// callback. Native and LVUI menu owners publish the same resulting tree.
[[nodiscard]] inline bool set_menu_command_state(std::span<ii::gui::AppMenuItem> menu,
                                                  std::string_view id, std::string_view title, bool enabled)
{
    for (auto& item : menu) {
        if (item.id == id && !item.separator && item.children.empty()) {
            item.title = title; item.enabled = enabled; return true;
        }
        if (set_menu_command_state(item.children, id, title, enabled)) return true;
    }
    return false;
}

// Only the window owner grants callbacks to this detached menu. Sequence and
// track availability are independent, and repeated projection keeps one row
// per command without retaining document or selection state.
inline void configure_timeline_gap_menu(std::span<ii::gui::AppMenuItem> menu,
                                        const std::function<void(ui::Action)>& dispatch,
                                        bool sequence_available, bool tracks_available) {
    for (auto& parent : menu) {
        if (parent.id != "sequence-go-to-gap" || parent.separator) {
            if (!parent.children.empty())
                configure_timeline_gap_menu(parent.children, dispatch, sequence_available, tracks_available);
            continue;
        }
        const auto placeholder = std::ranges::find(parent.children, "sequence-go-to-gap-unavailable",
                                                    &ii::gui::AppMenuItem::id);
        if (placeholder != parent.children.end()) {
            parent.children.erase(placeholder);
            parent.children.push_back({.id="sequence-gap-next-sequence", .title="Next in Sequence", .enabled=false});
            parent.children.push_back({.id="sequence-gap-previous-sequence", .title="Previous in Sequence", .enabled=false});
            parent.children.push_back({.id="sequence-gap-next-track", .title="Next in Track", .enabled=false});
            parent.children.push_back({.id="sequence-gap-previous-track", .title="Previous in Track", .enabled=false});
        }
        for (auto& item : parent.children) {
            const auto action = item.id == "sequence-gap-next-sequence" ? std::optional{ui::Action::timeline_gap_next_sequence} :
                                item.id == "sequence-gap-previous-sequence" ? std::optional{ui::Action::timeline_gap_previous_sequence} :
                                item.id == "sequence-gap-next-track" ? std::optional{ui::Action::timeline_gap_next_track} :
                                item.id == "sequence-gap-previous-track" ? std::optional{ui::Action::timeline_gap_previous_track} : std::nullopt;
            if (!action) continue;
            const bool sequence = *action == ui::Action::timeline_gap_next_sequence ||
                                  *action == ui::Action::timeline_gap_previous_sequence;
            item.enabled = bool(dispatch) && (sequence ? sequence_available : tracks_available);
            item.triggered = item.enabled ? std::function<void()>{[dispatch, value=*action] { dispatch(value); }}
                                          : std::function<void()>{};
        }
    }
}

// A menu snapshot starts detached and inactive. The window owner grants a
// weak dispatch for this view preference; disabling it removes that callback.
inline void configure_timeline_snap_menu(std::span<ii::gui::AppMenuItem> menu,
                                         const std::function<void(ui::Action)>& dispatch, bool available)
{
    for (auto& item : menu) {
        if (item.id == "sequence-snap" && !item.separator && item.children.empty()) {
            item.enabled = available && bool(dispatch);
            item.triggered = item.enabled ? std::function<void()>{[dispatch] { dispatch(ui::Action::toggle_timeline_snap); }}
                                          : std::function<void()>{};
        } else if (!item.children.empty()) {
            configure_timeline_snap_menu(item.children, dispatch, available);
        }
    }
}

// The window owns availability and the callback; menu snapshots retain only
// the supplied dispatch function, never a document, model or worker. The
// window must revalidate availability when any retained callback is invoked.
inline void configure_semantic_selection_menu(std::span<ii::gui::AppMenuItem> menu,
                                               const std::function<void(ui::Action)>& dispatch,
                                               bool available)
{
    for (auto& item : menu) {
        if (!item.separator && item.children.empty() &&
            (item.id == "select-subject" || item.id == "select-sky")) {
            const auto action = item.id == "select-subject" ? ui::Action::select_subject : ui::Action::select_sky;
            item.enabled = available && bool(dispatch);
            item.triggered = item.enabled ? std::function<void()>{[dispatch, action] { dispatch(action); }}
                                          : std::function<void()>{};
        } else if (!item.children.empty()) {
            configure_semantic_selection_menu(item.children, dispatch, available);
        }
    }
}

// Only the document owner supplies the weak dispatch and current eligibility;
// a disabled snapshot retains no callback or authority over the document.
inline void configure_object_mask_menu(std::span<ii::gui::AppMenuItem> menu,
                                       const std::function<void(ui::Action)>& dispatch,bool available) {
    for (auto& item:menu) {
        if (item.id=="mask-all-objects" && !item.separator && item.children.empty()) {
            item.enabled=available && bool(dispatch);
            item.triggered=item.enabled ? std::function<void()>{[dispatch]{dispatch(ui::Action::mask_all_objects);}}
                                        : std::function<void()>{};
        } else if (!item.children.empty()) configure_object_mask_menu(item.children,dispatch,available);
    }
}

// The window installs its own weak dispatch callback after the shared default
// tree is built. A disabled snapshot retains no callback or document access.
inline void configure_snap_all_menu(std::span<ii::gui::AppMenuItem> menu,
                                    const std::function<void(ui::Action)>& dispatch, bool available)
{
    for (auto& item : menu) {
        if (item.id == "view-snap-all" && !item.separator && item.children.empty()) {
            item.enabled = available && bool(dispatch);
            item.triggered = item.enabled ? std::function<void()>{[dispatch] { dispatch(ui::Action::snap_to_all); }}
                                          : std::function<void()>{};
        } else if (!item.children.empty()) {
            configure_snap_all_menu(item.children, dispatch, available);
        }
    }
}

// Bind only the slice commands whose current owner grants authority. The
// detached snapshot owns no document and revoked callbacks are discarded;
// the window revalidates selection and interaction state at invocation.
inline void configure_layer_slice_menu(std::span<ii::gui::AppMenuItem> menu,
    const std::function<void(ui::Action)>& dispatch,bool create_available,
    bool clear_available,bool view_available,std::optional<bool> locked=std::nullopt)
{
    for (auto& item:menu) {
        if (!item.children.empty()) {
            configure_layer_slice_menu(item.children,dispatch,create_available,clear_available,view_available,locked);
            continue;
        }
        if (item.separator) continue;
        const auto action=item.id=="new-layer-based-slice" ? std::optional{ui::Action::new_layer_based_slice} :
            item.id=="view-clear-slices" ? std::optional{ui::Action::clear_slices} :
            item.id=="view-show-slices" ? std::optional{ui::Action::toggle_slices} :
            item.id=="view-snap-slices" ? std::optional{ui::Action::snap_to_slices} :
            item.id=="view-lock-slices" ? std::optional{ui::Action::toggle_slice_lock} : std::nullopt;
        if (!action) continue;
        const bool available=*action==ui::Action::new_layer_based_slice ? create_available :
            *action==ui::Action::clear_slices ? clear_available :
            *action==ui::Action::toggle_slice_lock ? view_available && locked.has_value() : view_available;
        item.enabled=available && bool(dispatch);
        if (*action==ui::Action::toggle_slice_lock) item.checked=locked.value_or(false);
        item.triggered=item.enabled ? std::function<void()>{[dispatch,value=*action]{dispatch(value);}} : std::function<void()>{};
    }
}

// Every guide action receives a detached availability snapshot. The window
// rechecks its document, selection and gesture before applying an edit.
struct GuideMenuState final {
    bool available=false,idle=false,has_guides=false,has_selected=false,has_artboard=false,has_canvas=false,has_layer=false;
    bool visible=true,locked=false;
    friend bool operator==(const GuideMenuState&,const GuideMenuState&)=default;
};
inline void configure_guide_menu(std::span<ii::gui::AppMenuItem> menu,
                                 const std::function<void(ui::Action)>& dispatch,GuideMenuState state) {
    using ui::Action;
    for (auto& item:menu) {
        if (!item.children.empty()) {configure_guide_menu(item.children,dispatch,state);continue;}
        if (item.separator) continue;
        const auto action=item.id=="view-show-guides" ? std::optional{Action::toggle_guides} :
            item.id=="view-snap-guides" ? std::optional{Action::snap_to_guides} :
            item.id=="guide-lock" ? std::optional{Action::toggle_guide_lock} :
            item.id=="guide-clear-all" ? std::optional{Action::clear_guides} :
            item.id=="guide-clear-selected" ? std::optional{Action::clear_selected_guides} :
            item.id=="guide-clear-artboard" ? std::optional{Action::clear_artboard_guides} :
            item.id=="guide-clear-canvas" ? std::optional{Action::clear_canvas_guides} :
            item.id=="guide-from-shape" ? std::optional{Action::new_guides_from_shape} : std::nullopt;
        if (!action) continue;
        bool enabled=state.available && state.idle;
        if (*action==Action::clear_guides) enabled=enabled && state.has_guides;
        else if (*action==Action::clear_selected_guides) enabled=enabled && state.has_selected;
        else if (*action==Action::clear_artboard_guides) enabled=enabled && state.has_artboard;
        else if (*action==Action::clear_canvas_guides) enabled=enabled && state.has_canvas;
        else if (*action==Action::new_guides_from_shape) enabled=enabled && state.has_layer;
        item.enabled=enabled && bool(dispatch);
        item.checked=*action==Action::toggle_guides ? state.visible : *action==Action::toggle_guide_lock ? state.locked : item.checked;
        item.triggered=item.enabled ? std::function<void()>{[dispatch,value=*action]{dispatch(value);}} : std::function<void()>{};
    }
}

// The menu holds only a detached dispatch capability. The workspace owner
// revokes both the item and its callback whenever the command is unavailable.
inline void configure_scanned_photo_menu(std::span<ii::gui::AppMenuItem> menu,
                                         const std::function<void(ui::Action)>& dispatch,bool available)
{
    for (auto& item:menu) {
        if (item.id=="automate") item.enabled=available && bool(dispatch);
        if (item.id=="crop-straighten-photos" && !item.separator && item.children.empty()) {
            item.enabled=available && bool(dispatch);
            item.triggered=item.enabled ? std::function<void()>{[dispatch] {
                dispatch(ui::Action::crop_and_straighten_photos);
            }} : std::function<void()>{};
        } else if (!item.children.empty()) configure_scanned_photo_menu(item.children,dispatch,available);
    }
}

// Stable mode/action mapping is shared by the menu and its owner; names are
// static labels and the table retains no document or profile state.
struct ProofModeMenuOption final {std::string_view id,title;ui::Action action;ProofMode mode;};
[[nodiscard]] constexpr auto proof_mode_menu_options() noexcept {
    using A=ui::Action;using M=ProofMode;
    return std::array{
        ProofModeMenuOption{"view-proof-working-cmyk","Working CMYK",A::proof_working_cmyk,M::working_cmyk},
        ProofModeMenuOption{"view-proof-cyan-plate","Working Cyan Plate",A::proof_cyan_plate,M::cyan_plate},
        ProofModeMenuOption{"view-proof-magenta-plate","Working Magenta Plate",A::proof_magenta_plate,M::magenta_plate},
        ProofModeMenuOption{"view-proof-yellow-plate","Working Yellow Plate",A::proof_yellow_plate,M::yellow_plate},
        ProofModeMenuOption{"view-proof-black-plate","Working Black Plate",A::proof_black_plate,M::black_plate},
        ProofModeMenuOption{"view-proof-cmy-plates","Working CMY Plates",A::proof_cmy_plates,M::cmy_plates},
        ProofModeMenuOption{"view-proof-legacy-mac-rgb","Legacy Macintosh RGB (Gamma 1.8)",A::proof_legacy_mac_rgb,M::legacy_mac_rgb},
        ProofModeMenuOption{"view-proof-internet-srgb","Internet Standard RGB (sRGB)",A::proof_internet_srgb,M::internet_srgb},
        ProofModeMenuOption{"view-proof-monitor-rgb","Monitor RGB",A::proof_monitor_rgb,M::monitor_rgb},
        ProofModeMenuOption{"view-proof-protanopia","Protanopia-type",A::proof_protanopia,M::protanopia},
        ProofModeMenuOption{"view-proof-deuteranopia","Deuteranopia-type",A::proof_deuteranopia,M::deuteranopia}};
}
[[nodiscard]] constexpr std::optional<ProofMode> proof_mode_for_action(ui::Action action) noexcept {
    for (const auto& option:proof_mode_menu_options()) if (option.action==action) return option.mode;
    return {};
}

// The owner supplies availability and window-local state. A revoked snapshot
// retains no callback or access to ICC files. Custom settings remain disabled
// until their separate detailed interface is implemented.
struct ProofPreviewMenuState final {
    bool available=false,proof_colors=false,gamut_warning=false;
    ProofMode mode=ProofMode::working_cmyk;
    bool legacy_available=false;
    bool rgb_available=true,monitor_available=false;
};
inline void configure_proof_preview_menu(std::span<ii::gui::AppMenuItem> menu,
    const std::function<void(ui::Action)>& dispatch,ProofPreviewMenuState state)
{
    for (auto& item:menu) {
        if (item.id=="view-proof-setup" && !item.separator) {
            const auto placeholder=std::ranges::find(item.children,"view-proof-setup-unavailable",&ii::gui::AppMenuItem::id);
            if (placeholder!=item.children.end()) {
                item.children.erase(placeholder);
                for (const auto& option:proof_mode_menu_options())
                    if (option.mode!=ProofMode::protanopia && option.mode!=ProofMode::deuteranopia)
                        item.children.push_back({.id=std::string(option.id),.title=std::string(option.title),.enabled=false});
                item.children.push_back({.id="view-proof-color-blindness",.title="Color Blindness",.enabled=false,
                    .children={{.id="view-proof-protanopia",.title="Protanopia-type",.enabled=false},
                               {.id="view-proof-deuteranopia",.title="Deuteranopia-type",.enabled=false}}});
                item.children.push_back({.id="view-proof-custom",.title="Custom…",.enabled=false});
            }
            item.enabled=state.available && bool(dispatch);
        }
        if (item.id=="view-proof-color-blindness") item.enabled=state.available && bool(dispatch);
        if (!item.children.empty()) {
            configure_proof_preview_menu(item.children,dispatch,state);
            continue;
        }
        std::optional<ui::Action> action;
        for (const auto& option:proof_mode_menu_options()) if (option.id==item.id) {action=option.action;break;}
        if (!action && item.id=="view-proof-colors") action=ui::Action::toggle_proof_colors;
        if (!action && item.id=="view-gamut-warning") action=ui::Action::toggle_gamut_warning;
        if (!action || item.separator) continue;
        const auto mode=proof_mode_for_action(*action);
        item.enabled=state.available && bool(dispatch) && (!mode ||
            ((!proof_mode_requires_rgb_numbers(*mode) || state.rgb_available) &&
             (*mode!=ProofMode::legacy_mac_rgb || state.legacy_available) &&
             (*mode!=ProofMode::monitor_rgb || state.monitor_available)));
        if (*action==ui::Action::toggle_proof_colors && !state.proof_colors &&
            ((proof_mode_requires_rgb_numbers(state.mode) && !state.rgb_available) ||
             (state.mode==ProofMode::monitor_rgb && !state.monitor_available))) item.enabled=false;
        item.checked=mode ? state.mode==*mode : *action==ui::Action::toggle_proof_colors ? state.proof_colors : state.gamut_warning;
        item.triggered=item.enabled ? std::function<void()>{[dispatch,value=*action]{dispatch(value);}} : std::function<void()>{};
    }
}

// Window-local selection and sequence eligibility are supplied explicitly.
// Disabled snapshots hold no callback; the owner revalidates every invocation.
struct SequenceMenuState final {
    bool available=false,active=false,idle=false,has_clips=false,has_tracks=false,has_work_area=false;
    bool linked=false,follows=false,through=false;
    bool rendering=false,has_cached_frames=false,cache_available=false,has_captions=false;
    bool has_caption_tracks=false,has_targeted_caption_tracks=false;
    CaptionTrackVisibility caption_visibility=CaptionTrackVisibility::all;
    bool has_caption_merge_selection=false;
    bool has_editable_caption_target=false;
    bool has_caption_split_target=false;
    friend bool operator==(const SequenceMenuState&,const SequenceMenuState&)=default;
};
inline void configure_sequence_commands(std::span<ii::gui::AppMenuItem> menu,
    const std::function<void(ui::Action)>& dispatch,SequenceMenuState state)
{
    using ui::Action;
    for (auto& item:menu) {
        if (item.id=="sequence-captions" && item.children.size()==1 &&
            item.children.front().id=="sequence-captions-unavailable") {
            // Track creation and text editing require detailed configuration;
            // insertion and splitting operate directly at the playhead.
            item.children.clear();
            item.children.push_back({.id="sequence-caption-add-track",.title="Add New Caption Track",.enabled=false});
            item.children.push_back({.id="sequence-caption-add",.title="Add Caption at Playhead",.enabled=false});
            item.children.push_back({.id="sequence-caption-edit",.title="Edit Caption Text…",.enabled=false});
            item.children.push_back({.id="sequence-caption-merge",.title="Merge Captions",.enabled=false});
            item.children.push_back({.id="sequence-caption-split",.title="Split Caption",.enabled=false});
            item.children.push_back({.separator=true});
            item.children.push_back({.id="sequence-caption-next",.title="Go to Next Caption",.enabled=false});
            item.children.push_back({.id="sequence-caption-previous",.title="Go to Previous Caption",.enabled=false});
            item.children.push_back({.separator=true});
            item.children.push_back({.id="sequence-caption-show",.title="Show Caption Tracks",.enabled=false});
            item.children.push_back({.id="sequence-caption-hide",.title="Hide Caption Tracks",.enabled=false});
            item.children.push_back({.id="sequence-caption-show-active",.title="Show Active Caption Track",.enabled=false});
        }
        if (!item.children.empty()) {configure_sequence_commands(item.children,dispatch,state);continue;}
        if (item.separator) continue;
        const auto action=item.id=="sequence-timeline" ? std::optional{Action::toggle_sequence_timeline} :
            item.id=="sequence-linked-selection" ? std::optional{Action::sequence_linked_selection} :
            item.id=="sequence-selection-follows" ? std::optional{Action::sequence_selection_follows} :
            item.id=="sequence-show-through-edits" ? std::optional{Action::sequence_show_through} :
            item.id=="sequence-video-transition" ? std::optional{Action::sequence_video_transition} :
            item.id=="sequence-audio-transition" ? std::optional{Action::sequence_audio_transition} :
            item.id=="sequence-default-transitions" ? std::optional{Action::sequence_default_transitions} :
            item.id=="sequence-add-edit" ? std::optional{Action::sequence_add_edit} :
            item.id=="sequence-add-edit-all" ? std::optional{Action::sequence_add_edit_all} :
            item.id=="sequence-extend-edit" ? std::optional{Action::sequence_extend_edit} :
            item.id=="sequence-close-gap" ? std::optional{Action::sequence_close_gap} :
            item.id=="sequence-lift" ? std::optional{Action::sequence_lift} :
            item.id=="sequence-extract" ? std::optional{Action::sequence_extract} :
            item.id=="sequence-work-start" ? std::optional{Action::sequence_set_work_start} :
            item.id=="sequence-work-end" ? std::optional{Action::sequence_set_work_end} :
            item.id=="sequence-render-effects" ? std::optional{Action::sequence_render_effects} :
            item.id=="sequence-render-range" ? std::optional{Action::sequence_render_work_area} :
            item.id=="sequence-render-selection" ? std::optional{Action::sequence_render_selection} :
            item.id=="sequence-render-audio" ? std::optional{Action::sequence_render_audio} :
            item.id=="sequence-delete-render-files" ? std::optional{Action::sequence_delete_render_files} :
            item.id=="sequence-delete-render-range" ? std::optional{Action::sequence_delete_work_area_render_files} :
            item.id=="sequence-cancel-render" ? std::optional{Action::sequence_cancel_render} :
            item.id=="sequence-make-subsequence" ? std::optional{Action::sequence_make_subsequence} :
            item.id=="sequence-caption-add" ? std::optional{Action::sequence_add_caption} :
            item.id=="sequence-caption-split" ? std::optional{Action::sequence_split_caption} :
            item.id=="sequence-caption-next" ? std::optional{Action::sequence_next_caption} :
            item.id=="sequence-caption-previous" ? std::optional{Action::sequence_previous_caption} :
            item.id=="sequence-caption-merge" ? std::optional{Action::sequence_merge_captions} :
            item.id=="sequence-caption-show" ? std::optional{Action::sequence_show_caption_tracks} :
            item.id=="sequence-caption-hide" ? std::optional{Action::sequence_hide_caption_tracks} :
            item.id=="sequence-caption-show-active" ? std::optional{Action::sequence_show_targeted_caption_tracks} : std::nullopt;
        if (!action) continue;
        const bool view=*action==Action::toggle_sequence_timeline;
        const bool preference=*action==Action::sequence_linked_selection || *action==Action::sequence_selection_follows ||
                              *action==Action::sequence_show_through;
        bool available=state.available && state.idle && (view || state.active);
        if (!view && !preference) {
            if (*action==Action::sequence_cancel_render) available=available && state.rendering;
            else if (*action==Action::sequence_render_effects || *action==Action::sequence_render_work_area ||
                     *action==Action::sequence_render_audio)
                available=available && state.cache_available && state.has_work_area && !state.rendering;
            else if (*action==Action::sequence_render_selection)
                available=available && state.cache_available && state.has_clips && !state.rendering;
            else if (*action==Action::sequence_delete_render_files)
                available=available && state.has_cached_frames && !state.rendering;
            else if (*action==Action::sequence_delete_work_area_render_files)
                available=available && state.has_cached_frames && state.has_work_area && !state.rendering;
            else if (*action==Action::sequence_extend_edit || *action==Action::sequence_default_transitions)
                available=available && state.has_clips;
            else if (*action==Action::sequence_video_transition || *action==Action::sequence_audio_transition)
                available=available && (state.has_clips || state.has_tracks);
            else if (*action==Action::sequence_set_work_start || *action==Action::sequence_set_work_end) {}
            else if (*action==Action::sequence_next_caption || *action==Action::sequence_previous_caption)
                available=available && state.has_captions;
            else if (*action==Action::sequence_merge_captions)
                available=available && state.has_caption_merge_selection;
            else if (*action==Action::sequence_add_caption)
                available=available && state.has_editable_caption_target;
            else if (*action==Action::sequence_split_caption)
                available=available && state.has_caption_split_target;
            else if (*action==Action::sequence_show_caption_tracks || *action==Action::sequence_hide_caption_tracks)
                available=available && state.has_caption_tracks;
            else if (*action==Action::sequence_show_targeted_caption_tracks)
                available=available && state.has_targeted_caption_tracks;
            else if (*action==Action::sequence_lift || *action==Action::sequence_extract)
                available=available && state.has_tracks && state.has_work_area;
            else if (*action==Action::sequence_make_subsequence) available=available && state.has_work_area;
            else available=available && state.has_tracks;
        }
        item.enabled=available && bool(dispatch);
        item.checked=view ? state.active : *action==Action::sequence_linked_selection ? state.linked :
            *action==Action::sequence_selection_follows ? state.follows :
            *action==Action::sequence_show_through ? state.through :
            *action==Action::sequence_show_caption_tracks ? state.caption_visibility==CaptionTrackVisibility::all :
            *action==Action::sequence_hide_caption_tracks ? state.caption_visibility==CaptionTrackVisibility::hidden :
            *action==Action::sequence_show_targeted_caption_tracks ? state.caption_visibility==CaptionTrackVisibility::targeted : false;
        item.triggered=item.enabled ? std::function<void()>{[dispatch,value=*action]{dispatch(value);}} : std::function<void()>{};
    }
}

// The window grants the command only while it owns an eligible vector path.
// Disabling the detached menu snapshot also removes its dispatch authority.
inline void configure_custom_shape_menu(std::span<ii::gui::AppMenuItem> menu,
                                        const std::function<void(ui::Action)>& dispatch, bool available)
{
    for (auto& item : menu) {
        if (item.id == "define-custom-shape" && !item.separator && item.children.empty()) {
            item.enabled = available && bool(dispatch);
            item.triggered = item.enabled ? std::function<void()>{[dispatch] { dispatch(ui::Action::define_custom_shape_preset); }}
                                          : std::function<void()>{};
        } else if (!item.children.empty()) {
            configure_custom_shape_menu(item.children, dispatch, available);
        }
    }
}

// The window lends a dispatch callback to the detached menu snapshot. An
// unavailable menu does not retain a callback or access any canvas cache.
inline void configure_purge_video_cache_menu(std::span<ii::gui::AppMenuItem> menu,
                                            const std::function<void(ui::Action)>& dispatch, bool available) {
    for (auto& item : menu) {
        if (item.id == "purge-video-cache" && !item.separator && item.children.empty()) {
            item.enabled = available && bool(dispatch);
            item.triggered = item.enabled ? std::function<void()>{[dispatch] { dispatch(ui::Action::purge_video_cache); }}
                                          : std::function<void()>{};
        } else if (!item.children.empty()) {
            configure_purge_video_cache_menu(item.children, dispatch, available);
        }
    }
}
// The owner grants a callback only while this detached menu item is enabled.
// The menu itself never reads or mutates clipboard data.
inline void configure_purge_clipboard_menu(std::span<ii::gui::AppMenuItem> menu,
                                          const std::function<void(ui::Action)>& dispatch, bool available) {
    for (auto& item : menu) {
        if (item.id == "purge-clipboard" && !item.separator && item.children.empty()) {
            item.enabled = available && bool(dispatch);
            item.triggered = item.enabled ? std::function<void()>{[dispatch] { dispatch(ui::Action::purge_clipboard); }}
                                          : std::function<void()>{};
        } else if (!item.children.empty()) {
            configure_purge_clipboard_menu(item.children, dispatch, available);
        }
    }
}

// A menu row holds only a weak-owner dispatch supplied by its caller; the
// confirmation and data access remain under the application owner's control.
inline void configure_purge_all_menu(std::span<ii::gui::AppMenuItem> menu,
                                     const std::function<void(ui::Action)>& dispatch, bool available) {
    for (auto& item : menu) {
        if (item.id == "purge-all" && !item.separator && item.children.empty()) {
            item.enabled = available && bool(dispatch);
            item.triggered = item.enabled ? std::function<void()>{[dispatch] { dispatch(ui::Action::purge_all); }}
                                          : std::function<void()>{};
        } else if (!item.children.empty()) configure_purge_all_menu(item.children, dispatch, available);
    }
}

// Materialize the three independent Matting rows when an owner first binds
// the menu. The common unbound menu keeps its established placeholder; no
// document, pixel buffer or callback is retained by this structural operation.
inline void ensure_matting_menu_rows(std::span<ii::gui::AppMenuItem> menu) {
    for (auto& parent : menu) {
        if (parent.id == "matting" && !parent.separator) {
            const auto placeholder = std::ranges::find(parent.children, "matting-unavailable", &ii::gui::AppMenuItem::id);
            if (placeholder != parent.children.end()) {
                parent.children.erase(placeholder);
                parent.children.push_back({.id="defringe", .title="Defringe…", .enabled=false});
                parent.children.push_back({.id="remove-black-matte", .title="Remove Black Matte", .enabled=false});
                parent.children.push_back({.id="remove-white-matte", .title="Remove White Matte", .enabled=false});
            }
        } else if (!parent.children.empty()) ensure_matting_menu_rows(parent.children);
    }
}

// The caller supplies the owner dispatch; the menu carries no document or
// pixel authority and disables each command when the owner is unavailable.
inline void configure_remove_matte_menu(std::span<ii::gui::AppMenuItem> menu,
                                        const std::function<void(ui::Action)>& dispatch, bool available) {
    ensure_matting_menu_rows(menu);
    for (auto& item : menu) {
        if ((item.id == "remove-black-matte" || item.id == "remove-white-matte") &&
            !item.separator && item.children.empty()) {
            const auto action = item.id == "remove-black-matte" ? ui::Action::remove_black_matte : ui::Action::remove_white_matte;
            item.enabled = available && bool(dispatch);
            item.triggered = item.enabled ? std::function<void()>{[dispatch, action] { dispatch(action); }}
                                          : std::function<void()>{};
        } else if (!item.children.empty()) configure_remove_matte_menu(item.children, dispatch, available);
    }
}

// Bind the existing Defringe row without retaining document authority. The
// owning window supplies availability and rechecks its ticket on execution.
inline void configure_defringe_menu(std::span<ii::gui::AppMenuItem> menu,
                                    const std::function<void(ui::Action)>& dispatch, bool available) {
    ensure_matting_menu_rows(menu);
    for (auto& item:menu) {
        if (item.id=="defringe" && !item.separator && item.children.empty()) {
            item.enabled=available && bool(dispatch);
            item.triggered=item.enabled ? std::function<void()>{[dispatch] {dispatch(ui::Action::defringe_layer);}}
                                        : std::function<void()>{};
        } else if (!item.children.empty()) configure_defringe_menu(item.children,dispatch,available);
    }
}

// The owner supplies detached availability; callbacks never retain a
// document or clipboard. Selection-based variants require a live selection.
inline void configure_paste_special_menu(std::span<ii::gui::AppMenuItem> menu,
                                         const std::function<void(ui::Action)>& dispatch,
                                         bool available, bool has_selection) {
    for (auto& item : menu) {
        if (item.id == "paste-special" && !item.separator) {
            const auto placeholder = std::ranges::find(item.children, "paste-special-unavailable", &ii::gui::AppMenuItem::id);
            if (placeholder != item.children.end()) {
                item.children.erase(placeholder);
                item.children.push_back({.id="paste-in-place", .title="Paste In Place", .enabled=false,
                                         .shortcut=ii::gui::AppShortcut{.key="v", .shift=true}});
                item.children.push_back({.id="paste-into", .title="Paste Into", .enabled=false,
                                         .shortcut=ii::gui::AppShortcut{.key="v", .alt=true, .shift=true}});
                item.children.push_back({.id="paste-outside", .title="Paste Outside", .enabled=false});
            }
        }
        if (item.id == "copy-merged" && !item.separator && item.children.empty()) {
            item.enabled = available && bool(dispatch);
            item.triggered = item.enabled ? std::function<void()>{[dispatch] { dispatch(ui::Action::copy_merged); }}
                                          : std::function<void()>{};
            continue;
        }
        const auto action = item.id == "paste-in-place" ? std::optional{ui::Action::paste_in_place} :
                            item.id == "paste-into" ? std::optional{ui::Action::paste_into} :
                            item.id == "paste-outside" ? std::optional{ui::Action::paste_outside} : std::nullopt;
        if (action && !item.separator && item.children.empty()) {
            item.enabled = available && bool(dispatch) && (*action == ui::Action::paste_in_place || has_selection);
            item.triggered = item.enabled ? std::function<void()>{[dispatch, value=*action] { dispatch(value); }}
                                          : std::function<void()>{};
        } else if (!item.children.empty()) configure_paste_special_menu(item.children, dispatch, available, has_selection);
    }
}

// Project the owning document's availability into immediate image commands.
// Detailed adjustment interfaces remain disabled; this function owns neither
// a document nor a window and can be called again after an owner transition.
inline void configure_immediate_adjustments_menu(std::span<ii::gui::AppMenuItem> menu,
                                                const std::function<void(ui::Action)>& dispatch,
                                                bool available) {
    for (auto& parent : menu) {
        if (parent.id != "image-adjustments" || parent.separator) {
            if (!parent.children.empty()) configure_immediate_adjustments_menu(parent.children, dispatch, available);
            continue;
        }
        const auto placeholder = std::ranges::find(parent.children, "image-adjustments-unavailable", &ii::gui::AppMenuItem::id);
        if (placeholder != parent.children.end()) {
            parent.children.erase(placeholder);
            const auto pending = [&](const char* id, const char* title) {
                parent.children.push_back({.id=id, .title=title, .enabled=false});
            };
            pending("image-adjust-brightness", "Brightness/Contrast…");
            pending("image-adjust-levels", "Levels…");
            pending("image-adjust-curves", "Curves…");
            pending("image-adjust-exposure", "Exposure…");
            pending("image-adjust-vibrance", "Vibrance…");
            pending("image-adjust-hue", "Hue/Saturation…");
            pending("image-adjust-color-balance", "Color Balance…");
            pending("image-adjust-black-white", "Black & White…");
            pending("image-adjust-photo-filter", "Photo Filter…");
            pending("image-adjust-channel-mixer", "Channel Mixer…");
            pending("image-adjust-color-lookup", "Color Lookup…");
            parent.children.push_back({.separator=true});
            parent.children.push_back({.id="image-adjust-invert", .title="Invert",
                                       .shortcut=ii::gui::AppShortcut{.key="i"}});
            pending("image-adjust-posterize", "Posterize…");
            pending("image-adjust-threshold", "Threshold…");
            pending("image-adjust-gradient-map", "Gradient Map…");
            pending("image-adjust-selective-color", "Selective Color…");
            parent.children.push_back({.separator=true});
            pending("image-adjust-shadows", "Shadows/Highlights…");
            pending("image-adjust-hdr", "HDR Toning…");
            parent.children.push_back({.id="image-adjust-desaturate", .title="Desaturate",
                                       .shortcut=ii::gui::AppShortcut{.key="u", .shift=true}});
            pending("image-adjust-match-color", "Match Color…");
            pending("image-adjust-replace-color", "Replace Color…");
            pending("image-adjust-equalize", "Equalize");
        }
        for (auto& item : parent.children) {
            const auto action = item.id == "image-adjust-invert" ? std::optional{ui::Action::image_adjust_invert} :
                                item.id == "image-adjust-desaturate" ? std::optional{ui::Action::image_adjust_desaturate} :
                                item.id == "image-adjust-equalize" ? std::optional{ui::Action::image_adjust_equalize} :
                                std::nullopt;
            if (!action) continue;
            item.enabled = available && bool(dispatch);
            item.triggered = item.enabled ? std::function<void()>{[dispatch, value=*action] { dispatch(value); }}
                                          : std::function<void()>{};
        }
    }
}

// Populate the once-pending submenu without granting it document access.
// Every callback carries only the owner's explicit dispatch; a disabled item
// retains no authority and repeated state updates never duplicate rows.
inline void configure_layer_style_menu(std::span<ii::gui::AppMenuItem> menu,
                                       const std::function<void(ui::Action)>& dispatch,
                                       LayerStyleMenuState state) {
    for (auto& parent : menu) {
        if (parent.id != "layer-style" || parent.separator) {
            if (!parent.children.empty()) configure_layer_style_menu(parent.children, dispatch, state);
            continue;
        }
        const auto placeholder = std::ranges::find(parent.children, "layer-style-unavailable", &ii::gui::AppMenuItem::id);
        if (placeholder != parent.children.end()) {
            parent.children.erase(placeholder);
            const auto pending = [&](const char* id, const char* title) {
                parent.children.push_back({.id=id, .title=title, .enabled=false});
            };
            pending("layer-style-blending-options", "Blending Options…");
            pending("layer-style-bevel", "Bevel & Emboss…");
            pending("layer-style-stroke", "Stroke…");
            pending("layer-style-inner-shadow", "Inner Shadow…");
            pending("layer-style-inner-glow", "Inner Glow…");
            pending("layer-style-satin", "Satin…");
            pending("layer-style-color-overlay", "Color Overlay…");
            pending("layer-style-gradient-overlay", "Gradient Overlay…");
            pending("layer-style-pattern-overlay", "Pattern Overlay…");
            pending("layer-style-outer-glow", "Outer Glow…");
            pending("layer-style-drop-shadow", "Drop Shadow…");
            parent.children.push_back({.separator=true});
            pending("layer-style-copy", "Copy Layer Style");
            pending("layer-style-paste", "Paste Layer Style");
            pending("layer-style-clear", "Clear Layer Style");
        }
        for (auto& item : parent.children) {
            const auto action = item.id == "layer-style-copy" ? std::optional{ui::Action::copy_layer_style_command} :
                                item.id == "layer-style-paste" ? std::optional{ui::Action::paste_layer_style_command} :
                                item.id == "layer-style-clear" ? std::optional{ui::Action::clear_layer_style_command} : std::nullopt;
            if (!action) continue;
            const bool available = *action == ui::Action::copy_layer_style_command ? state.copy :
                                   *action == ui::Action::paste_layer_style_command ? state.paste : state.clear;
            item.enabled = available && bool(dispatch);
            item.triggered = item.enabled ? std::function<void()>{[dispatch, value=*action] { dispatch(value); }}
                                          : std::function<void()>{};
        }
    }
}

// Project Boolean combination and independent component-flattening authority
// without retaining the document or the dispatch owner.
inline void configure_combine_shapes_menu(std::span<ii::gui::AppMenuItem> menu,
        const std::function<void(ui::Action)>& dispatch, bool available, bool merge_available=false) {
    for (auto& parent : menu) {
        if (parent.id != "combine-shapes" || parent.separator) {
            if (!parent.children.empty()) configure_combine_shapes_menu(parent.children,dispatch,available,merge_available);
            continue;
        }
        const auto placeholder=std::ranges::find(parent.children,"combine-shapes-unavailable",&ii::gui::AppMenuItem::id);
        if (placeholder!=parent.children.end()) {
            parent.children.erase(placeholder);
            parent.children.push_back({.id="combine-shapes-union",.title="Unite Shapes"});
            parent.children.push_back({.id="combine-shapes-subtract",.title="Subtract Front Shape"});
            parent.children.push_back({.id="combine-shapes-intersect",.title="Unite Shapes at Overlap"});
            parent.children.push_back({.id="combine-shapes-xor",.title="Subtract Shapes at Overlap"});
            parent.children.push_back({.separator=true});
            parent.children.push_back({.id="combine-shapes-merge-components",.title="Merge Shape Components",.enabled=false});
        }
        for (auto& item : parent.children) {
            const auto action=item.id=="combine-shapes-union" ? std::optional{ui::Action::combine_shapes_union} :
                item.id=="combine-shapes-subtract" ? std::optional{ui::Action::combine_shapes_subtract} :
                item.id=="combine-shapes-intersect" ? std::optional{ui::Action::combine_shapes_intersect} :
                item.id=="combine-shapes-xor" ? std::optional{ui::Action::combine_shapes_xor} :
                item.id=="combine-shapes-merge-components" ? std::optional{ui::Action::combine_shapes_merge_components} : std::nullopt;
            if (!action) continue;
            item.enabled=(item.id=="combine-shapes-merge-components" ? merge_available : available) && bool(dispatch);
            item.triggered=item.enabled ? std::function<void()>{[dispatch,value=*action]{dispatch(value);}} : std::function<void()>{};
        }
    }
}

// The menu borrows a weak owner dispatch; unavailable rows carry no callback.
// File import and individual-frame editing remain separate pending commands.
inline void configure_blank_video_menu(std::span<ii::gui::AppMenuItem> menu,
        const std::function<void(ui::Action)>& dispatch, bool available) {
    for (auto& parent : menu) {
        if (parent.id != "video-layers" || parent.separator) {
            if (!parent.children.empty()) configure_blank_video_menu(parent.children, dispatch, available);
            continue;
        }
        const auto placeholder = std::ranges::find(parent.children, "video-layers-unavailable", &ii::gui::AppMenuItem::id);
        if (placeholder != parent.children.end()) {
            parent.children.erase(placeholder);
            parent.children.push_back({.id="new-video-layer-file", .title="New Video Layer from File…", .enabled=false});
            parent.children.push_back({.id="new-blank-video-layer", .title="New Blank Video Layer"});
            parent.children.push_back({.separator=true});
            parent.children.push_back({.id="insert-blank-video-frame", .title="Insert Blank Frame", .enabled=false});
            parent.children.push_back({.id="duplicate-video-frame", .title="Duplicate Frame", .enabled=false});
            parent.children.push_back({.id="delete-video-frame", .title="Delete Frame", .enabled=false});
            parent.children.push_back({.separator=true});
            parent.children.push_back({.id="restore-video-frame", .title="Restore Frame", .enabled=false});
            parent.children.push_back({.id="restore-all-video-frames", .title="Restore All Frames", .enabled=false});
            parent.children.push_back({.id="interpret-video-footage", .title="Interpret Footage…", .enabled=false});
            parent.children.push_back({.id="replace-video-footage", .title="Replace Footage…", .enabled=false});
        }
        for (auto& item : parent.children) if (item.id == "new-blank-video-layer") {
            item.enabled = available && bool(dispatch);
            item.triggered = item.enabled ? std::function<void()>{[dispatch] { dispatch(ui::Action::new_blank_video_layer); }}
                                          : std::function<void()>{};
        }
    }
}

// File import is offered only when the document owner and the compiled video
// backend are available. A disabled snapshot retains no file-opening callback.
inline void configure_video_import_menu(std::span<ii::gui::AppMenuItem> menu,
        const std::function<void(ui::Action)>& dispatch,bool available,bool replace_available=false) {
    for (auto& parent : menu) {
        if (parent.id!="video-layers" || parent.separator) {
            if (!parent.children.empty()) configure_video_import_menu(parent.children,dispatch,available,replace_available);
            continue;
        }
        for (auto& item : parent.children) if (item.id=="new-video-layer-file" || item.id=="replace-video-footage") {
            const bool replacement=item.id=="replace-video-footage";
            item.enabled=(replacement ? replace_available : available) && bool(dispatch);
            const auto action=replacement ? ui::Action::replace_video_footage : ui::Action::new_video_layer_from_file;
            item.triggered=item.enabled ? std::function<void()>{[dispatch,action]{dispatch(action);}} : std::function<void()>{};
        }
    }
}

// Frame commands are independently enabled after the blank-video submenu has
// been populated. The menu carries only a weak owner dispatch and state.
inline void configure_video_frames_menu(std::span<ii::gui::AppMenuItem> menu,
        const std::function<void(ui::Action)>& dispatch, bool available, bool can_remove=true,
        bool can_restore=false,bool can_restore_all=false) {
    for (auto& parent : menu) {
        if (parent.id != "video-layers" || parent.separator) {
            if (!parent.children.empty()) configure_video_frames_menu(parent.children,dispatch,available,can_remove,can_restore,can_restore_all);
            continue;
        }
        for (auto& item : parent.children) {
            const auto action=item.id=="insert-blank-video-frame" ? std::optional{ui::Action::insert_blank_video_frame} :
                item.id=="duplicate-video-frame" ? std::optional{ui::Action::duplicate_video_frame} :
                item.id=="delete-video-frame" ? std::optional{ui::Action::delete_video_frame} :
                item.id=="restore-video-frame" ? std::optional{ui::Action::restore_video_frame} :
                item.id=="restore-all-video-frames" ? std::optional{ui::Action::restore_all_video_frames} : std::nullopt;
            if (!action) continue;
            item.enabled=available && bool(dispatch) && (*action!=ui::Action::delete_video_frame || can_remove) &&
                (*action!=ui::Action::restore_video_frame || can_restore) &&
                (*action!=ui::Action::restore_all_video_frames || can_restore_all);
            item.triggered=item.enabled ? std::function<void()>{[dispatch,value=*action]{dispatch(value);}} : std::function<void()>{};
        }
    }
}

// The owner installs each supported rasterization row independently. Updating
// one row never removes another row or leaves authority on a disabled item.
inline void configure_rasterize_item(std::span<ii::gui::AppMenuItem> menu,
                                     const std::function<void(ui::Action)>& dispatch,
                                     std::string_view id, std::string_view title,
                                     ui::Action action, bool available) {
    for (auto& item : menu) {
        if (item.id == "rasterize" && !item.separator) {
            std::erase_if(item.children, [](const auto& child) { return child.id == "rasterize-unavailable"; });
            auto found = std::ranges::find(item.children, id, &ii::gui::AppMenuItem::id);
            if (found == item.children.end()) {
                item.children.push_back({.id = std::string(id), .title = std::string(title)});
                found = std::prev(item.children.end());
            }
            found->enabled = available && bool(dispatch);
            found->triggered = found->enabled ? std::function<void()>{[dispatch, action] { dispatch(action); }}
                                              : std::function<void()>{};
        } else if (!item.children.empty()) {
            configure_rasterize_item(item.children, dispatch, id, title, action, available);
        }
    }
}
inline void configure_rasterize_shape_menu(std::span<ii::gui::AppMenuItem> menu,
                                          const std::function<void(ui::Action)>& dispatch, bool available) {
    configure_rasterize_item(menu, dispatch, "rasterize-shape", "Shape", ui::Action::rasterize_shape, available);
}
inline void configure_rasterize_video_menu(std::span<ii::gui::AppMenuItem> menu,
                                          const std::function<void(ui::Action)>& dispatch, bool available) {
    configure_rasterize_item(menu, dispatch, "rasterize-video", "Video", ui::Action::rasterize_video, available);
}
inline void configure_rasterize_vector_mask_menu(std::span<ii::gui::AppMenuItem> menu,
                                                const std::function<void(ui::Action)>& dispatch, bool available) {
    configure_rasterize_item(menu, dispatch, "rasterize-vector-mask", "Vector Mask", ui::Action::rasterize_vector_mask, available);
}
// Each content command has its own selection-dependent grant.
inline void configure_rasterize_content_menu(std::span<ii::gui::AppMenuItem> menu,
    const std::function<void(ui::Action)>& dispatch,const std::array<bool,4>& available,bool type_available=false) {
    configure_rasterize_item(menu,dispatch,"rasterize-type","Type",ui::Action::rasterize_type,type_available);
    configure_rasterize_item(menu,dispatch,"rasterize-fill-content","Fill Content",ui::Action::rasterize_fill_content,available[0]);
    configure_rasterize_item(menu,dispatch,"rasterize-smart-object","Smart Object",ui::Action::rasterize_smart_object,available[1]);
    configure_rasterize_item(menu,dispatch,"rasterize-layer","Layer",ui::Action::rasterize_layer,available[2]);
    configure_rasterize_item(menu,dispatch,"rasterize-all-layers","All Layers",ui::Action::rasterize_all_layers,available[3]);
}

// Only an eligible owner supplies authority to reorder the selected rows.
// Reprojection removes the callback when the selection can no longer reverse.
inline void configure_reverse_layers_menu(std::span<ii::gui::AppMenuItem> menu,
    const std::function<void(ui::Action)>& dispatch,bool available) {
    for (auto& item:menu) {
        if (item.id=="layer-arrange-reverse" && !item.separator) {
            item.enabled=available && bool(dispatch);
            item.triggered=item.enabled ? std::function<void()>{[dispatch]{dispatch(ui::Action::layer_arrange_reverse);}}
                                        : std::function<void()>{};
        } else if (!item.children.empty()) configure_reverse_layers_menu(item.children,dispatch,available);
    }
}

// A window grants only detached dispatch capabilities; the handler
// revalidates document identity and selection before publishing any result.
inline void configure_scene_3d_menu(std::span<ii::gui::AppMenuItem> menu,
    const std::function<void(ui::Action)>& dispatch,bool can_import,bool selected_scene,std::size_t selected_objects=0,
    bool can_merge=false,bool can_postcard=false,bool can_work_path=false,bool can_paintable=false,
    bool can_extrude_layer=false,bool can_extrude_path=false,bool can_extrude_selection=false,
    bool can_tiled_stack=false) {
    for (auto& item:menu) {
        if (item.id=="3d-mesh-from-layer") {
            const auto placeholder=std::ranges::find(item.children,"3d-mesh-from-layer-unavailable",&ii::gui::AppMenuItem::id);
            if (placeholder!=item.children.end()) {
                item.children.clear();
                item.children.push_back({.id="3d-mesh-postcard",.title="Postcard",.enabled=false});
                item.children.push_back({.id="3d-mesh-preset",.title="Mesh Preset",.enabled=false});
                item.children.push_back({.id="3d-mesh-depth",.title="Depth Map to",.enabled=false});
                item.children.push_back({.id="3d-mesh-volume",.title="Volume…",.enabled=false});
            }
            item.enabled=can_postcard && bool(dispatch);
        }
        if (!item.children.empty()) {configure_scene_3d_menu(item.children,dispatch,can_import,selected_scene,selected_objects,can_merge,can_postcard,can_work_path,can_paintable,can_extrude_layer,can_extrude_path,can_extrude_selection,can_tiled_stack);continue;}
        if (item.separator) continue;
        const auto action=item.id=="3d-mesh-postcard" ? std::optional{ui::Action::scene_3d_postcard} :
            item.id=="3d-tiled-painting" ? std::optional{ui::Action::scene_3d_tiled_painting} :
            item.id=="3d-extrude-layer" ? std::optional{ui::Action::scene_3d_extrude_layer} :
            item.id=="3d-extrude-path" ? std::optional{ui::Action::scene_3d_extrude_path} :
            (item.id=="3d-extrude-selection" || item.id=="new-3d-extrusion") ? std::optional{ui::Action::scene_3d_extrude_selection} :
            item.id=="3d-layer-from-file" ? std::optional{ui::Action::scene_3d_import} :
            item.id=="3d-merge-layers" ? std::optional{ui::Action::scene_3d_merge} :
            item.id=="3d-group-objects" ? std::optional{ui::Action::scene_3d_group} :
            item.id=="3d-group-scene-objects" ? std::optional{ui::Action::scene_3d_group_all} :
            item.id=="3d-move-to-ground-plane" ? std::optional{ui::Action::scene_3d_ground} :
            item.id=="3d-pack-on-ground-plane" ? std::optional{ui::Action::scene_3d_pack} :
            item.id=="3d-split-extrusion" ? std::optional{ui::Action::scene_3d_split_extrusion} :
            item.id=="3d-unify-scene-for-printing" ? std::optional{ui::Action::scene_3d_unify} :
            item.id=="3d-layer-to-work-path" ? std::optional{ui::Action::scene_3d_make_work_path} :
            item.id=="3d-select-paintable-areas" ? std::optional{ui::Action::scene_3d_select_paintable} :
            item.id=="3d-render-layer" ? std::optional{ui::Action::scene_3d_render} : std::nullopt;
        if (!action) continue;
        const bool available=*action==ui::Action::scene_3d_postcard ? can_postcard :
            *action==ui::Action::scene_3d_tiled_painting ? (can_postcard || can_tiled_stack) :
            *action==ui::Action::scene_3d_extrude_layer ? can_extrude_layer :
            *action==ui::Action::scene_3d_extrude_path ? can_extrude_path :
            *action==ui::Action::scene_3d_extrude_selection ? can_extrude_selection :
            *action==ui::Action::scene_3d_make_work_path ? can_work_path :
            *action==ui::Action::scene_3d_select_paintable ? can_paintable :
            *action==ui::Action::scene_3d_import ? can_import :
            *action==ui::Action::scene_3d_merge ? can_merge :
            *action==ui::Action::scene_3d_group ? selected_scene && selected_objects>=2 :
            (*action==ui::Action::scene_3d_ground || *action==ui::Action::scene_3d_pack ||
             *action==ui::Action::scene_3d_split_extrusion) ? selected_scene && selected_objects>0 : selected_scene;
        item.enabled=available && bool(dispatch);
        item.triggered=item.enabled ? std::function<void()>{[dispatch,value=*action]{dispatch(value);}} : std::function<void()>{};
    }
    configure_rasterize_item(menu,dispatch,"rasterize-3d","3D",ui::Action::scene_3d_rasterize,selected_scene);
}

// Publish the owner's detached snap settings into both native and LVUI menu
// snapshots. A hidden grid is never offered as an active snap target.
inline void set_snap_menu_state(std::span<ii::gui::AppMenuItem> menu,
                                const CanvasSnapSettings& state, bool grid_visible) {
    (void)set_menu_checked(menu, "view-snap", state.enabled);
    (void)set_menu_checked(menu, "view-snap-grid", state.grid);
    (void)set_menu_checked(menu, "view-snap-document-bounds", state.document_bounds);
    (void)set_menu_checked(menu, "view-snap-layers", state.layers);
    (void)set_menu_checked(menu, "view-snap-slices", state.slices);
    (void)set_menu_checked(menu, "view-snap-guides", state.guides);
    (void)set_menu_command_state(menu, "view-snap-grid", "Grid", grid_visible);
}

// Update availability without replacing the callbacks owned by the menu.
inline void set_layer_layout_menu_state(std::span<ii::gui::AppMenuItem> menu,
                                        LayerLayoutMenuState state) {
    for (const auto& option : layer_layout_menu_options())
        (void)set_menu_command_state(menu, option.id, option.title,
                                     option.distribution ? state.distribute : state.align);
}

// Reflect document metadata without replacing callbacks or mutating the file.
inline void set_pixel_aspect_menu_checked(std::span<ii::gui::AppMenuItem> menu,
                                          iiSharedCanvas::DocumentPixelAspectRatio ratio) {
    for (const auto& preset : pixel_aspect_presets())
        (void)set_menu_checked(menu, preset.id, equivalent_pixel_aspect(preset.ratio, ratio));
}

// Text editors own their selection, clipboard and history. An application
// menu callback must not apply these commands to the artwork while an editor
// has focus; callers may instead forward supported text operations below.
[[nodiscard]] constexpr bool menu_action_respects_text_focus(ui::Action action) noexcept
{
    using ui::Action;
    return action == Action::toggle_guides || action == Action::toggle_guide_lock || action == Action::clear_guides ||
           action == Action::image_mode_grayscale || action == Action::image_mode_rgb || action == Action::image_mode_cmyk ||
           action == Action::image_mode_lab || action == Action::image_mode_multichannel || action == Action::image_depth_8 || action == Action::image_depth_16 || action == Action::image_depth_32 ||
           action == Action::clear_selected_guides || action == Action::clear_artboard_guides ||
           action == Action::clear_canvas_guides || action == Action::new_guides_from_shape || action == Action::snap_to_guides ||
           action == Action::scene_3d_import || action == Action::scene_3d_postcard || action == Action::scene_3d_tiled_painting || action == Action::scene_3d_extrude_layer ||
           action == Action::scene_3d_extrude_path || action == Action::scene_3d_extrude_selection || action == Action::scene_3d_merge || action == Action::scene_3d_group_all ||
           action == Action::scene_3d_group || action == Action::scene_3d_ground || action == Action::scene_3d_pack ||
           action == Action::scene_3d_render || action == Action::scene_3d_rasterize || action == Action::scene_3d_make_work_path || action == Action::scene_3d_select_paintable || action == Action::scene_3d_split_extrusion || action == Action::scene_3d_unify ||
           action == Action::crop_and_straighten_photos || action == Action::new_layer_based_slice || action == Action::clear_slices ||
           action == Action::toggle_slices || action == Action::toggle_slice_lock || action == Action::snap_to_slices || action == Action::toggle_target_path ||
           action == Action::import_document_notes || action == Action::toggle_document_notes ||
           action == Action::toggle_artboard_names || action == Action::toggle_smart_guides || action == Action::toggle_count ||
           action == Action::rasterize_fill_content || action == Action::rasterize_smart_object ||
           action == Action::rasterize_layer || action == Action::rasterize_all_layers || action == Action::rasterize_type || action == Action::layer_arrange_reverse ||
           proof_mode_for_action(action).has_value() ||
           action == Action::toggle_timeline_snap || action == Action::timeline_gap_next_sequence || action == Action::timeline_gap_previous_sequence ||
           action == Action::timeline_gap_next_track || action == Action::timeline_gap_previous_track ||
           action == Action::sequence_merge_captions || action == Action::sequence_next_caption ||
           action == Action::sequence_previous_caption || action == Action::sequence_show_caption_tracks ||
           action == Action::sequence_hide_caption_tracks || action == Action::sequence_show_targeted_caption_tracks ||
           action == Action::new_video_layer_from_file || action == Action::new_blank_video_layer || action == Action::insert_blank_video_frame ||
           action == Action::duplicate_video_frame || action == Action::delete_video_frame ||
           action == Action::restore_video_frame || action == Action::restore_all_video_frames || action == Action::replace_video_footage ||
           action == Action::combine_shapes_union || action == Action::combine_shapes_subtract ||
           action == Action::combine_shapes_intersect || action == Action::combine_shapes_xor || action == Action::combine_shapes_merge_components ||
           action == Action::copy_layer_style_command || action == Action::paste_layer_style_command ||
           action == Action::clear_layer_style_command || action == Action::image_adjust_equalize || action == Action::image_adjust_invert || action == Action::image_adjust_desaturate || action == Action::paste_in_place || action == Action::paste_into || action == Action::paste_outside || action == Action::defringe_layer || action == Action::remove_black_matte || action == Action::remove_white_matte || action == Action::purge_all || action == Action::rasterize_vector_mask || action == Action::purge_video_cache || action == Action::rasterize_video || action == Action::rasterize_shape || layer_layout_command_for_action(action).has_value() || pixel_aspect_ratio_for_action(action).has_value() || action == Action::toggle_snap || action == Action::snap_to_grid || action == Action::snap_to_document_bounds || action == Action::snap_to_layers || action == Action::snap_to_all || action == Action::snap_to_none || action == Action::pixel_aspect_custom || action == Action::pixel_aspect_delete || action == Action::pixel_aspect_reset || action == Action::pixel_aspect_catalog_apply || action == Action::measurement_scale_default || action == Action::undo || action == Action::redo || action == Action::toggle_last_state || action == Action::purge_histories || action == Action::revert_document || action == Action::save_copy_document || action == Action::print_one_copy ||
           action == Action::measurement_scale_catalog_apply || action == Action::script_delete_empty_layers || action == Action::script_flatten_layer_effects || action == Action::script_flatten_masks || action == Action::script_browse || action == Action::select_all || action == Action::select_subject || action == Action::select_sky || action == Action::mask_all_objects ||
           action == Action::feather_selection || action == Action::expand_selection ||
           action == Action::contract_selection || action == Action::border_selection || action == Action::smooth_selection ||
           action == Action::select_all_layers || action == Action::group_layers ||
           action == Action::ungroup_layers || action == Action::link_layers ||
           action == Action::select_linked_layers || action == Action::grow_selection || action == Action::select_similar || action == Action::deselect_layers ||
           action == Action::clear_selection || action == Action::reselect || action == Action::cut ||
           action == Action::clear_pixels || action == Action::crop_to_selection || action == Action::image_reveal_all || action == Action::image_duplicate || action == Action::define_brush_preset || action == Action::define_pattern_preset || action == Action::define_custom_shape_preset ||
           action == Action::transform_fixed_180 || action == Action::transform_fixed_clockwise ||
           action == Action::transform_fixed_counterclockwise || action == Action::transform_fixed_horizontal ||
           action == Action::transform_fixed_vertical ||
           action == Action::image_rotate_arbitrary || action == Action::image_rotate_180 || action == Action::image_rotate_clockwise ||
           action == Action::image_rotate_counterclockwise || action == Action::image_flip_horizontal ||
           action == Action::image_flip_vertical || action == Action::image_auto_tone ||
           action == Action::image_auto_contrast || action == Action::image_auto_color ||
           action == Action::filter_sharpen || action == Action::filter_sharpen_more ||
           action == Action::filter_sharpen_edges || action == Action::filter_clouds || action == Action::filter_difference_clouds ||
           action == Action::filter_average || action == Action::filter_blur || action == Action::filter_blur_more ||
           action == Action::filter_despeckle || action == Action::filter_facet ||
           action == Action::filter_fragment || action == Action::filter_find_edges ||
           action == Action::filter_solarize || action == Action::filter_ntsc_colors ||
           action == Action::flatten_image || action == Action::merge_layers ||
           action == Action::merge_visible_layers || action == Action::copy_layer_css ||
           action == Action::copy_layer_svg || action == Action::quick_export_jpg || action == Action::rename_layer_command || action == Action::layer_arrange_front ||
           action == Action::create_layer_mask || action == Action::layer_mask_reveal_all ||
           action == Action::layer_mask_hide_all || action == Action::layer_mask_reveal_selection ||
           action == Action::layer_mask_hide_selection || action == Action::layer_mask_from_transparency ||
           action == Action::layer_mask_delete || action == Action::layer_mask_apply ||
           action == Action::layer_mask_disable || action == Action::layer_mask_enable ||
           action == Action::vector_mask_reveal_all || action == Action::vector_mask_hide_all || action == Action::vector_mask_current_path ||
           action == Action::vector_mask_delete || action == Action::vector_mask_disable ||
           action == Action::vector_mask_enable ||
           action == Action::layer_arrange_forward || action == Action::layer_arrange_backward ||
           action == Action::layer_arrange_back || action == Action::copy || action == Action::copy_merged ||
           action == Action::paste || action == Action::invert_selection;
}

// Commands in this set consume individual artwork rows. While a selection
// includes multiple logical group/layer rows, interpreting its flattened
// children as the user's row selection could edit the wrong targets. Commands
// that operate on the whole document, view or selection are intentionally not
// included. This is a pure routing decision; callers own the selection state.
[[nodiscard]] constexpr bool menu_action_requires_individual_layer_nodes(ui::Action action) noexcept
{
    using ui::Action;
    switch (action) {
    case Action::duplicate_layer: case Action::delete_layer: case Action::merge_layers:
    case Action::combine_shapes_union: case Action::combine_shapes_subtract:
    case Action::combine_shapes_intersect: case Action::combine_shapes_xor:
    case Action::combine_shapes_merge_components:
    case Action::copy_layer_style_command: case Action::paste_layer_style_command:
    case Action::clear_layer_style_command: case Action::copy_layer_css: case Action::copy_layer_svg:
    case Action::rename_layer_command: case Action::rasterize_shape: case Action::rasterize_video:
    case Action::rasterize_fill_content: case Action::rasterize_smart_object: case Action::rasterize_layer: case Action::rasterize_type:
    case Action::rasterize_vector_mask: case Action::new_layer_based_slice:
    case Action::create_layer_mask: case Action::layer_mask_reveal_all: case Action::layer_mask_hide_all:
    case Action::layer_mask_reveal_selection: case Action::layer_mask_hide_selection:
    case Action::layer_mask_from_transparency: case Action::layer_mask_delete: case Action::layer_mask_apply:
    case Action::layer_mask_disable: case Action::layer_mask_enable:
    case Action::vector_mask_reveal_all: case Action::vector_mask_hide_all:
    case Action::vector_mask_current_path: case Action::vector_mask_delete:
    case Action::vector_mask_disable: case Action::vector_mask_enable:
    case Action::copy: case Action::cut: case Action::clear_pixels:
    case Action::image_auto_tone: case Action::image_auto_contrast: case Action::image_auto_color:
    case Action::image_adjust_equalize: case Action::image_adjust_invert: case Action::image_adjust_desaturate:
    case Action::filter_sharpen: case Action::filter_sharpen_more: case Action::filter_sharpen_edges:
    case Action::filter_clouds: case Action::filter_difference_clouds: case Action::filter_average:
    case Action::filter_blur: case Action::filter_blur_more: case Action::filter_despeckle:
    case Action::filter_facet: case Action::filter_fragment: case Action::filter_find_edges:
    case Action::filter_solarize: case Action::filter_ntsc_colors:
    case Action::defringe_layer: case Action::remove_black_matte: case Action::remove_white_matte:
        return true;
    default: return false;
    }
}

// Delete removes selected pixels while a canvas selection exists; otherwise it
// retains the existing layer deletion behavior. Text and active gestures are
// routed before this decision by the application input owner.
[[nodiscard]] constexpr ui::Action delete_key_action(bool has_selection) noexcept
{
    return has_selection ? ui::Action::clear_pixels : ui::Action::delete_layer;
}

// While Quick Mask owns an uncommitted selection, permit only its drawing and
// history commands and view-only navigation. The caller still owns focus,
// license and session routing; this predicate has no side effects or state.
[[nodiscard]] constexpr bool quick_mask_allows_action(ui::Action action) noexcept
{
    using ui::Action;
    switch (action) {
    case Action::purge_clipboard:
    case Action::brush:
    case Action::eraser:
    case Action::pan:
    case Action::zoom_tool:
    case Action::zoom_in:
    case Action::zoom_out:
    case Action::zoom_100:
    case Action::zoom_200:
    case Action::view_print_size:
    case Action::view_actual_size:
    case Action::timeline_zoom_in:
    case Action::timeline_zoom_out:
    case Action::toggle_timeline_snap:
    case Action::sequence_show_caption_tracks:
    case Action::sequence_hide_caption_tracks:
    case Action::sequence_show_targeted_caption_tracks:
    case Action::isolate_layers:
    case Action::toggle_selection_edges:
    case Action::toggle_target_path:
    case Action::toggle_document_notes:
    case Action::toggle_artboard_names:
    case Action::toggle_smart_guides:
    case Action::toggle_count:
    case Action::toggle_layer_edges:
    case Action::toggle_pixel_grid:
    case Action::toggle_canvas_guides:
    case Action::toggle_artboard_guides:
    case Action::show_all_extras:
    case Action::show_no_extras:
    case Action::view_flip_horizontal:
    case Action::toggle_pattern_preview:
    case Action::proof_working_cmyk:
    case Action::proof_cyan_plate:
    case Action::proof_magenta_plate:
    case Action::proof_yellow_plate:
    case Action::proof_black_plate:
    case Action::proof_cmy_plates:
    case Action::proof_legacy_mac_rgb:
    case Action::proof_internet_srgb:
    case Action::proof_monitor_rgb:
    case Action::toggle_proof_colors:
    case Action::toggle_gamut_warning:
    case Action::toggle_pixel_aspect_correction:
    case Action::toggle_snap:
    case Action::snap_to_grid:
    case Action::snap_to_document_bounds:
    case Action::snap_to_layers:
    case Action::snap_to_slices:
    case Action::toggle_slices:
    case Action::snap_to_all:
    case Action::snap_to_none:
    case Action::find_layers:
    case Action::fit:
    case Action::fit_layer:
    case Action::fit_artboard:
    case Action::undo:
    case Action::redo:
    case Action::toggle_last_state:
    case Action::save_tool_settings:
        return true;
    default:
        return false;
    }
}

// A native menu accelerator can arrive before the focused widget sees the
// key event. Convert text-editing commands into the widget protocol so the
// owning mount can deliver them without changing the canvas selection.
[[nodiscard]] inline std::optional<ii::gui::WidgetInput> text_input_for_menu_action(ui::Action action)
{
    if (action == ui::Action::select_all)
        return ii::gui::WidgetInput{.kind = ii::gui::WidgetInputKind::key_down,
                                    .key = ii::gui::WidgetKey::select_all};
    if (action == ui::Action::clear_pixels)
        return ii::gui::WidgetInput{.kind = ii::gui::WidgetInputKind::key_down,
                                    .key = ii::gui::WidgetKey::delete_forward};
    return std::nullopt;
}

// The platform owns the macOS application menu; this list contains only
// application-provided menus, shared by native desktop hosts.
// The caller supplies the desktop backend so function keys use Cocoa's native
// character on Apple hosts and portable F-key names on Windows and Linux.
inline std::vector<ii::gui::AppMenuItem> application_menu(std::function<void(ui::Action)> dispatch,
#if defined(__APPLE__)
    ii::gui::HostBackend platform = ii::gui::HostBackend::cocoa)
#elif defined(_WIN32)
    ii::gui::HostBackend platform = ii::gui::HostBackend::win32)
#else
    ii::gui::HostBackend platform = ii::gui::HostBackend::wayland)
#endif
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
    const bool desktop = platform == ii::gui::HostBackend::cocoa || platform == ii::gui::HostBackend::win32 ||
        platform == ii::gui::HostBackend::x11 || platform == ii::gui::HostBackend::wayland;
    auto migrate_presets = item("migrate-presets", "Migrate Presets…", Action::migrate_presets);
    if (!desktop) { migrate_presets.enabled = false; migrate_presets.triggered = {}; }
    // Control+H leaves the standard macOS Command+H app shortcut available.
    auto selection_edges = item("view-show-selection-edges", "Selection Edges", Action::toggle_selection_edges);
    selection_edges.checked = true;
    auto target_path = item("view-show-target-path", "Target Path", Action::toggle_target_path);
    target_path.checked = true;
    target_path.enabled = desktop;
    auto document_notes=item("view-show-notes", "Notes", Action::toggle_document_notes);
    document_notes.checked=true;document_notes.enabled=desktop;
    auto count=item("view-show-count", "Count", Action::toggle_count);
    count.checked=true;count.enabled=desktop;
    auto artboard_names=item("view-show-artboard-names", "Artboard Names", Action::toggle_artboard_names);
    artboard_names.checked=true;artboard_names.enabled=desktop;
    auto smart_guides=item("view-show-smart-guides", "Smart Guides", Action::toggle_smart_guides);
    // Snap owns the existing Shift+Command/Ctrl+semicolon binding. Leaving
    // Smart Guides accessible through its menu avoids an ambiguous shortcut.
    smart_guides.checked=true;smart_guides.enabled=desktop;
    auto extras = item("view-extras", "Extras", Action::toggle_extras);
    extras.shortcut = AppShortcut{.key="h", .control=true, .meta=false};
    extras.checked = true;
    auto aspect_correction = item("view-pixel-aspect-correction", "Pixel Aspect Ratio Correction", Action::toggle_pixel_aspect_correction);
    aspect_correction.checked = true;
    auto snap_bounds = item("view-snap-document-bounds", "Document Bounds", Action::snap_to_document_bounds);
    snap_bounds.checked = CanvasSnapSettings{}.document_bounds;
    auto print_size=item("view-print-size", "Print Size", Action::view_print_size);
    auto actual_size=item("view-actual-size", "Actual Size", Action::view_actual_size);
    auto pattern_preview=item("view-pattern-preview", "Pattern Preview", Action::toggle_pattern_preview);
    print_size.enabled=actual_size.enabled=desktop;
    pattern_preview.enabled=desktop;
    auto aspect_custom = item("view-aspect-custom", "Custom Pixel Aspect Ratio…", Action::pixel_aspect_custom);
    auto aspect_delete = item("view-aspect-delete", "Delete Pixel Aspect Ratio…", Action::pixel_aspect_delete);
    auto aspect_reset = item("view-aspect-reset", "Reset Pixel Aspect Ratios…", Action::pixel_aspect_reset);
    aspect_custom.enabled = aspect_delete.enabled = aspect_reset.enabled = desktop;
    std::vector<AppMenuItem> aspect_choices{std::move(aspect_custom), std::move(aspect_delete),
                                            std::move(aspect_reset), separator};
    for (const auto& preset : pixel_aspect_presets()) {
        auto option = item(std::string(preset.id), std::string(preset.title), preset.action);
        option.checked = preset.action == Action::pixel_aspect_square;
        aspect_choices.push_back(std::move(option));
    }
    std::vector<AppMenuItem> align_choices, distribute_choices;
    for (const auto& option : layer_layout_menu_options()) {
        auto row = item(std::string(option.id), std::string(option.title), option.action);
        (option.distribution ? distribute_choices : align_choices).push_back(std::move(row));
    }
    auto revert = item("revert", "Revert", Action::revert_document);
    if (platform == ii::gui::HostBackend::cocoa)
        revert.shortcut = AppShortcut{.key="\uF70F", .meta=false};
    else if (platform == ii::gui::HostBackend::win32 || platform == ii::gui::HostBackend::x11 ||
             platform == ii::gui::HostBackend::wayland)
        revert.shortcut = AppShortcut{.key="F12", .meta=false};
    auto feather = item("select-modify-feather", "Feather…", Action::feather_selection);
    if (platform == ii::gui::HostBackend::cocoa)
        feather.shortcut = AppShortcut{.key="\uF709", .shift=true, .meta=false};
    else if (platform == ii::gui::HostBackend::win32 || platform == ii::gui::HostBackend::x11 ||
             platform == ii::gui::HostBackend::wayland)
        feather.shortcut = AppShortcut{.key="F6", .shift=true, .meta=false};
    auto open_as = item("open-as", "Open As…", Action::open_as, "o", true, true);
    open_as.enabled = platform == ii::gui::HostBackend::cocoa || platform == ii::gui::HostBackend::win32 ||
        platform == ii::gui::HostBackend::x11 || platform == ii::gui::HostBackend::wayland;
    auto duplicate_image = item("duplicate-image", "Duplicate…", Action::image_duplicate);
    duplicate_image.enabled = open_as.enabled;
    auto print_one_copy = item("print-one-copy", "Print One Copy", Action::print_one_copy, "p", true, true);
    print_one_copy.enabled = desktop;
    auto measurement_default=item("image-measurement-default", "Default (1 Pixel = 1 Pixel)", Action::measurement_scale_default);
    measurement_default.enabled=false;
    auto vector_mask_current=item("vector-mask-current-path", "Current Path", Action::vector_mask_current_path);
    vector_mask_current.enabled=false;
    auto delete_empty_layers=item("script-delete-empty-layers", "Delete All Empty Layers", Action::script_delete_empty_layers);
    delete_empty_layers.enabled=false;
    auto flatten_effects=item("script-flatten-layer-effects", "Flatten All Layer Effects", Action::script_flatten_layer_effects);
    auto flatten_masks=item("script-flatten-masks", "Flatten All Masks", Action::script_flatten_masks);
    flatten_effects.enabled=flatten_masks.enabled=false;
    auto browse_script=item("script-browse", "Browse…", Action::script_browse);
    browse_script.enabled=false;
    auto import_notes=item("import-notes", "Notes…", Action::import_document_notes);
    import_notes.enabled=false;
    std::vector<ii::gui::AppMenuItem> menus{
        {.id="file", .title="File", .children={
            item("new", "New document…", Action::new_document, "n"),
            item("add-canvas", "Add canvas…", Action::add_canvas),
            item("open", "Open…", Action::open, "o"),
            std::move(open_as),
            pending_submenu("open-recent", "Open Recent"),
            separator,
            item("close", "Close", Action::close_document, "w"),
            item("close-all", "Close All", Action::close_all_documents, "w", false, true),
            item("close-others", "Close Others", Action::close_other_documents, "p", false, true),
            item("save", "Save", Action::save, "s"),
            item("save-as", "Save As…", Action::save_as, "s", true),
            item("save-copy", "Save a Copy…", Action::save_copy_document, "s", false, true),
            revert,
            separator,
            {.id="export-menu", .title="Export", .children={
                item("export", "Export…", Action::export_document),
            }},
            separator,
            item("place-embedded", "Place Embedded…", Action::image),
            pending_command("place-linked", "Place Linked…"),
            separator,
            {.id="automate", .title="Automate", .children={
                pending_command("crop-straighten-photos", "Crop and Straighten Photos"),
            }},
            {.id="scripts", .title="Scripts", .children={
                std::move(delete_empty_layers),
                std::move(flatten_effects),
                std::move(flatten_masks),
                separator,
                pending_command("script-image-processor", "Image Processor…"),
                pending_command("script-layer-comps-files", "Layer Comps to Files…"),
                pending_command("script-layer-comps-pdf", "Layer Comps to PDF…"),
                pending_command("script-export-layers", "Export Layers to Files…"),
                pending_command("script-events-manager", "Script Events Manager…"),
                pending_command("script-load-stack", "Load Files into Stack…"),
                pending_command("script-statistics", "Statistics…"),
                std::move(browse_script),
            }},
            {.id="import", .title="Import", .children={
                std::move(import_notes),
                pending_command("import-variable-data", "Variable Data Sets…"),
                pending_command("import-video-frames", "Video Frames to Layers…"),
                pending_command("import-wia", "WIA Support…"),
            }},
            separator,
            pending_command("file-info", "File Info…", AppShortcut{.key="i", .alt=true, .shift=true}),
            separator,
            pending_command("print", "Print…", AppShortcut{.key="p"}),
            std::move(print_one_copy),
        }},
        {.id="edit", .title="Edit", .children={
            item("undo", "Undo", Action::undo, "z"),
            item("redo", "Redo", Action::redo, "z", true),
            item("toggle-last-state", "Toggle Last State", Action::toggle_last_state, "z", false, true),
            separator,
            pending_command("fade", "Fade…", AppShortcut{.key="f", .shift=true}),
            separator,
            item("cut", "Cut", Action::cut, "x"),
            // Clipboard keys are handled by the focused text or canvas input path.
            item("copy", "Copy", Action::copy),
            item("copy-merged", "Copy Merged", Action::copy),
            item("paste", "Paste", Action::paste),
            pending_submenu("paste-special", "Paste Special"),
            item("clear", "Clear", Action::clear_pixels),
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
            {.id="transform", .title="Transform", .children={
                pending_command("transform-scale", "Scale"),
                pending_command("transform-rotate", "Rotate"),
                pending_command("transform-skew", "Skew"),
                pending_command("transform-distort", "Distort"),
                pending_command("transform-perspective", "Perspective"),
                pending_command("transform-warp", "Warp"), separator,
                item("transform-rotate-180", "Rotate 180°", Action::transform_fixed_180),
                item("transform-rotate-clockwise", "Rotate 90° Clockwise", Action::transform_fixed_clockwise),
                item("transform-rotate-counterclockwise", "Rotate 90° Counter Clockwise", Action::transform_fixed_counterclockwise), separator,
                item("transform-flip-horizontal", "Flip Horizontal", Action::transform_fixed_horizontal),
                item("transform-flip-vertical", "Flip Vertical", Action::transform_fixed_vertical),
            }},
            pending_command("auto-align-layers", "Auto-Align Layers…"),
            pending_command("auto-blend-layers", "Auto-Blend Layers…"),
            pending_command("sky-replacement", "Sky Replacement…"),
            separator,
            item("define-brush-preset", "Define Brush Preset…", Action::define_brush_preset),
            item("define-pattern", "Define Pattern…", Action::define_pattern_preset),
            pending_command("define-custom-shape", "Define Custom Shape…"),
            separator,
            {.id="purge", .title="Purge", .children={
                // The app currently shares one per-document Undo/Redo store
                // with Histories; both commands enter its guarded confirmation.
                item("purge-undo", "Undo", Action::purge_histories),
                pending_command("purge-clipboard", "Clipboard"),
                item("purge-histories", "Histories", Action::purge_histories),
                pending_command("purge-all", "All"),
                pending_command("purge-video-cache", "Video Cache"),
            }},
            separator,
            {.id="presets", .title="Presets", .children={
                pending_command("preset-manager", "Preset Manager…"),
                pending_command("export-import-presets", "Export/Import Presets…"),
                std::move(migrate_presets),
            }},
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
            item("select-all-layers", "All Layers", Action::select_all_layers, "a", false, true),
            item("deselect-layers", "Deselect Layers", Action::deselect_layers),
#if CONGREGATION_LAYER_NAME_FILTER
            item("find-layers", "Find Layers", Action::find_layers, "f", true, true),
#else
            pending_command("find-layers", "Find Layers", AppShortcut{.key="f", .alt=true, .shift=true}),
#endif
            item("isolate-layers", "Isolate Layers", Action::isolate_layers),
            separator,
            pending_command("select-color-range", "Color Range…"),
            pending_command("select-focus-area", "Focus Area…"),
            pending_command("select-subject", "Subject"),
            pending_command("select-sky", "Sky"),
            separator,
            pending_command("select-and-mask", "Select and Mask…", AppShortcut{.key="r", .alt=true}),
            {.id="modify-selection", .title="Modify", .children={
                item("select-modify-border", "Border…", Action::border_selection),
                item("select-modify-smooth", "Smooth…", Action::smooth_selection),
                item("select-modify-expand", "Expand…", Action::expand_selection),
                item("select-modify-contract", "Contract…", Action::contract_selection),
                feather,
            }},
            separator,
            item("grow-selection", "Grow", Action::grow_selection),
            item("select-similar", "Similar", Action::select_similar),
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
            {.id="view-pixel-aspect-ratio", .title="Pixel Aspect Ratio", .children=std::move(aspect_choices)},
            std::move(aspect_correction),
            pending_command("view-32-bit-preview", "32-bit Preview Options…"),
            separator,
            item("zoom-in", "Zoom In", Action::zoom_in, "+"),
            item("zoom-out", "Zoom Out", Action::zoom_out, "-"),
            item("fit", "Fit on Screen", Action::fit, "0"),
            item("view-fit-layer", "Fit Layer on Screen", Action::fit_layer),
            item("view-fit-artboard", "Fit Artboard on Screen", Action::fit_artboard),
            item("view-zoom-100", "100%", Action::zoom_100, "1"),
            item("view-zoom-200", "200%", Action::zoom_200),
            std::move(print_size),
            std::move(actual_size),
            item("view-flip-horizontal", "Flip Horizontal", Action::view_flip_horizontal),
            std::move(pattern_preview),
            separator,
            {.id="view-screen-mode", .title="Screen Mode", .children={
                item("view-presentation", "Presentation", Action::presentation),
            }},
            separator,
            extras,
            {.id="view-show", .title="Show", .children={
                item("view-show-layer-edges", "Layer Edges", Action::toggle_layer_edges),
                selection_edges,
                std::move(target_path),
                std::move(document_notes),
                std::move(count),
                item("view-show-grid", "Grid", Action::toggle_grid, "'"),
                item("view-show-pixel-grid", "Pixel Grid", Action::toggle_pixel_grid),
                pending_command("view-show-guides", "Guides", AppShortcut{.key=";"}),
                [&] { auto choice=item("view-show-canvas-guides", "Canvas Guides", Action::toggle_canvas_guides); choice.checked=true; choice.enabled=desktop; return choice; }(),
                [&] { auto choice=item("view-show-artboard-guides", "Artboard Guides", Action::toggle_artboard_guides); choice.checked=true; choice.enabled=desktop; return choice; }(),
                std::move(artboard_names),
                std::move(smart_guides),
                pending_command("view-show-slices", "Slices"),
                separator,
                item("view-show-all", "All", Action::show_all_extras),
                item("view-show-none", "None", Action::show_no_extras),
            }},
            separator,
            item(rulers.id, rulers.title, Action::toggle_rulers, rulers.shortcuts.front().key),
            separator,
            item("view-snap", "Snap", Action::toggle_snap, ";", true),
            {.id="view-snap-to", .title="Snap To", .children={
                pending_command("view-snap-guides", "Guides"),
                [&] { auto grid = item("view-snap-grid", "Grid", Action::snap_to_grid); grid.enabled = false; return grid; }(),
                item("view-snap-layers", "Layers", Action::snap_to_layers),
                pending_command("view-snap-slices", "Slices"),
                std::move(snap_bounds),
                separator, pending_command("view-snap-all", "All"),
                item("view-snap-none", "None", Action::snap_to_none),
            }},
            separator,
            {.id="view-guides", .title="Guides", .children={
                pending_command("guide-edit-selected", "Edit Selected Guides…"),
                pending_command("guide-lock", "Lock Guides", AppShortcut{.key=";", .alt=true}),
                pending_command("guide-clear-all", "Clear Guides"),
                pending_command("guide-clear-selected", "Clear Selected Guides"),
                pending_command("guide-clear-artboard", "Clear Selected Artboard Guides"),
                pending_command("guide-clear-canvas", "Clear Canvas Guides"),
                pending_command("guide-new", "New Guide…"),
                pending_command("guide-layout", "New Guide Layout…"),
                pending_command("guide-from-shape", "New Guides From Shape")
            }},
            separator,
            pending_command("view-lock-slices", "Lock Slices"),
            pending_command("view-clear-slices", "Clear Slices"),
        }},
        {.id="layer", .title="Layer", .children={
            {.id="layer-new", .title="New", .children={
                item("new-layer", "New Layer", Action::add_layer),
            }},
            item("copy-css", "Copy CSS", Action::copy_layer_css),
            item("copy-svg", "Copy SVG", Action::copy_layer_svg),
            item("duplicate-layer", "Duplicate Layer", Action::duplicate_layer),
            {.id="layer-delete", .title="Delete", .children={
                item("delete-layer", "Delete Layer", Action::delete_layer),
            }},
            separator,
            item("layer-quick-export", "Quick Export as JPG", Action::quick_export_jpg, "'", true),
            pending_command("layer-export-as", "Export As…", AppShortcut{.key="'", .alt=true, .shift=true}),
            separator,
            item("rename-layer", "Rename Layer…", Action::rename_layer_command),
            pending_submenu("layer-style", "Layer Style"),
            separator,
            pending_submenu("new-fill-layer", "New Fill Layer"),
            pending_submenu("new-adjustment-layer", "New Adjustment Layer"),
            pending_command("layer-content-options", "Layer Content Options…"),
            separator,
            {.id="layer-mask", .title="Layer Mask", .children={
                item("layer-mask-reveal-all", "Reveal All", Action::layer_mask_reveal_all),
                item("layer-mask-hide-all", "Hide All", Action::layer_mask_hide_all),
                item("layer-mask-reveal-selection", "Reveal Selection", Action::layer_mask_reveal_selection),
                item("layer-mask-hide-selection", "Hide Selection", Action::layer_mask_hide_selection),
                item("layer-mask-from-transparency", "From Transparency", Action::layer_mask_from_transparency),
                separator,
                item("layer-mask-delete", "Delete", Action::layer_mask_delete),
                item("layer-mask-apply", "Apply", Action::layer_mask_apply),
                item("layer-mask-disable", "Disable", Action::layer_mask_disable),
                item("layer-mask-enable", "Enable", Action::layer_mask_enable),
            }},
            {.id="vector-mask", .title="Vector Mask", .children={
                item("vector-mask-reveal-all", "Reveal All", Action::vector_mask_reveal_all),
                item("vector-mask-hide-all", "Hide All", Action::vector_mask_hide_all),
                std::move(vector_mask_current), separator,
                item("vector-mask-delete", "Delete", Action::vector_mask_delete),
                item("vector-mask-disable", "Disable", Action::vector_mask_disable),
                item("vector-mask-enable", "Enable", Action::vector_mask_enable),
            }},
            item("create-clipping-mask", "Create Clipping Mask", Action::create_clipping_mask, "g", false, true),
            pending_command("mask-all-objects", "Mask All Objects"),
            separator,
            pending_submenu("video-layers", "Video Layers"),
            pending_submenu("rasterize", "Rasterize"),
            separator,
            pending_command("new-layer-based-slice", "New Layer-Based Slice"),
            separator,
            item("group-layers", "Group Layers", Action::group_layers, "g"),
            item("ungroup-layers", "Ungroup Layers", Action::ungroup_layers, "g", true),
            // Command/Ctrl with a comma is already the Preferences shortcut.
            item("layer-visibility", "Toggle Layer Visibility", Action::toggle_layer_visibility),
            separator,
            {.id="arrange-layers", .title="Arrange", .children={
                item("layer-arrange-front", "Bring to Front", Action::layer_arrange_front, "]", true),
                item("layer-arrange-forward", "Bring Forward", Action::layer_arrange_forward, "]"),
                item("layer-arrange-backward", "Send Backward", Action::layer_arrange_backward, "["),
                item("layer-arrange-back", "Send to Back", Action::layer_arrange_back, "[", true),
                item("layer-arrange-reverse", "Reverse", Action::layer_arrange_reverse),
            }},
            pending_submenu("combine-shapes", "Combine Shapes"),
            separator,
            {.id="align-layers", .title="Align", .children=std::move(align_choices)},
            {.id="distribute-layers", .title="Distribute", .children=std::move(distribute_choices)},
            separator,
            pending_command("lock-layers", "Lock Layers…", AppShortcut{.key="/"}),
            separator,
            item("link-layers", "Link Layers", Action::link_layers),
            item("select-linked-layers", "Select Linked Layers", Action::select_linked_layers),
            separator,
            item("merge-layers", "Merge Layers", Action::merge_layers, "e"),
            item("merge-visible", "Merge Visible", Action::merge_visible_layers, "e", true),
            item("flatten-image", "Flatten Image", Action::flatten_image),
            separator,
            pending_submenu("matting", "Matting"),
        }},
        {.id="image", .title="Image", .children={
            pending_submenu("image-mode", "Mode"),
            separator,
            pending_submenu("image-adjustments", "Adjustments"),
            separator,
            item("auto-tone", "Auto Tone", Action::image_auto_tone, "l", true),
            item("auto-contrast", "Auto Contrast", Action::image_auto_contrast, "l", true, true),
            item("auto-color", "Auto Color", Action::image_auto_color, "b", true),
            separator,
            pending_command("image-size", "Image Size…", AppShortcut{.key="i", .alt=true}),
            pending_command("canvas-size", "Canvas Size…", AppShortcut{.key="c", .alt=true}),
            {.id="image-rotation", .title="Image Rotation", .children={
                item("image-rotate-180", "180°", Action::image_rotate_180),
                item("image-rotate-clockwise", "90° Clockwise", Action::image_rotate_clockwise),
                item("image-rotate-counterclockwise", "90° Counter Clockwise", Action::image_rotate_counterclockwise),
                item("image-rotate-arbitrary", "Arbitrary…", Action::image_rotate_arbitrary), separator,
                item("image-flip-horizontal", "Flip Canvas Horizontal", Action::image_flip_horizontal),
                item("image-flip-vertical", "Flip Canvas Vertical", Action::image_flip_vertical),
            }},
            item("crop-image", "Crop", Action::crop_to_selection),
            pending_command("trim-image", "Trim…"),
            item("reveal-all", "Reveal All", Action::image_reveal_all),
            separator,
            std::move(duplicate_image),
            pending_command("apply-image", "Apply Image…"),
            pending_command("calculations", "Calculations…"),
            separator,
            pending_submenu("image-variables", "Variables"),
            pending_command("apply-data-set", "Apply Data Set…"),
            separator,
            pending_command("trap", "Trap…"),
            separator,
            {.id="image-analysis", .title="Analysis", .children={
                {.id="image-measurement-scale", .title="Set Measurement Scale", .children={
                    std::move(measurement_default),
                    pending_command("image-measurement-custom", "Custom…"),
                }},
                {.id="image-analysis-data-points", .title="Select Data Points", .children={
                    pending_command("image-analysis-data-points-custom", "Custom…"),
                }},
                pending_command("image-analysis-record", "Record Measurements"),
                pending_command("image-analysis-place-marker", "Place Scale Marker…"),
            }},
            separator,
            item("place-image", "Place image…", Action::image),
            item("line", "Draw line", Action::line),
        }},
        // Pending sequence commands retain their reference shortcuts as disabled hints.
        {.id="sequence", .title="Sequence", .children={
            pending_command("sequence-timeline", "Sequence Timeline"),
            separator,
            pending_command("sequence-settings", "Sequence Settings…"), separator,
            pending_command("sequence-render-effects", "Render Effects in Work Area", AppShortcut{.key="\r", .meta=false}),
            pending_command("sequence-render-range", "Render Entire Work Area"),
            pending_command("sequence-render-selection", "Render Selection"),
            pending_command("sequence-render-audio", "Render Audio"),
            pending_command("sequence-cancel-render", "Cancel Sequence Render"),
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
            pending_command("sequence-extract", "Extract", AppShortcut{.key="'", .meta=false}),
            pending_command("sequence-work-start", "Set Work Area Start"),
            pending_command("sequence-work-end", "Set Work Area End"), separator,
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
            {.id="filter-noise", .title="Noise", .children={
                pending_command("filter-add-noise", "Add Noise…"),
                item("filter-despeckle", "Despeckle", Action::filter_despeckle),
                pending_command("filter-dust-scratches", "Dust & Scratches…"),
                pending_command("filter-median", "Median…"),
                pending_command("filter-reduce-noise", "Reduce Noise…"),
            }},
            {.id="filter-render", .title="Render", .children={
                item("filter-clouds", "Clouds", Action::filter_clouds),
                item("filter-difference-clouds", "Difference Clouds", Action::filter_difference_clouds),
                pending_command("filter-fibers", "Fibers…"),
                pending_command("filter-lens-flare", "Lens Flare…"),
                pending_command("filter-lighting-effects", "Lighting Effects…"),
            }},
            {.id="filter-video", .title="Video", .children={
                pending_command("filter-deinterlace", "De-Interlace…"),
                item("filter-ntsc-colors", "NTSC Colors", Action::filter_ntsc_colors),
            }},
            {.id="filter-sharpen", .title="Sharpen", .children={
                item("filter-sharpen-basic", "Sharpen", Action::filter_sharpen),
                item("filter-sharpen-more", "Sharpen More", Action::filter_sharpen_more),
                item("filter-sharpen-edges", "Sharpen Edges", Action::filter_sharpen_edges),
                separator,
                pending_command("filter-smart-sharpen", "Smart Sharpen…"),
                pending_command("filter-unsharp-mask", "Unsharp Mask…"),
            }},
            {.id="filter-stylize", .title="Stylize", .children={
                pending_command("filter-diffuse", "Diffuse…"), pending_command("filter-emboss", "Emboss…"),
                pending_command("filter-extrude", "Extrude…"),
                item("filter-find-edges", "Find Edges", Action::filter_find_edges),
                pending_command("filter-oil-paint", "Oil Paint…"),
                item("filter-solarize", "Solarize", Action::filter_solarize),
                pending_command("filter-tiles", "Tiles…"),
                pending_command("filter-trace-contour", "Trace Contour…"), pending_command("filter-wind", "Wind…"),
            }},
            pending_submenu("filter-distort", "Distort"),
            {.id="filter-pixelate", .title="Pixelate", .children={
                pending_command("filter-color-halftone", "Color Halftone…"),
                pending_command("filter-crystallize", "Crystallize…"),
                item("filter-facet", "Facet", Action::filter_facet),
                item("filter-fragment", "Fragment", Action::filter_fragment),
                pending_command("filter-mezzotint", "Mezzotint…"), pending_command("filter-mosaic", "Mosaic…"),
                pending_command("filter-pointillize", "Pointillize…"),
            }},
            {.id="filter-blur", .title="Blur", .children={
                item("filter-average", "Average", Action::filter_average),
                item("filter-blur-basic", "Blur", Action::filter_blur),
                item("filter-blur-more", "Blur More", Action::filter_blur_more),
                pending_command("filter-box-blur", "Box Blur…"),
                pending_command("filter-gaussian-blur-submenu", "Gaussian Blur…"),
                pending_command("filter-lens-blur", "Lens Blur…"), pending_command("filter-motion-blur", "Motion Blur…"),
                pending_command("filter-radial-blur", "Radial Blur…"), pending_command("filter-shape-blur", "Shape Blur…"),
                pending_command("filter-smart-blur", "Smart Blur…"), pending_command("filter-surface-blur", "Surface Blur…"),
            }},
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
            pending_submenu("3d-select-objects", "Select 3D Objects"),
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
