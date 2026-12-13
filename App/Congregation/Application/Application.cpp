#include "Canvas/Artwork.h"
#include "EditCommand.h"
#include "Canvas/ArtworkCombineShapes.h"
#include "Canvas/LayerStyleCodec.h"
#include "Tools/BrushPressure.h"
#include "Tools/BrushLimits.h"
#include "Canvas/StartupCanvas.h"
#include "Canvas/PhysicalZoom.h"
#include "AppMenu.h"
#include "ClipboardImageCache.h"
#include "LayerLinkCommands.h"
#include "LayerGroupCommands.h"
#if CONGREGATION_LAYER_SLICE_API
#include "LayerSliceCommands.h"
#include "Canvas/EmptyLayerCleanupPolicy.h"
#include "Canvas/AppearanceBakePolicy.h"
#endif
#include "MenuShortcuts.h"
#include "RulerCommands.h"
#include "TextCutRouting.h"
#include "PurgeHistoryGuard.h"
#include "QuickExportGuard.h"
#include "VideoImportGuard.h"
#include "VideoImportDialog.h"
#include "SocietyContainerDialog.h"
#include "VideoFrameMenuState.h"
#include "Document/VideoExtensions.h"
#include "Canvas/CanvasView.h"
#include "Canvas/SnapSettings.h"
#include "Canvas/SelectionEdgesPolicy.h"
#include "Canvas/SelectionStoragePolicy.h"
#include "Canvas/LayerContentBounds.h"
#include "Canvas/SelectionColorExpansion.h"
#include "Timeline/LayerSelection.h"
#include "Timeline/LayerGroupProjection.h"
#include "Timeline/DocumentFrame.h"
#if CONGREGATION_DESKTOP_DOCUMENTS
#include "Agent/ScriptRunner.h"
#include "Canvas/NoteImport.h"
#include "Timeline/TimelineGap.h"
#endif
#include "CanvasToolBindings.h"
#include "ChildWindowGeneration.h"
#include "Workspace/EditorBackend.h"
#include "Workspace/InspectorSegments.h"
#include "Workspace/ErrorNotificationQueue.h"
#include "Workspace/ToolPreferences.h"
#include "Shared/EditorLayout.h"
#include "Shared/ScopeExit.h"
#include "MainWindow.h"
#include "Shared/Style.h"
#include "Tools/ToolShortcuts.h"
#include "PreferencesView.generated.h"
#include "Canvas/CanvasSetupWindow.h"
#include <LVUI>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#if !TARGET_OS_IPHONE
#include <iiUpdateManager/ApplicationLifecycle.h>
#include <mach-o/dyld.h>
#include <vector>
#endif
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
#include "ObjectMaskTicket.h"
#include "DocumentCloseGuard.h"
#include "DocumentMenu.h"
#include "DocumentWindow.h"
#include "ScannedPhotoPolicy.h"
#include "ProofPreviewResources.h"
#include "ColorModeResources.h"
#include "SequenceRenderJob.h"
#include "SequenceCaptionPolicy.h"
#include "SequenceCaptionRaster.h"
#include "SequenceRenderCache.h"
#include "SequenceAudioPlayback.h"
#include "Scene/Scene3DJob.h"
#include "Scene/Scene3DMergePlan.h"
#include "Scene/Scene3DWorkPath.h"
#include "Scene/Scene3DPaintable.h"
#include "Scene/Scene3DExtrusionInput.h"
#include "Scene/Scene3DLayerCapture.h"
#include <Document/AlphaPathTrace.h>
#include "Canvas/ShapeMergePolicy.h"
#include "Canvas/VideoReplacement.h"
#include "Timeline/SequenceCommands.h"
#include "Timeline/SequenceMove.h"
#include "RecentDocumentStore.h"
#include "PixelRatioMenu.h"
#include "PixelRatioSession.h"
#include "MeasurementScaleMenu.h"
#include "MeasurementDataPointMenu.h"
#include "BrushPresetSession.h"
#include "BrushPresetRuntime.h"
#include "Canvas/SampledBrush.h"
#include "PatternPresetSession.h"
#include "CustomShapePresetSession.h"
#include "PresetMigration.h"
#include "Canvas/CustomShapeCapture.h"
#include "Canvas/PatternCapture.h"
#include "WorkspaceHistoryPurge.h"
#include "PurgeAll.h"
#include <Document/CanvasSampling.h>
#endif
#include <Application/ApplicationEngine.h>
#include <Preferences/Preferences.h>
#include <Account/AsyncLicenseService.h>
#include <Storage/SocietyRecovery.h>
#include <Update/SocietyUpdateFeed.h>
#include <Collaboration/CanvasSession.h>
#include <Collaboration/CanvasCollaboration.h>
#include <Collaboration/NearbyDiscovery.h>
#include <Agent/WorkspaceAgentClient.h>
#include <Agent/MaskAgent.h>
#include <Shared/Data.h>
#include <Document/LayerLayout.h>
#include "Canvas/SelectionCropBounds.h"
#include "Canvas/LayerCssExport.h"
#include "Canvas/LayerSvgExport.h"
#include "Canvas/LayerQuickExport.h"
#include "Canvas/LayerQuickExportFiles.h"
#if CONGREGATION_DESKTOP_SEMANTIC
#include "ObjectMaskJob.h"
#include "SemanticSelectionJob.h"
#include "SemanticSelectionTicket.h"
#include "Generation/GenerationJob.h"
#include "Generation/GenerationApply.h"
#include "Generation/GenerationSelection.h"
#include "Generation/LocalDiffusionJob.h"
#include "Generation/LocalDiffusionModelInspection.h"
#include "Generation/SocietyModelCatalog.h"
#include "Workspace/GenerationModelMenu.h"
#include <Generation/NativeDiffusion.hpp>
#include <Generation/NativeVideo.hpp>
#include <atomic>
#endif
#if CONGREGATION_DESKTOP_PRINT
#include "Print/PrintInvocation.h"
#include "Print/PrintResources.h"
#include "Print/PrintSnapshot.h"
#include <atomic>
#endif
#include <iiGUI>
#include <iiVisualCodec>
#include <iiUpdateManager>
#include <iiFileProvider>
#include <iiSocietyContainer>
#include <iiSDKCore>
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <cmath>
#include <future>
#include <iostream>
#include <limits>
#include <type_traits>
#include <variant>
#include <optional>
#include <set>
#include <string_view>
#include <thread>
#include <unordered_set>
#include <utility>

namespace congregation::native
{
using namespace iiSharedCanvas;
using MainView = MainWindow;
using PreferencesView = lvui_generated::PreferencesView;
using CanvasSetupView = CanvasSetupWindow;
using ui::Action;
namespace
{
// This identity is derived only from the explicitly supplied clipboard
// representation; the caller owns all operating-system IO and timing.
std::optional<ClipboardImageFingerprint> clipboard_image_fingerprint(const ii::gui::ClipboardContent& content)
{
    if (content.image.empty() || content.image_mime.empty()) return std::nullopt;
    const std::string_view bytes(reinterpret_cast<const char*>(content.image.data()), content.image.size());
    return ClipboardImageFingerprint{content.image_mime, iiFileProvider::native::sha256(bytes), content.image.size()};
}

void check(bool value, std::string message)
{
    if (!value)
        throw std::runtime_error(std::move(message));
}
template <class T> T take(ii::core::Result<T> result)
{
    if (!result)
    {
        if (result.error().cause)
            std::rethrow_exception(result.error().cause);
        throw std::runtime_error(result.error().message);
    }
    return std::move(*result);
}
template <class T> T take(ii::image::Result<T> result)
{
    if(!result)throw std::runtime_error(result.error().message);
    return std::move(*result);
}
void good(ii::core::Result<void> result)
{
    if (!result)
    {
        if (result.error().cause)
            std::rethrow_exception(result.error().cause);
        throw std::runtime_error(result.error().message);
    }
}
iisacc::accounts::native::SocietySessionOptions account_options(const std::filesystem::path& directory,bool test,
                                                                 ii::runtime::EventLoop::Sender ui)
{
    using namespace iisacc::accounts::native;
    std::string fallback(64,'a');
    if(!test) {
        const auto path=directory/"account-device.id";std::error_code error;
        if(std::filesystem::is_regular_file(path,error)) fallback=iiFileProvider::native::File::read(path,64);
        else {
            fallback=BrowserSession::random_device_id();
            iiFileProvider::native::File::createDirectories(directory);
            iiFileProvider::native::File::write(path,fallback);
        }
    }
#if defined(__APPLE__) && TARGET_OS_IOS
    // UIDevice belongs to UIKit's main thread. Only this small platform query
    // is dispatched there; disk and license operations stay on the worker.
    const std::string marker(64,'\0');
    auto promise=std::make_shared<std::promise<AppDevice>>();
    auto future=promise->get_future();
    auto queued=ui.post([promise,marker] {
        try { promise->set_value(detected_device("com.iisacc.congregation.painter",CONGREGATION_VERSION,marker)); }
        catch (...) { promise->set_exception(std::current_exception()); }
    });
    if (!queued || future.wait_for(std::chrono::seconds(10))!=std::future_status::ready)
        throw std::runtime_error("Cannot obtain the iOS account device");
    auto device=future.get();
    if (device.id==marker) device.id=std::move(fallback);
    return {.product_id="congregation",.device=std::move(device)};
#else
    (void)ui;
    return {.product_id="congregation",.device=detected_device("com.iisacc.congregation.painter",CONGREGATION_VERSION,fallback)};
#endif
}
LicenseService::Authority account_authority()
{
#if defined(__APPLE__) && TARGET_OS_IOS
    return LicenseService::Authority::web;
#else
    return LicenseService::Authority::society;
#endif
}
iisacc::accounts::native::SessionPersistence account_store(bool test)
{
#if defined(__APPLE__) && TARGET_OS_IOS
    if(!test) {
        auto store=std::make_shared<iisacc::accounts::native::SecureStore>(
            "com.iisacc.congregation.painter","web-app-session-v1");
        return {.read=[store]{return store->read();},
                .write=[store](std::string_view bytes){return store->write(bytes);},
                .remove=[store]{return store->remove();}};
    }
#else
    (void)test;
#endif
    return {};
}
std::string account_message(const AsyncLicenseService& license)
{
    if(license.offline_local()) return "Working locally; license verification is unavailable.";
    if(license.code=="waiting_for_browser") return "Finish connecting this iPad in your browser, then return.";
#if defined(__APPLE__) && TARGET_OS_IOS
    if(license.code=="sign_in_required" || license.code=="unauthenticated" ||
       license.code=="saved_session_invalid") return "Sign in with your iisacc account.";
    if(license.code=="checking_license") return "Checking your Congregation license…";
#endif
    if(license.code=="society_unavailable") return "Open Society and sign in to check your license.";
    if(license.code=="society_account_required" || license.code=="sign_in_required") return "Sign in to Society with your iisacc account.";
    if(license.code=="checking_license") return "Checking your license through Society…";
    if(license.code=="license_not_owned") return "Your account does not have access to Congregation.";
    if(license.code=="licensed") return "Congregation license verified.";
    if(license.code=="secure_storage_unavailable") return "Signed in for this run. Secure session storage is unavailable.";
    if(license.code=="sign_in_cancelled") return "Sign-in cancelled.";
    if(license.code=="unauthenticated"||license.code=="saved_session_invalid") return "Your session has expired. Sign in again.";
    if(license.code=="app_request_expired") return "Sign-in expired. Start a new sign-in request.";
    if(license.code=="device_limit_reached") return "This device limit was reached. Manage connected devices in your account.";
    if(!license.code.empty()) return "Verification unavailable. Check your connection and retry.";
#if defined(__APPLE__) && TARGET_OS_IOS
    return "Sign in with your iisacc account to check your license.";
#else
    return "Open Society to check your Congregation license.";
#endif
}
} // namespace
struct State final : std::enable_shared_from_this<State>
{
    ii::runtime::Application& app;
    bool test = false, closed = false, device_evidence = false, placeholder = false, startup_pending = false;
    std::string storage_error;
    // Per-window anchor for range selection; document IDs remain owned by Artwork.
    std::string layer_selection_anchor;
    // A folder selection is window state; its descendants remain the artwork's
    // separately owned visual selection. Empty folders are selectable too.
    std::string selected_group;
    // The window owns one detached style clipboard across its document tabs.
    // Menu rows retain only availability and weak dispatch, never this value.
    std::optional<CopiedLayerStyle> copied_layer_style;
    std::optional<LayerStyleMenuState> published_layer_style_state;
    std::optional<bool> published_combine_shapes_available;
    std::optional<bool> published_merge_shape_available;
    std::optional<bool> published_blank_video_available;
    std::optional<bool> published_video_frames_available, published_video_frame_remove_available;
    std::optional<bool> published_video_frame_restore_available, published_video_restore_all_available;
    std::optional<bool> published_video_import_available;
    std::optional<bool> published_video_replacement_available;
    // A window-local projection; the menu retains no document or track owner.
    std::optional<std::pair<bool, bool>> published_timeline_gap_state;
    std::optional<LayerLinkMenuState> published_layer_link_state;
    std::optional<bool> published_reverse_layers_available;
    std::optional<LayerLayoutMenuState> published_layer_layout_state;
    std::optional<LayerGroupMenuState> published_layer_group_state;
    // The confirmation carries only owned identities and history tokens; it
    // never retains a group or document pointer across the user's decision.
    struct UngroupDiscardTicket final {
        std::filesystem::path recovery;
        std::vector<std::string> groups;
        std::uint64_t revision=0,generation=0;
    };
    std::optional<UngroupDiscardTicket> pending_ungroup_discard;
#if CONGREGATION_LAYER_SLICE_API
    std::optional<LayerSliceMenuState> published_layer_slice_state;
    std::optional<GuideMenuState> published_guide_menu;
#endif
    std::optional<SocietyFiles> mobile_files;
    std::unique_ptr<ii::runtime::Runtime> mobile_storage_worker;
    std::jthread agent_worker;
    std::uint64_t agent_generation = 0;
    bool mobile_storage_pending = false;
    bool license_rejection_deferred = false;
    bool license_offline_notified = false;
    // Presentation-only state; an entitlement denial still gates edits.
    bool license_sheet_dismissed = false;
#if CONGREGATION_DESKTOP_DOCUMENTS
    // Window-owned recovery state. Workers receive copied inputs and post only
    // value results; a generation retires callbacks after retry or closure.
    SocietyRecoveryPhase society_recovery = SocietyRecoveryPhase::idle;
    std::uint64_t society_recovery_generation = 0;
    std::string society_device;
    bool society_onboarding = false;
    bool society_local_repair_pending = false;
    std::chrono::steady_clock::time_point society_local_repair_after{};
    std::shared_ptr<std::atomic_bool> society_recovery_closed = std::make_shared<std::atomic_bool>(false);
    ii::runtime::TaskToken society_device_timeout;
    ii::runtime::TaskToken society_health_timer;
    ii::runtime::TaskToken society_health_deadline;
    ii::runtime::TaskToken society_stage_timeout;
#endif
    // A manual check is reflected in the account sheet even when the result
    // repeats the original denial. This state does not authorize any action.
    bool license_check_requested = false;
    bool license_check_started = false;
    bool first_presentation_pending = false;
    unsigned startup_attempts = 0;
    int pressure_handle = -1;
    ii::gui::Renderer renderer = ii::gui::Renderer::automatic;
    std::filesystem::path directory, initial_file, reference_image;
    ApplicationEngine engine;
    Preferences preferences;
    // The window owns an initial document and an inert fallback separately.
    // A workspace may later take ownership of the initial document without
    // invalidating the view's borrow; all access stays on the owner thread.
    std::unique_ptr<Artwork> bootstrap_artwork, empty_artwork;
    Artwork* active_artwork = nullptr;
#if CONGREGATION_DESKTOP_DOCUMENTS
    // Session and persistence are owned per window; neither depends on a
    // process-global active document or a retained UI callback.
    DocumentWorkspaceState document_workspace;
    DocumentCloseGuard document_close_guard;
    struct DuplicateTicket final { std::string source_id; std::uint64_t revision = 0; };
    std::optional<DuplicateTicket> pending_duplicate;
    std::optional<RecentStoreSnapshot> recent_store;
    // Page navigation belongs to this window and is clamped as documents close.
    std::size_t document_menu_page = 0, recent_menu_page = 0, pixel_ratio_menu_page = 0, measurement_scale_page = 0;
    std::size_t measurement_data_point_page = 0;
    // The owner injects its settings path and serializes every catalog edit.
    // Pending choices carry only a generation, never a mutable preset pointer.
    PixelRatioSessionState pixel_ratios;
    MeasurementScaleSession measurement_scales;
    MeasurementDataPointSession measurement_data_points;
    std::optional<std::string> pending_measurement_scale_selection;
    // The catalog and selected brush are window-owned; choices only carry
    // detached metadata and callbacks to the owner thread.
    BrushPresetSessionState brush_presets;
    std::shared_ptr<ui::SavedBrushList> saved_brush_model = std::make_shared<ui::SavedBrushList>();
    ii::core::ObservableSubscription brush_choice_subscription, brush_label_subscription;
    bool setting_sampled_preset_label = false;
    std::optional<BrushPreset> active_sampled_brush;
    std::string active_sampled_brush_id;
    struct BrushDefinitionTicket final {
        std::string document_id;
        std::uint64_t revision = 0, history_generation = 0, catalog_generation = 0;
        int frame = 0;
        PixelSelectionIdentity selection;
    };
    std::optional<BrushDefinitionTicket> pending_brush_definition;
    std::optional<bool> published_brush_available;
    // The window owns the catalog and mediates row requests. Views retain
    // detached identities and revisions, never pointers to catalog entries.
    PatternPresetSessionState pattern_presets;
    std::shared_ptr<ui::SavedPatternList> saved_pattern_model = std::make_shared<ui::SavedPatternList>();
    ii::core::ObservableSubscription pattern_select_subscription, pattern_apply_subscription;
    std::string active_pattern_id;
    struct PatternDefinitionTicket final {
        std::string document_id, selected_layer;
        std::uint64_t revision = 0, history_generation = 0, catalog_generation = 0;
        int frame = 0;
        PixelSelectionIdentity selection;
        CanvasRegion active_canvas;
    };
    std::optional<PatternDefinitionTicket> pending_pattern_definition;
    std::optional<bool> published_pattern_available;
    // The shape catalog is window-owned; views carry only stable identities
    // and generation tokens, never mutable geometry or document references.
    CustomShapePresetSessionState shape_presets;
    // The detached migration owns only granted paths; the window serializes
    // catalog mutations until its completion is delivered on the UI thread.
    bool preset_migration_pending = false;
    std::shared_ptr<ui::SavedShapeList> saved_shape_model = std::make_shared<ui::SavedShapeList>();
    ii::core::ObservableSubscription shape_select_subscription, shape_apply_subscription;
    std::string active_shape_id;
    struct ShapeDefinitionTicket final {
        std::string document_id, selected_layer;
        std::uint64_t revision = 0, history_generation = 0, catalog_generation = 0;
        int frame = 0;
    };
    std::optional<ShapeDefinitionTicket> pending_shape_definition;
    std::optional<bool> published_shape_available;
    std::optional<bool> published_rasterize_shape_available, published_rasterize_video_available;
    std::optional<bool> published_rasterize_vector_mask_available;
    std::optional<std::array<bool,4>> published_rasterize_content_available;
    std::optional<bool> published_rasterize_type_available;
    std::optional<bool> published_work_path_mask_available;
    std::optional<std::uint64_t> pending_pixel_ratio_custom, pending_pixel_ratio_reset;
    std::optional<std::string> pending_pixel_ratio_selection;
    std::optional<WorkspaceHistoryPurgeTicket> pending_workspace_history_purge;
    // The confirmation holds detached identities only. The owner serializes
    // document, cache and decision changes on the same window thread.
    std::optional<PurgeAllTicket> pending_purge_all;
    std::vector<WorkspaceDocument> detached_documents;
    std::uint64_t next_document_id = 0, pending_document_effect = 0;
    std::filesystem::path scanned_photo_resource_directory;
    std::optional<bool> published_scanned_photo_available;
    // ICC resources are detached once per window; no monitor or printer is
    // discovered implicitly, and all menu state remains window-local.
    std::optional<ProofPreviewResources> proof_resources;
    std::optional<bool> published_proof_available;
    std::optional<bool> published_proof_rgb_available,published_monitor_profile_available;
    std::optional<iiColorManager::ProfileData> monitor_profile;
    std::optional<ColorModeResources> color_mode_resources;
    std::optional<ColorModeMenuState> published_color_mode_menu;
    bool color_mode_pending=false;
    struct ColorModeTicket final {
        std::filesystem::path recovery;
        std::uint64_t revision=0,generation=0;
        iiSharedCanvas::DocumentColorModel model;
        iiSharedCanvas::DocumentSampleDepth depth;
    };
    std::optional<ColorModeTicket> pending_color_mode_confirmation;
    // The latest requested frame is coalesced while a detached worker is
    // active. Cancellation never grants the worker access to live windows.
    std::optional<SequenceRenderPolicy> sequence_render_policy;
    // The resource owns the default caption duration and placeholder text.
    std::optional<SequenceCaptionPolicy> sequence_caption_policy;
    // Each 3D job owns detached bytes and runs without a live document or UI.
    // The window only publishes after checking this session's captured ticket.
    std::optional<Scene3DPolicy> scene_3d_policy;
    std::vector<Scene3DMeshPreset> scene_3d_mesh_presets;
    std::optional<ShapeMergeLimits> shape_merge_policy;
    std::optional<ScriptLimits> script_policy;
    bool script_pending=false;
    bool note_import_pending=false;
    bool shape_merge_pending=false;
    bool scene_3d_pending=false;
    Scene3DTextureChannel scene_3d_texture_channel=Scene3DTextureChannel::diffuse;
    bool scene_3d_live_texture_paint=true,scene_3d_preview_pending=false,scene_3d_preview_dirty=false;
    bool video_replacement_pending=false;
    struct Scene3DMenuState final {
        bool can_import=false,selected_scene=false,can_merge=false,can_postcard=false,can_work_path=false,can_paintable=false;
        std::size_t selected_objects=0;
        Scene3DTextureChannel texture_channel=Scene3DTextureChannel::diffuse;
        bool live_texture_paint=true;
        bool extrusion_layer=false,extrusion_path=false,extrusion_selection=false;
        bool can_tiled_stack=false;
        bool operator==(const Scene3DMenuState&) const = default;
    };
    std::optional<Scene3DMenuState> published_scene_3d_menu;
    struct Scene3DInspectionKey final {
        std::filesystem::path recovery;
        std::string layer,asset;
        std::uint64_t revision=0;
        bool operator==(const Scene3DInspectionKey&) const = default;
    };
    struct Scene3DObjectRow final {ii::scene3d::Id id=0,parent=0;std::string label;};
    std::optional<Scene3DInspectionKey> scene_3d_inspected;
    // Object selection belongs to a layer/asset identity, not to a particular
    // document revision. Keep it while an asynchronous scene edit is pending
    // and revalidate its IDs against the next published inspection.
    std::optional<Scene3DInspectionKey> scene_3d_selection_owner;
    std::vector<Scene3DObjectRow> scene_3d_objects;
    std::set<ii::scene3d::Id> scene_3d_selection;
    bool scene_3d_inspection_pending=false;
    std::string scene_3d_inspection_error;
    SequenceRenderCache sequence_cache;
    std::shared_ptr<iiFileProvider::native::TemporaryDirectory> sequence_cache_directory;
    std::shared_ptr<std::atomic_bool> sequence_batch_cancel;
    std::shared_ptr<std::atomic_bool> sequence_audio_cancel;
    std::optional<std::uint64_t> sequence_audio_revision;
    bool sequence_batch_pending=false;
    std::uint64_t sequence_batch_generation=0;
    std::shared_ptr<std::atomic_bool> sequence_render_cancel;
    std::shared_ptr<std::atomic_bool> sequence_owner_closed=std::make_shared<std::atomic_bool>(false);
    std::optional<int> sequence_queued_frame;
    std::optional<int> sequence_running_frame;
    std::optional<std::uint64_t> sequence_running_revision;
    std::optional<std::pair<std::uint64_t,int>> sequence_displayed_frame;
    std::optional<SequenceMenuState> published_sequence_menu;
    std::uint64_t sequence_render_generation=0,sequence_identity_counter=0;
    bool sequence_render_pending=false;
    std::filesystem::path sequence_bound_recovery;
    std::optional<TimelinePosition> pre_sequence_position;
    // A gesture owns only stable identities and a revision token. The view
    // cannot retain a project reference or publish stale drag results.
    struct SequenceMoveGesture final {
        std::filesystem::path recovery;
        std::string sequence_id;
        std::vector<std::string> clip_ids;
        std::uint64_t revision=0,playhead_frame=0;
        std::size_t maximum_items=0;
    };
    std::optional<SequenceMoveGesture> sequence_move_gesture;
    struct SaveReplacement final {
        std::string id, digest;
        std::filesystem::path destination, society_root;
        std::uint64_t revision = 0, token = 0;
    };
    std::optional<SaveReplacement> pending_save_replacement;
    // The pending Equalize choice carries identities, not authority or a
    // mutable document pointer; the owner revalidates before publication.
    std::optional<ObjectMaskTicket> pending_equalize;
#endif
#if CONGREGATION_DESKTOP_PRINT
    // The window owns at most one detached print job. Cancellation data is
    // shared with the worker; the worker never borrows a live document or UI.
    std::filesystem::path print_resource_directory;
    std::shared_ptr<std::atomic_bool> print_stop;
    std::jthread print_worker;
    bool print_pending = false;
#endif
#if CONGREGATION_DESKTOP_SEMANTIC
    // At most one worker uses a detached snapshot per window. Its cancellation
    // flag outlives the window, while its callback retains only a weak owner.
    std::filesystem::path semantic_resource_directory;
    std::shared_ptr<ui::GenerationPanelState> generation_panel = std::make_shared<ui::GenerationPanelState>();
    std::optional<GenerationModel> generation_model;
    std::shared_ptr<std::atomic_bool> generation_stop;
    std::uint64_t generation_sequence = 0;
    // The catalog is an owner-thread snapshot, independent of inference jobs.
    // Its revision invalidates callbacks retained by an earlier popup.
    std::vector<GenerationModel> generation_catalog;
    std::filesystem::path generation_catalog_root;
    std::uint64_t generation_catalog_revision = 0;
    std::size_t generation_catalog_page = 0, generation_catalog_pages = 0, generation_catalog_uninspectable = 0;
    bool generation_catalog_loading = false;
    std::shared_ptr<std::atomic_bool> semantic_stop;
    std::shared_ptr<std::stop_source> object_mask_stop;
    std::optional<bool> published_object_mask_available;
    // A number-entry sheet borrows no live document; the ticket records the
    // original selection, frame and layer until confirmation or cancellation.
    std::optional<ObjectMaskTicket> pending_defringe_ticket;
    std::optional<bool> published_defringe_available;
    bool semantic_pending = false;
#endif
    CanvasView canvas;
    std::unique_ptr<CanvasToolBindings> canvas_tool_bindings;
    ToolShortcuts tool_shortcuts;
    // A window-owned sequence supplies a distinct deterministic seed to each
    // cloud command without accessing process-global random state.
    std::uint32_t cloud_seed_sequence = 0;
    ii::command::Registry command_registry;
    // One owner-thread snapshot supplies native menus, LVUI and Wayland keys.
    std::vector<ii::gui::AppMenuItem> global_menu_items;
    // This app session owns only its retained raster copy, never the OS
    // clipboard. The owner serializes copy, paste, replacement and purge.
    ClipboardImageCache clipboard_image;
    std::optional<HistoryPurgeTicket> pending_history_purge;
    // Pending input is tied to a document and selection generation, not to a
    // retained selection pointer or authority to mutate an old document.
    std::optional<HistoryPurgeTicket> pending_selection_feather;
    std::optional<bool> published_feather_available;
    // This request records only identity and generation; it does not retain a
    // mutable selection or authority over a document that is later replaced.
    std::optional<HistoryPurgeTicket> pending_selection_resize;
    std::optional<SelectionResize> selection_resize_operation;
    std::optional<SelectionRefinement> selection_refinement_operation;
    // A sheet may outlive its originating document or selection.
    std::optional<HistoryPurgeTicket> pending_arbitrary_rotation;
    std::shared_ptr<ii::gui::Host> host, preferences_host, setup_host;
    ChildWindowGeneration preferences_generation, setup_generation;
    std::shared_ptr<CanvasSetupView> setup_view;
    CanvasSetupModel* setup = nullptr;
    bool setup_add_canvas = false;
    std::filesystem::path setup_target_document;
    std::shared_ptr<const ii::gui::RasterImage> avatar;
    std::shared_ptr<MainView> view = std::make_shared<MainView>();
    std::shared_ptr<PreferencesView> preferences_view;
    std::shared_ptr<ui::PresentationList> layer_source = std::make_shared<ui::PresentationList>(),
                                          member_source = std::make_shared<ui::PresentationList>();
    std::shared_ptr<ui::EditorColor> color = std::make_shared<ui::EditorColor>();
    ii::core::ObservableSubscription first_presentation_subscription;
    ii::core::ObservableSubscription paint_presentation_subscription;
    ii::core::ObservableSubscription ruler_visibility_subscription;
    ii::core::ObservableSubscription grid_visibility_subscription;
    ii::core::ObservableSubscription snap_settings_subscription;
    ii::core::ObservableSubscription extras_visibility_subscription;
    ii::core::ObservableSubscription selection_edges_visibility_subscription;
    ii::core::ObservableSubscription layer_edges_visibility_subscription, pixel_grid_visibility_subscription;
#if CONGREGATION_LAYER_SLICE_API
    ii::core::ObservableSubscription target_path_visibility_subscription;
    ii::core::ObservableSubscription document_notes_visibility_subscription;
    ii::core::ObservableSubscription artboard_names_visibility_subscription, smart_guides_visibility_subscription, count_visibility_subscription;
    ii::core::ObservableSubscription slices_visibility_subscription, slices_lock_subscription;
    ii::core::ObservableSubscription guides_visibility_subscription, guides_lock_subscription;
    ii::core::ObservableSubscription canvas_guides_visibility_subscription, artboard_guides_visibility_subscription;
#endif
    ii::core::ObservableSubscription view_flip_subscription;
    ii::core::ObservableSubscription pattern_preview_subscription;
    ii::core::ObservableSubscription pixel_aspect_correction_subscription;
    ii::core::ObservableSubscription layer_isolation_subscription;
    ui::EditorBackend* main = nullptr;
    ui::EditorBackend* secondary = nullptr;
    ui::ErrorNotificationQueue error_notifications;
    AsyncLicenseService license;
    std::unique_ptr<SocietyUpdateFeed> update_feed;
    iisacc::updates::native::UpdateManager updater;
    ii::network::Http image_http;
    std::string selected_member;
    NearbyDiscovery discovery;
    CanvasSession session;
    std::unique_ptr<CanvasCollaboration> collaboration;
    ii::runtime::TaskToken deadline, airbrush_timer, startup_retry, first_presentation_fallback;
    std::uint64_t airbrush_timer_generation = 0;
    std::shared_ptr<ToolSettings> tool_settings = std::make_shared<ToolSettings>();
    std::shared_ptr<TimelineModel> timeline_model = std::make_shared<TimelineModel>();
    // One app-owned selection context is shared by all inspector view models.
    std::shared_ptr<SelectedContentContext> selected_content = std::make_shared<SelectedContentContext>();
    std::uint64_t selection_document_generation = 1;
    ii::core::ObservableSubscription timeline_subscription;
    ii::core::ObservableSubscription timeline_snap_subscription;
    std::function<void()> after_setup, after_preferences;
    std::size_t self_test_preference_round = 0;
    State(ii::runtime::Application& application, bool self_test, std::filesystem::path data)
        : app(application), test(self_test), directory(std::move(data)), engine(app.event_loop()),
          preferences(test ? directory / "preferences.ini" : std::filesystem::path{},
                      directory / "recovery"),
          bootstrap_artwork(std::make_unique<Artwork>(directory / "recovery")),
          empty_artwork(std::make_unique<Artwork>(directory / "recovery")),
          active_artwork(bootstrap_artwork.get()),
#if CONGREGATION_DESKTOP_DOCUMENTS
          document_workspace(directory / "recovery"),
          pixel_ratios{std::filesystem::absolute(directory / "pixel-ratios.json"), default_pixel_ratio_catalog()},
          measurement_scales{std::filesystem::absolute(directory / "measurement-scales.json")},
          measurement_data_points{std::filesystem::absolute(directory / "measurement-data-points.json")},
          brush_presets{std::filesystem::absolute(directory / "brush-presets.json")},
          pattern_presets{std::filesystem::absolute(directory / "pattern-presets.json")},
          shape_presets{std::filesystem::absolute(directory / "shape-presets.json")},
#endif
          canvas(*active_artwork),
          license(app.event_loop(), !test, account_authority(),
                  [path=directory,self_test,ui=app.event_loop().sender()] { return account_options(path,self_test,ui); },
                  account_store(test)),
          updater(app.event_loop(), "congregation", CONGREGATION_VERSION),
          image_http(app.event_loop()),
          discovery(app.event_loop(), {}), session(app.event_loop(), discovery.id)
    {
        check(empty_artwork->create_startup_placeholder(), empty_artwork->error());
        check(register_rulers_command(command_registry), "Cannot register the Rulers command");
        good(color->set_color({.36, .18, 1, 1}));
        if (test) {
            check(current_artwork().create(128, 96), current_artwork().error());
        } else {
            // The actual screen is known only after the native window opens.
            // This private inert document cannot receive user edits.
            placeholder = startup_pending = true;
            storage_error = "Waiting for the window display";
            check(current_artwork().create_startup_placeholder(), current_artwork().error());
        }
        const auto program = std::filesystem::absolute(native_path(app.arguments().front()));
#if defined(__APPLE__) && TARGET_OS_IOS
        view->set_assets(program.parent_path() / "figma");
#elif defined(__APPLE__)
        view->set_assets(program.parent_path().parent_path() / "Resources" / "figma");
#else
        view->set_assets(program.parent_path() / "resources");
#endif
#if CONGREGATION_DESKTOP_PRINT
#if defined(__APPLE__)
        print_resource_directory=program.parent_path().parent_path()/"Resources";
#else
        print_resource_directory=program.parent_path()/"resources";
#endif
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
#if defined(__APPLE__)
        scanned_photo_resource_directory=program.parent_path().parent_path()/"Resources";
#else
        scanned_photo_resource_directory=program.parent_path()/"resources";
#endif
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (auto resources=load_proof_preview_resources(scanned_photo_resource_directory))
            proof_resources=std::move(*resources);
        if (proof_resources) try {
            const auto bytes=iiFileProvider::native::File::read(scanned_photo_resource_directory/"color-mode-policy.json",64U*1024U);
            if (auto resources=make_color_mode_resources(bytes,*proof_resources)) color_mode_resources=std::move(*resources);
        } catch (const std::exception&) {}
        try {
            const auto policy_bytes=iiFileProvider::native::File::read(
                scanned_photo_resource_directory/"sequence-render-policy.json",64U*1024U);
            if (auto policy=parse_sequence_render_policy(policy_bytes)) sequence_render_policy=std::move(*policy);
        } catch (const std::exception&) {}
        try {
            const auto policy_bytes=iiFileProvider::native::File::read(
                scanned_photo_resource_directory/"sequence-caption-policy.json",64U*1024U);
            if (auto policy=parse_sequence_caption_policy(policy_bytes)) sequence_caption_policy=std::move(*policy);
        } catch (const std::exception&) {}
        try {
            const auto policy_bytes=iiFileProvider::native::File::read(
                scanned_photo_resource_directory/"scene-3d-policy.json",64U*1024U);
            if (auto policy=parse_scene_3d_policy(policy_bytes)) scene_3d_policy=std::move(*policy);
        } catch (const std::exception&) {}
        try {
            const auto bytes=iiFileProvider::native::File::read(
                scanned_photo_resource_directory/"scene-3d-mesh-presets.json",64U*1024U);
            if (auto catalog=parse_scene_3d_mesh_presets(bytes)) scene_3d_mesh_presets=std::move(*catalog);
        } catch (const std::exception&) {}
        try {
            const auto policy_bytes=iiFileProvider::native::File::read(
                scanned_photo_resource_directory/"shape-merge-policy.json",64U*1024U);
            if (auto policy=parse_shape_merge_policy(policy_bytes)) shape_merge_policy=*policy;
        } catch (const std::exception&) {}
        try {
            const auto policy_bytes=iiFileProvider::native::File::read(
                scanned_photo_resource_directory/"script-policy.json",64U*1024U);
            if (auto policy=parse_script_limits(policy_bytes)) script_policy=*policy;
        } catch (const std::exception&) {}
#endif
#if CONGREGATION_DESKTOP_SEMANTIC
#if defined(__APPLE__)
        semantic_resource_directory=program.parent_path().parent_path()/"Resources"/"models"/"semantic-selection";
#else
        semantic_resource_directory=program.parent_path()/"resources"/"models"/"semantic-selection";
#endif
#endif
    }
    ~State() {
#if CONGREGATION_DESKTOP_DOCUMENTS
        society_recovery_closed->store(true,std::memory_order_release);
        (void)society_device_timeout.cancel();
        (void)society_health_timer.cancel();
        (void)society_health_deadline.cancel();
        (void)society_stage_timeout.cancel();
        sequence_owner_closed->store(true,std::memory_order_relaxed);
        if (sequence_render_cancel) sequence_render_cancel->store(true,std::memory_order_relaxed);
        if (sequence_batch_cancel) sequence_batch_cancel->store(true,std::memory_order_relaxed);
        if (sequence_audio_cancel) sequence_audio_cancel->store(true,std::memory_order_relaxed);
#endif
#if CONGREGATION_DESKTOP_PRINT
        if (print_stop) print_stop->store(true,std::memory_order_relaxed);
#endif
#if CONGREGATION_DESKTOP_SEMANTIC
        if (semantic_stop) semantic_stop->store(true,std::memory_order_relaxed);
        if (generation_stop) generation_stop->store(true,std::memory_order_relaxed);
        if (object_mask_stop) object_mask_stop->request_stop();
#endif
        (void)airbrush_timer.cancel(); (void)startup_retry.cancel(); (void)first_presentation_fallback.cancel();
    }
    // Borrow only the active document; the window owns its lifetime.
    Artwork& current_artwork() noexcept { return *active_artwork; }
    const Artwork& current_artwork() const noexcept { return *active_artwork; }
#if CONGREGATION_DESKTOP_DOCUMENTS
    // Clipboard I/O occurs only for an explicit copy or paste command. The
    // host supplies its native endpoint; no document reference is exported.
    std::expected<void,std::string> write_style_clipboard(const CopiedLayerStyle& style) {
        if (test) return {};
        if (!host) return std::unexpected("The desktop clipboard is unavailable");
        auto bytes=encode_layer_style(style);if (!bytes) return std::unexpected(bytes.error());
        auto endpoint=host->clipboard_endpoint();if (!endpoint) return std::unexpected(endpoint.error().message);
        auto payload=ii::gui::MultiFormatClipboardPayload{}.execute({},
            {{std::string(layer_style_clipboard_mime()),std::move(*bytes)}});
        if (!payload) return std::unexpected(payload.error().message);
        auto written=ii::gui::write_multiformat_pasteboard(*endpoint,*payload);
        if (!written) return std::unexpected(written.error().message);
        return {};
    }
    std::expected<std::optional<CopiedLayerStyle>,std::string> read_style_clipboard() {
        if (test) return copied_layer_style;
        if (!host) return std::unexpected("The desktop clipboard is unavailable");
        auto endpoint=host->clipboard_endpoint();if (!endpoint) return std::unexpected(endpoint.error().message);
        auto contents=ii::gui::read_multiformat_pasteboard(*endpoint,{std::string(layer_style_clipboard_mime())});
        if (!contents) return std::unexpected(contents.error().message);
        const auto item=std::ranges::find(contents->formats,layer_style_clipboard_mime(),&ii::gui::ClipboardRepresentation::mime);
        if (item==contents->formats.end()) return std::optional<CopiedLayerStyle>{};
        auto value=decode_layer_style(item->bytes);if (!value) return std::unexpected(value.error());
        return std::optional<CopiedLayerStyle>{std::move(*value)};
    }
#endif
    // Commands edit the frame displayed by the canvas, including when the
    // playhead is positioned exactly at the end of the document duration.
    [[nodiscard]] FrameIndex editing_frame() const noexcept {
        return displayed_document_frame(timeline_model->frame(), current_artwork().document().timeline.frameCount);
    }
#if CONGREGATION_DESKTOP_DOCUMENTS
    // Capture the displayed frame and immutable selection identities on the
    // window thread. This works independently of optional vision support.
    std::optional<ObjectMaskTicket> equalize_ticket() {
        if (!timeline_model || document_workspace.active_index >= document_workspace.documents.size())
            return std::nullopt;
        const auto& owner=document_workspace.documents[document_workspace.active_index];
        if (!owner.artwork || owner.artwork.get()!=active_artwork) return std::nullopt;
        const auto frame=editing_frame();
        if (frame>static_cast<FrameIndex>(std::numeric_limits<int>::max())) return std::nullopt;
        const bool group_mask=current_artwork().group_mask_selected();
        const auto node=current_artwork().active_layer_node();
        return ObjectMaskTicket{{owner.id,current_artwork().revision(),current_artwork().history_generation(),
            static_cast<int>(frame),{current_artwork().selection_mask_handle(),current_artwork().tiled_selection_handle()},
            current_artwork().active_canvas_region()},group_mask ? node : current_artwork().selected(),
            node,current_artwork().layer_mask_selected(),group_mask};
    }
    // Snapshot only the app-owned image identity; no OS clipboard is read.
    std::optional<ClipboardImageFingerprint> purge_all_clipboard_identity() const {
        if (!clipboard_image.image) return std::nullopt;
        return clipboard_image.image->fingerprint;
    }
    // All decisions have to settle before the owner grants destructive
    // history access. The pending Purge All ticket itself is not a conflict.
    bool purge_all_decision_pending() const noexcept {
        return document_close_guard.pending || pending_document_effect || pending_save_replacement || pending_duplicate ||
            pending_brush_definition || pending_pattern_definition || pending_shape_definition || pending_pixel_ratio_custom ||
            pending_pixel_ratio_reset || pending_workspace_history_purge || pending_history_purge ||
            pending_selection_feather || pending_selection_resize || pending_arbitrary_rotation;
    }
    // A video cache can be released only while its canvas and every document
    // are idle. Workspace ownership and active view must agree before access.
    bool purge_all_interaction_active() {
        auto* owner = active_workspace_artwork(document_workspace);
        return canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || canvas.quick_mask_active() ||
            (!document_workspace.documents.empty() && (!owner || owner != active_artwork)) ||
            (owner && owner->stroke_active());
    }
#endif
    // Retention is optional: failure or a budget rejection preserves the
    // successful OS copy and merely leaves the internal cache empty.
    void remember_clipboard_image(::RasterLayer pixels, const ii::gui::ClipboardContent& content,
                                  std::optional<ClipboardImageOffset> origin = std::nullopt) noexcept
    {
        try {
            // Avoid hashing a large exported image when its owned pixels
            // cannot fit the caller's existing editing-memory budget.
            if (pixels.pixels.capacity() > current_artwork().history_budget() / sizeof(std::uint32_t)) {
                (void)purge_clipboard_image(clipboard_image);
                return;
            }
            auto fingerprint = clipboard_image_fingerprint(content);
            clipboard_image.image = fingerprint
                ? prepare_clipboard_image(std::move(pixels), std::move(*fingerprint), current_artwork().history_budget(), origin)
                : std::nullopt;
        } catch (...) {
            (void)purge_clipboard_image(clipboard_image);
        }
    }
    // The returned data is borrowed only until the next cache mutation. A
    // different native representation invalidates the stale internal copy.
    const ::RasterLayer* cached_clipboard_image(const ii::gui::ClipboardContent& content) noexcept
    {
        if (!clipboard_image.image) return nullptr;
        const auto& previous = clipboard_image.image->fingerprint;
        if (content.image.empty() || content.image_mime != previous.media_type || content.image.size() != previous.byte_count) {
            (void)purge_clipboard_image(clipboard_image);
            return nullptr;
        }
        try { return resolve_cached_clipboard_image(clipboard_image, clipboard_image_fingerprint(content)); }
        catch (...) { (void)purge_clipboard_image(clipboard_image); return nullptr; }
    }
#if CONGREGATION_DESKTOP_SEMANTIC
    // Values in a ticket are observed only on the serialized window thread.
    // They retain immutable selection identities, never a mutable document.
    std::optional<SemanticSelectionTicket> semantic_selection_ticket() {
        if (!timeline_model || document_workspace.active_index >= document_workspace.documents.size()) return std::nullopt;
        const auto frame = timeline_model->frame();
        if (frame < 0) return std::nullopt;
        const auto& owner = document_workspace.documents[document_workspace.active_index];
        if (!owner.artwork || owner.artwork.get() != active_artwork) return std::nullopt;
        return SemanticSelectionTicket{owner.id, current_artwork().revision(), current_artwork().history_generation(),
            frame, {current_artwork().selection_mask_handle(), current_artwork().tiled_selection_handle()},
            current_artwork().active_canvas_region()};
    }
    // Conflicting interactions and document decisions must finish before a
    // selection may be replaced. The same check is repeated at publication.
    bool semantic_selection_interacting() {
        return placeholder || pending_document_effect || pending_save_replacement || document_close_guard.pending ||
            canvas.interaction_active() || canvas.crop_active() ||
            canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active();
    }
    // Eligibility is recomputed on the window thread whenever layer, frame,
    // document or interaction state changes. It does not open model files.
    bool object_mask_available() {
        if (semantic_pending || !selected_group.empty() || semantic_selection_interacting() ||
            current_artwork().layer_mask_selected() || !semantic_selection_ticket()) return false;
        const auto selected=current_artwork().selected_layers();
        if (selected.size()!=1 || selected.front()!=current_artwork().selected()) return false;
        const auto& document=current_artwork().document();
        const auto* layer=findLayer(document,selected.front());
        if (!layer || !layerProperties(*layer).visible || layerRole(*layer)!=LayerRole::Artwork ||
            hasLayerLock(document.relations.locks.effective(document,selected.front()),LayerLock::Structure)) return false;
        auto parent=document.relations.groups.groupOf(selected.front());
        for (std::size_t depth=0;!parent.empty();++depth) {
            const auto* group=document.relations.groups.find(parent);
            if (!group || !group->visible || depth>=document.relations.groups.groups().size()) return false;
            parent=group->parentId;
        }
        return true;
    }
    // Defringe additionally requires a dense editable bitmap and pixel-write
    // authority. This is a read-only owner-thread projection for both menus.
    bool defringe_available() {
        if (!object_mask_available()) return false;
        const auto& document=current_artwork().document();
        const auto* layer=findLayer(document,current_artwork().selected());
        if (!layer || (!std::holds_alternative<StaticBitmapLayer>(*layer) &&
                       !std::holds_alternative<DynamicBitmapLayer>(*layer)) ||
            hasLayerLock(document.relations.locks.effective(document,current_artwork().selected()),LayerLock::Pixels)) return false;
        const auto ticket=semantic_selection_ticket();
        const auto* asset=ticket ? resolveAssetAt(document,*layer,static_cast<FrameIndex>(ticket->frame)) : nullptr;
        return asset && std::holds_alternative<RasterAsset>(*asset);
    }
    // Publish one owner-thread value to the native and LVUI menu snapshots.
    // Retained callbacks are harmless after close because they use a weak owner
    // and start_semantic_selection repeats all authority and state checks.
    void publish_semantic_menu() {
        if (!main || global_menu_items.empty()) return;
        const auto weak = weak_from_this();
        const bool available = !semantic_pending && !placeholder && !pending_document_effect &&
            !pending_save_replacement && bool(semantic_selection_ticket());
        configure_semantic_selection_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, available);
        const bool object_available=available && object_mask_available();
        configure_object_mask_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },object_available);
        published_object_mask_available=object_available;
        const bool defringe=defringe_available();
        configure_defringe_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },defringe);
        published_defringe_available=defringe;
        main->global_menu.replace(global_menu_items);
        if (host) install_menu();
    }
    // Disabled rows make asynchronous states visible without granting a model
    // selection. No error row acts like a model, even if a popup was retained.
    void generation_catalog_message(std::string text) {
        generation_panel->model_choices.set({std::make_shared<ui::GenerationChoiceRow>(
            ui::GenerationChoiceRow{"message", std::move(text), false})});
    }

    // Build a bounded menu page for the current mode on the owner thread.
    void publish_generation_catalog() {
        auto page = ui::generation_model_menu(generation_catalog, generation_panel->video.get(),
            generation_catalog_page, generation_catalog_revision, generation_catalog_uninspectable);
        generation_catalog_page = page.page;
        generation_catalog_pages = page.pages;
        generation_panel->model_choices.set(std::move(page.rows));
    }

    // Metadata enumeration runs only on a detached worker. The popup opens
    // immediately with a loading row; a weak owner and storage/revision checks
    // prevent a late result from publishing into a different window or root.
    void refresh_generation_models() {
        if (!host || generation_panel->busy.get() || generation_catalog_loading) return;
        ++generation_catalog_revision;
        generation_catalog.clear();
        generation_catalog_root.clear();
        generation_catalog_page = generation_catalog_pages = generation_catalog_uninspectable = 0;
        const auto files = society_files();
        if (!files || !files->available()) {
            const auto error = files ? std::string("Society storage is unavailable") : files.error();
            generation_catalog_message(error);
            generation_panel->status.set(error);
            return;
        }
        const auto root = (files->root().parent_path() / "Models").lexically_normal();
        const auto revision = generation_catalog_revision;
        const auto weak = weak_from_this();
        const auto executor = host->executor();
        generation_catalog_loading = true;
        generation_catalog_message("Loading Society models…");
        try {
            std::thread([weak, executor, root, revision]() mutable {
                auto rejected = std::make_shared<std::size_t>(0);
                auto outcome = std::make_shared<std::expected<std::vector<GenerationModel>, std::string>>(
                    discover_generation_models(root, [rejected](const auto& path)
                        -> std::expected<GenerationModelTraits, std::string> {
                        auto traits = inspect_local_diffusion_model(path);
                        if (!traits) { ++*rejected; return GenerationModelTraits{}; }
                        return traits;
                    }));
                try {
                    while (!weak.expired()) {
                        auto submitted = executor.post([weak, root, revision, outcome, rejected] {
                            auto owner = weak.lock();
                            if (!owner || owner->closed || owner->generation_catalog_revision != revision) return;
                            owner->generation_catalog_loading = false;
                            const auto files_now = owner->society_files();
                            if (!files_now || !files_now->available() ||
                                (files_now->root().parent_path() / "Models").lexically_normal() != root) {
                                owner->generation_catalog_message("Society storage changed; open the menu again");
                                if (!owner->generation_panel->busy.get()) owner->generation_panel->status.set("Society storage changed");
                                return;
                            }
                            if (!*outcome) {
                                owner->generation_catalog_message(outcome->error());
                                if (!owner->generation_panel->busy.get()) owner->generation_panel->status.set(outcome->error());
                                return;
                            }
                            owner->generation_catalog_root = root;
                            owner->generation_catalog = std::move(**outcome);
                            owner->generation_catalog_uninspectable = *rejected;
                            owner->publish_generation_catalog();
                        });
                        if (submitted || (submitted.error != ii::runtime::SubmitError::full &&
                                          submitted.error != ii::runtime::SubmitError::overloaded)) return;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
            }).detach();
        } catch (const std::exception&) {
            generation_catalog_loading = false;
            generation_catalog_message("Could not load Society models");
            generation_panel->status.set("Could not load Society models");
        }
    }

    // Page commands do not choose a model. A model identity is usable only
    // for its current catalog revision, compatible mode and original Society
    // root; recorded members are revalidated again when a job starts.
    bool select_generation_model(const std::string& key) {
        if (generation_panel->busy.get() || generation_catalog_loading) return false;
        if (key == "page:previous" && generation_catalog_page > 0) {
            --generation_catalog_page; publish_generation_catalog(); return true;
        }
        if (key == "page:next" && generation_catalog_page + 1 < generation_catalog_pages) {
            ++generation_catalog_page; publish_generation_catalog(); return true;
        }
        const auto index = ui::generation_model_menu_index(key, generation_catalog_revision, generation_catalog.size());
        if (!index) return false;
        const auto& model = generation_catalog[*index];
        const auto files = society_files();
        if (!files || !files->available() ||
            (files->root().parent_path() / "Models").lexically_normal() != generation_catalog_root ||
            (generation_panel->video.get() ? !model.video : !model.image) ||
            !resolve_generation_model(generation_catalog_root, model)) {
            generation_panel->status.set("Society model changed; open the menu again");
            return false;
        }
        generation_model = model;
        generation_panel->model.set(path_text(model.relative));
        generation_panel->status.set("Ready");
        return false;
    }

    // A choice from the other modality must not look selected after a mode
    // switch. A model supporting both modes remains selected.
    void generation_mode_changed(bool video) {
        if (generation_model && (video ? !generation_model->video : !generation_model->image)) {
            generation_model.reset();
            generation_panel->model.set("Choose a Society model");
            generation_panel->status.set("Choose a Society model");
        }
    }

    // Cancellation is advisory until the worker has returned; retaining the
    // busy state prevents two large local inference jobs from overlapping.
    void cancel_generation() {
        if (generation_stop) {
            generation_stop->store(true, std::memory_order_relaxed);
            generation_panel->status.set("Cancelling…");
        }
    }

    // Capture all document and model authority on the window thread. The
    // worker receives only detached data and publishes through a checked ticket.
    void start_generation() {
        if (!host || generation_panel->busy.get() || semantic_selection_interacting()) {
            status("Open a document and finish the current interaction first"); return;
        }
        if (!test && !license.local_edits_allowed()) { status("Sign in to verify your Congregation license"); return; }
        const auto ticket = semantic_selection_ticket();
        const auto files = society_files();
        if (!ticket || !files || !files->available() || !generation_model) {
            status("Open a document and choose a Society model"); return;
        }
        const auto root = (files->root().parent_path() / "Models").lexically_normal();
        auto model = resolve_generation_model(root, *generation_model);
        const bool video = generation_panel->video.get(), inpaint = !video && generation_panel->inpaint.get();
        if (!model || (video ? !generation_model->video : !generation_model->image)) {
            status(model ? "Choose a model supporting this operation" : model.error()); return;
        }
        GenerationJobRequest request;
        request.operation = video ? GenerationOperation::video : inpaint ? GenerationOperation::inpaint : GenerationOperation::image;
        request.model = *model;
        request.prompt = generation_panel->prompt.get(); request.negative_prompt = generation_panel->negative_prompt.get();
        const auto parse = [](const std::string& value, auto& number) {
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
            return parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size();
        };
        // Floating-point from_chars is unavailable on the supported macOS 12
        // deployment target. The SDK's locale-independent parser is portable.
        const auto parse_float = [](const std::string& value, float& number) {
            const auto parsed = ii::core::parse_decimal(value);
            if (!parsed || !std::isfinite(*parsed)) return false;
            number = static_cast<float>(*parsed);
            return std::isfinite(number);
        };
        if (!parse(generation_panel->width.get(), request.width) || !parse(generation_panel->height.get(), request.height) ||
            !parse(generation_panel->steps.get(), request.steps) || !parse_float(generation_panel->guidance.get(), request.guidance) ||
            !parse(generation_panel->seed.get(), request.seed) || !parse_float(generation_panel->strength.get(), request.image_strength) ||
            (video && !parse(generation_panel->fps.get(), request.fps))) {
            status("Check the generation settings"); return;
        }
        if (video) {
            const auto seconds = ii::core::parse_decimal(generation_panel->duration.get());
            const auto frames = seconds ? generation_duration_frames(*seconds, request.fps) :
                std::expected<int,std::string>(std::unexpected("The video duration is invalid"));
            if (!frames) { status(frames.error()); return; }
            request.frames = *frames;
        }
        constexpr std::size_t budget = 512ULL * 1024 * 1024;
        request.maximum_output_bytes = budget;
        std::optional<SemanticSelectionSnapshot> source;
        auto origin = ticket->active_canvas.origin;
        if (inpaint) {
            const auto bounds = current_artwork().selected_pixel_bounds();
            if (!bounds || (!ticket->selection.dense && !ticket->selection.tiled)) {
                status("Select a pixel region to inpaint"); return;
            }
            auto snapshot = prepare_semantic_selection_snapshot({current_artwork().document(),
                static_cast<FrameIndex>(ticket->frame), *bounds, 4096, budget / 4, budget});
            if (!snapshot) { report_error(std::string(snapshot.error())); return; }
            source = std::move(*snapshot); origin = bounds->origin;
        }
        auto cache = std::make_shared<iiFileProvider::native::TemporaryDirectory>(std::filesystem::absolute(directory));
        if (!cache->isValid()) { report_error("Cannot create a generation cache"); return; }
        request.cache_directory = cache->path();
        const auto chosen = *generation_model;
        const auto cancel = std::make_shared<std::atomic_bool>(false);
        const auto sequence = ++generation_sequence;
        generation_stop = cancel; generation_panel->busy.set(true); generation_panel->status.set("Generating…");
        const auto weak = weak_from_this();
        const auto executor = host->executor();
        try {
            std::thread([weak, executor, cancel, sequence, root, chosen, ticket = *ticket, origin, cache, inpaint,
                         request = std::move(request), source = std::move(source)]() mutable {
                auto outcome = std::make_shared<std::expected<GenerationJobResult, std::string>>(
                    std::unexpected("Generation was cancelled"));
                try {
                    if (source && !cancel->load()) {
                        auto image = capture_semantic_selection({source->document, source->frame, source->region, 4096,
                                                                 request.maximum_output_bytes / 4});
                        if (!image) *outcome = std::unexpected(image.error());
                        else {
                            auto selection = prepare_generation_selection(canvasRegion(source->document), source->region,
                                std::move(image->image.rgba), ticket.selection, request.maximum_output_bytes / 4);
                            if (!selection) *outcome = std::unexpected(selection.error());
                            else request.source = std::move(*selection);
                        }
                        if (request.source.rgba.empty()) source.reset();
                    }
                    if ((!inpaint || !request.source.rgba.empty()) && !cancel->load()) {
                        if (auto resolved = resolve_generation_model(root, chosen); !resolved) *outcome = std::unexpected(resolved.error());
                        else *outcome = execute_generation_job(request, execute_local_diffusion_job, *cancel);
                    }
                } catch (const std::exception& error) { *outcome = std::unexpected(error.what()); }
                try {
                    while (!weak.expired()) {
                        auto submitted = executor.post([weak, cancel, sequence, root, chosen, ticket, origin, outcome] {
                            auto owner = weak.lock();
                            if (!owner || owner->closed || owner->generation_sequence != sequence) return;
                            owner->generation_stop.reset(); owner->generation_panel->busy.set(false);
                            if (cancel->load()) { owner->generation_panel->status.set("Cancelled"); return; }
                            if (!*outcome) { owner->generation_panel->status.set(outcome->error()); owner->report_error(outcome->error()); return; }
                            const auto current = owner->semantic_selection_ticket();
                            const auto files_now = owner->society_files();
                            if (!current || !files_now || !files_now->available() || files_now->root().parent_path() / "Models" != root ||
                                !resolve_generation_model(root, chosen) || (!owner->test && !owner->license.local_edits_allowed()) ||
                                !semantic_selection_ticket_is_current(ticket, *current, owner->semantic_selection_interacting())) {
                                owner->generation_panel->status.set("Document or model changed");
                                owner->status("The document or Society model changed; generate again"); return;
                            }
                            auto applied = apply_generation_result(owner->current_artwork(), std::move(**outcome),
                                origin.x, origin.y, static_cast<FrameIndex>(ticket.frame));
                            owner->generation_panel->status.set(applied ? "Complete" : "Could not add result");
                            if (applied) owner->status("Generation complete");
                            else owner->report_error(applied.error());
                        });
                        if (submitted || (submitted.error != ii::runtime::SubmitError::full && submitted.error != ii::runtime::SubmitError::overloaded)) return;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
            }).detach();
        } catch (const std::exception&) {
            generation_stop.reset(); generation_panel->busy.set(false); generation_panel->status.set("Could not start generation");
        }
    }

    // The document owner makes a bounded synchronous detached copy. Rendering,
    // model verification and inference then run without borrowing that owner;
    // the event loop applies the result only if the original ticket is current.
    void start_semantic_selection(SemanticSelectionKind kind) {
        if (semantic_pending) { status("A selection is already being prepared"); return; }
        if (!host || !main || semantic_selection_interacting()) {
            status("Open a document and finish the current interaction first"); return;
        }
        if (!test && !license.local_edits_allowed()) { status("Sign in to verify your Congregation license"); return; }
        const auto ticket = semantic_selection_ticket();
        if (!ticket) { status("Open a document before selecting a subject or sky"); return; }
        const ii::visual::vision::Limits limits;
        auto snapshot = prepare_semantic_selection_snapshot({current_artwork().document(),
            static_cast<FrameIndex>(ticket->frame), ticket->active_canvas, limits.image.dimension,
            limits.image.pixel_bytes / 4, limits.image.pixel_bytes});
        if (!snapshot) { report_error(std::string(snapshot.error())); return; }
        const auto& document = current_artwork().document();
        const bool tiled = selection_uses_tiled_storage(document.canvasMode, document.extent);
        auto cancel = std::make_shared<std::atomic_bool>(false);
        const auto weak = weak_from_this();
        const auto executor = host->executor();
        auto model_directory = semantic_resource_directory;
        semantic_pending = true; semantic_stop = cancel; publish_semantic_menu();
        status(kind == SemanticSelectionKind::subject ? "Selecting subject…" : "Selecting sky…");
        try {
            auto outcome = std::make_shared<std::expected<SemanticSelectionMask, std::string>>(
                std::unexpected(std::string{"The selection job could not be completed"}));
            std::thread worker([weak, executor, cancel, outcome, ticket = *ticket, kind, tiled, limits,
                                model_directory = std::move(model_directory), snapshot = std::move(*snapshot)]() mutable {
                // The detached thread owns its entire working set. Closing the
                // window requests cancellation without waiting for an inference
                // backend that does not itself support interruption.
                try {
                    *outcome = execute_semantic_selection_job({kind, snapshot, model_directory, tiled, limits, {}});
                } catch (...) {
                    // The already allocated error is published on the owner
                    // thread and leaves the current selection untouched.
                }
                try {
                    while (!cancel->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted = executor.post([weak, ticket, outcome] {
                            auto owner = weak.lock();
                            if (!owner || owner->closed) return;
                            owner->semantic_pending = false; owner->semantic_stop.reset(); owner->publish_semantic_menu();
                            if (!*outcome) { owner->report_error(outcome->error()); return; }
                            const auto current = owner->semantic_selection_ticket();
                            if (!current || (!owner->test && !owner->license.local_edits_allowed()) ||
                                !semantic_selection_ticket_is_current(ticket, *current, owner->semantic_selection_interacting())) {
                                owner->status("The document or selection changed; request the selection again"); return;
                            }
                            auto& mask = **outcome;
                            if (mask.dense) owner->result(owner->current_artwork().apply_selection_mask(std::move(*mask.dense)), "Selection created");
                            else if (mask.tiled) owner->result(owner->current_artwork().apply_tiled_selection_mask(std::move(*mask.tiled)), "Selection created");
                            else owner->report_error("The selection result is empty");
                        });
                        if (submitted || (submitted.error != ii::runtime::SubmitError::full &&
                                          submitted.error != ii::runtime::SubmitError::overloaded)) return;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {
                    // A closed executor cannot accept a callback. The worker
                    // still has no authority to change the live document.
                }
            });
            worker.detach();
        } catch (const std::exception&) {
            semantic_pending = false; semantic_stop.reset(); publish_semantic_menu();
            report_error("Could not start the selection job");
        }
    }

    // The worker owns a bounded immutable snapshot and only returns a detached
    // group plan. The owner checks all ticket identities before publishing it.
    void start_object_masking() {
        if (!host || !main || !object_mask_available()) {
            status("Select one visible, unlocked layer and finish the current interaction");return;
        }
        if (!test && !license.local_edits_allowed()) {status("Sign in to verify your Congregation license");return;}
        const auto selection=semantic_selection_ticket();
        if (!selection) {status("Open a document before detecting objects");return;}
        const ObjectMaskTicket ticket{*selection,current_artwork().selected()};
        const ii::visual::vision::Limits limits;
        auto snapshot=prepare_semantic_selection_snapshot({current_artwork().document(),
            static_cast<FrameIndex>(selection->frame),selection->active_canvas,limits.image.dimension,
            limits.image.pixel_bytes/4,limits.image.pixel_bytes});
        if (!snapshot) {report_error(std::string(snapshot.error()));return;}
        auto cancel=std::make_shared<std::atomic_bool>(false);
        auto stop=std::make_shared<std::stop_source>();
        const auto weak=weak_from_this();const auto executor=host->executor();
        auto model_directory=semantic_resource_directory.parent_path()/"instance-segmentation";
        semantic_pending=true;semantic_stop=cancel;object_mask_stop=stop;publish_semantic_menu();
        status("Detecting objects…");
        try {
            auto outcome=std::make_shared<std::expected<ObjectMaskJobResult,std::string>>(
                std::unexpected(std::string{"The object detection job could not be completed"}));
            std::thread worker([weak,executor,cancel,stop,outcome,ticket,limits,
                                model_directory=std::move(model_directory),snapshot=std::move(*snapshot)]() mutable {
                try {
                    *outcome=execute_object_mask_job({snapshot.document,ticket.layer_id,snapshot.frame,snapshot.region,
                        model_directory,limits,{},stop->get_token()});
                } catch (...) {}
                try {
                    while (!cancel->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,ticket,outcome,limits] {
                            auto owner=weak.lock();if (!owner || owner->closed) return;
                            owner->semantic_pending=false;owner->semantic_stop.reset();owner->object_mask_stop.reset();
                            owner->publish_semantic_menu();
                            if (!*outcome) {owner->report_error(outcome->error());return;}
                            const auto selection=owner->semantic_selection_ticket();
                            if (!selection || (!owner->test && !owner->license.local_edits_allowed()) ||
                                !object_mask_ticket_is_current(ticket,{*selection,owner->current_artwork().selected()},
                                    owner->semantic_selection_interacting() || !owner->selected_group.empty() ||
                                    owner->current_artwork().layer_mask_selected())) {
                                owner->status("The document or layer changed; detect objects again");return;
                            }
                            auto& result=**outcome;
                            if (!result.object_count) {owner->status("No objects detected");return;}
                            owner->result(owner->current_artwork().apply_object_mask_groups(ticket.layer_id,
                                ticket.selection.revision,ticket.selection.history_generation,std::move(result.relations),
                                limits.objects),"Object masks created");
                        });
                        if (submitted || (submitted.error!=ii::runtime::SubmitError::full &&
                                          submitted.error!=ii::runtime::SubmitError::overloaded)) return;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
            });
            worker.detach();
        } catch (const std::exception&) {
            semantic_pending=false;semantic_stop.reset();object_mask_stop.reset();publish_semantic_menu();
            report_error("Could not start object detection");
        }
    }
#endif
#if CONGREGATION_DESKTOP_PRINT
    // Project this window's job state into both native and LVUI menus; no
    // device or document is retained by the menu callback itself.
    void publish_print_menu() {
        if (!main || global_menu_items.empty()) return;
        const bool available=!print_pending && !placeholder && !pending_document_effect &&
            document_workspace.active_index<document_workspace.documents.size();
        (void)set_menu_command_state(global_menu_items,"print-one-copy","Print One Copy",available);
        main->global_menu.replace(global_menu_items);
        if (host) install_menu();
    }
    // The owner thread validates resources and detaches the current frame.
    // A worker then owns every byte needed for at most one device submission.
    void start_print_one_copy() {
        if (print_pending) { status("A print job is already being submitted");return; }
        if (!host || !main || document_workspace.active_index>=document_workspace.documents.size()) {
            status("Open a document before printing");return;
        }
        if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() ||
            canvas.quick_mask_active() || current_artwork().stroke_active() || pending_document_effect) {
            status("Finish the current document interaction before printing");return;
        }
        auto resources=load_print_resources(print_resource_directory);
        if (!resources) { report_error(resources.error());return; }
        const auto frame=timeline_model->frame();
        if (frame<0) { report_error("The current frame cannot be printed");return; }
        auto snapshot=prepare_print_snapshot({current_artwork().document(),static_cast<FrameIndex>(frame),
            canvasRegion(current_artwork().document()),resources->defaults.maximum_pixels,
            resources->defaults.maximum_snapshot_bytes});
        if (!snapshot) { report_error(std::string(snapshot.error()));return; }
        const auto& owner=document_workspace.documents[document_workspace.active_index];
        auto title=!owner.identity.empty() ? path_text(owner.identity.filename()) :
            !owner.display_name.empty() ? owner.display_name : std::string{"Untitled"};
        auto cancel=std::make_shared<std::atomic_bool>(false);
        const auto weak=weak_from_this();
        const auto executor=host->executor();
        print_pending=true;print_stop=cancel;publish_print_menu();
        status("Submitting one print copy…");
        try {
            print_worker=std::jthread([weak,executor,cancel,snapshot=std::move(*snapshot),
                                       resources=std::move(*resources),title=std::move(title)]() mutable {
                const auto outcome=execute_desktop_print({snapshot.document,snapshot.frame,snapshot.region,
                    resources.defaults,resources.profile_bytes,{},title,true,true,cancel.get()});
                // A saturated event loop may accept the result later. The
                // worker exits promptly when the owning window is closing.
                while (!cancel->load(std::memory_order_relaxed) && !weak.expired()) {
                    auto submitted=executor.post([weak,outcome] {
                        if (auto owner=weak.lock();owner && !owner->closed) {
                            owner->print_pending=false;owner->print_stop.reset();owner->publish_print_menu();
                            const auto id=outcome.job_id>0 ? " (job " + std::to_string(outcome.job_id) + ")" : std::string{};
                            if (outcome.status==DesktopPrintStatus::accepted)
                                owner->status("Print job accepted"+id);
                            else if (outcome.status==DesktopPrintStatus::uncertain)
                                owner->report_error("Print result is uncertain"+id+". Check the printer before retrying.");
                            else owner->report_error(std::string(outcome.message));
                        }
                    });
                    if (submitted || (submitted.error!=ii::runtime::SubmitError::full &&
                                      submitted.error!=ii::runtime::SubmitError::overloaded)) return;
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                }
            });
        } catch (const std::exception&) {
            print_pending=false;print_stop.reset();publish_print_menu();
            report_error("Could not start the print job");
        }
    }
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
    // Rebuild only retained presentation rows. Each row can publish an
    // identity and generation, never a pointer into the application catalog.
    void publish_saved_brushes()
    {
        std::vector<std::shared_ptr<ui::SavedBrushChoice>> rows;
        rows.reserve(brush_presets.entries.size());
        const auto generation = brush_presets.generation;
        for (const auto& entry : brush_presets.entries) {
            auto row = std::make_shared<ui::SavedBrushChoice>(entry.id, entry.preset.name,
                                                             generation, saved_brush_model->request);
            row->selected.set(entry.id == active_sampled_brush_id);
            rows.push_back(std::move(row));
        }
        const bool has_entries = !rows.empty();
        saved_brush_model->entries.set(std::move(rows));
        saved_brush_model->has_entries.set(has_entries);
    }

    // Selection is a tool preference, never a document edit. The retained
    // row's generation rejects stale choices after another catalog update.
    void select_saved_brush(const std::string& id, std::uint64_t generation)
    {
        if (!main || !brush_presets.loaded || generation != brush_presets.generation) {
            status("The brush catalog changed; choose the brush again"); return;
        }
        if (!test && !license.local_edits_allowed()) { status("Sign in to verify your Congregation license"); return; }
        if (pending_brush_definition || placeholder || canvas.interaction_active() || canvas.crop_active() ||
            canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active()) {
            status("Finish the current interaction before selecting a brush"); return;
        }
        const auto found = std::ranges::find_if(brush_presets.entries, [&](const auto& entry) { return entry.id == id; });
        if (found == brush_presets.entries.end()) { status("The brush preset is no longer available"); return; }
        if (auto checked = apply_sampled_brush_tip(BrushState{}, found->preset); !checked) {
            report_error(checked.error()); return;
        }
        active_sampled_brush = found->preset;
        active_sampled_brush_id = id;
        {
            setting_sampled_preset_label = true;
            ScopeExit restore([this] { setting_sampled_preset_label = false; });
            main->preset.set(found->preset.name);
        }
        select_native_tool("brush");
        main->set_brush_size(std::min(double(found->preset.size), main->brush_size_limit.get()));
        apply_brush(*main);
        publish_saved_brushes();
        status("Brush preset selected");
    }

    bool load_brush_presets()
    {
        const auto loaded = execute_brush_preset_session(brush_presets, {});
        if (!loaded) report_error("Cannot load brush presets: " + loaded.error());
        publish_saved_brushes();
        refresh_feather_menu();
        return bool(loaded);
    }

    // The ticket owns only data snapshots and explicit generation tokens.
    // Rendering and storage occur after the user has supplied one name.
    void request_brush_definition()
    {
        if (!main || pending_brush_definition || !brush_presets.loaded) return;
        if (placeholder || session.state != CanvasSession::State::idle || canvas.interaction_active() ||
            canvas.crop_active() || canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active()) {
            status("Finish the current interaction or collaboration first"); return;
        }
        const auto dense = current_artwork().selection_mask_handle();
        const auto tiled = current_artwork().tiled_selection_handle();
        const auto frame = timeline_model->frame();
        if ((!dense && !tiled) || frame < 0) { status("Select an image area before defining a brush"); return; }
        WorkspaceRequest sync; sync.operation = WorkspaceOperation::synchronize;
        const auto snapshot = transition_document(sync);
        const auto document = std::ranges::find(snapshot.session.documents, snapshot.session.active, &ii::document::Document::id);
        if (!snapshot.error.empty() || document == snapshot.session.documents.end()) {
            status("Open a document before defining a brush"); return;
        }
        pending_brush_definition = BrushDefinitionTicket{document->id, document->revision,
            current_artwork().history_generation(), brush_presets.generation, frame, {dense, tiled}};
        main->brush_preset_name.set("Sampled Brush");
        main->brush_preset_error.set("");
        main->brush_preset_open.set(true);
    }

    void finish_brush_definition(bool confirm)
    {
        if (!main || !pending_brush_definition) return;
        if (!confirm) { pending_brush_definition.reset(); main->brush_preset_open.set(false); return; }
        if (!test && !license.local_edits_allowed()) {
            pending_brush_definition.reset(); main->brush_preset_open.set(false);
            status("Sign in to verify your Congregation license"); return;
        }
        const auto ticket = *pending_brush_definition;
        const bool interacting = placeholder || session.state != CanvasSession::State::idle || canvas.interaction_active() ||
            canvas.crop_active() || canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active();
        WorkspaceRequest sync; sync.operation = WorkspaceOperation::synchronize;
        const auto snapshot = transition_document(sync);
        const auto document = std::ranges::find(snapshot.session.documents, ticket.document_id, &ii::document::Document::id);
        if (interacting || !snapshot.error.empty() || document == snapshot.session.documents.end() ||
            snapshot.session.active != ticket.document_id || document->revision != ticket.revision ||
            current_artwork().history_generation() != ticket.history_generation || timeline_model->frame() != ticket.frame ||
            current_artwork().selection_mask_handle() != ticket.selection.dense ||
            current_artwork().tiled_selection_handle() != ticket.selection.tiled ||
            brush_presets.generation != ticket.catalog_generation) {
            pending_brush_definition.reset(); main->brush_preset_open.set(false);
            status("The document, selection or brush catalog changed; request the operation again"); return;
        }
        const auto raw = main->brush_preset_name.get();
        const auto first = raw.find_first_not_of(" \t\r\n"), last = raw.find_last_not_of(" \t\r\n");
        if (first == std::string::npos || last - first + 1 > 1024) {
            main->brush_preset_error.set("Enter a brush name"); return;
        }
        const auto name = raw.substr(first, last - first + 1);
        BrushPreset base;
        auto sampled = capture_sampled_brush({current_artwork().document(), ticket.selection.dense.get(),
            ticket.selection.tiled.get(), static_cast<FrameIndex>(ticket.frame), base, name, sampled_brush_tip_maximum, 64ULL * 1024 * 1024});
        if (!sampled) { main->brush_preset_error.set(sampled.error()); return; }
        std::string id;
        for (std::size_t number = 1; number <= 129; ++number) {
            auto candidate = "brush-" + std::to_string(number);
            if (std::ranges::none_of(brush_presets.entries, [&](const auto& entry) { return entry.id == candidate; })) {
                id = std::move(candidate); break;
            }
        }
        if (id.empty()) { main->brush_preset_error.set("The brush catalog is full"); return; }
        BrushPresetSessionRequest request;
        request.operation = BrushPresetSessionOperation::define;
        request.expected_generation = ticket.catalog_generation;
        request.entry = {id, std::move(sampled->preset)};
        const auto saved = execute_brush_preset_session(brush_presets, request);
        if (!saved) { main->brush_preset_error.set(saved.error()); return; }
        pending_brush_definition.reset(); main->brush_preset_open.set(false);
        publish_saved_brushes();
        select_saved_brush(saved->id, saved->generation);
        status("Brush preset saved");
    }

    // Publish immutable row identities. All catalog and document operations
    // remain serialized by the owning window on its UI thread.
    void publish_saved_patterns()
    {
        std::vector<std::shared_ptr<ui::SavedPatternChoice>> rows;
        rows.reserve(pattern_presets.entries.size());
        const auto generation = pattern_presets.generation;
        bool found = false;
        for (const auto& entry : pattern_presets.entries) {
            auto row = std::make_shared<ui::SavedPatternChoice>(entry.id, entry.name, generation,
                                                               saved_pattern_model->select_request);
            const bool selected = entry.id == active_pattern_id;
            row->selected.set(selected); found = found || selected;
            rows.push_back(std::move(row));
        }
        if (!found) active_pattern_id.clear();
        saved_pattern_model->selected_id.set(active_pattern_id);
        saved_pattern_model->selected_generation.set(found ? generation : 0);
        saved_pattern_model->has_selection.set(found);
        saved_pattern_model->has_entries.set(!rows.empty());
        saved_pattern_model->entries.set(std::move(rows));
    }

    void select_saved_pattern(const std::string& id, std::uint64_t generation)
    {
        if (!main || !pattern_presets.loaded || generation != pattern_presets.generation) {
            status("The pattern catalog changed; choose the pattern again"); return;
        }
        if (std::ranges::none_of(pattern_presets.entries, [&](const auto& entry) { return entry.id == id; })) {
            status("The pattern preset is no longer available"); return;
        }
        active_pattern_id = id;
        publish_saved_patterns();
        status("Pattern selected");
    }

    void apply_saved_pattern(const std::string& id, std::uint64_t generation)
    {
        if (!main || !pattern_presets.loaded || generation != pattern_presets.generation || id != active_pattern_id) {
            status("The pattern catalog changed; choose the pattern again"); return;
        }
        if (!test && !license.local_edits_allowed()) { status("Sign in to verify your Congregation license"); return; }
        if (placeholder || pending_document_effect || pending_brush_definition || pending_pattern_definition || pending_shape_definition ||
            session.state != CanvasSession::State::idle || canvas.interaction_active() || canvas.crop_active() ||
            canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active()) {
            status("Finish the current interaction or collaboration first"); return;
        }
        const auto found = std::ranges::find_if(pattern_presets.entries, [&](const auto& entry) { return entry.id == id; });
        const auto frame = timeline_model->frame();
        if (found == pattern_presets.entries.end() || frame < 0) { status("The pattern or frame is unavailable"); return; }
        result(current_artwork().apply_pattern(found->tile, static_cast<FrameIndex>(frame), pattern_catalog_maximum_pixels),
               "Pattern applied");
    }

    bool load_pattern_presets()
    {
        const auto loaded = execute_pattern_preset_session(pattern_presets, {});
        if (!loaded) report_error("Cannot load pattern presets: " + loaded.error());
        publish_saved_patterns();
        refresh_feather_menu();
        return bool(loaded);
    }

    // The name sheet is backed by a revision ticket. It does not retain any
    // mutable document, and stale input can never overwrite a changed catalog.
    void request_pattern_definition()
    {
        if (!main || pending_pattern_definition || !pattern_presets.loaded) return;
        if (placeholder || session.state != CanvasSession::State::idle || canvas.interaction_active() ||
            canvas.crop_active() || canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active()) {
            status("Finish the current interaction or collaboration first"); return;
        }
        const auto dense = current_artwork().selection_mask_handle();
        const auto tiled = current_artwork().tiled_selection_handle();
        const auto frame = timeline_model->frame();
        if (frame < 0 || (!dense && !tiled && current_artwork().document().canvasMode != CanvasMode::Finite)) {
            status("Select a rectangular area before defining a pattern"); return;
        }
        WorkspaceRequest sync; sync.operation = WorkspaceOperation::synchronize;
        const auto snapshot = transition_document(sync);
        const auto document = std::ranges::find(snapshot.session.documents, snapshot.session.active, &ii::document::Document::id);
        if (!snapshot.error.empty() || document == snapshot.session.documents.end()) {
            status("Open a document before defining a pattern"); return;
        }
        pending_pattern_definition = PatternDefinitionTicket{document->id, current_artwork().selected(), document->revision,
            current_artwork().history_generation(), pattern_presets.generation, frame, {dense, tiled},
            current_artwork().active_canvas_region()};
        main->pattern_preset_name.set("Pattern");
        main->pattern_preset_error.set("");
        main->pattern_preset_open.set(true);
    }

    void finish_pattern_definition(bool confirm)
    {
        if (!main || !pending_pattern_definition) return;
        if (!confirm) { pending_pattern_definition.reset(); main->pattern_preset_open.set(false); return; }
        if (!test && !license.local_edits_allowed()) {
            pending_pattern_definition.reset(); main->pattern_preset_open.set(false);
            status("Sign in to verify your Congregation license"); return;
        }
        const auto ticket = *pending_pattern_definition;
        const bool interacting = placeholder || session.state != CanvasSession::State::idle || canvas.interaction_active() ||
            canvas.crop_active() || canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active();
        WorkspaceRequest sync; sync.operation = WorkspaceOperation::synchronize;
        const auto snapshot = transition_document(sync);
        const auto document = std::ranges::find(snapshot.session.documents, ticket.document_id, &ii::document::Document::id);
        if (interacting || !snapshot.error.empty() || document == snapshot.session.documents.end() ||
            snapshot.session.active != ticket.document_id || document->revision != ticket.revision ||
            current_artwork().history_generation() != ticket.history_generation || timeline_model->frame() != ticket.frame ||
            current_artwork().selected() != ticket.selected_layer || current_artwork().active_canvas_region() != ticket.active_canvas ||
            current_artwork().selection_mask_handle() != ticket.selection.dense ||
            current_artwork().tiled_selection_handle() != ticket.selection.tiled ||
            pattern_presets.generation != ticket.catalog_generation) {
            pending_pattern_definition.reset(); main->pattern_preset_open.set(false);
            status("The document, selection or pattern catalog changed; request the operation again"); return;
        }
        const auto raw = main->pattern_preset_name.get();
        const auto first = raw.find_first_not_of(" \t\r\n"), last = raw.find_last_not_of(" \t\r\n");
        if (first == std::string::npos || last - first + 1 > 1024) {
            main->pattern_preset_error.set("Enter a pattern name"); return;
        }
        auto captured = capture_pattern({current_artwork().document(), ticket.selection.dense.get(),
            ticket.selection.tiled.get(), static_cast<FrameIndex>(ticket.frame),
            std::numeric_limits<std::uint32_t>::max(), pattern_catalog_maximum_pixels,
            ticket.selection.dense || ticket.selection.tiled ? std::nullopt : std::optional<CanvasRegion>{ticket.active_canvas}});
        if (!captured) { main->pattern_preset_error.set(captured.error()); return; }
        std::string id;
        for (std::size_t number = 1; number <= 129; ++number) {
            auto candidate = "pattern-" + std::to_string(number);
            if (std::ranges::none_of(pattern_presets.entries, [&](const auto& entry) { return entry.id == candidate; })) {
                id = std::move(candidate); break;
            }
        }
        if (id.empty()) { main->pattern_preset_error.set("The pattern catalog is full"); return; }
        PatternPresetSessionRequest request;
        request.operation = PatternPresetSessionOperation::define;
        request.expected_generation = ticket.catalog_generation;
        request.entry = {id, raw.substr(first, last - first + 1), std::move(captured->tile)};
        const auto saved = execute_pattern_preset_session(pattern_presets, request);
        if (!saved) { main->pattern_preset_error.set(saved.error()); return; }
        pending_pattern_definition.reset(); main->pattern_preset_open.set(false);
        select_saved_pattern(saved->id, saved->generation);
        status("Pattern preset saved");
    }

    // Eligibility is a cheap owner-thread projection. The full path contract
    // is checked again before the name sheet opens and when it is confirmed.
    bool custom_shape_available()
    {
        if (!shape_presets.loaded || placeholder || pending_document_effect ||
            current_artwork().layer_mask_selected()) return false;
        const auto frame = timeline_model->frame();
        if (frame < 0) return false;
        const auto& document = current_artwork().document();
        const auto* layer = findLayer(document, current_artwork().selected());
        const auto* resolved = layer ? resolveAssetAt(document, *layer, static_cast<FrameIndex>(frame)) : nullptr;
        const auto* vector = resolved ? std::get_if<VectorAsset>(resolved) : nullptr;
        return vector && !vector->paths.empty();
    }

    // This inexpensive projection only grants the menu callback. The actual
    // operation revalidates geometry, locks and resource budgets on execution.
    bool rasterize_shape_available()
    {
        if (placeholder || pending_document_effect || current_artwork().layer_mask_selected()) return false;
        const auto& document = current_artwork().document();
        const auto selected = current_artwork().selected_layers();
        if (selected.empty()) return false;
        for (const auto& id : selected) {
            const auto* layer = findLayer(document, id);
            const auto* vector = layer ? std::get_if<StaticVectorLayer>(layer) : nullptr;
            if (!vector || document.relations.locks.effective(document, id) != LayerLock::None ||
                !vector->properties.motion.empty()) return false;
            const auto* asset = findVectorAsset(document, vector->content.assetId);
            if (!asset || asset->paths.empty() ||
                std::ranges::any_of(vector->properties.appearance.filters, [](const auto& filter) { return filter.enabled; }))
                return false;
        }
        return true;
    }

    // Availability is only a cheap owner-thread projection. The transaction
    // revalidates frame timing, locks, source data and memory before editing.
    bool rasterize_video_available()
    {
        if (placeholder || pending_document_effect || current_artwork().layer_mask_selected()) return false;
        const auto& document = current_artwork().document();
        const auto selected = current_artwork().selected_layers();
        const auto frame = timeline_model->frame();
        if (selected.empty() || frame < 0 || static_cast<std::uint64_t>(frame) >= document.timeline.frameCount)
            return false;
        for (const auto& id : selected) {
            const auto* layer = findLayer(document, id);
            const auto* video = layer ? std::get_if<VideoLayer>(layer) : nullptr;
            const auto* dynamic = layer ? std::get_if<DynamicBitmapLayer>(layer) : nullptr;
#if CONGREGATION_LAYER_SLICE_API
            const bool dynamic_video=dynamic && !dynamic->originalFrames.empty();
#else
            const bool dynamic_video=false;
#endif
            if ((!video && !dynamic_video) || document.relations.locks.effective(document, id) != LayerLock::None)
                return false;
            if (dynamic_video) {
                if (!resolveAssetAt(document,*layer,static_cast<FrameIndex>(frame))) return false;
            } else {
                const auto range=video->properties.frameRange.value_or(LayerFrameRange{0,document.timeline.frameCount-1});
                if (static_cast<FrameIndex>(frame)<range.firstFrame || static_cast<FrameIndex>(frame)>range.lastFrame)
                    return false;
            }
        }
        return true;
    }

    // The menu projection is intentionally cheap; geometry, all mask
    // controls and resource limits are revalidated by the transaction.
    bool rasterize_vector_mask_available()
    {
        if (placeholder || pending_document_effect) return false;
        const auto& document = current_artwork().document();
        const auto nodes=current_artwork().selected_layer_nodes();
        const bool has_group=std::ranges::any_of(nodes,[&](const auto& id){return document.relations.groups.find(id)!=nullptr;});
        if (has_group) {
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
            const auto* group=nodes.size()==1 ? document.relations.groups.find(nodes.front()) : nullptr;
            return group && group->vectorMask &&
                (!group->mask ? (group->vectorMask->outsideCoverage==0 || group->vectorMask->outsideCoverage==1) :
                                (group->mask->enabled && group->vectorMask->enabled)) &&
                findVectorAsset(document,group->vectorMask->assetId) &&
                document.relations.locks.effectiveGroup(document,group->id)==LayerLock::None;
#else
            return false;
#endif
        }
        const auto selected = current_artwork().selected_layers();
        if (selected.empty()) return false;
        for (const auto& id : selected) {
            const auto* layer = findLayer(document, id);
            if (!layer || layerRole(*layer) != LayerRole::Artwork ||
                document.relations.locks.effective(document, id) != LayerLock::None) return false;
            const auto& appearance = layerProperties(*layer).appearance;
            if (!appearance.vectorMask || !findVectorAsset(document, appearance.vectorMask->assetId) ||
                (appearance.rasterMask && (!appearance.maskStackEnabled || appearance.maskStack.size() >= 4096))) return false;
        }
        return true;
    }

    // Availability is a cheap projection only. The detached job checks each
    // source, geometry, lock and budget again before publishing a transaction.
    bool rasterize_content_available(LayerRasterizationMode mode)
    {
        if (placeholder || pending_document_effect || current_artwork().layer_mask_selected()) return false;
        const auto& document=current_artwork().document();
        const auto frame=timeline_model->frame();
        if ((document.colorEncoding && mode!=LayerRasterizationMode::type) || frame<0 || std::uint64_t(frame)>=document.timeline.frameCount) return false;
        std::vector<std::string> ids;
        if (mode==LayerRasterizationMode::all) {
            for (const auto& layer:document.layers) ids.push_back(layerProperties(layer).id);
        } else {
            const auto nodes=current_artwork().selected_layer_nodes();
            if (std::ranges::any_of(nodes,[&](const auto& id){return document.relations.groups.find(id)!=nullptr;})) return false;
            ids=current_artwork().selected_layers();
        }
        if (ids.empty() || ids.size()>1024) return false;
        bool found=false;
        for (const auto& id:ids) {
            const auto* layer=findLayer(document,id);if (!layer) return false;
            const auto* source=staticLayerSource(*layer);const auto* asset=source ? findAsset(document,source->assetId) : nullptr;
            const auto* raster=asset ? std::get_if<RasterAsset>(asset) : nullptr;
            const bool text=raster && raster->textSource;
            const bool vector=std::holds_alternative<StaticVectorLayer>(*layer);
            const bool fill=asset && std::holds_alternative<FillLayerContent>(*asset);
            const bool linked=asset && std::holds_alternative<LinkedCanvasAsset>(*asset);
            const auto* dynamic=std::get_if<DynamicBitmapLayer>(layer);
#if CONGREGATION_LAYER_SLICE_API
            const bool dynamic_video=dynamic && !dynamic->originalFrames.empty();
#else
            const bool dynamic_video=false;
#endif
            const bool video=std::holds_alternative<VideoLayer>(*layer) || dynamic_video;
            const bool eligible=mode==LayerRasterizationMode::fill_content ? (vector || fill) :
                mode==LayerRasterizationMode::smart_object ? linked :
                mode==LayerRasterizationMode::type ? text :
                (vector || fill || linked || video || (raster && (raster->scene3D || text)));
            if (!eligible) {
                if (mode==LayerRasterizationMode::fill_content || mode==LayerRasterizationMode::smart_object || mode==LayerRasterizationMode::type ||
                    std::holds_alternative<DynamicVectorLayer>(*layer)) return false;
                continue;
            }
            if (document.relations.locks.effective(document,id)!=LayerLock::None) return false;
            if (vector && (!asset || !std::holds_alternative<VectorAsset>(*asset) ||
                !layerProperties(*layer).motion.empty() ||
                std::ranges::any_of(layerProperties(*layer).appearance.filters,[](const auto& filter){return filter.enabled;}) ||
                (mode==LayerRasterizationMode::fill_content && layerProperties(*layer).appearance.vectorMask))) return false;
            found=true;
        }
        return found;
    }

    void publish_saved_shapes()
    {
        std::vector<std::shared_ptr<ui::SavedShapeChoice>> rows;
        rows.reserve(shape_presets.entries.size());
        const auto generation = shape_presets.generation;
        bool found = false;
        for (const auto& entry : shape_presets.entries) {
            auto row = std::make_shared<ui::SavedShapeChoice>(entry.id, entry.name, generation,
                                                             saved_shape_model->select_request);
            const bool selected = entry.id == active_shape_id;
            row->selected.set(selected); found = found || selected;
            rows.push_back(std::move(row));
        }
        if (!found) active_shape_id.clear();
        saved_shape_model->selected_id.set(active_shape_id);
        saved_shape_model->selected_generation.set(found ? generation : 0);
        saved_shape_model->has_selection.set(found);
        saved_shape_model->has_entries.set(!rows.empty());
        saved_shape_model->entries.set(std::move(rows));
    }

    void select_saved_shape(const std::string& id, std::uint64_t generation)
    {
        if (!main || !shape_presets.loaded || generation != shape_presets.generation ||
            std::ranges::none_of(shape_presets.entries, [&](const auto& entry) { return entry.id == id; })) {
            status("The shape catalog changed; choose the shape again"); return;
        }
        active_shape_id = id;
        publish_saved_shapes();
        status("Shape selected");
    }

    void apply_saved_shape(const std::string& id, std::uint64_t generation)
    {
        if (!main || !shape_presets.loaded || generation != shape_presets.generation || id != active_shape_id) {
            status("The shape catalog changed; choose the shape again"); return;
        }
        if (!test && !license.local_edits_allowed()) { status("Sign in to verify your Congregation license"); return; }
        if (placeholder || pending_document_effect || pending_brush_definition || pending_pattern_definition ||
            pending_shape_definition || session.state != CanvasSession::State::idle || canvas.interaction_active() ||
            canvas.crop_active() || canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active()) {
            status("Finish the current interaction or collaboration first"); return;
        }
        const auto found = std::ranges::find_if(shape_presets.entries, [&](const auto& entry) { return entry.id == id; });
        const auto frame = timeline_model->frame();
        if (found == shape_presets.entries.end() || frame < 0) { status("The shape or frame is unavailable"); return; }
        const auto region = current_artwork().active_canvas_region();
        if (region.extent.width <= 0 || region.extent.height <= 0) { status("The active canvas is unavailable"); return; }
        const auto& shape = found->shape;
        const auto& transform = shape.transform;
        const double width = shape.asset.viewport.width, height = shape.asset.viewport.height;
        const std::array<double, 4> xs{0, transform.m11 * width, transform.m21 * height,
                                       transform.m11 * width + transform.m21 * height};
        const std::array<double, 4> ys{0, transform.m12 * width, transform.m22 * height,
                                       transform.m12 * width + transform.m22 * height};
        const auto [min_x, max_x] = std::minmax_element(xs.begin(), xs.end());
        const auto [min_y, max_y] = std::minmax_element(ys.begin(), ys.end());
        const Point origin{region.origin.x + region.extent.width / 2.0 - (*min_x + *max_x) / 2.0,
                           region.origin.y + region.extent.height / 2.0 - (*min_y + *max_y) / 2.0};
        const auto current = main->current_color.get();
        if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(current.red) ||
            !std::isfinite(current.green) || !std::isfinite(current.blue) || !std::isfinite(current.alpha)) {
            status("The shape location or current color is invalid"); return;
        }
        const auto channel = [](double value) { return std::uint32_t(std::lround(std::clamp(value, 0., 1.) * 255)); };
        const auto color = (channel(current.alpha) << 24) | (channel(current.red) << 16) |
                           (channel(current.green) << 8) | channel(current.blue);
        result(current_artwork().insert_custom_shape(shape, origin, color, static_cast<FrameIndex>(frame)), "Shape inserted");
    }

    bool load_shape_presets()
    {
        const auto loaded = execute_custom_shape_preset_session(shape_presets, {});
        if (!loaded) report_error("Cannot load shape presets: " + loaded.error());
        publish_saved_shapes();
        refresh_feather_menu();
        return bool(loaded);
    }

    // The picker grants one previous data directory. The worker holds only
    // paths and owned results; it never borrows the window's catalog state.
    // Catalog definitions stay serialized until the callback refreshes the
    // retained snapshots, including after a partially completed migration.
    void request_preset_migration()
    {
        if (!host || closed || preset_migration_pending) {
            status("A preset migration is already in progress"); return;
        }
        if (!brush_presets.loaded || !pattern_presets.loaded || !shape_presets.loaded) {
            status("The current preset catalogs are unavailable"); return;
        }
        if (!test && !license.local_edits_allowed()) { status("Sign in to verify your Congregation license"); return; }
        preset_migration_pending = true;
        const auto weak = weak_from_this();
        auto selected = host->choose_file({.mode=ii::gui::FileDialogMode::directory,
                                          .title="Choose the previous Congregation data folder"},
            [weak](auto choice) {
                auto owner = weak.lock();
                if (!owner || owner->closed) return;
                if (!choice) { owner->preset_migration_pending=false; owner->report_error(choice.error().message); return; }
                if (choice->canceled || choice->paths.empty()) { owner->preset_migration_pending=false; return; }
                try {
                    const auto source = std::filesystem::absolute(native_path(choice->paths.front()));
                    const auto destination = std::filesystem::absolute(owner->directory);
                    const auto executor = owner->host->executor();
                    const auto owner_closed = owner->sequence_owner_closed;
                    auto outcome = std::make_shared<std::expected<PresetMigrationResult, std::string>>(
                        std::unexpected(std::string{"Preset migration did not complete"}));
                    owner->status("Migrating presets…");
                    std::thread([weak, executor, owner_closed, outcome, source, destination] {
                        try { *outcome = execute_preset_migration({source, destination}); } catch (...) {}
                        try {
                            while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                                auto posted = executor.post([weak, outcome] {
                                    auto state = weak.lock();
                                    if (!state || state->closed) return;
                                    state->preset_migration_pending = false;
                                    if (!*outcome) { state->report_error(outcome->error()); return; }
                                    auto& result = **outcome;
                                    std::size_t imported=0, skipped=0;
                                    bool changed=false;
                                    for (const auto& catalog : result.catalogs) {
                                        imported += catalog.imported_entries;
                                        skipped += catalog.skipped_entries;
                                        changed = changed || catalog.written;
                                    }
                                    if (changed) {
                                        state->brush_presets.loaded=false;
                                        state->pattern_presets.loaded=false;
                                        state->shape_presets.loaded=false;
                                        const bool brushes=state->load_brush_presets();
                                        const bool patterns=state->load_pattern_presets();
                                        const bool shapes=state->load_shape_presets();
                                        if (!brushes || !patterns || !shapes) {
                                            state->report_error("Presets were imported, but a catalog could not be refreshed");
                                            return;
                                        }
                                    }
                                    const auto summary = std::to_string(imported) + " imported; " +
                                        std::to_string(skipped) + " existing names or IDs skipped";
                                    if (!result.publication_error.empty())
                                        state->report_error("Preset migration stopped after " + summary + ": " + result.publication_error);
                                    else state->status("Preset migration: " + summary);
                                });
                                if (posted || (posted.error != ii::runtime::SubmitError::full &&
                                               posted.error != ii::runtime::SubmitError::overloaded)) return;
                                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                            }
                        } catch (...) {}
                    }).detach();
                } catch (const std::exception& failure) {
                    owner->preset_migration_pending=false;
                    owner->report_error(failure.what());
                }
            });
        if (!selected) { preset_migration_pending=false; report_error(selected.error().message); }
    }

    void request_custom_shape_definition()
    {
        if (!main || pending_shape_definition || !custom_shape_available()) return;
        if (session.state != CanvasSession::State::idle || canvas.interaction_active() || canvas.crop_active() ||
            canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active()) {
            status("Finish the current interaction or collaboration first"); return;
        }
        const auto frame = timeline_model->frame();
        const auto captured = capture_custom_shape({current_artwork().document(), current_artwork().selected(),
            static_cast<FrameIndex>(frame), CustomShapePresetLimits::paths, CustomShapePresetLimits::commands});
        if (!captured) { status(captured.error()); return; }
        WorkspaceRequest sync; sync.operation = WorkspaceOperation::synchronize;
        const auto snapshot = transition_document(sync);
        const auto document = std::ranges::find(snapshot.session.documents, snapshot.session.active, &ii::document::Document::id);
        if (!snapshot.error.empty() || document == snapshot.session.documents.end()) {
            status("Open a document before defining a shape"); return;
        }
        pending_shape_definition = ShapeDefinitionTicket{document->id, current_artwork().selected(), document->revision,
            current_artwork().history_generation(), shape_presets.generation, frame};
        main->shape_preset_name.set("Shape");
        main->shape_preset_error.set("");
        main->shape_preset_open.set(true);
    }

    void finish_custom_shape_definition(bool confirm)
    {
        if (!main || !pending_shape_definition) return;
        if (!confirm) { pending_shape_definition.reset(); main->shape_preset_open.set(false); return; }
        if (!test && !license.local_edits_allowed()) {
            pending_shape_definition.reset(); main->shape_preset_open.set(false);
            status("Sign in to verify your Congregation license"); return;
        }
        const auto ticket = *pending_shape_definition;
        const bool interacting = placeholder || session.state != CanvasSession::State::idle || canvas.interaction_active() ||
            canvas.crop_active() || canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active();
        WorkspaceRequest sync; sync.operation = WorkspaceOperation::synchronize;
        const auto snapshot = transition_document(sync);
        const auto document = std::ranges::find(snapshot.session.documents, snapshot.session.active, &ii::document::Document::id);
        if (interacting || !snapshot.error.empty() || document == snapshot.session.documents.end() ||
            snapshot.session.active != ticket.document_id || document->revision != ticket.revision ||
            current_artwork().history_generation() != ticket.history_generation || timeline_model->frame() != ticket.frame ||
            current_artwork().selected() != ticket.selected_layer || current_artwork().layer_mask_selected() ||
            shape_presets.generation != ticket.catalog_generation) {
            pending_shape_definition.reset(); main->shape_preset_open.set(false);
            status("The document, selected path or shape catalog changed; request the operation again"); return;
        }
        const auto raw = main->shape_preset_name.get();
        const auto first = raw.find_first_not_of(" \t\r\n"), last = raw.find_last_not_of(" \t\r\n");
        if (first == std::string::npos || last - first + 1 > 1024) {
            main->shape_preset_error.set("Enter a shape name"); return;
        }
        auto captured = capture_custom_shape({current_artwork().document(), ticket.selected_layer,
            static_cast<FrameIndex>(ticket.frame), CustomShapePresetLimits::paths, CustomShapePresetLimits::commands});
        if (!captured) { main->shape_preset_error.set(captured.error()); return; }
        std::string id;
        for (std::size_t number = 1; number <= CustomShapePresetLimits::entries + 1; ++number) {
            auto candidate = "shape-" + std::to_string(number);
            if (std::ranges::none_of(shape_presets.entries, [&](const auto& entry) { return entry.id == candidate; })) {
                id = std::move(candidate); break;
            }
        }
        if (id.empty()) { main->shape_preset_error.set("The shape catalog is full"); return; }
        CustomShapePresetSessionRequest request;
        request.operation = CustomShapePresetSessionOperation::define;
        request.expected_generation = ticket.catalog_generation;
        request.entry = {id, raw.substr(first, last - first + 1), std::move(*captured)};
        const auto saved = execute_custom_shape_preset_session(shape_presets, request);
        if (!saved) { main->shape_preset_error.set(saved.error()); return; }
        pending_shape_definition.reset(); main->shape_preset_open.set(false);
        select_saved_shape(saved->id, saved->generation);
        status("Shape preset saved");
    }

    // The store is explicitly owned by this window. An unreadable or newer
    // format disables persistence instead of overwriting data it cannot read.
    void load_recent_documents()
    {
        RecentStoreRequest request;
        request.store = std::filesystem::absolute(directory / "recent-documents.json");
        auto loaded = execute_recent_store(request);
        if (!loaded) { report_error(loaded.error()); return; }
        WorkspaceRequest restore;
        restore.operation = WorkspaceOperation::restore_recent;
        restore.recent = loaded->paths;
        auto result = execute_document_workspace(document_workspace, restore);
        if (!result.error.empty() || result.session.status != ii::document::Status::ok) {
            report_error(result.error.empty() ? "Cannot restore recent documents" : result.error);
            return;
        }
        recent_store = std::move(*loaded);
    }

    // Project a single owner-thread catalog to every desktop menu backend.
    // A delayed menu callback rechecks both the catalog generation and the
    // active document before it is allowed to enter the normal action route.
    void project_pixel_ratio_menu()
    {
        if (global_menu_items.empty()) return;
        const auto& ratio = current_artwork().document().pixelAspectRatio;
        const bool ready = !placeholder && !pending_document_effect && !pending_save_replacement;
        const auto data_pages=measurement_data_points.entries.empty() ? 1 :
            1+(measurement_data_points.entries.size()-1)/measurement_data_point_page_size;
        measurement_data_point_page=std::min(measurement_data_point_page,data_pages-1);
        const auto data_generation=measurement_data_points.generation;
        const auto data_owner=weak_from_this();
        if (!project_measurement_data_point_menu(global_menu_items,measurement_data_points,ready,
                measurement_data_point_page,[data_owner,data_generation](std::string id) {
                    if (auto owner=data_owner.lock();owner && owner->host && !owner->closed) {
                        const auto queued=owner->host->executor().post([data_owner,data_generation,id=std::move(id)] {
                            if (auto state=data_owner.lock();state && !state->closed) {
                                if (state->placeholder || state->pending_document_effect || state->pending_save_replacement ||
                                    state->measurement_data_points.generation!=data_generation) {
                                    state->status("The data point preset list or document changed; choose again"); return;
                                }
                                MeasurementDataPointRequest request;
                                request.operation=MeasurementDataPointOperation::select;
                                request.expected_generation=data_generation; request.preset.id=id;
                                const auto selected=execute_measurement_data_points(state->measurement_data_points,request);
                                if (!selected) {state->report_error(selected.error()); return;}
                                state->publish_pixel_ratio_menu();
                                state->status("Measurement data point preset selected");
                            }
                        });
                        if (!queued) owner->report_error("Cannot select the measurement data point preset");
                    }
                },[data_owner,data_generation](std::size_t page) {
                    if (auto owner=data_owner.lock();owner && owner->host && !owner->closed) {
                        const auto queued=owner->host->executor().post([data_owner,data_generation,page] {
                            if (auto state=data_owner.lock();state && !state->closed &&
                                state->measurement_data_points.generation==data_generation) {
                                state->measurement_data_point_page=page; state->publish_pixel_ratio_menu();
                            }
                        });
                        if (!queued) owner->report_error("Cannot change the data point preset page");
                    }
                })) {report_error("Cannot update the measurement data point menu");return;}
        const auto scale_pages=measurement_scales.entries.empty() ? 1 :
            1+(measurement_scales.entries.size()-1)/measurement_scale_page_size;
        measurement_scale_page=std::min(measurement_scale_page,scale_pages-1);
        const auto scale_generation=measurement_scales.generation;
        const auto scale_target=current_artwork().recovery();
        const auto scale_owner=weak_from_this();
        if (!project_measurement_scale_menu(global_menu_items,measurement_scales,
                current_artwork().document().measurementScale,ready,measurement_scale_page,
                [scale_owner,scale_generation,scale_target](std::string id) {
                    if (auto owner=scale_owner.lock();owner && owner->host && !owner->closed) {
                        const auto queued=owner->host->executor().post([scale_owner,scale_generation,scale_target,id=std::move(id)] {
                            if (auto state=scale_owner.lock();state && !state->closed) {
                                if (state->measurement_scales.generation!=scale_generation ||
                                    state->current_artwork().recovery()!=scale_target) {
                                    state->status("The document or measurement scale list changed; choose again");return;
                                }
                                state->pending_measurement_scale_selection=id;
                                state->act(Action::measurement_scale_catalog_apply);
                            }
                        });
                        if (!queued) owner->report_error("Cannot apply the measurement scale");
                    }
                },[scale_owner,scale_generation](std::size_t page) {
                    if (auto owner=scale_owner.lock();owner && owner->host && !owner->closed) {
                        const auto queued=owner->host->executor().post([scale_owner,scale_generation,page] {
                            if (auto state=scale_owner.lock();state && !state->closed &&
                                state->measurement_scales.generation==scale_generation) {
                                state->measurement_scale_page=page;state->publish_pixel_ratio_menu();
                            }
                        });
                        if (!queued) owner->report_error("Cannot change the measurement scale page");
                    }
                })) {report_error("Cannot update the measurement scale menu");return;}
        PixelRatioMenuState state{pixel_ratios.loaded ? pixel_ratios.entries : pixel_ratios.defaults,
                                  ratio.numerator, ratio.denominator, ready, ready && pixel_ratios.loaded};
        state.page_size = pixel_ratio_menu_page_size;
        const auto pages = state.entries.empty() ? 1 : 1 + (state.entries.size() - 1) / state.page_size;
        pixel_ratio_menu_page = std::min(pixel_ratio_menu_page, pages - 1);
        state.page = pixel_ratio_menu_page;
        const auto reserve = document_menu_reserved_capacity(global_menu_items);
        const auto measurement_reserve = measurement_scale_reserved_capacity(global_menu_items);
        const auto data_reserve = measurement_data_point_reserved_capacity(global_menu_items);
        if (!reserve || !measurement_reserve || !data_reserve) { report_error("Cannot reserve dynamic menu capacity"); return; }
        state.reserved_menu_items = *reserve + *measurement_reserve + *data_reserve;
        const auto generation = pixel_ratios.generation;
        const auto weak = weak_from_this();
        if (!update_pixel_ratio_menu(global_menu_items, state, [weak, generation](std::string id) {
            if (auto owner = weak.lock(); owner && owner->host && !owner->closed) {
                const auto target = owner->current_artwork().recovery();
                const auto queued = owner->host->executor().post([weak, generation, target, id = std::move(id)] {
                    if (auto current = weak.lock(); current && !current->closed) {
                        if (current->pixel_ratios.generation != generation || current->current_artwork().recovery() != target) {
                            current->status("The document or pixel ratio list changed; choose again"); return;
                        }
                        current->pending_pixel_ratio_selection = id;
                        current->act(Action::pixel_aspect_catalog_apply);
                    }
                });
                if (!queued) owner->report_error("Cannot apply the pixel ratio");
            }
        }, [weak, generation](std::size_t page) {
            if (auto owner = weak.lock(); owner && owner->host && !owner->closed) {
                const auto queued = owner->host->executor().post([weak, generation, page] {
                    if (auto current = weak.lock(); current && !current->closed && current->pixel_ratios.generation == generation) {
                        current->pixel_ratio_menu_page = page;
                        current->publish_pixel_ratio_menu();
                    }
                });
                if (!queued) owner->report_error("Cannot change the pixel ratio menu page");
            }
        })) report_error("Cannot update the pixel ratio menu");
    }

    void publish_pixel_ratio_menu()
    {
        project_pixel_ratio_menu();
        if (main) main->global_menu.replace(global_menu_items);
        if (host) install_menu();
    }

    // A missing file means documented defaults. An unreadable or newer file
    // leaves it untouched and disables catalog changes for this window.
    void load_pixel_ratios()
    {
        auto loaded = execute_pixel_ratio_session(pixel_ratios, {});
        if (!loaded) report_error("Cannot load pixel ratios: " + loaded.error());
        publish_pixel_ratio_menu();
    }

    // Validate the resulting full menu before writing the settings file.
    // This uses the same detached catalog proposal as the session, so a
    // platform menu limit cannot leave a newly saved preset inaccessible.
    std::expected<void, std::string> preflight_pixel_ratio_change(const PixelRatioSessionRequest& request)
    {
        if (!pixel_ratios.loaded || request.expected_generation != pixel_ratios.generation)
            return std::unexpected("The pixel ratio list changed; request the operation again");
        PixelRatioRequest proposed;
        switch (request.operation) {
        case PixelRatioSessionOperation::define: proposed.operation = PixelRatioOperation::define; break;
        case PixelRatioSessionOperation::erase: proposed.operation = PixelRatioOperation::erase; break;
        case PixelRatioSessionOperation::reset_append: proposed.operation = PixelRatioOperation::reset_append; break;
        case PixelRatioSessionOperation::reset_replace: proposed.operation = PixelRatioOperation::reset_replace; break;
        default: return std::unexpected("Unsupported pixel ratio menu change");
        }
        proposed.id = request.id; proposed.name = request.name; proposed.factor = request.factor;
        const auto ratio = current_artwork().document().pixelAspectRatio;
        PixelRatioMenuState menu{pixel_ratios.entries, ratio.numerator, ratio.denominator, true, true};
        menu.page_size = pixel_ratio_menu_page_size;
        menu.page = pixel_ratio_menu_page;
        const auto reserve = document_menu_reserved_capacity(global_menu_items);
        const auto measurement_reserve = measurement_scale_reserved_capacity(global_menu_items);
        const auto data_reserve = measurement_data_point_reserved_capacity(global_menu_items);
        if (!reserve || !measurement_reserve || !data_reserve) return std::unexpected("Cannot reserve dynamic menu capacity");
        menu.reserved_menu_items = *reserve + *measurement_reserve + *data_reserve;
        return preflight_pixel_ratio_menu_change(global_menu_items, menu, pixel_ratios.defaults, proposed);
    }

    void request_custom_pixel_ratio()
    {
        if (!main || !pixel_ratios.loaded || pending_pixel_ratio_custom || pending_pixel_ratio_reset) return;
        pending_pixel_ratio_custom = pixel_ratios.generation;
        const auto ratio = current_artwork().document().pixelAspectRatio;
        main->pixel_ratio_name.set("");
        main->pixel_ratio_factor.set(ii::core::format_decimal(double(ratio.numerator) / ratio.denominator));
        main->pixel_ratio_error.set("");
        main->pixel_ratio_custom_open.set(true);
    }

    // The name and factor remain view-owned until a checked settings write
    // succeeds. The locally generated identity is explicit and collision-free
    // in both the current and default catalog snapshots.
    void finish_custom_pixel_ratio(bool confirm)
    {
        if (!main || !pending_pixel_ratio_custom) return;
        if (!confirm) { pending_pixel_ratio_custom.reset(); main->pixel_ratio_custom_open.set(false); return; }
        if (!test && !license.local_edits_allowed()) {
            pending_pixel_ratio_custom.reset(); main->pixel_ratio_custom_open.set(false);
            status("Sign in to verify your Congregation license"); return;
        }
        const auto trim = [](std::string value) {
            const auto first = value.find_first_not_of(" \t\r\n"), last = value.find_last_not_of(" \t\r\n");
            return first == std::string::npos ? std::string{} : value.substr(first, last - first + 1);
        };
        PixelRatioSessionRequest request;
        request.operation = PixelRatioSessionOperation::define;
        request.expected_generation = *pending_pixel_ratio_custom;
        request.name = trim(main->pixel_ratio_name.get());
        request.factor = trim(main->pixel_ratio_factor.get());
        for (std::uint64_t serial = 1;; ++serial) {
            request.id = "custom-pixel-ratio-" + std::to_string(serial);
            const auto used = [&](const PixelRatioEntry& value) { return value.id == request.id; };
            if (!std::ranges::any_of(pixel_ratios.entries, used) && !std::ranges::any_of(pixel_ratios.defaults, used)) break;
            if (serial == std::numeric_limits<std::uint64_t>::max()) {
                main->pixel_ratio_error.set("Cannot allocate a pixel ratio identity"); return;
            }
        }
        if (auto valid = preflight_pixel_ratio_change(request); !valid) {
            main->pixel_ratio_error.set(valid.error()); return;
        }
        auto saved = execute_pixel_ratio_session(pixel_ratios, request);
        if (!saved) { main->pixel_ratio_error.set(saved.error()); return; }
        pending_pixel_ratio_custom.reset(); main->pixel_ratio_custom_open.set(false);
        publish_pixel_ratio_menu(); status("Pixel ratio saved");
    }

    // Removing a preset never edits document metadata. The generation ticket
    // rejects a row retained by an older native or LVUI menu snapshot.
    void delete_pixel_ratio(std::string id, std::uint64_t generation)
    {
        if (closed || pending_pixel_ratio_custom || pending_pixel_ratio_reset ||
            pending_document_effect || pending_save_replacement) return;
        if (!test && !license.local_edits_allowed()) { status("Sign in to verify your Congregation license"); return; }
        PixelRatioSessionRequest request;
        request.operation = PixelRatioSessionOperation::erase;
        request.expected_generation = generation; request.id = std::move(id);
        auto saved = execute_pixel_ratio_session(pixel_ratios, request);
        if (!saved) { report_error(saved.error()); return; }
        publish_pixel_ratio_menu(); status("Pixel ratio deleted");
    }

    void show_pixel_ratio_delete_choices()
    {
        if (!main || !view || !host || closed || !pixel_ratios.loaded) return;
        std::vector<ui::GlobalApplicationMenu::Entry> choices;
        const auto generation = pixel_ratios.generation;
        const auto weak = weak_from_this();
        const auto pages = pixel_ratios.entries.empty() ? 1 : 1 + (pixel_ratios.entries.size() - 1) / pixel_ratio_menu_page_size;
        pixel_ratio_menu_page = std::min(pixel_ratio_menu_page, pages - 1);
        const auto first = pixel_ratio_menu_page * pixel_ratio_menu_page_size;
        const auto end = std::min(pixel_ratios.entries.size(), first + pixel_ratio_menu_page_size);
        for (std::size_t index = first; index < end; ++index) {
            const auto& preset = pixel_ratios.entries[index];
            auto row = std::make_shared<ui::GlobalApplicationMenuEntry>();
            row->id = "pixel-ratio-delete-entry-" + std::to_string(index); row->label = preset.name;
            row->command = [weak, generation, id = preset.id] {
                if (auto owner = weak.lock(); owner && owner->host && !owner->closed) {
                    const auto queued = owner->host->executor().post([weak, generation, id] {
                        if (auto current = weak.lock()) current->delete_pixel_ratio(id, generation);
                    });
                    if (!queued) owner->report_error("Cannot delete the pixel ratio");
                }
            };
            choices.push_back(std::move(row));
        }
        if (choices.empty()) { status("There are no pixel ratios to delete"); return; }
        // Page commands retain only a generation and index; reopening happens
        // on the owner executor after the current popup has closed.
        const auto add_page = [&](std::string id, std::string label, std::size_t target) {
            auto row = std::make_shared<ui::GlobalApplicationMenuEntry>();
            row->id = std::move(id); row->label = std::move(label);
            row->command = [weak, generation, target] {
                if (auto owner = weak.lock(); owner && owner->host && !owner->closed) {
                    const auto queued = owner->host->executor().post([weak, generation, target] {
                        if (auto current = weak.lock(); current && !current->closed && current->pixel_ratios.generation == generation) {
                            current->pixel_ratio_menu_page = target;
                            current->publish_pixel_ratio_menu();
                            current->show_pixel_ratio_delete_choices();
                        }
                    });
                    if (!queued) owner->report_error("Cannot change the pixel ratio delete page");
                }
            };
            choices.push_back(std::move(row));
        };
        if (pixel_ratio_menu_page > 0) add_page("pixel-ratio-delete-previous", "Previous Pixel Ratios", pixel_ratio_menu_page - 1);
        if (pixel_ratio_menu_page + 1 < pages) add_page("pixel-ratio-delete-next", "Next Pixel Ratios", pixel_ratio_menu_page + 1);
        main->pixel_ratio_delete_choices.set(std::move(choices));
        auto popup = view->widgets().find("pixel-ratio-delete-menu");
        if (!popup) { report_error("Cannot show pixel ratios"); return; }
        if (auto opened = popup->open_at(Metric::space16, Metric::space40); !opened)
            report_error(opened.error().message);
    }

    void request_pixel_ratio_reset()
    {
        if (!main || !pixel_ratios.loaded || pending_pixel_ratio_custom || pending_pixel_ratio_reset) return;
        pending_pixel_ratio_reset = pixel_ratios.generation;
        main->pixel_ratio_reset_open.set(true);
    }

    void finish_pixel_ratio_reset(std::optional<PixelRatioSessionOperation> operation)
    {
        if (!main || !pending_pixel_ratio_reset) return;
        const auto generation = *pending_pixel_ratio_reset;
        pending_pixel_ratio_reset.reset(); main->pixel_ratio_reset_open.set(false);
        if (!operation) return;
        if (!test && !license.local_edits_allowed()) { status("Sign in to verify your Congregation license"); return; }
        PixelRatioSessionRequest request;
        request.operation = *operation; request.expected_generation = generation;
        if (auto valid = preflight_pixel_ratio_change(request); !valid) { report_error(valid.error()); return; }
        auto saved = execute_pixel_ratio_session(pixel_ratios, request);
        if (!saved) { report_error(saved.error()); return; }
        publish_pixel_ratio_menu(); status("Pixel ratios restored");
    }

    // FileProvider's checked publication preserves another process's update.
    // A conflict is reported once and later writes stay disabled this session.
    void persist_recent_documents(const std::vector<std::string>& paths)
    {
        if (!recent_store || recent_store->paths == paths) return;
        RecentStoreRequest request;
        request.operation = RecentStoreOperation::write;
        request.store = std::filesystem::absolute(directory / "recent-documents.json");
        request.paths = paths;
        request.original = recent_store->original;
        auto saved = execute_recent_store(request);
        if (!saved) {
            recent_store.reset();
            report_error("Cannot update recent documents: " + saved.error());
            return;
        }
        recent_store = std::move(*saved);
    }

    // An unsaved duplicate has a display name but intentionally no path.
    // Existing files are always labeled from the actual opened path.
    std::string document_display_name(const ii::document::Document& document) const
    {
        if (!document.path.empty()) return path_text(native_path(document.path).filename());
        const auto owner = std::ranges::find(document_workspace.documents, document.id, &WorkspaceDocument::id);
        return owner != document_workspace.documents.end() && !owner->display_name.empty()
            ? owner->display_name : std::string{"Untitled"};
    }

    // Project the same value snapshot to both native and LVUI menu owners.
    // Captured callbacks hold only a weak window and copied IDs or paths.
    void refresh_document_menus(const ii::document::Result& session_state)
    {
        if (!main || global_menu_items.empty()) return;
        DocumentMenuState menu;
        menu.recent = session_state.recent;
        menu.busy = session_state.effect.kind != ii::document::EffectKind::none;
        for (const auto& document : session_state.documents) {
            auto title = document_display_name(document);
            if (title.empty()) title = document.id;
            if (document.dirty) title += " •";
            menu.documents.push_back({document.id, std::move(title), document.id == session_state.active});
        }
        const auto page_count = menu.documents.empty() ? 1 : 1 + (menu.documents.size() - 1) / document_menu_page_size;
        document_menu_page = std::min(document_menu_page, page_count - 1);
        menu.document_page = document_menu_page;
        const auto recent_pages = menu.recent.empty() ? 1 : 1 + (menu.recent.size() - 1) / document_menu_page_size;
        recent_menu_page = std::min(recent_menu_page, recent_pages - 1);
        menu.recent_page = recent_menu_page;
        const auto weak = weak_from_this();
        if (!update_document_menu(global_menu_items, menu,
                [weak](std::string path) { if (auto owner = weak.lock()) owner->open_document_path(native_path(path)); },
                [weak](std::string id) { if (auto owner = weak.lock()) owner->activate_document(std::move(id)); },
                [weak](std::size_t page) {
                    if (auto owner = weak.lock(); owner && owner->host && !owner->closed) {
                        const auto queued = owner->host->executor().post([weak, page] {
                            if (auto current = weak.lock(); current && !current->closed && !current->pending_document_effect) {
                                current->document_menu_page = page;
                                current->refresh_document_menus(execute_document_workspace(current->document_workspace, {}).session);
                            }
                        });
                        if (!queued) owner->report_error("Cannot change the document menu page");
                    }
                }, [weak](std::size_t page) {
                    if (auto owner = weak.lock(); owner && owner->host && !owner->closed) {
                        const auto queued = owner->host->executor().post([weak, page] {
                            if (auto current = weak.lock(); current && !current->closed && !current->pending_document_effect) {
                                current->recent_menu_page = page;
                                current->refresh_document_menus(execute_document_workspace(current->document_workspace, {}).session);
                            }
                        });
                        if (!queued) owner->report_error("Cannot change the recent document menu page");
                    }
                })) {
            report_error("Cannot update the document menus");
            return;
        }
        const bool available = !menu.busy && !menu.documents.empty();
        (void)set_menu_command_state(global_menu_items,"script-browse","Browse…",
                                     available && !placeholder && script_policy.has_value() && !script_pending);
        (void)set_menu_command_state(global_menu_items,"import-notes","Notes…",
                                     available && !placeholder && !note_import_pending);
#if CONGREGATION_LAYER_SLICE_API
        (void)set_menu_command_state(global_menu_items,"script-delete-empty-layers","Delete All Empty Layers",available && !placeholder);
        (void)set_menu_command_state(global_menu_items,"script-flatten-layer-effects","Flatten All Layer Effects",available && !placeholder);
        (void)set_menu_command_state(global_menu_items,"script-flatten-masks","Flatten All Masks",available && !placeholder);
#endif
        configure_paste_special_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, available && !placeholder, current_artwork().has_selection());
        configure_immediate_adjustments_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, available && !placeholder);
        const bool brush_available = available && brush_presets.loaded && !placeholder && current_artwork().has_selection();
        (void)set_menu_command_state(global_menu_items, "define-brush-preset", "Define Brush Preset…", brush_available);
        published_brush_available = brush_available;
        const bool pattern_available = available && pattern_presets.loaded && !placeholder &&
            (current_artwork().has_selection() || current_artwork().document().canvasMode == CanvasMode::Finite);
        (void)set_menu_command_state(global_menu_items, "define-pattern", "Define Pattern…", pattern_available);
        published_pattern_available = pattern_available;
        const bool shape_available = available && custom_shape_available();
        configure_custom_shape_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, shape_available);
        published_shape_available = shape_available;
        const bool rasterize_available = available && rasterize_shape_available();
        configure_rasterize_shape_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, rasterize_available);
        published_rasterize_shape_available = rasterize_available;
        const bool video_available = available && rasterize_video_available();
        configure_rasterize_video_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, video_available);
        published_rasterize_video_available = video_available;
        const bool vector_mask_available = available && rasterize_vector_mask_available();
        configure_rasterize_vector_mask_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, vector_mask_available);
        published_rasterize_vector_mask_available = vector_mask_available;
        const std::array<bool,4> content_available{
            available && rasterize_content_available(LayerRasterizationMode::fill_content),
            available && rasterize_content_available(LayerRasterizationMode::smart_object),
            available && rasterize_content_available(LayerRasterizationMode::selected),
            available && rasterize_content_available(LayerRasterizationMode::all)};
        const bool type_available=available && rasterize_content_available(LayerRasterizationMode::type);
        configure_rasterize_content_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },content_available,type_available);
        published_rasterize_content_available=content_available;
        published_rasterize_type_available=type_available;
        (void)set_menu_command_state(global_menu_items, "close", "Close", available);
        (void)set_menu_command_state(global_menu_items, "close-all", "Close All", available);
        (void)set_menu_command_state(global_menu_items, "close-others", "Close Others", available && menu.documents.size() > 1);
#if CONGREGATION_DESKTOP_PRINT
        (void)set_menu_command_state(global_menu_items, "print-one-copy", "Print One Copy", available && !print_pending);
#endif
#if CONGREGATION_DESKTOP_SEMANTIC
        configure_semantic_selection_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, available && !semantic_pending && !placeholder && bool(semantic_selection_ticket()));
        const bool object_available=available && object_mask_available();
        configure_object_mask_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },object_available);
        published_object_mask_available=object_available;
        const bool defringe=available && defringe_available();
        configure_defringe_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },defringe);
        published_defringe_available=defringe;
#endif
        project_pixel_ratio_menu();
        main->global_menu.replace(global_menu_items);
        if (host) install_menu();
    }

    // A new monotonically increasing local ID is never a path or a global
    // handle. Exhaustion is reported rather than reusing an existing ID.
    std::string allocate_document_id()
    {
        if (next_document_id == std::numeric_limits<std::uint64_t>::max()) return {};
        return "document-" + std::to_string(++next_document_id);
    }

    // The controller returns closed owners until the borrowed canvas has been
    // rebound. If presentation fails before rebinding, retain those owners so
    // no pointer can outlive its storage and surface the failure to the user.
    WorkspaceResult transition_document(const WorkspaceRequest& request)
    {
        const bool cancellation = (request.operation == WorkspaceOperation::decide && request.decision == ii::document::Decision::cancel) ||
            (request.operation == WorkspaceOperation::complete && request.outcome != ii::document::Outcome::success);
        const bool modifies_binding = !cancellation && request.operation != WorkspaceOperation::snapshot &&
            request.operation != WorkspaceOperation::synchronize && request.operation != WorkspaceOperation::mark_saved &&
            request.operation != WorkspaceOperation::restore_recent &&
            !(request.operation == WorkspaceOperation::save && request.token == 0);
        if (modifies_binding && session.state != CanvasSession::State::idle) {
            auto result = execute_document_workspace(document_workspace, {});
            result.error = "End the current collaboration before changing documents";
            return result;
        }
        auto* previous = active_artwork;
        auto result = execute_document_window(document_workspace, request, canvas, *empty_artwork, active_artwork);
        if (active_artwork != previous) {
            bind_artwork(*active_artwork);
            placeholder = active_artwork == empty_artwork.get();
            startup_pending = false;
            storage_error = placeholder ? "Open or create a document" : std::string{};
            ++selection_document_generation;
            layer_selection_anchor.clear();
            set_selected_group({});
            {
                applying_document_timing = true;
                const ScopeExit release([&] { applying_document_timing = false; });
                timeline_model->playing(false);
                timeline_model->scrub(0);
            }
            refresh();
            detached_documents.clear();
        } else if (!result.error.empty() && !result.closed_documents.empty()) {
            detached_documents.reserve(detached_documents.size() + result.closed_documents.size());
            for (auto& document : result.closed_documents) detached_documents.push_back(std::move(document));
            result.closed_documents.clear();
        }
        persist_recent_documents(result.session.recent);
        refresh_document_menus(result.session);
        return result;
    }

    // Transfer the existing startup/recovery owner without moving the object
    // itself, so the already mounted canvas keeps a valid borrow. Recovery is
    // dirty and is deliberately not recorded as an original recent document.
    void adopt_startup_document()
    {
        if (!bootstrap_artwork || placeholder || startup_pending || !document_workspace.documents.empty()) return;
        WorkspaceRequest request;
        request.operation = WorkspaceOperation::adopt;
        request.id = allocate_document_id();
        request.adopted_artwork = &bootstrap_artwork;
        request.adopted_dirty = true;
        if (!initial_file.empty() && !current_artwork().opened_source().empty()) {
            request.path = std::filesystem::absolute(initial_file);
            request.adopted_dirty = false;
        }
        auto result = execute_document_window(document_workspace, request, canvas, *empty_artwork, active_artwork);
        if (!result.error.empty() || result.session.status != ii::document::Status::ok) {
            report_error(result.error.empty() ? "Cannot register the initial document" : result.error);
            return;
        }
        persist_recent_documents(result.session.recent);
        refresh_document_menus(result.session);
    }

    bool prepare_empty_document_window()
    {
        if (!document_workspace.documents.empty() || active_artwork == empty_artwork.get()) return true;
        if (!placeholder || !canvas.switch_document(*empty_artwork)) return false;
        active_artwork = empty_artwork.get();
        bootstrap_artwork.reset();
        bind_artwork(*active_artwork);
        startup_pending = false;
        storage_error = "Open or create a document";
        (void)startup_retry.cancel();
        return true;
    }

    void open_document_path(const std::filesystem::path& path, std::string format = {})
    {
        if (!prepare_empty_document_window()) { status("Finish the current canvas interaction first"); return; }
        WorkspaceRequest request;
        request.operation = format.empty() ? WorkspaceOperation::open : WorkspaceOperation::open_as;
        request.format = std::move(format);
        request.id = allocate_document_id();
        request.path = path;
        auto result = transition_document(request);
        if (!result.error.empty()) report_error(result.error);
        else if (result.session.status != ii::document::Status::ok) report_error("The document could not be opened");
        else {
            std::string message = "Document opened";
            for (const auto& warning : result.warnings) message += " — " + warning;
            status(message);
        }
    }

    // Open As offers the SDK's current readable formats without deriving the
    // decoder from the selected filename. The host owns the asynchronous file
    // selection; cancellation and a stale window leave every document intact.
    void choose_open_as_file(std::string format)
    {
        if (!host || closed || pending_document_effect || pending_save_replacement) return;
        auto label = format;
        std::ranges::transform(label, label.begin(), [](unsigned char value) { return static_cast<char>(std::toupper(value)); });
        ii::gui::FileDialogOptions options;
        options.mode = ii::gui::FileDialogMode::open;
        options.title = "Open as " + label;
        // Do not filter by extension: a differently named file is precisely
        // why an explicit decoder can be needed.
        const auto weak = weak_from_this();
        auto selected = host->choose_file(std::move(options), [weak, format = std::move(format)](auto choice) {
            const auto owner = weak.lock();
            if (!owner || owner->closed) return;
            if (!choice) { owner->report_error(choice.error().message); return; }
            if (choice->canceled || choice->paths.empty()) return;
            owner->open_document_path(std::filesystem::absolute(native_path(choice->paths.front())), format);
        });
        if (!selected) report_error(selected.error().message);
    }

    // The list is projected from actual SDK capabilities and belongs to this
    // window. Each weak callback carries only the chosen format, then posts
    // the native chooser after the LVUI menu has retired its current row.
    void show_open_as_formats()
    {
        if (!main || !view || !host || closed) return;
        std::vector<ui::GlobalApplicationMenu::Entry> choices;
        std::set<std::string> seen;
        const auto weak = weak_from_this();
        const auto append = [&](std::string format) {
            if (format.empty() || !seen.insert(format).second) return;
            auto row = std::make_shared<ui::GlobalApplicationMenuEntry>();
            row->id = format;
            row->label = format;
            std::ranges::transform(row->label, row->label.begin(),
                [](unsigned char value) { return static_cast<char>(std::toupper(value)); });
            row->command = [weak, format = std::move(format)] {
                if (auto owner = weak.lock(); owner && owner->host && !owner->closed) {
                    const auto queued = owner->host->executor().post([weak, format] {
                        if (auto current = weak.lock(); current && !current->closed) current->choose_open_as_file(format);
                    });
                    if (!queued) owner->report_error("Cannot open the file chooser");
                }
            };
            choices.push_back(std::move(row));
        };
        append("iisc");
        for (const auto& capability : iiSharedCanvas::layeredDocumentFormats()) if (capability.canRead) append(capability.name);
        for (const auto& capability : iiSharedCanvas::bitmapFormats()) if (capability.canRead) append(capability.name);
        main->open_as_formats.set(std::move(choices));
        auto popup = view->widgets().find("open-as-format-menu");
        if (!popup) { report_error("Cannot show available document formats"); return; }
        auto opened = popup->open_at(Metric::space16, Metric::space40);
        if (!opened) report_error(opened.error().message);
    }

    void activate_document(std::string id)
    {
        WorkspaceRequest request;
        request.operation = WorkspaceOperation::activate;
        request.id = std::move(id);
        auto result = transition_document(request);
        if (!result.error.empty()) report_error(result.error);
        else if (result.session.status != ii::document::Status::ok) report_error("The document is no longer available");
    }

    // Eligibility reads only the owner-thread state. Exact scan geometry and
    // selection validation remain the workspace's responsibility at execution.
    bool scanned_photo_available() {
        if (video_import_interacting() || pending_duplicate || session.state!=CanvasSession::State::idle ||
            !timeline_model || timeline_model->frame()<0 || current_artwork().recovery().empty() ||
            document_workspace.active_index>=document_workspace.documents.size() ||
            active_workspace_artwork(document_workspace)!=active_artwork) return false;
        const auto& document=current_artwork().document();
        return document.canvasMode==CanvasMode::Finite && document.artboards.empty() &&
            document.extent.width>0 && document.extent.height>0 && document.pixelAspectRatio.numerator!=0 &&
            document.pixelAspectRatio.numerator==document.pixelAspectRatio.denominator &&
            editing_frame()<document.timeline.frameCount;
    }

    // Read the replaceable resource and prepare a revision-bound batch on the
    // window thread. The workspace publishes all resulting owners together;
    // no modal, user file write or borrowed document survives this call.
    void split_scanned_photo_documents() {
        if (!scanned_photo_available()) { status("Open a supported scan and finish the current interaction"); return; }
        try {
            const auto bytes=iiFileProvider::native::File::read(scanned_photo_resource_directory/"scanned-photo-policy.json",64U*1024U);
            const auto policy=parse_scanned_photo_policy(bytes);
            if (!policy) { report_error(std::string(policy.error())); return; }
            WorkspaceRequest sync;sync.operation=WorkspaceOperation::synchronize;
            const auto current=transition_document(sync);
            if (!current.error.empty()) { report_error(current.error); return; }
            const auto source=std::ranges::find(current.session.documents,current.session.active,&ii::document::Document::id);
            if (source==current.session.documents.end() || !scanned_photo_available()) {
                status("The scan document is no longer available"); return;
            }
            WorkspaceRequest request;request.operation=WorkspaceOperation::split_scanned_photos;
            request.id=allocate_document_id();request.source_id=source->id;request.expected_revision=source->revision;
            request.display_name=source->path.empty() ? document_display_name(*source) : path_text(native_path(source->path).stem());
            if (request.display_name.empty()) request.display_name=document_display_name(*source);
            request.frame=editing_frame();request.scanned_photo_limits=*policy;
            if (request.id.empty()) { report_error("Cannot allocate photograph document identities"); return; }
            const auto result=transition_document(request);
            if (!result.error.empty()) report_error(result.error);
            else if (result.session.status!=ii::document::Status::ok) status("The scan changed; try again");
            else status("Photographs separated into new documents");
        } catch (const std::exception&) {
            report_error("Cannot read the scan separation policy");
        }
    }

    // Capture the exact active source and session revision before presenting
    // the two simple choices. No copy, file or recent entry exists yet.
    void request_image_duplicate()
    {
        if (!main || pending_duplicate) return;
        if (placeholder || session.state != CanvasSession::State::idle || canvas.interaction_active() ||
            canvas.crop_active() || canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active()) {
            status("Finish the current interaction or collaboration first"); return;
        }
        WorkspaceRequest request; request.operation = WorkspaceOperation::synchronize;
        const auto state = transition_document(request);
        if (!state.error.empty()) { report_error(state.error); return; }
        const auto document = std::ranges::find(state.session.documents, state.session.active, &ii::document::Document::id);
        if (document == state.session.documents.end()) { status("Open a document before duplicating it"); return; }
        pending_duplicate = DuplicateTicket{document->id, document->revision};
        auto name = document->path.empty() ? document_display_name(*document) : path_text(native_path(document->path).stem());
        if (name.empty()) name = document_display_name(*document);
        main->duplicate_name.set(name + " copy");
        main->duplicate_error.set("");
        main->duplicate_merged.set(false);
        main->duplicate_dialog_open.set(true);
    }

    // The caller owns both the source ticket and the UI. A changed source,
    // current interaction or failed detached copy never publishes a document.
    void finish_image_duplicate(bool confirm)
    {
        if (!main || !pending_duplicate) return;
        if (!confirm) {
            pending_duplicate.reset(); main->duplicate_dialog_open.set(false); return;
        }
        if (!test && !license.local_edits_allowed()) {
            pending_duplicate.reset(); main->duplicate_dialog_open.set(false);
            status("Sign in to verify your Congregation license"); return;
        }
        const bool interacting = placeholder || session.state != CanvasSession::State::idle || canvas.interaction_active() ||
            canvas.crop_active() || canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active();
        WorkspaceRequest sync; sync.operation = WorkspaceOperation::synchronize;
        const auto current = transition_document(sync);
        const auto metadata = std::ranges::find(current.session.documents, pending_duplicate->source_id, &ii::document::Document::id);
        if (interacting || !current.error.empty() || metadata == current.session.documents.end() ||
            current.session.active != pending_duplicate->source_id || metadata->revision != pending_duplicate->revision) {
            pending_duplicate.reset(); main->duplicate_dialog_open.set(false);
            status("The source document changed; request duplication again"); return;
        }
        const auto raw = main->duplicate_name.get();
        const auto first = raw.find_first_not_of(" \t\r\n"), last = raw.find_last_not_of(" \t\r\n");
        if (first == std::string::npos || last - first + 1 > 1024) {
            main->duplicate_error.set("Enter a name for the duplicate"); return;
        }
        WorkspaceRequest request;
        request.operation = WorkspaceOperation::duplicate;
        request.id = allocate_document_id(); request.source_id = pending_duplicate->source_id;
        request.expected_revision = pending_duplicate->revision;
        request.display_name = raw.substr(first, last - first + 1); request.merge_visible = main->duplicate_merged.get();
        auto result = transition_document(request);
        if (!result.error.empty()) { main->duplicate_error.set(result.error); return; }
        if (result.session.status != ii::document::Status::ok) {
            pending_duplicate.reset(); main->duplicate_dialog_open.set(false);
            status("The source document changed; request duplication again"); return;
        }
        pending_duplicate.reset(); main->duplicate_dialog_open.set(false);
        status("Image duplicated");
    }

    // Present SDK effects as a three-choice confirmation or a separate save
    // operation. Tokens are consumed once; an old dialog cannot decide a
    // later document's close request.
    void present_document_result(const WorkspaceResult& result)
    {
        if (document_close_guard.pending) {
            const auto action = execute_document_close_guard(document_close_guard, DocumentCloseEvent::progress, result);
            if (action == DocumentCloseAction::allow) {
                pending_document_effect = 0;
                if (main) main->close_document_confirmation.set(false);
                const auto weak = weak_from_this();
                const auto queued = host->executor().post([weak] {
                    if (auto owner = weak.lock(); owner && !owner->closed && owner->host) {
                        auto closed = owner->host->request_close();
                        if (!closed) owner->report_error(closed.error().message);
                    }
                });
                if (!queued) report_error("Cannot complete the window close request");
                return;
            }
        }
        if (!result.error.empty()) report_error(result.error);
        else if (result.session.status == ii::document::Status::changed)
            status("The document changed while the request was pending");
        else if (result.session.status == ii::document::Status::stale ||
                 result.session.status == ii::document::Status::busy ||
                 result.session.status == ii::document::Status::invalid ||
                 result.session.status == ii::document::Status::not_found)
            status("The document request is no longer available");
        const auto effect = result.session.effect;
        if (!result.error.empty() && effect.kind == ii::document::EffectKind::save) {
            pending_document_effect = effect.token;
            finish_pending_save(effect.token, false);
            return;
        }
        if (effect.kind == ii::document::EffectKind::decide_close) {
            pending_document_effect = effect.token;
            const auto found = std::ranges::find(result.session.documents, effect.document_id, &ii::document::Document::id);
            auto name = found == result.session.documents.end() ? std::string{"Untitled"} : document_display_name(*found);
            if (main) {
                main->close_document_message.set("Save changes to " + name + " before closing?");
                main->close_document_confirmation.set(true);
            }
            return;
        }
        if (main) main->close_document_confirmation.set(false);
        if (effect.kind == ii::document::EffectKind::save) {
            pending_document_effect = effect.token;
            const auto weak = weak_from_this();
            const auto queued = host->executor().post([weak, effect] {
                if (auto owner = weak.lock(); owner && !owner->closed) owner->save_pending_document(effect);
            });
            if (!queued) finish_pending_save(effect.token, false, "Cannot schedule the document save");
            return;
        }
        pending_document_effect = 0;
    }

    // The native close callback returns synchronously. A clean close-all can
    // proceed immediately; pending decisions resume the close later on the
    // UI executor. Any failure or cancellation leaves the window alive.
    bool request_window_close()
    {
        if (document_close_guard.pending || pending_document_effect || pending_save_replacement || pending_duplicate ||
            pending_brush_definition || pending_pattern_definition || pending_shape_definition || pending_pixel_ratio_custom || pending_pixel_ratio_reset || pending_workspace_history_purge || pending_purge_all) {
            status("Complete the current document decision first");
            return false;
        }
        if (document_workspace.documents.empty() && bootstrap_artwork && !placeholder && !startup_pending) {
            adopt_startup_document();
            if (document_workspace.documents.empty()) {
                status("Cannot close until the current document is registered");
                return false;
            }
        }
        if (execute_document_close_guard(document_close_guard, DocumentCloseEvent::request, {}) != DocumentCloseAction::start)
            return false;
        WorkspaceRequest request;
        request.operation = WorkspaceOperation::close_all;
        auto result = transition_document(request);
        const auto action = execute_document_close_guard(document_close_guard, DocumentCloseEvent::progress, result);
        if (action == DocumentCloseAction::allow) return true;
        present_document_result(result);
        return false;
    }

    // Complete a failed or cancelled external effect without closing its
    // document or proceeding to later members of a close-all request.
    void finish_pending_save(std::uint64_t token, bool cancelled, std::string message = {})
    {
        if (!token || token != pending_document_effect) return;
        WorkspaceRequest request;
        request.operation = WorkspaceOperation::complete;
        request.token = token;
        request.outcome = cancelled ? ii::document::Outcome::cancelled : ii::document::Outcome::failure;
        auto result = transition_document(request);
        present_document_result(result);
        if (!message.empty()) report_error(std::move(message));
    }

    // A selected existing file receives its own confirmation bound to the
    // exact observed bytes. The workspace rechecks that fingerprint and all
    // open-document identities immediately before publication.
    void save_to_chosen_path(std::string id, std::uint64_t revision, std::uint64_t token,
                             const std::filesystem::path& destination, const std::filesystem::path& root)
    {
        try {
            const auto owner = std::ranges::find(document_workspace.documents, id, &WorkspaceDocument::id);
            if (owner == document_workspace.documents.end()) throw std::runtime_error("The document is no longer open");
            std::error_code error;
            const auto destination_status = std::filesystem::symlink_status(destination, error);
            if (error && error != std::errc::no_such_file_or_directory)
                throw std::runtime_error("Cannot inspect the save destination");
            const bool exists = !error && std::filesystem::exists(destination_status);
            bool same_source = false;
            if (exists && !owner->artwork->source().empty()) {
                error.clear();
                same_source = std::filesystem::equivalent(destination, owner->artwork->source(), error) && !error;
            }
            if (exists && !same_source) {
                for (const auto& other : document_workspace.documents) {
                    if (other.id == id || other.identity.empty()) continue;
                    error.clear();
                    if (std::filesystem::equivalent(destination, other.identity, error) && !error)
                        throw std::runtime_error("Another open document already uses that file");
                }
                if (!main) throw std::runtime_error("Cannot ask whether to replace the selected file");
                const auto bytes = iiFileProvider::native::File::read(destination);
                pending_save_replacement = SaveReplacement{std::move(id), iiFileProvider::native::sha256(bytes),
                                                          destination, root, revision, token};
                main->replace_document_message.set("Replace " + path_text(destination.filename()) + "?");
                main->replace_document_confirmation.set(true);
                return;
            }
            WorkspaceRequest request;
            request.operation = WorkspaceOperation::save;
            request.id = std::move(id); request.path = destination;
            request.expected_revision = revision; request.token = token;
            auto result = transition_document(request);
            present_document_result(result);
            if (result.error.empty() && result.session.status == ii::document::Status::completed && !token)
                status("Canvas saved");
        } catch (const std::exception& error) {
            if (token) finish_pending_save(token, false, error.what());
            else report_error(error.what());
        }
    }

    void decide_document_replacement(bool replace)
    {
        if (!pending_save_replacement) return;
        auto ticket = std::move(*pending_save_replacement);
        pending_save_replacement.reset();
        if (main) main->replace_document_confirmation.set(false);
        if (!replace) {
            if (ticket.token) finish_pending_save(ticket.token, true);
            return;
        }
        const auto current = execute_document_workspace(document_workspace, {}).session;
        const bool valid = ticket.token
            ? current.effect.kind == ii::document::EffectKind::save && current.effect.token == ticket.token &&
              current.effect.document_id == ticket.id
            : current.effect.kind == ii::document::EffectKind::none && current.active == ticket.id;
        // An empty root represents a location explicitly chosen while no
        // Society container was available. A Society-owned working document
        // remains confined to its verified container even in that case.
        bool storage_valid = false;
        if (ticket.society_root.empty()) {
            const auto owner = std::ranges::find(document_workspace.documents, ticket.id, &WorkspaceDocument::id);
            storage_valid = owner != document_workspace.documents.end() && !owner->artwork->has_society_temporary();
        } else if (const auto files = document_save_storage(); files) {
            storage_valid = files->root() == ticket.society_root && bool(files->destination(ticket.destination));
        }
        if (!valid || !storage_valid) {
            if (ticket.token) finish_pending_save(ticket.token, false, "The document or storage changed before replacement");
            else status("The document or storage changed before replacement");
            return;
        }
        WorkspaceRequest request;
        request.operation = WorkspaceOperation::save;
        request.id = ticket.id; request.path = ticket.destination;
        request.expected_revision = ticket.revision; request.token = ticket.token;
        request.allow_replace = true; request.replacement_digest = std::move(ticket.digest);
        auto result = transition_document(request);
        present_document_result(result);
        if (result.error.empty() && result.session.status == ii::document::Status::completed && !ticket.token)
            status("Canvas saved");
    }

    // The selected path is tied to the original document and session revision.
    // Until the user chooses a filename, no destination is changed. Replacing
    // another existing file requires a separate fingerprint-bound decision.
    void choose_document_save_path(std::string id, std::uint64_t revision, std::uint64_t token)
    {
        const auto document = std::ranges::find(document_workspace.documents, id, &WorkspaceDocument::id);
        if (document == document_workspace.documents.end()) {
            if (token) finish_pending_save(token, false, "The document is no longer open");
            else report_error("The document is no longer open");
            return;
        }
        const auto files = document_save_storage();
        if (!files && document->artwork->has_society_temporary()) {
            if (token) finish_pending_save(token, false, files.error());
            else report_error(files.error());
            return;
        }
        const auto root = files ? files->root() : std::filesystem::path{};
        ii::gui::FileDialogOptions options;
        options.mode = ii::gui::FileDialogMode::save;
        options.title = "Save canvas";
        options.filename = "Canvas.iisc";
        if (!root.empty()) options.initial_directory = path_text(root);
        options.filters = {{"Congregation canvas", {"iisc"}}};
        const auto weak = weak_from_this();
        auto chosen = host->choose_file(std::move(options), [weak, id = std::move(id), revision, token, root](auto selected) {
            auto owner = weak.lock();
            if (!owner || owner->closed) return;
            if (token && token != owner->pending_document_effect) return;
            if (!selected) {
                if (token) owner->finish_pending_save(token, false, selected.error().message);
                else owner->report_error(selected.error().message);
                return;
            }
            if (selected->canceled || selected->paths.empty()) {
                if (token) owner->finish_pending_save(token, true);
                return;
            }
            const auto current = execute_document_workspace(owner->document_workspace, {}).session;
            if ((!token && (current.active != id || current.effect.kind != ii::document::EffectKind::none)) ||
                (token && (current.effect.token != token || current.effect.document_id != id ||
                           current.effect.kind != ii::document::EffectKind::save))) {
                if (token) owner->finish_pending_save(token, true);
                else owner->status("The active document changed while choosing a path");
                return;
            }
            auto destination = native_path(selected->paths.front());
            if (!root.empty()) {
                const auto files_now = owner->document_save_storage();
                if (!files_now || files_now->root() != root) {
                    const auto message = files_now ? std::string{"Society storage changed while choosing a path"} : files_now.error();
                    if (token) owner->finish_pending_save(token, false, message);
                    else owner->report_error(message);
                    return;
                }
                const auto resolved = files_now->destination(destination);
                if (!resolved) {
                    if (token) owner->finish_pending_save(token, false, resolved.error());
                    else owner->report_error(resolved.error());
                    return;
                }
                destination = *resolved;
            } else {
                const auto document = std::ranges::find(owner->document_workspace.documents, id, &WorkspaceDocument::id);
                if (document == owner->document_workspace.documents.end() || document->artwork->has_society_temporary()) {
                    if (token) owner->finish_pending_save(token, false, "The document or storage changed while choosing a path");
                    else owner->report_error("The document or storage changed while choosing a path");
                    return;
                }
            }
            owner->save_to_chosen_path(id, revision, token, destination, root);
        });
        if (!chosen) {
            if (token) finish_pending_save(token, false, chosen.error().message);
            else report_error(chosen.error().message);
        }
    }

    void save_pending_document(const ii::document::Effect& effect)
    {
        if (!effect.token || effect.token != pending_document_effect) return;
        const auto current = execute_document_workspace(document_workspace, {}).session;
        if (current.effect.kind != ii::document::EffectKind::save || current.effect.token != effect.token ||
            current.effect.document_id != effect.document_id) return;
        const auto owner = std::ranges::find(document_workspace.documents, effect.document_id, &WorkspaceDocument::id);
        if (owner == document_workspace.documents.end()) {
            finish_pending_save(effect.token, false, "The document is no longer open");
            return;
        }
        const auto files = document_save_storage();
        if (!files && owner->artwork->has_society_temporary()) { finish_pending_save(effect.token, false, files.error()); return; }
        if (owner->artwork->source().empty() || (files && !files->destination(owner->artwork->source()))) {
            choose_document_save_path(effect.document_id, effect.revision, effect.token);
            return;
        }
        WorkspaceRequest request;
        request.operation = WorkspaceOperation::save;
        request.id = effect.document_id; request.token = effect.token; request.expected_revision = effect.revision;
        auto result = transition_document(request);
        present_document_result(result);
    }

    void save_active_document(bool choose_path)
    {
        if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() ||
            canvas.quick_mask_active() || current_artwork().stroke_active()) {
            status("Finish the current canvas interaction before saving");
            return;
        }
        WorkspaceRequest sync; sync.operation = WorkspaceOperation::synchronize;
        auto result = transition_document(sync);
        if (!result.error.empty()) { report_error(result.error); return; }
        const auto metadata = std::ranges::find(result.session.documents, result.session.active, &ii::document::Document::id);
        if (metadata == result.session.documents.end()) { status("Open a document before saving"); return; }
        const auto files = document_save_storage();
        if (!files && current_artwork().has_society_temporary()) { report_error(files.error()); return; }
        if (choose_path || current_artwork().source().empty() || (files && !files->destination(current_artwork().source()))) {
            choose_document_save_path(metadata->id, metadata->revision, 0);
            return;
        }
        WorkspaceRequest request;
        request.operation = WorkspaceOperation::save;
        request.id = metadata->id; request.expected_revision = metadata->revision;
        auto saved = transition_document(request);
        present_document_result(saved);
        if (saved.error.empty() && saved.session.status == ii::document::Status::completed) status("Canvas saved");
    }

    void close_documents(WorkspaceOperation operation)
    {
        WorkspaceRequest request;
        request.operation = operation;
        request.id = execute_document_workspace(document_workspace, {}).session.active;
        auto result = transition_document(request);
        present_document_result(result);
    }

    void decide_document_close(ii::document::Decision decision)
    {
        if (!pending_document_effect) return;
        WorkspaceRequest request;
        request.operation = WorkspaceOperation::decide;
        request.decision = decision;
        request.token = std::exchange(pending_document_effect, 0);
        if (main) main->close_document_confirmation.set(false);
        auto result = transition_document(request);
        present_document_result(result);
    }
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
    // Publish only presentation values. Recovery never owns or replaces an
    // open document and never treats a connected container as a license.
    void publish_society_recovery(const std::string& message = {}) {
        const bool busy=society_recovery==SocietyRecoveryPhase::local ||
            society_recovery==SocietyRecoveryPhase::waiting_account || society_recovery==SocietyRecoveryPhase::account ||
            society_recovery==SocietyRecoveryPhase::selecting;
        const bool show=society_onboarding && !canvas.interaction_active() && !first_presentation_pending;
        for (auto* backend : {main,secondary}) if (backend) {
            backend->society_onboarding_open.set(show);
            backend->society_recovery_busy.set(busy);
            if (!message.empty()) backend->society_connection_status.set(message);
        }
    }
    void finish_society_recovery(bool connected, const std::string& code) {
        (void)society_device_timeout.cancel();
        (void)society_stage_timeout.cancel();
        society_recovery=connected ? SocietyRecoveryPhase::connected : SocietyRecoveryPhase::failed;
        society_onboarding=!connected;
        license.set_container_recovery_pending(false);
        const auto message=connected ? std::string{} :
            code=="invalid_app_request" || code=="container_recovery_unavailable"
                ? std::string{"Society could not complete the connection. Update Society or choose a container and try again."}
                : std::string{"Choose an existing Society container or retry the connection."};
        publish_society_recovery(message);
        synchronize_license();
        if (connected) {
            storage_error.clear();
            for (auto* backend : {main,secondary}) if (backend)
                backend->society_storage_revision.set(backend->society_storage_revision.get()+1);
            status("Society storage connected");
            if (startup_pending && placeholder) initialize_startup_canvas();
            schedule_society_health_check();
        }
    }
    // A verified app-local record is usable offline. If Society is running,
    // also restore its shared selection in the background. The daemon will
    // preserve any newer or different selection made by another application.
    void repair_society_selection(std::filesystem::path container, std::string id) {
        if (!host || closed || society_local_repair_pending || society_recovery!=SocietyRecoveryPhase::connected ||
            std::chrono::steady_clock::now()<society_local_repair_after) return;
        society_local_repair_pending=true;
        society_local_repair_after=std::chrono::steady_clock::now()+std::chrono::seconds(30);
        const auto weak=weak_from_this(); const auto executor=host->executor();
        const auto stopped=society_recovery_closed; const auto generation=society_recovery_generation;
        const auto localRecord=std::filesystem::absolute(directory/".society-container-selection-v1.json");
        const SocietyRecoveryRequest request{iisacc::accounts::native::SocietySession::default_socket_path(),
            std::move(container),{},std::chrono::seconds(15),std::move(id)};
        try {
            std::thread([weak,executor,stopped,generation,localRecord,request] {
                bool connected=false;
                try {
                    const auto result=execute_society_recovery(request);
                    if (result.connected) {
                        const auto selected=SocietyFiles::discover();
                        connected=bool(selected);
                        if (selected) (void)selected->remember(localRecord);
                    }
                } catch (...) {}
                while (!stopped->load(std::memory_order_acquire) && !weak.expired()) {
                    auto posted=executor.post([weak,generation,connected] {
                        auto owner=weak.lock();
                        if (!owner || owner->closed || owner->society_recovery_generation!=generation) return;
                        owner->society_local_repair_pending=false;
                        if (connected) for (auto* backend : {owner->main,owner->secondary}) if (backend)
                            backend->society_storage_revision.set(backend->society_storage_revision.get()+1);
                    });
                    if (posted) return;
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
            }).detach();
        } catch (...) { society_local_repair_pending=false; }
    }
    // Periodic discovery is also performed on a worker: a disconnected or
    // slow external volume must never stall the window's event loop.
    void schedule_society_health_check() {
        (void)society_health_timer.cancel();
        if (!host || closed || society_recovery!=SocietyRecoveryPhase::connected) return;
        const auto weak=weak_from_this();
        const auto generation=society_recovery_generation;
        auto timer=host->executor().after(std::chrono::seconds(5),[weak,generation] {
            auto owner=weak.lock();
            if (!owner || owner->closed || owner->society_recovery_generation!=generation ||
                owner->society_recovery!=SocietyRecoveryPhase::connected) return;
            const auto executor=owner->host->executor();
            const auto stopped=owner->society_recovery_closed;
            const auto localRecord=std::filesystem::absolute(owner->directory/".society-container-selection-v1.json");
            auto deadline=executor.after(std::chrono::seconds(5),[weak,generation] {
                if (auto current=weak.lock(); current && !current->closed &&
                    current->society_recovery_generation==generation &&
                    current->society_recovery==SocietyRecoveryPhase::connected) current->start_society_recovery();
            });
            if (!deadline) { owner->start_society_recovery(); return; }
            owner->society_health_deadline=deadline.token;
            try {
                std::thread([weak,executor,stopped,generation,localRecord] {
                    bool available=false; std::filesystem::path repairPath; std::string repairId;
                    try {
                        const auto primary=SocietyFiles::discover();
                        if (primary) { (void)primary->remember(localRecord); available=true; }
                        else if (const auto local=SocietyFiles::discover(localRecord); local) {
                            available=true; repairPath=local->container_path(); repairId=local->container_id();
                        }
                    } catch (...) {}
                    while (!stopped->load(std::memory_order_acquire) && !weak.expired()) {
                        auto posted=executor.post([weak,generation,available,repairPath,repairId] {
                            auto current=weak.lock();
                            if (!current || current->closed || current->society_recovery_generation!=generation ||
                                current->society_recovery!=SocietyRecoveryPhase::connected) return;
                            (void)current->society_health_deadline.cancel();
                            if (available) {
                                if (!repairPath.empty()) current->repair_society_selection(repairPath,repairId);
                                current->schedule_society_health_check();
                            }
                            else current->start_society_recovery();
                        });
                        if (posted) return;
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    }
                }).detach();
            } catch (...) { (void)owner->society_health_deadline.cancel(); owner->schedule_society_health_check(); }
        });
        if (timer) society_health_timer=timer.token;
    }
    void await_society_device(std::uint64_t generation) {
        society_recovery=SocietyRecoveryPhase::waiting_account;
        publish_society_recovery();
        const auto weak=weak_from_this();
        auto timer=host->executor().after(std::chrono::seconds(10),[weak,generation] {
            if (auto current=weak.lock(); current && !current->closed &&
                current->society_recovery_generation==generation &&
                current->society_recovery==SocietyRecoveryPhase::waiting_account)
                current->finish_society_recovery(false,"container_recovery_unavailable");
        });
        if (timer) society_device_timeout=timer.token;
        else finish_society_recovery(false,"container_recovery_unavailable");
    }
    void run_society_recovery_worker(SocietyRecoveryPhase phase, std::filesystem::path selected = {}) {
        if (!host || closed) return;
        const auto generation=society_recovery_generation;
        const auto weak=weak_from_this();
        const auto executor=host->executor();
        const auto stopped=society_recovery_closed;
        const auto localRecord=std::filesystem::absolute(directory/".society-container-selection-v1.json");
        const SocietyRecoveryRequest request{iisacc::accounts::native::SocietySession::default_socket_path(),
                                             std::move(selected),society_device};
        (void)society_stage_timeout.cancel();
        auto timeout=executor.after(phase==SocietyRecoveryPhase::local ? std::chrono::seconds(5) : std::chrono::seconds(18),
            [weak,generation,phase] {
                auto owner=weak.lock();
                if (!owner || owner->closed || owner->society_recovery_generation!=generation ||
                    owner->society_recovery!=phase) return;
                if (phase==SocietyRecoveryPhase::local) {
                    if (!owner->society_device.empty()) owner->start_society_account_recovery();
                    else owner->await_society_device(generation);
                } else owner->finish_society_recovery(false,"container_recovery_unavailable");
            });
        if (!timeout) {
            if (phase==SocietyRecoveryPhase::local) {
                if (!society_device.empty()) start_society_account_recovery();
                else await_society_device(generation);
            } else finish_society_recovery(false,"container_recovery_unavailable");
            return;
        }
        society_stage_timeout=timeout.token;
        try {
            std::thread([weak,executor,stopped,generation,phase,request,localRecord] {
                bool connected=false; std::string code; std::filesystem::path repairPath; std::string repairId;
                try {
                    if (phase==SocietyRecoveryPhase::local) {
                        const auto primary=SocietyFiles::discover();
                        if (primary) (void)primary->remember(localRecord);
                        const auto files=primary ? primary : SocietyFiles::discover(localRecord);
                        connected=bool(files); if (!files) code=files.error();
                        else if (!primary) { repairPath=files->container_path(); repairId=files->container_id(); }
                    } else {
                        const auto result=execute_society_recovery(request);
                        code=result.code;
                        if (result.connected) {
                            const auto files=SocietyFiles::discover(); connected=bool(files);
                            if (files) (void)files->remember(localRecord);
                        } else if (phase==SocietyRecoveryPhase::account) {
                            connected=bool(SocietyFiles::discover(localRecord));
                        }
                    }
                } catch (...) { code="container_recovery_unavailable"; }
                while (!stopped->load(std::memory_order_acquire) && !weak.expired()) {
                    auto posted=executor.post([weak,generation,phase,connected,code,repairPath,repairId] {
                        auto owner=weak.lock();
                        if (!owner || owner->closed || owner->society_recovery_generation!=generation ||
                            owner->society_recovery!=phase) return;
                        (void)owner->society_stage_timeout.cancel();
                        const auto next=society_recovery_next(phase,connected,!owner->society_device.empty());
                        if (next==SocietyRecoveryNext::connected || next==SocietyRecoveryNext::onboarding) {
                            owner->finish_society_recovery(next==SocietyRecoveryNext::connected,code);
                            if (next==SocietyRecoveryNext::connected && !repairPath.empty())
                                owner->repair_society_selection(repairPath,repairId);
                            return;
                        }
                        if (next==SocietyRecoveryNext::account) { owner->start_society_account_recovery(); return; }
                        owner->await_society_device(generation);
                    });
                    if (posted) return;
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
            }).detach();
        } catch (...) {
            (void)society_stage_timeout.cancel();
            if (phase==SocietyRecoveryPhase::local) {
                if (!society_device.empty()) start_society_account_recovery();
                else await_society_device(generation);
            } else finish_society_recovery(false,"container_recovery_unavailable");
        }
    }
    void start_society_account_recovery() {
        (void)society_device_timeout.cancel();
        society_recovery=SocietyRecoveryPhase::account;
        publish_society_recovery();
        run_society_recovery_worker(SocietyRecoveryPhase::account);
    }
    void start_society_recovery() {
        if (!host || closed || test || society_recovery==SocietyRecoveryPhase::local ||
            society_recovery==SocietyRecoveryPhase::waiting_account || society_recovery==SocietyRecoveryPhase::account ||
            society_recovery==SocietyRecoveryPhase::selecting) return;
        ++society_recovery_generation;
        (void)society_health_timer.cancel();
        (void)society_health_deadline.cancel();
        society_local_repair_pending=false;
        society_local_repair_after={};
        society_recovery=SocietyRecoveryPhase::local;
        society_onboarding=false;
        // Workspace asset discovery must not synchronously touch the same
        // unavailable mount while the worker is attempting recovery.
        for (auto* backend : {main,secondary}) if (backend) backend->society_storage_revision.set(0);
        license.set_container_recovery_pending(true);
        publish_society_recovery(); synchronize_license();
        status("Reconnecting Society storage…");
        run_society_recovery_worker(SocietyRecoveryPhase::local);
    }
    void choose_society_container() {
        if (!host || closed || society_recovery!=SocietyRecoveryPhase::failed) return;
        const auto weak=weak_from_this();
        auto options=society_container_dialog_options();
        auto chosen=host->choose_file(std::move(options),[weak](auto result) {
            auto owner=weak.lock();
            if (!owner || owner->closed || owner->society_recovery!=SocietyRecoveryPhase::failed) return;
            if (!result) { owner->publish_society_recovery("The container chooser is unavailable."); return; }
            if (result->canceled || result->paths.empty()) return;
            ++owner->society_recovery_generation;
            owner->society_recovery=SocietyRecoveryPhase::selecting;
            owner->license.set_container_recovery_pending(true);
            owner->publish_society_recovery("Connecting the selected container…");
            owner->synchronize_license();
            owner->run_society_recovery_worker(SocietyRecoveryPhase::selecting,
                std::filesystem::absolute(native_path(result->paths.front())));
        });
        if (!chosen) publish_society_recovery("The container chooser is unavailable.");
    }
#endif
    std::expected<SocietyFiles,std::string> society_files() {
#if (defined(__APPLE__) && TARGET_OS_IOS) || defined(__ANDROID__)
        if(mobile_files && mobile_files->available())return *mobile_files;
        return std::unexpected(storage_error.empty() ? "Mobile Society storage is unavailable" : storage_error);
#else
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (!test && society_recovery!=SocietyRecoveryPhase::connected) {
            if (society_recovery==SocietyRecoveryPhase::failed && !society_onboarding) start_society_recovery();
            return std::unexpected("Society storage is reconnecting or unavailable");
        }
#endif
        auto files=SocietyFiles::discover(std::filesystem::absolute(directory/".society-container-selection-v1.json"));
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (!files && (society_recovery==SocietyRecoveryPhase::connected ||
            (society_recovery==SocietyRecoveryPhase::failed && !society_onboarding))) start_society_recovery();
#endif
        return files;
#endif
    }
#if CONGREGATION_DESKTOP_DOCUMENTS
    // Saving an unbound document may continue at an explicitly selected local
    // path while the asynchronous container recovery is still in progress.
    std::expected<SocietyFiles,std::string> document_save_storage() {
        if (!test && society_recovery!=SocietyRecoveryPhase::connected)
            return std::unexpected("Society storage is reconnecting or unavailable");
        return society_files();
    }
#endif
    void initialize_startup_canvas()
    {
        if (!startup_pending || closed) return;
        const auto pixels=host->display_pixels();
        if (!pixels) {
            if (pixels.error().code==ii::core::ErrorCode::busy && startup_attempts++<100) {
                const auto weak=weak_from_this();
                auto scheduled=host->executor().after(std::chrono::milliseconds(50),[weak] {
                    if (auto p=weak.lock()) p->initialize_startup_canvas();
                });
                if (scheduled) { startup_retry=scheduled.token; return; }
            }
            startup_pending=false;
            storage_error=pixels.error().message;
            report_error(storage_error);
            return;
        }
        const auto definition=startup_canvas_definition(*pixels);
        if (!definition) {
            startup_pending=false;storage_error=definition.error();report_error(storage_error);return;
        }
#if CONGREGATION_DESKTOP_DOCUMENTS
        // The recovery workspace is private to this app. It becomes an
        // editable unsaved document immediately and is never replaced when a
        // later Society connection succeeds.
        if (!test && society_recovery!=SocietyRecoveryPhase::connected) {
            if (!current_artwork().create(*definition)) {
                startup_pending=false;storage_error=current_artwork().error();report_error(storage_error);return;
            }
        } else
#endif
        {
            const auto files=society_files();
            if (!files) {
#if CONGREGATION_DESKTOP_DOCUMENTS
                if (!test) {
                    start_society_recovery();
                    if (!current_artwork().create(*definition)) {
                        startup_pending=false;storage_error=current_artwork().error();report_error(storage_error);return;
                    }
                } else
#endif
                { startup_pending=false;storage_error=files.error();report_error(storage_error);return; }
            } else if (!current_artwork().create_in_society(*definition,*files)) {
                startup_pending=false;storage_error=current_artwork().error();report_error(storage_error);return;
            }
        }
        startup_pending=false;
        placeholder=false;
        canvas.fit();
        update_document_info();
#if CONGREGATION_DESKTOP_DOCUMENTS
        adopt_startup_document();
#endif
    }
    void finish_document_startup()
    {
        if(closed)return;
        if (!test && preferences.start_recent && initial_file.empty() && startup_pending) {
            const auto path=preferences.existing_canvas();
            if(!path.empty()) {
                const bool recovered=current_artwork().recover(path);
                result(recovered);
                if(recovered) {placeholder=false;startup_pending=false;}
            }
        }
        if (!initial_file.empty() && startup_pending) {
#if CONGREGATION_DESKTOP_DOCUMENTS
            // The workspace performs a fresh, checked open instead of first
            // replacing the bootstrap owner and then guessing its saved state.
            open_document_path(std::filesystem::absolute(initial_file));
#else
            const bool opened=current_artwork().open(initial_file);
            result(opened);
            if(opened) {placeholder=false;startup_pending=false;}
            canvas.fit();update_document_info();
#endif
        }
        if(startup_pending)initialize_startup_canvas();
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (!placeholder && !startup_pending) adopt_startup_document();
        refresh_document_menus(execute_document_workspace(document_workspace, {}).session);
#endif
        if(placeholder && !startup_pending)status(storage_error);
    }
    bool prepare_mobile_storage()
    {
#if (defined(__APPLE__) && TARGET_OS_IOS) || defined(__ANDROID__)
        if(test)return false;
        std::error_code error;
        const auto root=std::filesystem::canonical(directory,error);
        if(error){storage_error="The application storage is unavailable";return false;}
        const auto group=iiSocietyContainer::MobileStorage::app_group_root("group.com.iisacc.society");
        const auto private_package=root/"Society.societycontainer";
        const bool local_exists=std::filesystem::exists(std::filesystem::symlink_status(private_package,error));
        if(error && error!=std::errc::no_such_file_or_directory) {
            storage_error="The application storage cannot be inspected";return false;
        }
        const auto complete=[this](const auto& value) {
            if(value){mobile_files=*value;storage_error.clear();}
            else storage_error=value.error();
        };
        if(!group || !local_exists) {
            complete(SocietyFiles::from_mobile(root,group,false));
            return false;
        }
        // A migration can involve large files: keep it off the UI thread and
        // postpone document opening until the source is no longer being copied.
        try {
            mobile_storage_worker=std::make_unique<ii::runtime::Runtime>(ii::runtime::RuntimeOptions{.workers=1,.capacity=4});
            mobile_storage_pending=true;
            status("Preparing Society storage…");
            const auto weak=weak_from_this();const auto executor=host->executor();
            auto submitted=mobile_storage_worker->post([weak,executor,root,group] {
                auto value=SocietyFiles::from_mobile(root,group,true);
                (void)executor.post([weak,root,value=std::move(value)]() mutable {
                    if(auto state=weak.lock();state && !state->closed) {
                        state->mobile_storage_pending=false;
                        if(value){state->mobile_files=*value;state->storage_error.clear();}
                        else {
                            state->storage_error="Society migration was postponed: "+value.error();
                            auto local=SocietyFiles::from_mobile(root,{},false);
                            if(local)state->mobile_files=*local;
                        }
                        state->finish_document_startup();
                        if(!state->storage_error.empty() && state->mobile_files)state->report_error(state->storage_error);
                    }
                });
            });
            if(submitted)return true;
            mobile_storage_pending=false;
            storage_error="Cannot start Society storage migration";
        } catch(const std::exception& failure) {storage_error=failure.what();mobile_storage_pending=false;}
        const auto local=SocietyFiles::from_mobile(root,{},false);
        if(local)mobile_files=*local;
        else storage_error=local.error();
#endif
        return false;
    }
    void synchronize_airbrush_timer()
    {
        if (!canvas.airbrush_active()) { (void)airbrush_timer.cancel(); airbrush_timer = {}; return; }
        const auto generation = canvas.airbrush_generation();
        if (airbrush_timer.pending() && airbrush_timer_generation == generation) return;
        (void)airbrush_timer.cancel();
        airbrush_timer_generation = generation;
        const auto started = ii::runtime::Clock::now();
        const auto weak = weak_from_this();
        auto scheduled = host->executor().every(std::chrono::milliseconds(33), [weak, started, generation] {
            if (auto p = weak.lock()) {
                if (!p->test && !p->license.local_edits_allowed() && !p->license_rejection_deferred && p->canvas.airbrush_active()) {
                    p->canvas.cancel_airbrush_stroke();
                    p->status("Sign in to verify your Congregation license");
                }
                if (!p->canvas.airbrush_active() || p->canvas.airbrush_generation() != generation) {
                    (void)p->airbrush_timer.cancel(); p->airbrush_timer = {}; return;
                }
                const auto elapsed = std::chrono::duration<double>(ii::runtime::Clock::now() - started).count();
                if (!p->canvas.airbrush_tick(elapsed)) { (void)p->airbrush_timer.cancel(); p->airbrush_timer = {}; }
            }
        });
        if (scheduled) airbrush_timer = scheduled.token;
        else report_error("Airbrush preview timer is unavailable");
    }
    void synchronize_license()
    {
        if (license.workspace_visible()) license_sheet_dismissed = false;
        const bool offline = !test && license.offline_local();
        if (offline && !license_offline_notified)
            status("Offline: local editing is available; license is not verified");
        else if (!offline && license_offline_notified && license.licensed)
            status("Congregation license verified");
        license_offline_notified = offline;
        if (license_check_requested && license.verifying) license_check_started = true;
        license_rejection_deferred = !test && license_defer_rejection(
            license.workspace_visible(), canvas.interaction_active(), first_presentation_pending);
        // The activation popup controls input while the existing workspace stays rendered.
        const bool blocked = !test && !license.workspace_visible() && !license_rejection_deferred
#if CONGREGATION_DESKTOP_DOCUMENTS
            && !society_onboarding
#endif
            ;
        if (blocked) canvas.clear_pointer();
        for (auto* backend : {main,secondary}) if (backend) {
            backend->licensed.set(test || license.licensed);
            backend->needs_license.set(license_sheet_visible(blocked, license_sheet_dismissed));
            backend->can_activate.set(!license.verifying);
            backend->signing_in.set(license.verifying);
            backend->signed_in.set(license.signed_in);
            backend->account_email.set(license.signed_in ? license.email : "Not connected");
            backend->account_status.set(license_check_message(account_message(license),
                license_check_requested && license_check_started, license.verifying));
        }
    }
    void await_first_presentation()
    {
        const auto source=host->presentation_source();
        if (!source || !*source) return;
        const auto weak=weak_from_this();
        auto observed=(*source)->observe([weak](const ii::gui::PresentationEvent& event) {
            if (event.kind!=ii::gui::PresentationKind::queued) return;
            if (auto p=weak.lock(); p && p->first_presentation_pending) {
                p->first_presentation_pending=false;
                (void)p->first_presentation_fallback.cancel();
                p->first_presentation_subscription.reset();
                p->synchronize_license();
#if CONGREGATION_DESKTOP_DOCUMENTS
                if (p->society_onboarding) p->publish_society_recovery();
#endif
            }
        });
        if (!observed) return;
        first_presentation_pending=true;
        first_presentation_subscription=std::move(*observed);
        auto fallback=host->executor().after(std::chrono::seconds(3),[weak] {
            if (auto p=weak.lock(); p && p->first_presentation_pending) {
                p->first_presentation_pending=false;
                p->first_presentation_subscription.reset();
                p->synchronize_license();
#if CONGREGATION_DESKTOP_DOCUMENTS
                if (p->society_onboarding) p->publish_society_recovery();
#endif
            }
        });
        if (fallback) first_presentation_fallback=fallback.token;
        else { first_presentation_pending=false; first_presentation_subscription.reset(); }
    }
    void observe_paint_presentations()
    {
        if (!canvas.paint_profiling_enabled()) return;
        const auto source = host->presentation_source();
        if (!source || !*source) return;
        const auto weak = weak_from_this();
        auto observed = (*source)->observe([weak](const ii::gui::PresentationEvent& event) {
            if (event.kind != ii::gui::PresentationKind::queued) return;
            if (auto state = weak.lock()) state->canvas.presentation_queued(event.timestamp);
        });
        if (observed) paint_presentation_subscription = std::move(*observed);
    }
    void status(std::string value)
    {
        if(setup)setup->status.set(value);
        if (main)
            main->status.set(value);
        if (secondary)
            secondary->status.set(std::move(value));
    }
    // Project the current error into the main view once its widget tree is ready.
    void present_error(bool reposition = false)
    {
        if (closed || !main || !view || error_notifications.empty()) return;
        auto mount = view->widgets();
        auto root = mount.find("root");
        auto notice = mount.find("status-notice");
        if (!root || !notice) return;
        auto root_state = root->snapshot();
        auto notice_state = notice->snapshot();
        if (!root_state || !notice_state || root_state->bounds.width <= 0) return;
        main->notification_message.set(std::string(error_notifications.current()));
        if (notice_state->opened && !reposition) return;
        (void)notice->open_at(std::max(0.0, double(root_state->bounds.width) - Metric::size360 - Metric::space16),
                              Metric::space16);
    }
    // Keep existing status reporting and separately queue only explicit errors.
    void report_error(std::string message)
    {
        if (message.empty()) return;
        status(message);
        error_notifications.push(std::move(message));
        present_error();
    }
    void result(bool ok, std::string success = {})
    {
        if (!ok) {
            report_error(current_artwork().error().empty() ? "The operation could not be completed" : current_artwork().error());
        }
        else if (!success.empty())
            status(std::move(success));
    }
    void publish_rows(const std::shared_ptr<ui::PresentationList>& source,
                      std::vector<ui::PresentationRow> rows)
    {
        if (auto published = source->replace(std::move(rows)); !published)
            throw std::runtime_error(published.error().message);
    }
    void update_timing()
    {
#if CONGREGATION_DESKTOP_DOCUMENTS
        const auto state=timeline_model->sequence.get();
        if (state.active && current_artwork().document().sequenceProject) {
            const auto* sequence=findTimelineSequence(*current_artwork().document().sequenceProject,state.sequence_id);
            if (sequence && sequence->editingFrameRate.denominator && sequence->timeBase.denominator) {
                const auto rate=double(sequence->editingFrameRate.numerator)/sequence->editingFrameRate.denominator;
                const auto duration=double(sequence->durationTicks)*sequence->timeBase.numerator/sequence->timeBase.denominator;
                if (std::isfinite(rate) && rate>0 && rate<=240 && std::isfinite(duration) && duration>0) {
                    timeline_model->set_rate(rate);timeline_model->set_duration(duration);return;
                }
            }
        }
#endif
        const auto& timing = current_artwork().document().timeline;
        const auto rate = double(timing.frameRate.numerator) / std::max(1u, timing.frameRate.denominator);
        timeline_model->set_rate(rate);
        timeline_model->set_duration(double(timing.frameCount) / timeline_model->state.get().rate);
    }
#if CONGREGATION_DESKTOP_DOCUMENTS
    // The workspace ID is stable for this document owner even if its visible
    // file name changes. Reopening a file obtains a different owner identity.
    std::optional<std::string> sequence_cache_document_id() const
    {
        if (document_workspace.active_index>=document_workspace.documents.size()) return std::nullopt;
        const auto& entry=document_workspace.documents[document_workspace.active_index];
        if (!entry.artwork || entry.artwork.get()!=active_artwork || entry.id.empty()) return std::nullopt;
        return entry.id;
    }

    // Every native and LVUI menu receives the same detached window state.
    // Eligibility is recomputed on the owner thread after document changes.
    void publish_sequence_menu()
    {
        if (!main || global_menu_items.empty()) return;
        const auto state=timeline_model->sequence.get();
        const auto& document=current_artwork().document();
        const TimelineSequence* sequence=nullptr;
        if (document.sequenceProject)
            sequence=findTimelineSequence(*document.sequenceProject,state.active ? state.sequence_id : document.sequenceProject->activeSequenceId);
        const bool idle=!placeholder && !mobile_storage_pending && !pending_document_effect && !pending_save_replacement &&
            !pending_equalize && !canvas.interaction_active() && !canvas.crop_active() && !canvas.polygon_active() &&
            !canvas.quick_mask_active() && !current_artwork().stroke_active();
        const auto cache_document=sequence_cache_document_id();
        const bool cached=cache_document && (std::ranges::any_of(sequence_cache.index.entries,[&](const auto& entry) {
            return entry.document==*cache_document && entry.profile==state.sequence_id;
        }) || std::ranges::any_of(sequence_cache.audio_artifacts,[&](const auto& entry) {
            return entry.document==*cache_document && entry.sequence==state.sequence_id;
        }));
        const bool captions=sequence && std::ranges::any_of(sequence->tracks,[](const auto& item) {
            const auto* track=std::get_if<TimelineSubtitleTrack>(&item);
            return track && track->properties.enabled &&
                std::ranges::any_of(track->clips,[](const auto& clip){return clip.properties.enabled;});
        });
        const bool caption_tracks=sequence && std::ranges::any_of(sequence->tracks,[](const auto& item) {
            return std::holds_alternative<TimelineSubtitleTrack>(item);
        });
        const bool targeted_captions=sequence && std::ranges::any_of(sequence->tracks,[&](const auto& item) {
            const auto* track=std::get_if<TimelineSubtitleTrack>(&item);
            return track && track->properties.id==state.active_caption_track_id &&
                std::ranges::find(state.target_track_ids,track->properties.id)!=state.target_track_ids.end();
        });
        const bool merge_captions=sequence && state.selected_clip_ids.size()>=2 && [&] {
            const std::unordered_set<std::string_view> selected(state.selected_clip_ids.begin(),state.selected_clip_ids.end());
            return std::ranges::any_of(sequence->tracks,[&](const auto& item) {
                const auto* track=std::get_if<TimelineSubtitleTrack>(&item);
                return track && !track->properties.locked && std::ranges::count_if(track->clips,[&](const auto& clip) {
                    return selected.contains(clip.properties.id);
                })==static_cast<std::ptrdiff_t>(state.selected_clip_ids.size());
            });
        }();
        const bool editable_caption_track=sequence && std::ranges::any_of(sequence->tracks,[&](const auto& item) {
            const auto* track=std::get_if<TimelineSubtitleTrack>(&item);
            return track && !track->properties.locked && track->properties.id==state.active_caption_track_id;
        });
        const bool editable_caption=bool(sequence_caption_policy) && editable_caption_track;
        const SequenceMenuState menu{bool(sequence_render_policy) && sequence, state.active,idle,
            !state.selected_clip_ids.empty(),!state.target_track_ids.empty(),
            sequence && sequence->workArea && sequence->workArea->duration>0,
            state.linked_selection,state.selection_follows_playhead,state.show_through_edits,
            sequence_batch_pending,cached,bool(cache_document),captions,caption_tracks,targeted_captions,
            state.caption_visibility,merge_captions,editable_caption,editable_caption_track && captions};
        if (published_sequence_menu==menu) return;
        const auto weak=weak_from_this();
        configure_sequence_commands(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },menu);
        main->global_menu.replace(global_menu_items);
        if (host) install_menu();
        published_sequence_menu=menu;
    }

    // Coalesce playhead changes into one worker at a time. The worker owns a
    // detached project/media snapshot, and only an identical live revision may
    // publish its pixels back to this window.
    void request_sequence_frame(int frame)
    {
        const auto state=timeline_model->sequence.get();
        if (!state.active || !sequence_render_policy || !host || frame<0) return;
        const auto& document=current_artwork().document();
        if (!document.sequenceProject || current_artwork().recovery()!=sequence_bound_recovery) return;
        const auto* sequence=findTimelineSequence(*document.sequenceProject,state.sequence_id);
        if (!sequence || sequence->pixelAspectRatio.numerator<=0 || !sequence->pixelAspectRatio.denominator) return;
        if (!sequence_render_pending && sequence_displayed_frame==std::pair{current_artwork().revision(),frame}) return;
        if (sequence_render_pending) {
            if (sequence_running_frame==frame && sequence_running_revision==current_artwork().revision() && sequence_render_cancel &&
                !sequence_render_cancel->load(std::memory_order_relaxed)) return;
            sequence_queued_frame=frame;
            if (sequence_render_cancel) sequence_render_cancel->store(true,std::memory_order_relaxed);
            return;
        }
        if (sequence_render_generation==std::numeric_limits<std::uint64_t>::max()) {
            report_error("Sequence render identities are exhausted");return;
        }
        try {
            Document snapshot;snapshot.sequenceProject=document.sequenceProject;snapshot.sequenceMedia=document.sequenceMedia;
            const auto recovery=current_artwork().recovery();const auto revision=current_artwork().revision();
            const auto generation=++sequence_render_generation;
            const double aspect=double(sequence->pixelAspectRatio.numerator)/double(sequence->pixelAspectRatio.denominator);
            if (!std::isfinite(aspect) || aspect<=0) {report_error("The sequence pixel aspect is invalid");return;}
            auto cancel=std::make_shared<std::atomic_bool>(false);
            auto outcome=std::make_shared<std::expected<RasterLayer,std::string>>(
                std::unexpected(std::string("The sequence frame could not be rendered")));
            const auto cache_document=sequence_cache_document_id();
            const auto cached_root=sequence_cache_directory;
            std::optional<SequenceRenderArtifact> cached;
            if (cached_root && cache_document) {
                const auto entry=std::ranges::find_if(sequence_cache.index.entries,[&](const auto& value) {
                    return value.document==*cache_document && value.revision==std::to_string(revision) &&
                        value.profile==state.sequence_id && value.frame==frame;
                });
                if (entry!=sequence_cache.index.entries.end()) {
                    const auto artifact=sequence_cache.artifacts.find(entry->artifact);
                    if (artifact!=sequence_cache.artifacts.end()) cached=artifact->second;
                }
            }
            // Native text services belong to the UI owner; workers receive only
            // detached bitmaps and never access the window's font environment.
            const std::array<std::uint64_t,1> caption_frames{std::uint64_t(frame)};
            auto caption_bitmaps=rasterize_sequence_frame_captions(document,state.sequence_id,caption_frames,
                sequence_caption_policy ? &*sequence_caption_policy : nullptr,sequence_render_policy->maximum_items,
                sequence_render_policy->maximum_matches,sequence_render_policy->maximum_media_bytes,
                sequence_render_policy->maximum_total_pixels,native_sequence_caption_text_backend());
            if (!caption_bitmaps) {report_error(caption_bitmaps.error());return;}
            auto invalid_cache=std::make_shared<std::atomic_bool>(false);
            sequence_render_cancel=cancel;sequence_render_pending=true;sequence_running_frame=frame;sequence_running_revision=revision;
            const auto weak=weak_from_this();const auto executor=host->executor();const auto policy=*sequence_render_policy;
            const auto owner_closed=sequence_owner_closed;
            std::thread([weak,executor,cancel,owner_closed,outcome,invalid_cache,cached_root,cached,cache_document,
                         snapshot=std::move(snapshot),caption_bitmaps=std::move(*caption_bitmaps),policy,recovery,revision,
                         generation,sequence_id=state.sequence_id,frame,aspect]() mutable {
                try {
                    if (cached && cached_root && !cancel->load(std::memory_order_relaxed)) {
                        auto read=read_sequence_artifact(cached_root->path(),*cached,policy.maximum_output_pixels);
                        if (read) *outcome=std::move(*read);
                        else invalid_cache->store(true,std::memory_order_relaxed);
                    }
                    if (!*outcome && !cancel->load(std::memory_order_relaxed))
                        *outcome=render_sequence_frame({snapshot,sequence_id,std::uint64_t(frame),policy,
                            [cancel]{return cancel->load(std::memory_order_relaxed);},caption_bitmaps});
                } catch (...) {}
                try {
                    while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,cancel,outcome,invalid_cache,cached_root,cache_document,
                                                      recovery,revision,generation,sequence_id,frame,aspect] {
                            auto owner=weak.lock();if (!owner || owner->closed || owner->sequence_render_cancel!=cancel) return;
                            owner->sequence_render_pending=false;owner->sequence_render_cancel.reset();owner->sequence_running_frame.reset();
                            owner->sequence_running_revision.reset();
                            if (invalid_cache->load(std::memory_order_relaxed) && cache_document && cached_root &&
                                owner->sequence_cache_directory==cached_root) {
                                const auto removed=invalidate_sequence_cache(owner->sequence_cache,cached_root->path(),
                                    {*cache_document,std::to_string(revision),sequence_id,
                                     iiTimelineRender::FrameRange{frame,std::int64_t(frame)+1}});
                                if (!removed) owner->report_error(removed.error());
                                owner->published_sequence_menu.reset();owner->publish_sequence_menu();
                            }
                            if (owner->sequence_queued_frame) {
                                const auto queued=*owner->sequence_queued_frame;owner->sequence_queued_frame.reset();
                                if (owner->timeline_model->sequence.get().active) owner->request_sequence_frame(queued);
                                return;
                            }
                            const auto current=owner->timeline_model->sequence.get();
                            if (cancel->load(std::memory_order_relaxed) || !current.active || current.sequence_id!=sequence_id ||
                                owner->sequence_render_generation!=generation) return;
                            if (owner->current_artwork().recovery()!=recovery || owner->current_artwork().revision()!=revision ||
                                owner->timeline_model->frame()!=frame) {
                                owner->request_sequence_frame(owner->timeline_model->frame());return;
                            }
                            if (!*outcome) {
                                owner->report_error(outcome->error());
                                if (!owner->canvas.sequence_preview_active()) owner->leave_sequence_timeline();
                                return;
                            }
                            try {
                                auto pixels=std::make_shared<const RasterLayer>(std::move(**outcome));
                                const auto shown=owner->canvas.set_sequence_preview(std::move(pixels),aspect);
                                if (!shown) owner->report_error(shown.error());
                                else owner->sequence_displayed_frame=std::pair{revision,frame};
                            } catch (const std::exception& error) {owner->report_error(error.what());}
                        });
                        if (submitted) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
            }).detach();
        } catch (const std::exception& error) {
            sequence_render_pending=false;sequence_render_cancel.reset();sequence_running_frame.reset();sequence_running_revision.reset();
            report_error(error.what());
        }
    }

    // A play request owns one worker and one explicitly opened output device.
    // Preparing freezes the window's playhead; detached output is accepted
    // only for the same document, revision, sequence and starting frame.
    void synchronize_sequence_audio(const TimelinePosition& position)
    {
        auto state=timeline_model->sequence.get();
        const auto stop=[&] {
            if (sequence_audio_cancel) sequence_audio_cancel->store(true,std::memory_order_relaxed);
            sequence_audio_cancel.reset();sequence_audio_revision.reset();
            if (state.audio_preparing) {state.audio_preparing=false;timeline_model->sequence.set(state);}
        };
        if (!state.active || !position.playing || !sequence_render_policy || !host ||
            current_artwork().recovery()!=sequence_bound_recovery || !current_artwork().document().sequenceProject) {
            stop();return;
        }
        const auto revision=current_artwork().revision();
        if (sequence_audio_cancel && sequence_audio_revision==revision) return;
        stop();
        const auto& document=current_artwork().document();const auto& project=*document.sequenceProject;
        const auto* sequence=findTimelineSequence(project,state.sequence_id);
        if (!sequence) {timeline_model->playing(false);report_error("The audio sequence is unavailable");return;}
        const bool has_audio=std::ranges::any_of(sequence->tracks,[](const auto& value) {
            const auto* track=std::get_if<TimelineAudioTrack>(&value);
            return track && track->properties.enabled && !track->properties.muted && !track->clips.empty();
        });
        if (!has_audio) return;
        auto projection=project_sequence({project,state.sequence_id,{},false,state.maximum_items});
        const auto tick=projection && position.frame>=0 ? sequence_frame_to_ticks(*projection,std::uint64_t(position.frame)) :
            std::expected<std::int64_t,std::string_view>{std::unexpected("Invalid sequence playhead")};
        if (!sequence->audioSampleRate || !sequence->timeBase.numerator || !sequence->timeBase.denominator ||
            !tick || sequence->durationTicks<=0 || sequence->startTicks>std::numeric_limits<std::int64_t>::max()-sequence->durationTicks) {
            timeline_model->playing(false);report_error("The sequence audio timing is invalid");return;
        }
        const auto sequence_end=sequence->startTicks+sequence->durationTicks;
        if (*tick>=sequence_end) {timeline_model->playing(false);return;}
        const auto tick_limit=std::floor(static_cast<long double>(sequence_render_policy->maximum_audio_frames)*
            sequence->timeBase.denominator/(static_cast<long double>(sequence->audioSampleRate)*sequence->timeBase.numerator));
        if (!std::isfinite(tick_limit) || tick_limit<1) {
            timeline_model->playing(false);report_error("The sequence audio playback budget is too small");return;
        }
        const auto maximum_ticks=tick_limit>=std::ldexp(1.0L,std::numeric_limits<std::int64_t>::digits) ?
            std::numeric_limits<std::int64_t>::max() : std::int64_t(tick_limit);
        const TimelineTickRange requested{*tick,std::min(sequence_end-*tick,maximum_ticks)};
        const auto cache_document=sequence_cache_document_id();
        std::optional<SequenceAudioArtifact> cached;
        if (cache_document && sequence_cache_directory) {
            const auto found=std::find_if(sequence_cache.audio_artifacts.rbegin(),sequence_cache.audio_artifacts.rend(),[&](const auto& item) {
                return item.document==*cache_document && item.revision==std::to_string(revision) && item.sequence==state.sequence_id &&
                    item.ticks.duration>0 && item.ticks.start<=*tick &&
                    item.ticks.start<=std::numeric_limits<std::int64_t>::max()-item.ticks.duration &&
                    *tick<item.ticks.start+item.ticks.duration;
            });
            if (found!=sequence_cache.audio_artifacts.rend()) cached=*found;
        }
        try {
            Document snapshot;snapshot.sequenceProject=document.sequenceProject;snapshot.sequenceMedia=document.sequenceMedia;
            auto cancel=std::make_shared<std::atomic_bool>(false);
            const auto policy=*sequence_render_policy;const auto weak=weak_from_this();const auto executor=host->executor();
            const auto root=sequence_cache_directory;const auto owner_closed=sequence_owner_closed;
            const auto recovery=current_artwork().recovery();const auto sequence_id=state.sequence_id;
            const auto time_base=sequence->timeBase;const auto start_frame=position.frame;
            sequence_audio_cancel=cancel;sequence_audio_revision=revision;
            state.audio_preparing=true;timeline_model->sequence.set(state);
            std::thread([weak,executor,cancel,owner_closed,root,cached=std::move(cached),snapshot=std::move(snapshot),
                         policy,recovery,revision,sequence_id,time_base,start_frame,requested,sequence_end]() mutable {
              try {
                std::expected<SequenceAudio,std::string> audio=std::unexpected(std::string("No cached audio preview"));
                if (cached && root) audio=read_sequence_audio_artifact(root->path(),*cached,policy.maximum_audio_frames);
                if (!audio) audio=render_sequence_audio({snapshot,sequence_id,requested,policy,
                    [cancel]{return cancel->load(std::memory_order_relaxed);}});
                auto outcome=std::make_shared<std::expected<void,std::string>>(
                    std::unexpected(audio ? std::string("Sequence audio playback did not complete") : audio.error()));
                std::int64_t rendered_end=requested.start+requested.duration;
                if (audio && !cancel->load(std::memory_order_relaxed)) {
                    rendered_end=audio->range.start+audio->range.duration;
                    const long double offset=static_cast<long double>(requested.start-audio->range.start)*
                        time_base.numerator*audio->sample_rate/time_base.denominator;
                    if (!std::isfinite(offset) || offset<0 || offset>=audio->samples.size()/audio->channels) {
                        *outcome=std::unexpected("The cached audio preview does not cover the playhead");
                    } else {
                        const auto started=[weak,executor,cancel,owner_closed,recovery,revision,sequence_id,start_frame]() {
                            while (!owner_closed->load(std::memory_order_relaxed) && !cancel->load(std::memory_order_relaxed) && !weak.expired()) {
                                auto submitted=executor.post([weak,cancel,recovery,revision,sequence_id,start_frame] {
                                    auto owner=weak.lock();
                                    if (!owner || owner->closed || owner->sequence_audio_cancel!=cancel ||
                                        owner->current_artwork().recovery()!=recovery || owner->current_artwork().revision()!=revision ||
                                        owner->timeline_model->frame()!=start_frame || !owner->timeline_model->state.get().playing) {
                                        cancel->store(true,std::memory_order_relaxed);return;
                                    }
                                    auto current=owner->timeline_model->sequence.get();
                                    if (!current.active || current.sequence_id!=sequence_id) {
                                        cancel->store(true,std::memory_order_relaxed);return;
                                    }
                                    current.audio_preparing=false;owner->timeline_model->sequence.set(std::move(current));
                                });
                                if (submitted) return true;
                                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                            }
                            return false;
                        };
                        *outcome=play_sequence_audio({*audio,std::size_t(offset),"",policy.audio_playback_buffer_frames,
                            policy.audio_playback_queued_frames,[cancel]{return cancel->load(std::memory_order_relaxed);},started});
                    }
                }
                try {
                    while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,cancel,outcome,recovery,revision,sequence_id,rendered_end,sequence_end] {
                            auto owner=weak.lock();
                            if (!owner || owner->closed || owner->sequence_audio_cancel!=cancel) return;
                            owner->sequence_audio_cancel.reset();owner->sequence_audio_revision.reset();
                            auto current=owner->timeline_model->sequence.get();current.audio_preparing=false;
                            owner->timeline_model->sequence.set(current);
                            if (cancel->load(std::memory_order_relaxed) || !current.active || current.sequence_id!=sequence_id ||
                                owner->current_artwork().recovery()!=recovery || owner->current_artwork().revision()!=revision) return;
                            if (!*outcome) {owner->timeline_model->playing(false);owner->report_error(outcome->error());return;}
                            if (rendered_end>=sequence_end) owner->timeline_model->playing(false);
                            else if (owner->timeline_model->state.get().playing)
                                owner->synchronize_sequence_audio(owner->timeline_model->state.get());
                        });
                        if (submitted) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    }
                } catch (...) {}
              } catch (...) {
                // Detached workers must never let allocation or executor
                // failures terminate the process. The owner clears only this
                // worker's token, preserving any later playback request.
                try {
                    while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,cancel] {
                            auto owner=weak.lock();
                            if (!owner || owner->closed || owner->sequence_audio_cancel!=cancel) return;
                            owner->sequence_audio_cancel.reset();owner->sequence_audio_revision.reset();
                            auto current=owner->timeline_model->sequence.get();current.audio_preparing=false;
                            owner->timeline_model->sequence.set(current);
                            owner->timeline_model->playing(false);
                            owner->report_error("Sequence audio preparation failed");
                        });
                        if (submitted) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    }
                } catch (...) {}
              }
            }).detach();
        } catch (const std::exception& error) {
            stop();timeline_model->playing(false);report_error(error.what());
        }
    }

    // Restore the prior canvas timeline, including its playback position, and
    // invalidate pending work before releasing this window's preview pixels.
    void leave_sequence_timeline()
    {
        // Keep the model and viewport in agreement if a gesture or rendering
        // failure prevents the existing canvas preview from being restored.
        const auto restored=canvas.set_sequence_preview({});
        if (!restored) {report_error(restored.error());return;}
        sequence_move_gesture.reset();
        (void)canvas.set_sequence_navigation_only(false);
        if (sequence_render_cancel) sequence_render_cancel->store(true,std::memory_order_relaxed);
        if (sequence_audio_cancel) sequence_audio_cancel->store(true,std::memory_order_relaxed);
        sequence_audio_cancel.reset();sequence_audio_revision.reset();
        sequence_queued_frame.reset();
        sequence_displayed_frame.reset();
        auto state=timeline_model->sequence.get();state.active=false;state.audio_preparing=false;timeline_model->sequence.set(std::move(state));
        if (pre_sequence_position) {timeline_model->state.set(*pre_sequence_position);pre_sequence_position.reset();}
        sequence_bound_recovery.clear();
        if (view) {view->refresh_document(current_artwork().document(),current_artwork().selected());
                   view->select_layers(current_artwork().selected(),current_artwork().selected_layers());}
        published_sequence_menu.reset();refresh_layer_menus();
    }

    // Enter the document's active sequence without reusing layer identities as
    // clip identities. The prior canvas position is retained for later return.
    void enter_sequence_timeline()
    {
        if (!sequence_render_policy || placeholder || mobile_storage_pending || pending_document_effect ||
            pending_save_replacement || pending_equalize || canvas.interaction_active() || canvas.crop_active() ||
            canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active()) {
            status("Finish the current interaction and open a sequence document");return;
        }
        const auto& document=current_artwork().document();
        if (!document.sequenceProject) {status("The document has no sequence");return;}
        const auto* sequence=findTimelineSequence(*document.sequenceProject,document.sequenceProject->activeSequenceId);
        if (!sequence || !sequence->editingFrameRate.denominator || !sequence->timeBase.denominator) {
            report_error("The active sequence timing is invalid");return;
        }
        const auto rate=double(sequence->editingFrameRate.numerator)/sequence->editingFrameRate.denominator;
        const auto duration=double(sequence->durationTicks)*sequence->timeBase.numerator/sequence->timeBase.denominator;
        if (!std::isfinite(rate) || rate<=0 || rate>240 || !std::isfinite(duration) || duration<=0 ||
            duration*rate>std::numeric_limits<int>::max()) {
            report_error("The sequence timing exceeds the timeline view limits");return;
        }
        auto projection=project_sequence({*document.sequenceProject,sequence->id,{},false,sequence_render_policy->maximum_items});
        if (!projection) {report_error(projection.error());return;}
        if (canvas.pattern_preview()) {
            if (main) main->pattern_preview.set(false);
            if (canvas.pattern_preview()) {status("Finish Pattern Preview before opening the sequence");return;}
        }
        if (!canvas.set_sequence_navigation_only(true)) {
            status("Finish the current canvas interaction first");return;
        }
        auto state=timeline_model->sequence.get();state.active=true;state.sequence_id=sequence->id;
        state.maximum_items=sequence_render_policy->maximum_items;
        state.first_track_is_bottom=sequence_render_policy->track_order==SequenceTrackOrder::first_is_bottom;
        state.selected_clip_ids.clear();state.target_track_ids.clear();state.active_caption_track_id.clear();
        for (const auto& track:projection->tracks) {
            state.target_track_ids.push_back(track.id);
            if (track.kind==TimelineStreamKind::Subtitle) state.active_caption_track_id=track.id;
        }
        pre_sequence_position=timeline_model->state.get();sequence_bound_recovery=current_artwork().recovery();
        timeline_model->sequence.set(std::move(state));
        auto position=timeline_model->state.get();position.frame=0;position.rate=rate;position.duration=duration;position.playing=false;
        {
            applying_document_timing=true;
            const ScopeExit release([&] {applying_document_timing=false;});
            timeline_model->state.set(position);
        }
        if (view) view->refresh_document(document,current_artwork().selected());
        published_sequence_menu.reset();refresh_layer_menus();request_sequence_frame(0);
    }

    // Resolve selection against the current project instead of granting a row
    // callback authority to mutate document or window state directly.
    void select_sequence_clip(const std::string& track_id,const std::string& clip_id,bool additive)
    {
        auto state=timeline_model->sequence.get();const auto& document=current_artwork().document();
        if (!state.active || !document.sequenceProject) return;
        const auto* sequence=findTimelineSequence(*document.sequenceProject,state.sequence_id);
        const auto* track=sequence ? findTimelineTrack(*sequence,track_id) : nullptr;
        if (!track) {report_error("The sequence track is unavailable");return;}
        bool contains=clip_id.empty();
        std::visit([&](const auto& typed) {
            contains=contains || std::ranges::any_of(typed.clips,[&](const auto& clip){return clip.properties.id==clip_id;});
        },*track);
        if (!contains) {report_error("The selected clip is not on that track");return;}
        std::vector<std::string> requested;if (!clip_id.empty()) requested.push_back(clip_id);
        auto resolved=SequenceSelectionPlanner{}.execute({*document.sequenceProject,state.sequence_id,{},requested,
                                                           false,state.linked_selection,state.maximum_items});
        if (!resolved) {report_error(resolved.error());return;}
        if (additive && !clip_id.empty()) {
            const bool remove=std::ranges::find(state.selected_clip_ids,clip_id)!=state.selected_clip_ids.end();
            if (remove) {
                std::erase_if(state.selected_clip_ids,[&](const auto& id){return std::ranges::find(*resolved,id)!=resolved->end();});
            } else {
                auto combined=SequenceSelectionPlanner{}.execute({*document.sequenceProject,state.sequence_id,
                    state.selected_clip_ids,*resolved,true,false,state.maximum_items});
                if (!combined) {report_error(combined.error());return;}
                state.selected_clip_ids=std::move(*combined);
            }
        } else state.selected_clip_ids=std::move(*resolved);
        timeline_model->sequence.set(std::move(state));published_sequence_menu.reset();refresh_layer_menus();
    }

    bool begin_sequence_move()
    {
        sequence_move_gesture.reset();
        const auto state=timeline_model->sequence.get();
        if (!test && !license.local_edits_allowed()) {status("Sign in to verify your Congregation license");return false;}
        if (!state.active || state.selected_clip_ids.empty() || placeholder || mobile_storage_pending ||
            pending_document_effect || pending_save_replacement || pending_equalize ||
            canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() ||
            canvas.quick_mask_active() || current_artwork().stroke_active() || timeline_model->frame()<0 ||
            current_artwork().recovery()!=sequence_bound_recovery || !current_artwork().document().sequenceProject) {
            status("Finish the current interaction before moving sequence clips");return false;
        }
        timeline_model->playing(false);
        sequence_move_gesture=SequenceMoveGesture{current_artwork().recovery(),state.sequence_id,
            state.selected_clip_ids,current_artwork().revision(),std::uint64_t(timeline_model->frame()),state.maximum_items};
        return true;
    }

    bool sequence_move_is_current(const SequenceMoveGesture& gesture)
    {
        const auto state=timeline_model->sequence.get();
        return state.active && state.sequence_id==gesture.sequence_id && state.selected_clip_ids==gesture.clip_ids &&
            current_artwork().recovery()==gesture.recovery && current_artwork().revision()==gesture.revision &&
            current_artwork().document().sequenceProject && !current_artwork().stroke_active() &&
            !placeholder && !mobile_storage_pending &&
            !pending_document_effect && !pending_save_replacement && !pending_equalize &&
            !canvas.interaction_active() && !canvas.crop_active() && !canvas.polygon_active() && !canvas.quick_mask_active();
    }

    std::optional<SequenceMovePreview> preview_sequence_move(double delta,double scale,double tolerance,
                                                              const std::string& source={},const std::string& target={})
    {
        if (!sequence_move_gesture || !sequence_move_is_current(*sequence_move_gesture)) return {};
        const auto& gesture=*sequence_move_gesture;
        const auto candidate=move_sequence_clips({*current_artwork().document().sequenceProject,gesture.sequence_id,
            gesture.clip_ids,delta,scale,tolerance,gesture.playhead_frame,timeline_model->snap_enabled.get(),gesture.maximum_items,
            source,target,true});
        if (!candidate) return {};
        return SequenceMovePreview{candidate->plan.delta_frames,candidate->plan.snapped_frame,candidate->plan.track_destinations};
    }

    void commit_sequence_move(double delta,double scale,double tolerance,
                              const std::string& source={},const std::string& target={})
    {
        auto gesture=std::exchange(sequence_move_gesture,std::nullopt);
        if (!gesture || !sequence_move_is_current(*gesture)) {
            status("The sequence changed before the clip move");return;
        }
        if (!test && !license.local_edits_allowed()) {status("Sign in to verify your Congregation license");return;}
        auto result=move_sequence_clips({*current_artwork().document().sequenceProject,gesture->sequence_id,
            gesture->clip_ids,delta,scale,tolerance,gesture->playhead_frame,timeline_model->snap_enabled.get(),gesture->maximum_items,
            source,target,true});
        if (!result) {report_error(result.error());return;}
        if (!result->plan.delta_ticks && result->plan.track_destinations.empty()) return;
        if (!current_artwork().publish_sequence_project(std::move(result->project),gesture->revision)) {
            report_error(current_artwork().error());return;
        }
        published_sequence_menu.reset();publish_sequence_menu();status("Sequence clips moved");
    }

    void target_sequence_track(const std::string& id,bool additive)
    {
        auto state=timeline_model->sequence.get();const auto& document=current_artwork().document();
        const auto* sequence=state.active && document.sequenceProject ? findTimelineSequence(*document.sequenceProject,state.sequence_id) : nullptr;
        if (!sequence || !findTimelineTrack(*sequence,id)) {report_error("The sequence track is unavailable");return;}
        const auto found=std::ranges::find(state.target_track_ids,id);
        if (!additive) state.target_track_ids={id};
        else if (found==state.target_track_ids.end()) state.target_track_ids.push_back(id);
        else state.target_track_ids.erase(found);
        const auto* target=findTimelineTrack(*sequence,id);
        const bool selected=std::ranges::find(state.target_track_ids,id)!=state.target_track_ids.end();
        if (target && std::holds_alternative<TimelineSubtitleTrack>(*target) && selected)
            state.active_caption_track_id=id;
        else if (!additive || state.active_caption_track_id==id)
            state.active_caption_track_id.clear();
        const bool refresh_caption_rows=state.caption_visibility==CaptionTrackVisibility::targeted;
        timeline_model->sequence.set(std::move(state));
        if (refresh_caption_rows && view) view->refresh_document(document,current_artwork().selected());
        published_sequence_menu.reset();refresh_layer_menus();publish_sequence_menu();
    }

    void follow_sequence_playhead(int frame)
    {
        auto state=timeline_model->sequence.get();const auto& document=current_artwork().document();
        if (!state.active || !state.selection_follows_playhead || !document.sequenceProject || frame<0) return;
        const auto projected=project_sequence({*document.sequenceProject,state.sequence_id,{},false,state.maximum_items});
        if (!projected) {report_error(projected.error());return;}
        const auto ticks=sequence_frame_to_ticks(*projected,std::uint64_t(frame));
        if (!ticks) {report_error(std::string(ticks.error()));return;}
        auto selected=SequencePlayheadSelection{}.execute({*document.sequenceProject,state.sequence_id,
            state.target_track_ids,*ticks,state.linked_selection,state.maximum_items});
        if (!selected) {report_error(selected.error());return;}
        state.selected_clip_ids=std::move(*selected);timeline_model->sequence.set(std::move(state));
        published_sequence_menu.reset();publish_sequence_menu();
    }

    // Undo, document switching or remote edits can remove the sequence or its
    // selected identities. Keep only IDs still owned by this exact document.
    void reconcile_sequence_window()
    {
        auto state=timeline_model->sequence.get();
        if (!state.active) return;
        const auto& document=current_artwork().document();
        if (current_artwork().recovery()!=sequence_bound_recovery || !document.sequenceProject ||
            !findTimelineSequence(*document.sequenceProject,state.sequence_id)) {
            leave_sequence_timeline();return;
        }
        const auto* sequence=findTimelineSequence(*document.sequenceProject,state.sequence_id);
        std::erase_if(state.selected_clip_ids,[&](const auto& id){return !findTimelineClip(*sequence,id);});
        std::erase_if(state.target_track_ids,[&](const auto& id){return !findTimelineTrack(*sequence,id);});
        if (std::ranges::find(state.target_track_ids,state.active_caption_track_id)==state.target_track_ids.end())
            state.active_caption_track_id.clear();
        timeline_model->sequence.set(std::move(state));
        published_sequence_menu.reset();publish_sequence_menu();
    }

    // A render job owns only a detached project/media snapshot and a private
    // temporary directory. The owner adopts all artifacts together only while
    // the same workspace document and revision remain present.
    void perform_sequence_cache_action(Action action)
    {
        if (action==Action::sequence_cancel_render) {
            if (sequence_batch_cancel) sequence_batch_cancel->store(true,std::memory_order_relaxed);
            status("Cancelling sequence render");return;
        }
        const auto state=timeline_model->sequence.get();
        const auto document_id=sequence_cache_document_id();
        const auto& document=current_artwork().document();
        if (!state.active || !sequence_render_policy || !document_id || !document.sequenceProject ||
            current_artwork().recovery()!=sequence_bound_recovery || sequence_batch_pending) {
            status("Open a sequence and finish its current render first");return;
        }
        const auto projected=project_sequence({*document.sequenceProject,state.sequence_id,state.selected_clip_ids,
                                                false,state.maximum_items});
        if (!projected) {report_error(projected.error());return;}
        std::optional<TimelineTickRange> ticks;
        if (action==Action::sequence_render_selection) {
            std::optional<std::int64_t> start,end;
            for (const auto& track:projected->tracks) for (const auto& clip:track.clips) {
                if (!clip.selected || clip.duration_ticks<=0 ||
                    clip.start_ticks>std::numeric_limits<std::int64_t>::max()-clip.duration_ticks) continue;
                start=start ? std::min(*start,clip.start_ticks) : clip.start_ticks;
                const auto clip_end=clip.start_ticks+clip.duration_ticks;
                end=end ? std::max(*end,clip_end) : clip_end;
            }
            if (start && end && *end>*start) ticks=TimelineTickRange{*start,*end-*start};
        } else if (action!=Action::sequence_delete_render_files) ticks=projected->work_area;
        std::optional<iiTimelineRender::FrameRange> range;
        if (ticks) {
            const auto maximum=action==Action::sequence_delete_work_area_render_files
                ? std::numeric_limits<std::size_t>::max() : sequence_render_policy->maximum_render_batch_frames;
            auto value=sequence_render_frame_range(*projected,*ticks,maximum);
            if (!value) {report_error(value.error());return;}range=*value;
        }
        if (action!=Action::sequence_delete_render_files && !range) {
            status(action==Action::sequence_render_selection ? "Select sequence clips first" : "Set a sequence work area first");return;
        }
        if (action==Action::sequence_delete_render_files || action==Action::sequence_delete_work_area_render_files) {
            if (!sequence_cache_directory) {status("No sequence render files to delete");return;}
            const auto removed=invalidate_sequence_cache(sequence_cache,sequence_cache_directory->path(),
                {*document_id,std::nullopt,state.sequence_id,range});
            published_sequence_menu.reset();publish_sequence_menu();
            if (!removed) {report_error(removed.error());return;}
            status(*removed ? "Sequence render files deleted" : "No sequence render files to delete");return;
        }
        if (!host || sequence_batch_generation==std::numeric_limits<std::uint64_t>::max()) {
            report_error("The sequence render worker is unavailable");return;
        }
        try {
            if (!sequence_cache_directory) {
                const auto parent=std::filesystem::absolute(directory/"render-cache");
                iiFileProvider::native::File::createDirectories(parent);
                auto created=std::make_shared<iiFileProvider::native::TemporaryDirectory>(parent);
                if (!created->isValid()) {report_error("Cannot create the private sequence render directory");return;}
                sequence_cache_directory=std::move(created);
            }
            const auto generation=++sequence_batch_generation;
            const auto revision=current_artwork().revision();
            if (action==Action::sequence_render_audio) {
                if (sequence_cache.stored_bytes>sequence_render_policy->maximum_cached_bytes) {
                    report_error("The sequence render cache exceeds its configured limit");return;
                }
                auto cancel=std::make_shared<std::atomic_bool>(false);
                auto outcome=std::make_shared<std::expected<SequenceAudioArtifact,std::string>>(
                    std::unexpected(std::string("The sequence audio render did not complete")));
                Document snapshot;snapshot.sequenceProject=document.sequenceProject;snapshot.sequenceMedia=document.sequenceMedia;
                const auto recovery=current_artwork().recovery();const auto policy=*sequence_render_policy;
                const auto root=sequence_cache_directory;const auto weak=weak_from_this();const auto executor=host->executor();
                const auto owner_closed=sequence_owner_closed;
                const auto allowance=policy.maximum_cached_bytes-sequence_cache.stored_bytes;
                sequence_batch_cancel=cancel;sequence_batch_pending=true;
                published_sequence_menu.reset();publish_sequence_menu();
                std::thread([weak,executor,cancel,owner_closed,outcome,root,snapshot=std::move(snapshot),policy,
                             recovery,revision,generation,document_id=*document_id,sequence_id=state.sequence_id,
                             tick_range=*ticks,frame_range=*range,allowance]() mutable {
                    try {
                        *outcome=render_sequence_audio_batch({snapshot,document_id,std::to_string(revision),sequence_id,
                            "audio-"+std::to_string(generation),tick_range,frame_range,policy,root->path(),allowance,
                            [cancel]{return cancel->load(std::memory_order_relaxed);}});
                    } catch (...) {}
                    bool delivered=false;
                    try {
                        while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                            auto submitted=executor.post([weak,cancel,outcome,root,recovery,revision,generation,document_id,sequence_id] {
                                auto owner=weak.lock();
                                if (!owner || owner->closed || owner->sequence_batch_cancel!=cancel) {
                                    if (*outcome) discard_sequence_audio(root->path(),**outcome);return;
                                }
                                owner->sequence_batch_cancel.reset();owner->sequence_batch_pending=false;
                                const auto target=std::ranges::find(owner->document_workspace.documents,document_id,&WorkspaceDocument::id);
                                const bool valid=target!=owner->document_workspace.documents.end() && target->artwork &&
                                    target->artwork->recovery()==recovery && target->artwork->revision()==revision &&
                                    target->artwork->document().sequenceProject &&
                                    findTimelineSequence(*target->artwork->document().sequenceProject,sequence_id);
                                if (cancel->load(std::memory_order_relaxed) || !valid || owner->sequence_batch_generation!=generation) {
                                    if (*outcome) discard_sequence_audio(root->path(),**outcome);
                                    owner->status("Sequence audio render cancelled or document changed");
                                } else if (!*outcome) owner->report_error(outcome->error());
                                else {
                                    auto adopted=adopt_sequence_audio(owner->sequence_cache,**outcome,
                                                                      owner->sequence_render_policy->maximum_cached_bytes);
                                    if (!adopted) {discard_sequence_audio(root->path(),**outcome);owner->report_error(adopted.error());}
                                    else owner->status("Sequence audio render completed");
                                }
                                owner->published_sequence_menu.reset();owner->publish_sequence_menu();
                            });
                            if (submitted) {delivered=true;break;}
                            std::this_thread::sleep_for(std::chrono::milliseconds(20));
                        }
                    } catch (...) {}
                    if (!delivered && *outcome) discard_sequence_audio(root->path(),**outcome);
                }).detach();
                status("Rendering sequence audio");return;
            }
            iiTimelineRender::RenderRequest wanted{"batch-"+std::to_string(generation),*document_id,
                std::to_string(revision),state.sequence_id,*range,std::nullopt,std::nullopt};
            auto plan=iiTimelineRender::plan(sequence_cache.index,wanted);
            std::vector<SequenceCaptionBitmap> caption_bitmaps;
            if (!plan.frames_to_render.empty()) {
                std::vector<std::uint64_t> caption_frames;caption_frames.reserve(plan.frames_to_render.size());
                for (const auto value:plan.frames_to_render) {
                    if (value<0) {report_error("The sequence caption render interval is invalid");return;}
                    caption_frames.push_back(std::uint64_t(value));
                }
                auto prepared=rasterize_sequence_frame_captions(document,state.sequence_id,caption_frames,
                    sequence_caption_policy ? &*sequence_caption_policy : nullptr,sequence_render_policy->maximum_items,
                    sequence_render_policy->maximum_matches,sequence_render_policy->maximum_media_bytes,
                    sequence_render_policy->maximum_total_pixels,native_sequence_caption_text_backend());
                if (!prepared) {report_error(prepared.error());return;}
                caption_bitmaps=std::move(*prepared);
            }
            auto cached_artifacts=sequence_cache.artifacts;
            auto cache_index=sequence_cache.index;
            if (sequence_cache.stored_bytes>sequence_render_policy->maximum_cached_bytes) {
                report_error("The sequence render cache exceeds its configured limit");return;
            }
            const auto allowance=sequence_render_policy->maximum_cached_bytes-sequence_cache.stored_bytes;
            auto cancel=std::make_shared<std::atomic_bool>(false);
            auto outcome=std::make_shared<std::expected<SequenceRenderBatchGroup,std::string>>(
                std::unexpected(std::string("The sequence render did not complete")));
            Document snapshot;snapshot.sequenceProject=document.sequenceProject;snapshot.sequenceMedia=document.sequenceMedia;
            const auto recovery=current_artwork().recovery();const auto policy=*sequence_render_policy;
            const auto root=sequence_cache_directory;const auto weak=weak_from_this();const auto executor=host->executor();
            const auto owner_closed=sequence_owner_closed;
            sequence_batch_cancel=cancel;sequence_batch_pending=true;
            published_sequence_menu.reset();publish_sequence_menu();
            const bool effects_only=action==Action::sequence_render_effects;
            std::thread([weak,executor,cancel,owner_closed,outcome,root,plan=std::move(plan),
                         cached_artifacts=std::move(cached_artifacts),cache_index=std::move(cache_index),snapshot=std::move(snapshot),
                         caption_bitmaps=std::move(caption_bitmaps),policy,recovery,revision,generation,
                         document_id=*document_id,sequence_id=state.sequence_id,allowance,effects_only]() mutable {
                try {
                    *outcome=render_sequence_batch_group({snapshot,plan,cached_artifacts,sequence_id,"batch-"+std::to_string(generation),policy,
                        root->path(),allowance,policy.maximum_render_batch_frames,
                        [cancel]{return cancel->load(std::memory_order_relaxed);},caption_bitmaps},cache_index,effects_only,
                        software_sequence_frame_requires_preview);
                } catch (...) {}
                bool delivered=false;
                try {
                    while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,cancel,outcome,root,recovery,revision,generation,document_id,sequence_id,effects_only] {
                            auto owner=weak.lock();
                            if (!owner || owner->closed || owner->sequence_batch_cancel!=cancel) {
                                if (*outcome) discard_sequence_batch_group(root->path(),**outcome);return;
                            }
                            owner->sequence_batch_cancel.reset();owner->sequence_batch_pending=false;
                            const auto target=std::ranges::find(owner->document_workspace.documents,document_id,&WorkspaceDocument::id);
                            const bool valid=target!=owner->document_workspace.documents.end() && target->artwork &&
                                target->artwork->recovery()==recovery && target->artwork->revision()==revision &&
                                target->artwork->document().sequenceProject &&
                                findTimelineSequence(*target->artwork->document().sequenceProject,sequence_id);
                            if (cancel->load(std::memory_order_relaxed) || !valid || owner->sequence_batch_generation!=generation) {
                                if (*outcome) discard_sequence_batch_group(root->path(),**outcome);
                                owner->status("Sequence render cancelled or document changed");
                            } else if (!*outcome) owner->report_error(outcome->error());
                            else {
                                auto adopted=adopt_sequence_batch_group(owner->sequence_cache,**outcome,
                                                                  owner->sequence_render_policy->maximum_cached_bytes);
                                if (!adopted) {discard_sequence_batch_group(root->path(),**outcome);owner->report_error(adopted.error());}
                                else owner->status(effects_only && outcome->value().batches.empty()
                                    ? "No unrendered sequence effects in the work area" : "Sequence render completed");
                            }
                            owner->published_sequence_menu.reset();owner->publish_sequence_menu();
                        });
                        if (submitted) {delivered=true;break;}
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
                if (!delivered && *outcome) discard_sequence_batch_group(root->path(),**outcome);
            }).detach();
            status("Rendering sequence frames");
        } catch (const std::exception& error) {
            sequence_batch_cancel.reset();sequence_batch_pending=false;
            published_sequence_menu.reset();publish_sequence_menu();report_error(error.what());
        }
    }

    // All menu edits first produce a detached SDK plan, then publish only if
    // the document revision still matches. Work-area operations use the
    // sequence's explicit half-open range and never alter canvas layers.
    void perform_sequence_action(Action action)
    {
        if (action==Action::toggle_sequence_timeline) {
            if (timeline_model->sequence.get().active) leave_sequence_timeline();else enter_sequence_timeline();
            return;
        }
        auto state=timeline_model->sequence.get();
        if (!state.active || !sequence_render_policy || current_artwork().recovery()!=sequence_bound_recovery ||
            !current_artwork().document().sequenceProject) {status("Open the sequence timeline first");return;}
        if (action==Action::sequence_linked_selection || action==Action::sequence_selection_follows ||
            action==Action::sequence_show_through) {
            if (action==Action::sequence_linked_selection) state.linked_selection=!state.linked_selection;
            else if (action==Action::sequence_selection_follows) state.selection_follows_playhead=!state.selection_follows_playhead;
            else state.show_through_edits=!state.show_through_edits;
            timeline_model->sequence.set(state);
            if (action==Action::sequence_show_through && view)
                view->refresh_document(current_artwork().document(),current_artwork().selected());
            if (action==Action::sequence_selection_follows && state.selection_follows_playhead)
                follow_sequence_playhead(timeline_model->frame());
            published_sequence_menu.reset();publish_sequence_menu();return;
        }
        if (action==Action::sequence_show_caption_tracks || action==Action::sequence_hide_caption_tracks ||
            action==Action::sequence_show_targeted_caption_tracks) {
            const auto* sequence=findTimelineSequence(*current_artwork().document().sequenceProject,state.sequence_id);
            const bool targeted=sequence && std::ranges::any_of(sequence->tracks,[&](const auto& item) {
                const auto* track=std::get_if<TimelineSubtitleTrack>(&item);
                return track && track->properties.id==state.active_caption_track_id &&
                    std::ranges::find(state.target_track_ids,track->properties.id)!=state.target_track_ids.end();
            });
            if (action==Action::sequence_show_targeted_caption_tracks && !targeted) {
                status("Select a caption track first");return;
            }
            state.caption_visibility=action==Action::sequence_show_caption_tracks ? CaptionTrackVisibility::all :
                action==Action::sequence_hide_caption_tracks ? CaptionTrackVisibility::hidden : CaptionTrackVisibility::targeted;
            timeline_model->sequence.set(std::move(state));
            if (view) view->refresh_document(current_artwork().document(),current_artwork().selected());
            published_sequence_menu.reset();publish_sequence_menu();return;
        }
        if (action==Action::sequence_next_caption || action==Action::sequence_previous_caption) {
            if (placeholder || mobile_storage_pending || pending_document_effect || pending_save_replacement ||
                pending_equalize || canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() ||
                canvas.quick_mask_active() || current_artwork().stroke_active() || timeline_model->frame()<0) {
                status("Finish the current interaction before navigating captions");return;
            }
            const auto found=navigate_sequence_caption({*current_artwork().document().sequenceProject,
                state.sequence_id,std::uint64_t(timeline_model->frame()),
                action==Action::sequence_previous_caption,state.maximum_items});
            if (!found) {report_error(found.error());return;}
            if (!*found) {status("No caption in that direction");return;}
            const auto timing=timeline_model->state.get();
            const auto time=timeline_gap_seek_time(static_cast<FrameIndex>(**found),timing.rate,timing.duration);
            if (!time) {report_error(std::string(time.error()));return;}
            timeline_model->playing(false);
            if (!timeline_model->scrub(*time)) {report_error("The timeline playhead could not move to the caption");return;}
            status("Moved to caption");return;
        }
        if (!test && !license.local_edits_allowed()) {status("Sign in to verify your Congregation license");return;}
        if (pending_document_effect || pending_save_replacement || pending_equalize || canvas.interaction_active() ||
            canvas.crop_active() || canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active()) {
            status("Finish the current interaction before editing the sequence");return;
        }
        const auto revision=current_artwork().revision();
        const auto& project=*current_artwork().document().sequenceProject;
        const auto* sequence=findTimelineSequence(project,state.sequence_id);
        const auto projection=project_sequence({project,state.sequence_id,state.selected_clip_ids,
                                                 state.show_through_edits,state.maximum_items});
        if (!sequence || !projection || timeline_model->frame()<0) {
            report_error(projection ? "The sequence playhead is invalid" : projection.error());return;
        }
        const auto tick=sequence_frame_to_ticks(*projection,std::uint64_t(timeline_model->frame()));
        if (!tick) {report_error(std::string(tick.error()));return;}
        if (action==Action::sequence_set_work_start || action==Action::sequence_set_work_end) {
            if (sequence->durationTicks<=0 || sequence->startTicks>std::numeric_limits<std::int64_t>::max()-sequence->durationTicks) {
                report_error("The sequence range is invalid");return;
            }
            const auto sequence_end=sequence->startTicks+sequence->durationTicks;
            auto start=sequence->workArea ? sequence->workArea->start : sequence->startTicks;
            auto end=sequence->workArea ? start+sequence->workArea->duration : sequence_end;
            if (action==Action::sequence_set_work_start) {
                start=*tick;if (start>=end) end=sequence_end;
            } else {
                end=*tick;if (end<=start) start=sequence->startTicks;
            }
            if (start<sequence->startTicks || end>sequence_end || start>=end) {
                status("Place the playhead inside the sequence work area");return;
            }
            auto candidate=project;
            auto* editable=findTimelineSequence(candidate,state.sequence_id);
            if (!editable) {report_error("The sequence is unavailable");return;}
            editable->workArea=TimelineTickRange{start,end-start};
            if (!current_artwork().publish_sequence_project(std::move(candidate),revision)) {
                report_error(current_artwork().error());return;
            }
            published_sequence_menu.reset();publish_sequence_menu();status("Sequence work area updated");return;
        }
        if (sequence_identity_counter==std::numeric_limits<std::uint64_t>::max()) {
            report_error("Sequence edit identities are exhausted");return;
        }
        const auto prefix="sequence-"+std::to_string(revision)+"-"+std::to_string(++sequence_identity_counter);
        if (action==Action::sequence_add_caption) {
            if (!sequence_caption_policy) {report_error("Caption creation policy is unavailable");return;}
            auto candidate=plan_sequence_caption_insert({project,state.sequence_id,state.active_caption_track_id,
                prefix+"-caption",sequence_caption_policy->initial_text,*tick,
                sequence_caption_policy->default_duration_milliseconds,state.maximum_items});
            if (!candidate) {report_error(candidate.error());return;}
            const auto clip_id=candidate->clip_id;
            if (!current_artwork().publish_sequence_project(std::move(candidate->project),revision)) {
                report_error(current_artwork().error());return;
            }
            auto next=timeline_model->sequence.get();next.selected_clip_ids={clip_id};
            timeline_model->sequence.set(std::move(next));
            if (view) view->refresh_document(current_artwork().document(),current_artwork().selected());
            request_sequence_frame(timeline_model->frame());
            published_sequence_menu.reset();publish_sequence_menu();status("Caption added");return;
        }
        if (action==Action::sequence_split_caption) {
            auto candidate=plan_sequence_caption_split({project,state.sequence_id,state.active_caption_track_id,
                                                        prefix,*tick,state.maximum_items});
            if (!candidate) {report_error(candidate.error());return;}
            const auto left=candidate->left_clip_id,right=candidate->right_clip_id;
            if (!current_artwork().publish_sequence_project(std::move(candidate->project),revision)) {
                report_error(current_artwork().error());return;
            }
            auto next=timeline_model->sequence.get();next.selected_clip_ids={left,right};
            timeline_model->sequence.set(std::move(next));
            if (view) view->refresh_document(current_artwork().document(),current_artwork().selected());
            request_sequence_frame(timeline_model->frame());
            published_sequence_menu.reset();publish_sequence_menu();status("Caption split");return;
        }
        if (action==Action::sequence_merge_captions) {
            auto candidate=plan_sequence_caption_merge({project,state.sequence_id,state.selected_clip_ids,
                state.maximum_items,current_artwork().history_budget()});
            if (!candidate) {report_error(candidate.error());return;}
            const auto merged_id=candidate->clip_id;
            if (!current_artwork().publish_sequence_project(std::move(candidate->project),revision)) {
                report_error(current_artwork().error());return;
            }
            auto next=timeline_model->sequence.get();next.selected_clip_ids={merged_id};
            timeline_model->sequence.set(std::move(next));
            if (view) view->refresh_document(current_artwork().document(),current_artwork().selected());
            request_sequence_frame(timeline_model->frame());
            published_sequence_menu.reset();publish_sequence_menu();status("Captions merged");return;
        }
        if (action==Action::sequence_video_transition || action==Action::sequence_audio_transition ||
            action==Action::sequence_default_transitions) {
            const auto scope=action==Action::sequence_video_transition ? SequenceDefaultTransitionScope::video :
                action==Action::sequence_audio_transition ? SequenceDefaultTransitionScope::audio :
                SequenceDefaultTransitionScope::selection;
            auto candidate=plan_default_sequence_transitions({project,state.sequence_id,prefix,state.selected_clip_ids,
                state.target_track_ids,*tick,scope,sequence_render_policy->default_video_transition_frames,
                sequence_render_policy->default_audio_transition_milliseconds,state.maximum_items});
            if (!candidate) {report_error(candidate.error());return;}
            if (!current_artwork().publish_sequence_project(std::move(*candidate),revision)) {
                report_error(current_artwork().error());return;
            }
            published_sequence_menu.reset();publish_sequence_menu();status("Default sequence transitions applied");return;
        }
        SequenceCommandRequest request{project,state.sequence_id,SequenceCommand::split};
        request.maximum_items=state.maximum_items;request.playhead_ticks=*tick;request.id_prefix=prefix;
        request.track_ids=state.target_track_ids;
        if (action==Action::sequence_add_edit || action==Action::sequence_add_edit_all) {
            std::vector<std::string> candidates;
            if (action==Action::sequence_add_edit && !state.selected_clip_ids.empty()) candidates=state.selected_clip_ids;
            else for (const auto& track:sequence->tracks) {
                const auto& properties=timelineTrackProperties(track);
                if (action!=Action::sequence_add_edit_all &&
                    std::ranges::find(state.target_track_ids,properties.id)==state.target_track_ids.end()) continue;
                std::visit([&](const auto& typed) {
                    for (const auto& clip:typed.clips) candidates.push_back(clip.properties.id);
                },track);
            }
            std::vector<std::string> crossing;
            for (const auto& id:candidates) {
                const auto clip=findTimelineClip(*sequence,id);
                if (!clip) {report_error("A selected sequence clip is unavailable");return;}
                const auto& range=timelineClipProperties(clip).timelineRange;
                if (range.duration>0 && range.start<=std::numeric_limits<std::int64_t>::max()-range.duration &&
                    range.start<*tick && *tick<range.start+range.duration) crossing.push_back(id);
            }
            if (crossing.empty()) {status("No selected clip crosses the playhead");return;}
            if (state.linked_selection) {
                auto linked=SequenceSelectionPlanner{}.execute({project,state.sequence_id,{},crossing,false,true,state.maximum_items});
                if (!linked) {report_error(linked.error());return;}crossing=std::move(*linked);
            }
            auto identities=prepare_sequence_split({project,state.sequence_id,prefix,crossing,*tick,state.maximum_items});
            if (!identities) {report_error(identities.error());return;}
            request.split_targets=std::move(identities->clips);request.split_links=std::move(identities->links);
        } else if (action==Action::sequence_extend_edit) {
            if (state.selected_clip_ids.empty()) {status("Select an edit before extending it");return;}
            bool before=true,after=true;
            for (const auto& id:state.selected_clip_ids) {
                const auto clip=findTimelineClip(*sequence,id);
                if (!clip) {report_error("A selected sequence clip is unavailable");return;}
                const auto& range=timelineClipProperties(clip).timelineRange;
                if (range.duration<=0 || range.start>std::numeric_limits<std::int64_t>::max()-range.duration) {
                    report_error("A selected sequence clip has invalid timing");return;
                }
                before=before && *tick<=range.start;after=after && *tick>=range.start+range.duration;
            }
            if (!before && !after) {status("Place the playhead beyond the selected clip edge");return;}
            request.command=before ? SequenceCommand::extend_start : SequenceCommand::extend_end;
            request.clip_ids=state.selected_clip_ids;
        } else if (action==Action::sequence_close_gap) {
            auto gap=sequence_gap_at_playhead({project,state.sequence_id,state.target_track_ids,*tick,state.maximum_items});
            if (!gap) {report_error(gap.error());return;}
            if (!*gap) {status("There is no common gap at the playhead");return;}
            request.command=SequenceCommand::close_gap;request.range=**gap;
        } else {
            if (!sequence->workArea || sequence->workArea->duration<=0) {status("Set a sequence work area first");return;}
            request.range=*sequence->workArea;
            if (action==Action::sequence_lift) request.command=SequenceCommand::lift;
            else if (action==Action::sequence_extract) request.command=SequenceCommand::extract;
            else if (action==Action::sequence_make_subsequence) {
                request.command=SequenceCommand::make_subsequence;request.new_sequence_id=prefix+"-subsequence";
            } else return;
        }
        auto candidate=plan_sequence_command(request);
        if (!candidate) {report_error(candidate.error());return;}
        const auto new_sequence=request.new_sequence_id;
        if (!new_sequence.empty()) candidate->activeSequenceId=new_sequence;
        if (!current_artwork().publish_sequence_project(std::move(*candidate),revision)) {
            report_error(current_artwork().error());return;
        }
        if (!new_sequence.empty()) {
            auto next=timeline_model->sequence.get();next.sequence_id=new_sequence;next.selected_clip_ids.clear();
            next.target_track_ids.clear();next.active_caption_track_id.clear();
            const auto* created=findTimelineSequence(*current_artwork().document().sequenceProject,new_sequence);
            if (created) for (const auto& track:created->tracks) {
                const auto& id=timelineTrackProperties(track).id;next.target_track_ids.push_back(id);
                if (std::holds_alternative<TimelineSubtitleTrack>(track)) next.active_caption_track_id=id;
            }
            timeline_model->sequence.set(std::move(next));
            {applying_document_timing=true;const ScopeExit release([&]{applying_document_timing=false;});
             auto position=timeline_model->state.get();position.frame=0;position.playing=false;timeline_model->state.set(position);update_timing();}
            if (view) view->refresh_document(current_artwork().document(),current_artwork().selected());
            request_sequence_frame(0);
        }
        published_sequence_menu.reset();publish_sequence_menu();status("Sequence edit applied");
    }
#endif
    void update_layer_rows()
    {
        std::vector<ui::PresentationRow> rows;
        for (auto it = current_artwork().document().layers.rbegin(); it != current_artwork().document().layers.rend();
             ++it)
        {
            const auto& p = layerProperties(*it);
            rows.push_back({p.id, p.name, "", true, true, p.visible, true});
        }
        for (auto it = current_artwork().document().audioTracks.rbegin(); it != current_artwork().document().audioTracks.rend(); ++it)
            rows.push_back({it->id, it->name, "", true, true, !it->muted, true});
        publish_rows(layer_source, std::move(rows));
    }
    void update_layer_rows(const iiSharedCanvas::IiscEditImpact& impact)
    {
        const auto& doc = current_artwork().document();
        std::vector<std::string> order;
        std::vector<ui::PresentationRow> edits;
        order.reserve(doc.layers.size() + doc.audioTracks.size());
        edits.reserve(impact.layers.size() + impact.audioTracks.size());
        for (auto i = doc.layers.rbegin(); i != doc.layers.rend(); ++i) {
            const auto& p = layerProperties(*i);
            order.push_back(p.id);
            if (std::ranges::find(impact.layers, p.id) != impact.layers.end())
                edits.push_back({p.id, p.name, "", true, true, p.visible, true});
        }
        for (auto i = doc.audioTracks.rbegin(); i != doc.audioTracks.rend(); ++i) {
            order.push_back(i->id);
            if (std::ranges::find(impact.audioTracks, i->id) != impact.audioTracks.end())
                edits.push_back({i->id, i->name, "", true, true, !i->muted, true});
        }
        if (const auto result = layer_source->apply_rows(order, edits); !result)
            throw std::runtime_error(result.error().message);
    }
    void update_document_info()
    {
        const auto title =
            current_artwork().source().empty() ? "Untitled" : path_text(current_artwork().source().filename());
        if (main)
            main->title.set(title);
        if (secondary)
            secondary->title.set(title);
        if (main) {
            const auto& document=current_artwork().document();
            std::string color="RGB / 8-bit · sRGB";
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            if (document.colorEncoding) {
                const auto& encoding=*document.colorEncoding;
                const char* model=encoding.model==DocumentColorModel::Gray ? "Grayscale" :
                    encoding.model==DocumentColorModel::Cmyk ? "CMYK" :
                    encoding.model==DocumentColorModel::Lab ? "Lab" :
                    encoding.model==DocumentColorModel::Multichannel ? "Multichannel" : "RGB";
                color=std::string(model)+" / "+std::to_string(static_cast<unsigned>(encoding.depth))+"-bit · "+encoding.working.id;
            }
#endif
            main->document_info.set(std::to_string(document.extent.width)+" × "+
                                    std::to_string(document.extent.height)+" · "+color);
        }
        if (main)
            main->zoom.set(
                ii::core::format_decimal(std::round(canvas.viewport().scale * 1000) / 10) + "%");
    }
    // Publish identity changes and only notify content consumers for affected objects.
    void publish_selection(const DocumentChange* change = nullptr)
    {
        const auto before = selected_content->current.get();
        auto after = describe_selected_content(current_artwork(), static_cast<iiSharedCanvas::FrameIndex>(timeline_model->frame()),
                                               selection_document_generation);
        selected_content->publish(after);
        if (!change || !(before == after) || change->kind == DocumentChangeKind::selection ||
            (after.layer_id.empty() && !after.dense_mask && !after.tiled_mask)) return;
        if (selected_content_affected(after, *change)) selected_content->content_changed();
    }
    void refresh()
    {
#if CONGREGATION_DESKTOP_DOCUMENTS
        reconcile_sequence_window();
#endif
        update_timing();
        publish_selection();
        update_layer_rows();
        update_document_info();
        canvas.initialize_document();
        view->refresh_document(current_artwork().document(), current_artwork().selected());
        view->select_layers(current_artwork().selected(), current_artwork().selected_layers());
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (timeline_model->sequence.get().active) request_sequence_frame(timeline_model->frame());
#endif
    }
    bool applying_document_timing = false;
    void changed(const DocumentChange& change)
    {
#if CONGREGATION_DESKTOP_DOCUMENTS
        reconcile_sequence_window();
#endif
        if (change.kind == DocumentChangeKind::selection || change.kind == DocumentChangeKind::reset ||
            change.kind == DocumentChangeKind::structure || change.kind == DocumentChangeKind::properties)
            refresh_feather_menu();
        if (change.kind == DocumentChangeKind::selection || change.kind == DocumentChangeKind::reset ||
            change.kind == DocumentChangeKind::structure) {
            const auto nodes=current_artwork().selected_layer_nodes();
            const auto group=nodes.size()==1 && current_artwork().document().relations.groups.find(nodes.front())
                ? nodes.front() : std::string{};
            set_selected_group(group);
        }
        if (change.kind == DocumentChangeKind::selection || change.kind == DocumentChangeKind::reset ||
            change.kind == DocumentChangeKind::structure || change.kind == DocumentChangeKind::properties)
            refresh_layer_menus();
        // Undo, redo, recovery, and imported documents can all change the
        // stored ratio without originating from a menu command.
        if ((change.geometry || change.kind == DocumentChangeKind::reset || change.kind == DocumentChangeKind::properties) && main && !global_menu_items.empty()) {
#if CONGREGATION_DESKTOP_DOCUMENTS
            project_pixel_ratio_menu();
#else
            set_pixel_aspect_menu_checked(global_menu_items, current_artwork().document().pixelAspectRatio);
#endif
            main->global_menu.replace(global_menu_items);
            if (host) install_menu();
        }
        if (change.kind == DocumentChangeKind::reset && main) {
            main->isolated_layer_filter.set(false);
            main->layer_name_search_active.set(false);
            main->layer_name_search_query.set(std::string{});
            layer_selection_anchor.clear();
        }
        if (main) main->layer_mask_editing.set(current_artwork().layer_mask_selected() || current_artwork().group_mask_selected());
        if (secondary) secondary->layer_mask_editing.set(current_artwork().layer_mask_selected() || current_artwork().group_mask_selected());
        if (change.kind == DocumentChangeKind::reset) ++selection_document_generation;
        const auto& previous = selected_content->current.get();
        const PixelSelectionIdentity before{previous.dense_mask, previous.tiled_mask};
        const PixelSelectionIdentity after{current_artwork().selection_mask_handle(), current_artwork().tiled_selection_handle()};
        if (main && selection_edges_should_restore(before, after)) main->selection_edges_visible.set(true);
        publish_selection(&change);
        if (collaboration) collaboration->local_change(change);
        if (change.kind == DocumentChangeKind::selection) {
            view->select_layers(current_artwork().selected(), current_artwork().selected_layers());
            canvas.render();
            return;
        }
        if (change.kind == DocumentChangeKind::reset) {
            refresh();
            if (!test) preferences.record_recovery(current_artwork().recovery());
            return;
        }
        const int previous_frame = timeline_model->frame();
        if (change.timing) {
            applying_document_timing = true;
            const ScopeExit release([&] { applying_document_timing = false; });
            update_timing();
        }
        if (change.geometry || (change.impact && change.impact->header)) update_document_info();
        if (change.impact && (!change.impact->layers.empty() || !change.impact->audioTracks.empty()))
            update_layer_rows(*change.impact);
        canvas.refresh_change(change);
        view->apply_document_change(current_artwork().document(), current_artwork().selected(), change);
        view->select_layers(current_artwork().selected(), current_artwork().selected_layers());
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (timeline_model->sequence.get().active) request_sequence_frame(timeline_model->frame());
#endif
        if (previous_frame != timeline_model->frame()) {
            canvas.set_frame(timeline_model->frame());
            publish_selection();
            view->refresh_frame(current_artwork().document(), timeline_model->frame());
        }
    }
    void request_new_layer(NewLayerType type)
    {
        if (placeholder || mobile_storage_pending) { status(storage_error.empty() ? "Preparing Society storage…" : storage_error); return; }
        const auto option = std::ranges::find(layer_creation_options, type, &NewLayerOption::type);
        if (option == layer_creation_options.end()) { status("Unknown layer type"); return; }
        if (option->source == LayerSourceRequirement::none) { result(execute_edit_command(current_artwork(), {.operation=EditOperation::add_layer, .layer_type=type}).ok); return; }
        ii::gui::FileDialogOptions options;
        options.title = "Choose a document containing the layer";
        options.filters = {{"iiSharedCanvas documents", {"iisc"}}};
        const auto target = current_artwork().recovery();
        const auto weak = weak_from_this();
        good(host->choose_file(std::move(options), [weak, target, type](auto choice) {
            if (auto p = weak.lock(); p && choice && !choice->canceled && !choice->paths.empty()) {
                if (p->current_artwork().recovery() != target) {
                    p->status("The active document changed; choose the source again"); return;
                }
                p->result(p->current_artwork().add_layer_from_file(type, native_path(choice->paths.front())));
            }
        }));
    }
#if CONGREGATION_DESKTOP_DOCUMENTS
    // The owner captures only values before opening the normal file picker.
    // The callback does not retain the document or acquire any file authority
    // until the same live document, frame and canvas have been revalidated.
    std::optional<VideoImportTicket> video_import_ticket() {
        if (placeholder || current_artwork().recovery().empty() || !timeline_model ||
            timeline_model->frame()<0 || !current_artwork().document().timeline.frameCount) return std::nullopt;
        return VideoImportTicket{current_artwork().recovery(),current_artwork().revision(),
            current_artwork().history_generation(),editing_frame(),current_artwork().active_canvas_region(),
            current_artwork().selected()};
    }
    bool video_import_interacting() {
        return placeholder || mobile_storage_pending || pending_document_effect || pending_save_replacement ||
            pending_equalize || pending_purge_all || video_replacement_pending || document_close_guard.pending || canvas.interaction_active() ||
            canvas.crop_active() || canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active();
    }
    struct ScriptTicket final {
        std::filesystem::path recovery;
        std::uint64_t revision=0,generation=0;
        std::vector<std::string> nodes;
        std::string active_node;
        bool layer_mask=false;
        std::shared_ptr<const iiSharedCanvas::RasterMask> dense;
        std::shared_ptr<const iiSharedCanvas::TiledMask> tiled;
        friend bool operator==(const ScriptTicket&,const ScriptTicket&)=default;
    };
    // Values only: neither the picker nor the worker retains a live document.
    std::optional<ScriptTicket> script_ticket() {
        if (!host || !script_policy || script_pending || video_import_interacting() || pending_duplicate ||
            session.state!=CanvasSession::State::idle || current_artwork().recovery().empty() ||
            (timeline_model && timeline_model->sequence.get().active)) return {};
        const auto& art=current_artwork();
        return ScriptTicket{art.recovery(),art.revision(),art.history_generation(),
            art.selected_layer_nodes(),art.active_layer_node(),art.layer_mask_selected(),
            art.selection_mask_handle(),art.tiled_selection_handle()};
    }
    void refresh_script_menu() {
        if (main) refresh_document_menus(execute_document_workspace(document_workspace,{}).session);
    }
    struct NoteImportTicket final {
        std::filesystem::path recovery;
        std::uint64_t revision=0,generation=0;
        NoteImportCanvas canvas;
        bool operator==(const NoteImportTicket &) const = default;
    };
    // Snapshot only geometry and revision. The picker and worker never retain
    // mutable artwork; publication rechecks the exact owner-thread ticket.
    std::optional<NoteImportTicket> note_import_ticket() {
        if (!host || !main || placeholder || note_import_pending || script_pending || video_import_interacting() ||
            pending_duplicate || session.state!=CanvasSession::State::idle || canvas.interaction_active() ||
            canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active() ||
            current_artwork().recovery().empty() || (timeline_model && timeline_model->sequence.get().active)) return {};
        const auto &art=current_artwork();
        return NoteImportTicket{art.recovery(),art.revision(),art.history_generation(),note_import_canvas(art.document())};
    }
    void start_document_note_import(NoteImportTicket ticket,std::filesystem::path path) {
        if (!host || !path.is_absolute()) {report_error("Choose an absolute note source path");return;}
        try {
            auto limits=ii::document::pdf::TextNoteLimits{};
            const auto budget=current_artwork().history_budget();
            limits.maximumInputBytes=std::min(limits.maximumInputBytes,budget);
            limits.maximumTextBytes=std::min(limits.maximumTextBytes,budget);
            limits.maximumNotes=std::min<std::size_t>(limits.maximumNotes,iiSharedCanvas::SerializationLimits{}.maximumDocumentNotes);
            const auto weak=weak_from_this();const auto owner_closed=sequence_owner_closed;
            const auto executor=host->executor();
            auto outcome=std::make_shared<std::expected<std::vector<ImportedDocumentNote>,std::string>>(
                std::unexpected(std::string("The note import did not complete")));
            note_import_pending=true;refresh_script_menu();
            std::thread([weak,owner_closed,executor,outcome,ticket=std::move(ticket),path=std::move(path),limits]() mutable {
                try {
                    const auto bytes=iiFileProvider::native::File::read(path,limits.maximumInputBytes);
                    const auto data=std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes.data()),bytes.size());
                    auto notes=ii::document::pdf::readTextNotes(data,limits);
                    if (!notes) *outcome=std::unexpected(notes.error().message);
                    else *outcome=plan_imported_document_notes(*notes,ticket.canvas,limits.maximumNotes);
                } catch (const std::exception &error) {*outcome=std::unexpected(std::string(error.what()));}
                  catch (...) {*outcome=std::unexpected(std::string("Cannot read the note source"));}
                try {
                    while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,outcome,ticket,maximum=limits.maximumNotes] {
                            auto owner=weak.lock();if (!owner || owner->closed) return;
                            owner->note_import_pending=false;
                            const auto current=owner->note_import_ticket();
                            if ((!owner->test && !owner->license.local_edits_allowed()) || !current || *current!=ticket)
                                owner->status("The document changed; choose the note source again");
                            else if (!*outcome) owner->report_error(outcome->error());
                            else {
                                const auto count=(**outcome).size();
                                if (owner->current_artwork().append_document_notes(std::move(**outcome),ticket.revision,
                                                                                  ticket.generation,maximum)) {
                                    if (count && owner->main) {
                                        owner->main->extras_visible.set(true);
                                        owner->main->document_notes_visible.set(true);
                                    }
                                    owner->status(count ? "Notes imported" : "No text notes found");
                                } else owner->report_error(owner->current_artwork().error());
                            }
                            owner->refresh_script_menu();
                        });
                        if (submitted) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
            }).detach();
            status("Importing notes");
        } catch (const std::exception &error) {
            note_import_pending=false;refresh_script_menu();report_error(error.what());
        }
    }
    void request_document_note_import() {
        const auto ticket=note_import_ticket();
        if (!ticket) {status("Open a canvas and finish the current interaction before importing notes");return;}
        ii::gui::FileDialogOptions options;options.mode=ii::gui::FileDialogMode::open;
        options.title="Choose a PDF or FDF file";options.filters={{"PDF and FDF",{"pdf","fdf"}}};
        const auto weak=weak_from_this();
        good(host->choose_file(std::move(options),[weak,ticket=*ticket](auto chosen) {
            auto owner=weak.lock();if (!owner || owner->closed) return;
            if (!chosen) {owner->report_error(chosen.error().message);return;}
            if (chosen->canceled || chosen->paths.empty()) return;
            if (!owner->test && !owner->license.local_edits_allowed()) {owner->status("Sign in to verify your Congregation license");return;}
            const auto current=owner->note_import_ticket();
            if (!current || *current!=ticket) {owner->status("The document changed; choose the note source again");return;}
            owner->start_document_note_import(ticket,native_path(chosen->paths.front()));
        }));
    }
    void run_chosen_script(ScriptTicket ticket,std::filesystem::path path) {
        if (!script_policy || !host || !path.is_absolute()) {report_error("The script path or policy is unavailable");return;}
        try {
            auto& art=current_artwork();
            auto snapshot=art.snapshot();
            if (snapshot.empty() || snapshot.size()>art.history_budget()) {
                report_error("The document exceeds the script snapshot budget");return;
            }
            AgentScriptSelection selection{art.selected_layers(),art.selected(),art.layer_mask_selected(),
                                            art.selection_mask_handle(),art.tiled_selection_handle(),
                                            art.selected_layer_nodes(),art.active_layer_node()};
            const auto policy=*script_policy;const auto root=directory;const auto weak=weak_from_this();
            const auto document_budget=art.history_budget();
            const auto executor=host->executor();const auto owner_closed=sequence_owner_closed;
            auto outcome=std::make_shared<std::expected<AgentScriptResult,std::string>>(
                std::unexpected(std::string("The script did not complete")));
            script_pending=true;refresh_script_menu();
            std::thread([weak,executor,owner_closed,outcome,ticket,path=std::move(path),root,policy,document_budget,
                         snapshot=std::move(snapshot),selection=std::move(selection)]() mutable {
                try {
                    const auto source=iiFileProvider::native::File::read(path,policy.source_bytes);
                    MaskAgentSession isolated(root);
                    const auto initialized=isolated.begin_script(snapshot,selection);
                    if (!initialized) *outcome=std::unexpected(initialized.error());
                    else {
                        const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(policy.timeout_milliseconds);
                        const auto interrupted=[owner_closed,deadline] {
                            return owner_closed->load(std::memory_order_relaxed) || std::chrono::steady_clock::now()>=deadline;
                        };
                        const auto executed=run_document_script({source,path_text(path.filename()),policy,
                            [&](const ii::json::Value& request){return isolated.invoke(request);},interrupted});
                        if (!executed) *outcome=std::unexpected(executed.error());
                        else *outcome=isolated.finish_script(document_budget);
                    }
                } catch (const std::exception& error) {*outcome=std::unexpected(std::string(error.what()));}
                  catch (...) {*outcome=std::unexpected(std::string("Cannot execute the script"));}
                try {
                    while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,outcome,ticket] {
                            auto owner=weak.lock();if (!owner || owner->closed) return;
                            owner->script_pending=false;
                            const auto current=owner->script_ticket();
                            if ((!owner->test && !owner->license.local_edits_allowed()) || !current || *current!=ticket)
                                owner->status("The document or selection changed; run the script again");
                            else if (!*outcome) owner->report_error(outcome->error());
                            else {
                                auto& value=**outcome;
                                owner->result(owner->current_artwork().publish_script_result(std::move(value.document),
                                    std::move(value.selection.layers),std::move(value.selection.active),value.selection.layer_mask,
                                    std::move(value.selection.dense),std::move(value.selection.tiled),ticket.revision,ticket.generation,
                                    std::move(value.selection.nodes),std::move(value.selection.active_node)),
                                    "Script completed");
                            }
                            owner->refresh_script_menu();owner->refresh_layer_menus();
                        });
                        if (submitted) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
            }).detach();
            status("Running script");
        } catch (const std::exception& error) {
            script_pending=false;refresh_script_menu();report_error(error.what());
        }
    }
    void request_script() {
        const auto ticket=script_ticket();
        if (!ticket) {status("Open a document and finish the current interaction first");return;}
        ii::gui::FileDialogOptions options;options.title="Choose a JavaScript file";
        options.filters={{"JavaScript",{"js","jsx"}}};
        const auto weak=weak_from_this();
        good(host->choose_file(std::move(options),[weak,ticket=*ticket](auto chosen) {
            auto owner=weak.lock();if (!owner || owner->closed) return;
            if (!chosen) {owner->report_error(chosen.error().message);return;}
            if (chosen->canceled || chosen->paths.empty()) return;
            if (!owner->test && !owner->license.local_edits_allowed()) {owner->status("Sign in to verify your Congregation license");return;}
            if (const auto current=owner->script_ticket();!current || *current!=ticket) {
                owner->status("The document or selection changed; choose the script again");return;
            }
            owner->run_chosen_script(ticket,std::filesystem::absolute(native_path(chosen->paths.front())));
        }));
    }
    // Selection and document are observed only on the owner thread. The
    // eventual publication repeats these checks after the file job finishes.
    bool video_replacement_available() {
        if (!host || video_import_interacting() || !selected_group.empty() || current_artwork().layer_mask_selected() ||
            current_artwork().selected_layers().size()!=1) return false;
        const auto& document=current_artwork().document();
        const auto* layer=findVideoLayer(document,current_artwork().selected());
        const auto* source=layer ? std::get_if<StaticSource>(&layer->source) : nullptr;
        const auto* dynamic=findDynamicBitmapLayer(document,current_artwork().selected());
        return ((source && findVideoAsset(document,source->assetId)) ||
                (dynamic && dynamic->properties.frameRange && !dynamic->originalFrames.empty())) &&
            document.relations.locks.effective(document,current_artwork().selected())==LayerLock::None;
    }

    // The window owns its detached monitor snapshot. A profile change never
    // changes document data and never falls back to a different display.
    bool proof_rgb_available() const noexcept {
        const auto& encoding=current_artwork().document().colorEncoding;
        return !encoding || (encoding->model!=DocumentColorModel::Cmyk && encoding->model!=DocumentColorModel::Lab);
    }
    void reconcile_display_proof() {
        if (!main || !main->proof_colors.get()) return;
        const auto mode=main->proof_mode.get();
        const bool incompatible=(proof_mode_requires_rgb_numbers(mode) && !proof_rgb_available()) ||
            (mode==ProofMode::monitor_rgb && !monitor_profile);
        const auto& current=canvas.proof_preview();
        const bool profile_changed=mode==ProofMode::monitor_rgb && monitor_profile && current &&
            (!current->monitor_profile || current->monitor_profile->bytes!=monitor_profile->bytes);
        if (!incompatible && !profile_changed) return;
        if (!current || canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() ||
            canvas.quick_mask_active() || current_artwork().stroke_active()) return;
        auto next=*current;
        if (incompatible) next.proof_colors=false;
        else next.monitor_profile=monitor_profile;
        const auto applied=canvas.set_proof_preview((next.proof_colors || next.gamut_warning)
            ? std::optional<ProofPreviewSettings>{std::move(next)} : std::nullopt);
        if (!applied) return;
        if (incompatible) {main->proof_colors.set(false);status("Proof colors disabled because the document or display changed");}
    }
    void refresh_display_profile() {
        std::optional<iiColorManager::ProfileData> next;
        if (host && proof_resources) {
            const auto display=host->display_color_profile(proof_resources->policy.maximum_profile_bytes);
            if (display && display->standard_srgb) next=proof_resources->settings.source_profile;
            else if (display && !display->bytes.empty()) {
                iiColorManager::ProfileData candidate{"window-display",display->bytes};
                const auto info=iiColorManager::IccProfileParser{}.execute(candidate);
                if (info && info->colorSpace=="RGB " && info->channels==3) next=std::move(candidate);
            }
        }
        const bool changed=bool(next)!=bool(monitor_profile) ||
            (next && monitor_profile && next->bytes!=monitor_profile->bytes);
        if (!changed) return;
        monitor_profile=std::move(next);
        published_monitor_profile_available.reset();
        if (main && !global_menu_items.empty()) refresh_layer_menus();
    }

    // Menu projection is intentionally cheap. Full source, profile, lock and
    // memory validation happens on the detached conversion worker.
    ColorModeMenuState color_mode_menu_state() {
        const auto& art=current_artwork();const auto& document=art.document();
        ColorModeMenuState state;
        if (document.colorEncoding) {state.model=document.colorEncoding->model;state.depth=document.colorEncoding->depth;}
        state.available=main && host && color_mode_resources && !color_mode_pending && !pending_color_mode_confirmation &&
            !placeholder && !mobile_storage_pending && !pending_document_effect && !pending_save_replacement &&
            !pending_equalize && !canvas.interaction_active() && !canvas.crop_active() && !canvas.polygon_active() &&
            !canvas.quick_mask_active() && !art.stroke_active() && !art.recovery().empty() &&
            session.state==CanvasSession::State::idle && (!timeline_model || !timeline_model->sequence.get().active);
        return state;
    }
    bool color_mode_ticket_current(const ColorModeTicket& ticket) {
        const auto& art=current_artwork();
        return !placeholder && !mobile_storage_pending && !pending_document_effect && !pending_save_replacement &&
            !pending_equalize && !canvas.interaction_active() && !canvas.crop_active() && !canvas.polygon_active() &&
            !canvas.quick_mask_active() && !art.stroke_active() && art.recovery()==ticket.recovery &&
            art.revision()==ticket.revision && art.history_generation()==ticket.generation &&
            session.state==CanvasSession::State::idle && (!timeline_model || !timeline_model->sequence.get().active);
    }
    // The worker owns an encoded document snapshot and explicit ICC bytes.
    // It cannot access the live session; publication rechecks its ticket.
    void start_color_mode_job(ColorModeTicket ticket) {
        if (!host || !color_mode_resources || color_mode_pending || !color_mode_ticket_current(ticket)) {
            status("The document changed; request the color conversion again");return;
        }
        try {
            auto& art=current_artwork();
            std::optional<DocumentColorEncoding> encoding;
            if (ticket.model!=DocumentColorModel::Multichannel) {
                auto resolved=color_mode_encoding(art.document(),ticket.model,ticket.depth,*color_mode_resources);
                if (!resolved) {report_error(resolved.error());return;}
                encoding=std::move(*resolved);
            } else if (art.document().colorEncoding && art.document().colorEncoding->model==DocumentColorModel::Multichannel) {
                encoding=*art.document().colorEncoding;encoding->depth=ticket.depth;
            }
            DocumentColorProfile legacySrgb{color_mode_resources->rgb.id,color_mode_resources->rgb.bytes};
            DocumentColorProfile labProfile{color_mode_resources->lab.id,color_mode_resources->lab.bytes};
            DocumentColorProfile grayProfile{color_mode_resources->gray.id,color_mode_resources->gray.bytes};
            auto layerId=congregation::uuid(),assetPrefix=congregation::uuid();
            auto work=color_mode_resources->limits;
            const auto budget=art.history_budget();
            const auto workingBudget=budget>std::numeric_limits<std::size_t>::max()/4 ?
                std::numeric_limits<std::size_t>::max() : budget*4;
            work.maximumBytes=std::min(work.maximumBytes,workingBudget);
            SerializationLimits limits;
            limits.maximumContainerBytes=std::min<std::uint64_t>(limits.maximumContainerBytes,budget);
            limits.maximumEmbeddedCanvasBytes=std::min<std::uint64_t>(limits.maximumEmbeddedCanvasBytes,budget);
            limits.maximumNativeColorBytes=std::min<std::uint64_t>(limits.maximumNativeColorBytes,budget);
            limits.maximumTotalRasterPixels=std::min<std::uint64_t>(limits.maximumTotalRasterPixels,budget/4);
            auto snapshot=encodeIisc(art.document(),limits);
            if (!snapshot.ok()) {report_error(snapshot.error.message);return;}
            const auto weak=weak_from_this();const auto executor=host->executor();const auto owner_closed=sequence_owner_closed;
            auto outcome=std::make_shared<std::expected<ColorModeConversionPlan,std::string>>(
                std::unexpected(std::string("Color conversion did not complete")));
            color_mode_pending=true;published_color_mode_menu.reset();refresh_layer_menus();
            std::thread([weak,executor,owner_closed,outcome,ticket,work,limits,
                         bytes=std::move(snapshot.bytes),encoding=std::move(encoding),legacySrgb=std::move(legacySrgb),
                         labProfile=std::move(labProfile),grayProfile=std::move(grayProfile),
                         layerId=std::move(layerId),assetPrefix=std::move(assetPrefix)]() mutable {
                try {
                    auto decoded=decodeIisc(bytes,limits);
                    std::vector<std::uint8_t>{}.swap(bytes);
                    if (!decoded.ok()) *outcome=std::unexpected(decoded.error.message);
                    else if (decoded.document.colorEncoding &&
                             decoded.document.colorEncoding->model==DocumentColorModel::Multichannel && encoding)
                        *outcome=prepare_multichannel_reencoding(decoded.document,std::move(*encoding),grayProfile,legacySrgb,work);
                    else if (ticket.model==DocumentColorModel::Multichannel)
                        *outcome=prepare_multichannel_conversion(decoded.document,legacySrgb,labProfile,work,
                                                                 std::move(layerId),std::move(assetPrefix));
                    else *outcome=prepare_color_mode_conversion(decoded.document,std::move(*encoding),work,legacySrgb);
                } catch (const std::exception& error) {*outcome=std::unexpected(std::string(error.what()));}
                  catch (...) {*outcome=std::unexpected(std::string("Cannot prepare the color conversion"));}
                try {
                    while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,outcome,ticket] {
                            auto owner=weak.lock();if (!owner || owner->closed) return;
                            owner->color_mode_pending=false;owner->published_color_mode_menu.reset();
                            if ((!owner->test && !owner->license.local_edits_allowed()) || !owner->color_mode_ticket_current(ticket))
                                owner->status("The document changed; request the color conversion again");
                            else if (!*outcome) owner->report_error(outcome->error());
                            else owner->result(owner->current_artwork().apply_color_mode_plan(std::move(**outcome)),"Color mode changed");
                            owner->refresh_layer_menus();
                        });
                        if (submitted) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
            }).detach();
            status("Converting document color");
        } catch (const std::exception& error) {
            color_mode_pending=false;published_color_mode_menu.reset();refresh_layer_menus();report_error(error.what());
        }
    }
    void request_color_mode(Action action) {
        using M=DocumentColorModel;using D=DocumentSampleDepth;
        const auto state=color_mode_menu_state();
        if (!state.available) {status("Finish the current interaction before changing color mode");return;}
        auto model=state.model;auto depth=state.depth;
        switch (action) {
        case Action::image_mode_grayscale:model=M::Gray;break;
        case Action::image_mode_rgb:model=M::Rgb;break;
        case Action::image_mode_cmyk:model=M::Cmyk;break;
        case Action::image_mode_lab:model=M::Lab;break;
        case Action::image_mode_multichannel:model=M::Multichannel;break;
        case Action::image_depth_8:depth=D::U8;break;
        case Action::image_depth_16:depth=D::U16;break;
        case Action::image_depth_32:depth=D::F32;break;
        default:return;
        }
        if (state.model==model && state.depth==depth) return;
        if ((depth==D::F32 && model!=M::Rgb && model!=M::Gray) || (state.depth==D::F32 && depth!=D::F32)) {
            status("This conversion requires the HDR toning interface");return;
        }
        auto& art=current_artwork();
        ColorModeTicket ticket{art.recovery(),art.revision(),art.history_generation(),model,depth};
        if ((model==M::Gray && state.model!=M::Gray) || (model==M::Multichannel && state.model!=M::Multichannel) ||
            (state.model==M::Multichannel && model!=M::Multichannel)) {
            main->color_mode_confirmation_title.set(model==M::Multichannel ? "Convert to Multichannel?" : "Convert to Grayscale?");
            if (state.model==M::Multichannel && model!=M::Multichannel) {
                main->color_mode_confirmation_title.set("Convert Multichannel Image?");
                main->color_mode_confirmation_message.set("Converting combines visible inks and discards independent channel definitions. You can undo this change.");
            } else main->color_mode_confirmation_message.set(model==M::Multichannel ?
                    "Converting flattens layers into independent channels. You can undo this change." :
                    "Converting discards color information. You can undo this change.");
            pending_color_mode_confirmation=ticket;main->color_mode_confirmation.set(true);
            published_color_mode_menu.reset();refresh_layer_menus();return;
        }
        start_color_mode_job(std::move(ticket));
    }

    // A ticket contains values and an immutable scene snapshot only. It does
    // not retain the document, window or filesystem authority for the worker.
    struct Scene3DTicket final {
        std::filesystem::path recovery;
        std::uint64_t revision=0,history_generation=0;
        std::string selected,asset;
        CanvasRegion canvas;
        std::uint32_t width=0,height=0;
        std::shared_ptr<const std::vector<std::uint8_t>> archive;
    };
    enum class Scene3DOperation { load,postcard,tiled,preset,group_all,group,ground,pack,split,unify,render };
    // Borrow an eligible static raster only on the window thread. The worker
    // must own a separate snapshot and a revision-bound publication ticket.
    const RasterAsset* scene_3d_postcard_source() const {
        if (!scene_3d_policy || !selected_group.empty() || current_artwork().layer_mask_selected() ||
            current_artwork().selected_layers().size()!=1) return nullptr;
        const auto& document=current_artwork().document();
        const auto* layer=findLayer(document,current_artwork().selected());
        const auto* source=layer ? staticLayerSource(*layer) : nullptr;
        const auto* raster=source ? findRasterAsset(document,source->assetId) : nullptr;
        if (!layer || !std::holds_alternative<StaticBitmapLayer>(*layer) || !raster || raster->scene3D || raster->nativeColor ||
            raster->pixels.width<=0 || raster->pixels.height<=0 ||
            std::uint64_t(raster->pixels.width)*raster->pixels.height!=raster->pixels.pixels.size() ||
            raster->pixels.pixels.size()>scene_3d_policy->limits.maximum_texture_pixels) return nullptr;
        const auto lock=document.relations.locks.effective(document,current_artwork().selected());
        return hasLayerLock(lock,LayerLock::Pixels) || hasLayerLock(lock,LayerLock::Transparency) ||
            hasLayerLock(lock,LayerLock::Structure) ? nullptr : raster;
    }
    // A direct local-space extrusion is exact only when no layer-level
    // appearance needs baking into the silhouette. Other static layers use
    // the detached composite path and retain their original content hidden.
    const RasterAsset* scene_3d_direct_extrusion_source() const {
        const auto* source=scene_3d_postcard_source();
        const auto* layer=source ? findLayer(current_artwork().document(),current_artwork().selected()) : nullptr;
        if (!layer) return nullptr;
        const auto& p=layerProperties(*layer);
        return p.appearance==LayerAppearance{} && p.opacity==1 && p.blendMode==RasterBlendMode::SourceOver ? source : nullptr;
    }
    std::optional<Scene3DTicket> scene_3d_ticket(bool selected_scene,bool read_only=false) {
        if (!host || !scene_3d_policy || scene_3d_pending || video_import_interacting() || pending_duplicate ||
            session.state!=CanvasSession::State::idle || current_artwork().recovery().empty() ||
            (timeline_model && timeline_model->sequence.get().active)) return {};
        auto& art=current_artwork();const auto region=art.active_canvas_region();
        if (region.extent.width<=0 || region.extent.height<=0) return {};
        Scene3DTicket result{art.recovery(),art.revision(),art.history_generation(),art.selected(),{},region};
        if (selected_scene) {
            if (art.layer_mask_selected() || art.selected_layers().size()!=1) return {};
            const auto* layer=findLayer(art.document(),art.selected());
            const auto* source=layer ? staticLayerSource(*layer) : nullptr;
            const auto* raster=source ? findRasterAsset(art.document(),source->assetId) : nullptr;
            if (!layer || !std::holds_alternative<StaticBitmapLayer>(*layer) || !raster || !raster->scene3D ||
                raster->pixels.width<=0 || raster->pixels.height<=0 ||
                (!read_only && assetReferences(art.document(),source->assetId).size()!=1))
                return {};
            const auto locks=art.document().relations.locks.effective(art.document(),art.selected());
            if (!read_only && (hasLayerLock(locks,LayerLock::Pixels) || hasLayerLock(locks,LayerLock::Transparency))) return {};
            result.asset=source->assetId;result.archive=raster->scene3D;
            result.width=std::uint32_t(raster->pixels.width);result.height=std::uint32_t(raster->pixels.height);
        }
        return result;
    }
    bool scene_3d_ticket_current(const Scene3DTicket& ticket,bool selected_scene,bool read_only=false) {
        const auto current=scene_3d_ticket(selected_scene,read_only);
        return current && current->recovery==ticket.recovery && current->revision==ticket.revision &&
            current->history_generation==ticket.history_generation && current->selected==ticket.selected &&
            (!selected_scene || current->asset==ticket.asset) && current->canvas.origin.x==ticket.canvas.origin.x &&
            current->canvas.origin.y==ticket.canvas.origin.y && current->canvas.extent.width==ticket.canvas.extent.width &&
            current->canvas.extent.height==ticket.canvas.extent.height && current->width==ticket.width &&
            current->height==ticket.height && current->archive==ticket.archive;
    }
    static Scene3DInspectionKey scene_3d_key(const Scene3DTicket& ticket) {
        return {ticket.recovery,ticket.selected,ticket.asset,ticket.revision};
    }
    void inspect_scene_3d_objects(Scene3DTicket ticket) {
        if (scene_3d_inspection_pending || !scene_3d_policy || !host) return;
        try {
            const auto policy=*scene_3d_policy;const auto key=scene_3d_key(ticket);
            const auto weak=weak_from_this();const auto executor=host->executor();const auto owner_closed=sequence_owner_closed;
            auto outcome=std::make_shared<std::expected<std::vector<Scene3DObjectRow>,std::string>>(
                std::unexpected(std::string("Cannot inspect 3D objects")));
            scene_3d_inspection_pending=true;
            std::thread([weak,executor,owner_closed,outcome,ticket=std::move(ticket),key,policy] {
                try {
                    auto scene=decode_scene_archive(*ticket.archive,policy.limits,policy.maximum_archive_bytes,policy.maximum_lights);
                    if (!scene) *outcome=std::unexpected(scene.error());
                    else {
                        std::vector<Scene3DObjectRow> rows;rows.reserve(scene->state.graph.objects.size());
                        for (const auto& object:scene->state.graph.objects) {
                            const auto name=scene->state.labels.find(object.id);
                            rows.push_back({object.id,object.parent,name==scene->state.labels.end() ? std::string{} : name->second});
                        }
                        *outcome=std::move(rows);
                    }
                } catch (const std::exception& error) {*outcome=std::unexpected(std::string(error.what()));}
                  catch (...) {*outcome=std::unexpected(std::string("Cannot inspect 3D objects"));}
                try {
                    while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,outcome,ticket,key] {
                            auto owner=weak.lock();if (!owner || owner->closed) return;
                            owner->scene_3d_inspection_pending=false;
                            if (owner->scene_3d_ticket_current(ticket,true)) {
                                owner->scene_3d_inspected=key;
                                if (*outcome) {
                                    owner->scene_3d_objects=std::move(**outcome);
                                    try {
                                        std::set<ii::scene3d::Id> retained;
                                        for (const auto& row:owner->scene_3d_objects)
                                            if (owner->scene_3d_selection.contains(row.id)) retained.insert(row.id);
                                        owner->scene_3d_selection=std::move(retained);
                                        owner->scene_3d_inspection_error.clear();
                                    } catch (const std::bad_alloc&) {
                                        owner->scene_3d_selection.clear();
                                        owner->scene_3d_inspection_error="Insufficient memory to restore the 3D object selection";
                                    }
                                }
                                else {owner->scene_3d_objects.clear();owner->scene_3d_inspection_error=outcome->error();}
                            }
                            owner->published_scene_3d_menu.reset();owner->publish_scene_3d_menu();
                        });
                        if (submitted) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
            }).detach();
        } catch (const std::exception& error) {
            scene_3d_inspection_pending=false;scene_3d_inspected=scene_3d_key(ticket);
            scene_3d_inspection_error=error.what();
        }
    }
    void publish_scene_3d_menu() {
        if (!main || global_menu_items.empty()) return;
        const auto ticket=scene_3d_ticket(true);
        const auto key=ticket ? std::optional{scene_3d_key(*ticket)} : std::nullopt;
        if (key) {
            if (!scene_3d_selection_owner || scene_3d_selection_owner->recovery!=key->recovery ||
                scene_3d_selection_owner->layer!=key->layer || scene_3d_selection_owner->asset!=key->asset) {
                scene_3d_selection.clear();
                scene_3d_selection_owner=key;
            }
            if (scene_3d_inspected!=key) {
                scene_3d_inspected.reset();scene_3d_objects.clear();scene_3d_inspection_error.clear();
                if (!scene_3d_inspection_pending) inspect_scene_3d_objects(*ticket);
            }
        }
        const bool can_import=scene_3d_ticket(false).has_value();
        const auto selected=current_artwork().selected_layers();
        const bool can_merge=can_import && scene_3d_policy &&
            bool(plan_scene_3d_merge(current_artwork().document(),selected,current_artwork().selected(),scene_3d_policy->limits.maximum_nodes));
        const bool extrusion=can_import && scene_3d_policy && scene_3d_policy->maximum_extrusion_work &&
            scene_3d_policy->extrusion_minimum_alpha;
        const auto& document=current_artwork().document();
        const bool work_path=document.workPathAssetId && findVectorAsset(document,*document.workPathAssetId);
        const bool tiled_stack=can_import && scene_3d_policy && selected_group.empty() &&
            !current_artwork().layer_mask_selected() &&
            bool(plan_scene_3d_layer_capture(document,selected,current_artwork().selected(),
                current_artwork().active_canvas_region(),scene_3d_policy->limits.maximum_nodes,
                scene_3d_policy->limits.maximum_texture_pixels,scene_3d_policy->maximum_render_work));
        const Scene3DMenuState state{can_import,ticket.has_value(),can_merge,can_import && scene_3d_postcard_source(),
                                     scene_3d_policy && scene_3d_policy->path_minimum_alpha &&
                                         scene_3d_ticket(true,true).has_value(),
                                     scene_3d_policy && scene_3d_policy->paintability.default_texture_width &&
                                         scene_3d_ticket(true,true).has_value(),
                                     key && scene_3d_inspected==key && scene_3d_inspection_error.empty()
                                         ? scene_3d_selection.size() : 0,
                                     scene_3d_texture_channel,scene_3d_live_texture_paint,
                                     extrusion && (scene_3d_direct_extrusion_source() || (selected.size()==1 && tiled_stack)),extrusion && work_path,
                                     extrusion && current_artwork().has_selection(),tiled_stack};
        if (published_scene_3d_menu==state) return;
        const auto weak=weak_from_this();
        configure_scene_3d_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },state.can_import,state.selected_scene,state.selected_objects,state.can_merge,state.can_postcard,state.can_work_path,state.can_paintable,
          state.extrusion_layer,state.extrusion_path,state.extrusion_selection,state.can_tiled_stack);
        auto root=std::ranges::find(global_menu_items,"3d",&ii::gui::AppMenuItem::id);
        if (root!=global_menu_items.end()) {
            auto system_menu=std::ranges::find(root->children,"3d-paint-system",&ii::gui::AppMenuItem::id);
            if(system_menu!=root->children.end()) {
                system_menu->children.clear();
                system_menu->enabled=state.selected_scene && scene_3d_policy && scene_3d_policy->maximum_paint_bytes;
                for(const auto [id,title,live]:std::array{
                    std::tuple{"3d-paint-system-texture","Texture",true},
                    std::tuple{"3d-paint-system-projection","Projection",false}}) {
                    ii::gui::AppMenuItem item{.id=id,.title=title,.enabled=system_menu->enabled,.checked=state.live_texture_paint==live};
                    if(item.enabled)item.triggered=[weak,live] {
                        auto owner=weak.lock();if(!owner || owner->closed || !owner->host)return;
                        const auto posted=owner->host->executor().post([weak,live] {
                            auto current=weak.lock();if(!current || current->closed || current->canvas.interaction_active() ||
                                !current->scene_3d_ticket(true))return;
                            current->scene_3d_live_texture_paint=live;current->published_scene_3d_menu.reset();
                            current->publish_scene_3d_menu();
                        });
                        if(!posted)owner->report_error("Cannot change the 3D paint system");
                    };
                    system_menu->children.push_back(std::move(item));
                }
            }
            auto target_menu=std::ranges::find(root->children,"3d-paint-on-target-texture",&ii::gui::AppMenuItem::id);
            if(target_menu!=root->children.end()) {
                target_menu->children.clear();
                target_menu->enabled=state.selected_scene && scene_3d_policy && scene_3d_policy->maximum_paint_bytes;
                struct Choice {const char* id;const char* title;Scene3DTextureChannel value;};
                constexpr std::array choices{
                    Choice{"diffuse","Diffuse",Scene3DTextureChannel::diffuse},
                    Choice{"bump","Bump",Scene3DTextureChannel::bump},
                    Choice{"specular-color","Specular Color",Scene3DTextureChannel::specular_color},
                    Choice{"opacity","Opacity",Scene3DTextureChannel::opacity},
                    Choice{"shininess","Shininess",Scene3DTextureChannel::shininess},
                    Choice{"self-illumination","Self-Illumination",Scene3DTextureChannel::self_illumination},
                    Choice{"reflectivity","Reflectivity",Scene3DTextureChannel::reflectivity},
                    Choice{"roughness","Roughness",Scene3DTextureChannel::roughness},
                    Choice{"depth","Depth",Scene3DTextureChannel::depth}};
                for(const auto& choice:choices) {
                    ii::gui::AppMenuItem item{.id=std::string("3d-target-")+choice.id,.title=choice.title,
                        .enabled=target_menu->enabled,.checked=choice.value==state.texture_channel};
                    if(item.enabled)item.triggered=[weak,value=choice.value] {
                        auto owner=weak.lock();if(!owner || owner->closed || !owner->host)return;
                        const auto posted=owner->host->executor().post([weak,value] {
                            auto current=weak.lock();if(!current || current->closed || current->canvas.interaction_active() ||
                                !current->scene_3d_ticket(true))return;
                            current->scene_3d_texture_channel=value;current->published_scene_3d_menu.reset();
                            current->publish_scene_3d_menu();
                        });
                        if(!posted)owner->report_error("Cannot change the 3D paint target");
                    };
                    target_menu->children.push_back(std::move(item));
                }
            }
            auto mesh_menu=std::ranges::find(root->children,"3d-mesh-from-layer",&ii::gui::AppMenuItem::id);
            if (mesh_menu!=root->children.end()) {
                for (const auto [menu_id,want_depth]:std::array{std::pair{"3d-mesh-preset",false},std::pair{"3d-mesh-depth",true}}) {
                    auto presets=std::ranges::find(mesh_menu->children,menu_id,&ii::gui::AppMenuItem::id);
                    if (presets==mesh_menu->children.end()) continue;
                    presets->children.clear();
                    const bool available=std::ranges::any_of(scene_3d_mesh_presets,[&](const auto& preset) {
                        return (preset.kind==Scene3DMeshKind::depth)==want_depth;
                    });
                    presets->enabled=state.can_postcard && available;
                    if (!available)
                        presets->children.push_back({.id=std::string(menu_id)+"-unavailable",.title="Mesh presets unavailable",.enabled=false});
                    else for (const auto& preset:scene_3d_mesh_presets) {
                        if ((preset.kind==Scene3DMeshKind::depth)!=want_depth) continue;
                        ii::gui::AppMenuItem item{.id="3d-mesh-preset-"+preset.id,.title=preset.title,.enabled=presets->enabled};
                        if (item.enabled) item.triggered=[weak,id=preset.id] {
                            auto owner=weak.lock();if (!owner || owner->closed || !owner->host) return;
                            const auto posted=owner->host->executor().post([weak,id] {
                                if (auto current=weak.lock();current && !current->closed) current->create_scene_3d_preset(id);
                            });
                            if (!posted) owner->report_error("Cannot create the 3D mesh preset");
                        };
                        presets->children.push_back(std::move(item));
                    }
                }
            }
            auto menu=std::ranges::find(root->children,"3d-select-objects",&ii::gui::AppMenuItem::id);
            if (menu!=root->children.end()) {
                menu->children.clear();
                menu->enabled=key && scene_3d_inspected==key && !scene_3d_objects.empty();
                if (!menu->enabled) menu->children.push_back({.id="3d-object-status",.title=
                    scene_3d_inspection_pending ? "Loading 3D objects…" : "No 3D objects available",.enabled=false});
                else for (const auto& object:scene_3d_objects) {
                    auto label=object.label;
                    if (label.size()>128) label.clear();
                    std::erase_if(label,[](unsigned char c){return c<32 || c==127;});
                    auto title=std::string("Object ")+std::to_string(object.id);
                    if (!label.empty()) title+=" · "+label;
                    ii::gui::AppMenuItem item{.id="3d-object-"+std::to_string(object.id),.title=std::move(title),
                        .checked=scene_3d_selection.contains(object.id)};
                    item.triggered=[weak,key=*key,id=object.id] {
                        auto owner=weak.lock();if (!owner || owner->closed || !owner->host) return;
                        const auto posted=owner->host->executor().post([weak,key,id] {
                            auto current=weak.lock();if (!current || current->closed) return;
                            const auto ticket=current->scene_3d_ticket(true);
                            if (!ticket || scene_3d_key(*ticket)!=key || current->scene_3d_inspected!=key) return;
                            if (!current->scene_3d_selection.erase(id)) current->scene_3d_selection.insert(id);
                            current->published_scene_3d_menu.reset();current->publish_scene_3d_menu();
                        });
                        if (!posted) owner->report_error("Cannot update the 3D object selection");
                    };
                    menu->children.push_back(std::move(item));
                }
            }
        }
        main->global_menu.replace(global_menu_items);
        if (host) install_menu();
        published_scene_3d_menu=state;
    }

    // The detached worker may read exactly the selected file or immutable
    // archive. Only the owner executor can commit the resulting transaction.
    void start_scene_3d_job(Scene3DTicket ticket,Scene3DOperation operation,std::filesystem::path path={},
                            std::vector<ii::scene3d::Id> selected_objects={},
                            std::shared_ptr<const RasterLayer> postcard={},
                            std::optional<Scene3DMeshPreset> mesh_preset={}) {
        if (!scene_3d_policy || !host || scene_3d_pending) return;
        try {
            const auto policy=*scene_3d_policy;const auto weak=weak_from_this();const auto executor=host->executor();
            const auto owner_closed=sequence_owner_closed;
            auto outcome=std::make_shared<std::expected<Scene3DPrepared,std::string>>(
                std::unexpected(std::string("The 3D operation did not complete")));
            scene_3d_pending=true;published_scene_3d_menu.reset();publish_scene_3d_menu();
            std::thread([weak,executor,owner_closed,outcome,ticket=std::move(ticket),operation,path=std::move(path),
                         selected_objects=std::move(selected_objects),postcard=std::move(postcard),
                         mesh_preset=std::move(mesh_preset),policy]() mutable {
                try {
                    if (operation==Scene3DOperation::load) {
                        if (!path.is_absolute()) *outcome=std::unexpected(std::string("Choose an absolute 3D file path"));
                        else {
                            const auto bytes=iiFileProvider::native::File::read(path,policy.limits.geometry.input_bytes);
                            auto extension=path_text(path.extension());
                            std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char c){return char(std::tolower(c));});
                            const auto input=std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size());
                            *outcome=prepare_scene_3d_import(input,extension,std::uint32_t(ticket.canvas.extent.width),
                                                             std::uint32_t(ticket.canvas.extent.height),policy);
                        }
                    } else if (operation==Scene3DOperation::postcard) {
                        if (!postcard) *outcome=std::unexpected(std::string("The 3D postcard source is unavailable"));
                        else *outcome=prepare_scene_3d_postcard(*postcard,"Postcard",policy);
                    } else if (operation==Scene3DOperation::tiled) {
                        if (!postcard) *outcome=std::unexpected(std::string("The tiled painting source is unavailable"));
                        else *outcome=prepare_scene_3d_tiled_painting(*postcard,"Tiled painting",policy);
                    } else if (operation==Scene3DOperation::preset) {
                        if (!postcard || !mesh_preset) *outcome=std::unexpected(std::string("The mesh preset source is unavailable"));
                        else *outcome=prepare_scene_3d_preset(*postcard,*mesh_preset,policy);
                    } else if (operation==Scene3DOperation::group_all) {
                        *outcome=prepare_group_all_scene_3d(*ticket.archive,"3D Group",ticket.width,ticket.height,policy);
                    } else if (operation==Scene3DOperation::unify) {
                        *outcome=prepare_unify_scene_3d(*ticket.archive,ticket.width,ticket.height,policy);
                    } else if (operation==Scene3DOperation::group || operation==Scene3DOperation::ground ||
                               operation==Scene3DOperation::pack || operation==Scene3DOperation::split) {
                        const auto mode=operation==Scene3DOperation::group ? Scene3DSelectionEdit::group :
                            operation==Scene3DOperation::ground ? Scene3DSelectionEdit::ground :
                            operation==Scene3DOperation::split ? Scene3DSelectionEdit::split : Scene3DSelectionEdit::pack;
                        *outcome=prepare_scene_3d_selection_edit(*ticket.archive,mode,selected_objects,"3D Group",
                                                                 ticket.width,ticket.height,policy);
                    } else {
                        *outcome=prepare_scene_3d_edit(*ticket.archive,{},"",ticket.width,ticket.height,policy);
                    }
                } catch (const std::exception& error) {*outcome=std::unexpected(std::string(error.what()));}
                  catch (...) {*outcome=std::unexpected(std::string("Cannot prepare the 3D scene"));}
                try {
                    while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,outcome,ticket,operation,path] {
                            auto owner=weak.lock();if (!owner || owner->closed) return;
                            owner->scene_3d_pending=false;owner->published_scene_3d_menu.reset();
                            const bool selected_scene=operation!=Scene3DOperation::load && operation!=Scene3DOperation::postcard && operation!=Scene3DOperation::tiled &&
                                operation!=Scene3DOperation::preset;
                            if ((!owner->test && !owner->license.local_edits_allowed()) ||
                                !owner->scene_3d_ticket_current(ticket,selected_scene)) {
                                owner->status("The document or 3D selection changed; request the operation again");
                            } else if (!*outcome) owner->report_error(outcome->error());
                            else if (operation==Scene3DOperation::load) {
                                auto name=path_text(path.stem());if (name.empty()) name="3D Layer";
                                owner->result(owner->current_artwork().insert_scene_3d(std::move((**outcome).preview),
                                    std::move((**outcome).archive),std::move(name),ticket.canvas,ticket.revision),"3D layer imported");
                            } else if (operation==Scene3DOperation::postcard || operation==Scene3DOperation::tiled || operation==Scene3DOperation::preset) {
                                owner->result(owner->current_artwork().convert_raster_to_scene_3d(std::move((**outcome).preview),
                                    std::move((**outcome).archive),ticket.selected,ticket.asset,ticket.revision),
                                    operation==Scene3DOperation::postcard ? "3D postcard created" :
                                    operation==Scene3DOperation::tiled ? "Tiled 3D painting created" : "Textured 3D mesh created");
                            } else {
                                owner->result(owner->current_artwork().update_scene_3d(std::move((**outcome).preview),
                                    std::move((**outcome).archive),ticket.selected,ticket.asset,ticket.revision),
                                    operation==Scene3DOperation::group_all || operation==Scene3DOperation::group ? "3D objects grouped" :
                                    operation==Scene3DOperation::ground ? "3D objects moved to the ground" :
                                    operation==Scene3DOperation::pack ? "3D objects packed" :
                                    operation==Scene3DOperation::split ? "3D extrusion split" :
                                    operation==Scene3DOperation::unify ? "3D scene unified" : "3D layer rendered");
                            }
                            owner->publish_scene_3d_menu();owner->refresh_layer_menus();
                        });
                        if (submitted) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
            }).detach();
            status(operation==Scene3DOperation::load ? "Importing 3D layer" :
                   operation==Scene3DOperation::postcard ? "Creating 3D postcard" :
                   operation==Scene3DOperation::tiled ? "Creating tiled 3D painting" :
                   operation==Scene3DOperation::preset ? "Creating textured 3D mesh" : "Rendering 3D scene");
        } catch (const std::exception& error) {
            scene_3d_pending=false;published_scene_3d_menu.reset();publish_scene_3d_menu();report_error(error.what());
        }
    }
#if CONGREGATION_LAYER_SLICE_API
    // Coalesce live texture previews while a detached worker is active. A
    // completed preview carries an epoch and is discarded after cancellation,
    // document changes or stroke release; it never creates a history entry.
    void request_scene_3d_live_preview() {
        if(!scene_3d_live_texture_paint || !scene_3d_policy || !host || scene_3d_pending)return;
        scene_3d_preview_dirty=true;
        if(scene_3d_preview_pending)return;
        auto snapshot=canvas.scene_3d_preview_snapshot();
        if(!snapshot) {scene_3d_preview_dirty=false;return;}
        try {
            scene_3d_preview_dirty=false;scene_3d_preview_pending=true;
            const auto policy=*scene_3d_policy;const auto channel=scene_3d_texture_channel;
            const std::vector<ii::scene3d::Id> objects(scene_3d_selection.begin(),scene_3d_selection.end());
            const auto weak=weak_from_this();const auto executor=host->executor();const auto owner_closed=sequence_owner_closed;
            auto outcome=std::make_shared<std::expected<std::optional<Scene3DPrepared>,std::string>>(
                std::unexpected(std::string("The 3D preview did not complete")));
            std::thread([weak,executor,owner_closed,outcome,snapshot=std::move(*snapshot),policy,channel,objects]() mutable {
                try {*outcome=prepare_scene_3d_paint(*snapshot.archive,snapshot.pixels,channel,snapshot.erase,policy,objects);}
                catch(...) {*outcome=std::unexpected(std::string("Cannot render the 3D paint preview"));}
                try {
                    while(!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,outcome,epoch=snapshot.epoch] {
                            auto owner=weak.lock();if(!owner || owner->closed)return;
                            owner->scene_3d_preview_pending=false;
                            if(owner->scene_3d_live_texture_paint && !owner->scene_3d_pending && *outcome && **outcome)
                                (void)owner->canvas.publish_scene_3d_preview(epoch,std::move((***outcome).preview));
                            if(owner->scene_3d_preview_dirty)owner->request_scene_3d_live_preview();
                        });
                        if(submitted)break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch(...) {}
            }).detach();
        } catch(const std::exception&) {scene_3d_preview_pending=false;scene_3d_preview_dirty=false;}
    }
    // The canvas supplies a finished, selection-clipped brush value. A worker
    // owns the immutable archive and detached pixels; only this window can
    // publish a matching scene and preview as one undoable document change.
    void paint_scene_3d(std::unique_ptr<Scene3DStroke> stroke,RasterLayer pixels) {
        auto ticket=scene_3d_ticket(true);
        if(!stroke || !ticket || !scene_3d_policy || !scene_3d_policy->maximum_paint_bytes ||
           ticket->selected!=stroke->layer || ticket->asset!=stroke->asset || ticket->archive!=stroke->archive ||
           editing_frame()!=stroke->frame || current_artwork().selection_mask_handle()!=stroke->selection ||
           current_artwork().tiled_selection_handle()!=stroke->tiled_selection ||
           (!test && !license.local_edits_allowed())) {
            status("The 3D layer or selection changed; paint the stroke again");return;
        }
        try {
            const auto policy=*scene_3d_policy;const auto channel=scene_3d_texture_channel;
            const std::vector<ii::scene3d::Id> objects(scene_3d_selection.begin(),scene_3d_selection.end());
            const auto selection=stroke->selection;const auto tiled=stroke->tiled_selection;
            const auto frame=stroke->frame;const auto erase=stroke->erase;
            const auto weak=weak_from_this();const auto executor=host->executor();const auto owner_closed=sequence_owner_closed;
            auto outcome=std::make_shared<std::expected<std::optional<Scene3DPrepared>,std::string>>(
                std::unexpected(std::string("The 3D paint operation did not complete")));
            scene_3d_pending=true;published_scene_3d_menu.reset();publish_scene_3d_menu();
            std::thread([weak,executor,owner_closed,outcome,ticket=*ticket,pixels=std::move(pixels),
                         policy,channel,objects,selection,tiled,frame,erase]() mutable {
                try {*outcome=prepare_scene_3d_paint(*ticket.archive,pixels,channel,erase,policy,objects);}
                catch(const std::exception& error) {*outcome=std::unexpected(std::string(error.what()));}
                catch(...) {*outcome=std::unexpected(std::string("Cannot paint the 3D texture"));}
                try {
                    while(!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,outcome,ticket,selection,tiled,frame] {
                            auto owner=weak.lock();if(!owner || owner->closed)return;
                            owner->scene_3d_pending=false;owner->published_scene_3d_menu.reset();
                            if((!owner->test && !owner->license.local_edits_allowed()) ||
                               !owner->scene_3d_ticket_current(ticket,true) || owner->editing_frame()!=frame ||
                               owner->current_artwork().selection_mask_handle()!=selection ||
                               owner->current_artwork().tiled_selection_handle()!=tiled)
                                owner->status("The 3D layer or selection changed; paint the stroke again");
                            else if(!*outcome)owner->report_error(outcome->error());
                            else if(!**outcome)owner->status("The stroke did not reach a paintable 3D surface");
                            else {
                                auto& prepared=***outcome;
                                owner->result(owner->current_artwork().update_scene_3d(std::move(prepared.preview),
                                    std::move(prepared.archive),ticket.selected,ticket.asset,ticket.revision),"3D texture painted");
                            }
                            owner->publish_scene_3d_menu();owner->refresh_layer_menus();
                        });
                        if(submitted)break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch(...) {}
            }).detach();
            status("Painting 3D texture");
        } catch(const std::exception& error) {
            scene_3d_pending=false;published_scene_3d_menu.reset();publish_scene_3d_menu();report_error(error.what());
        }
    }
#endif
    // Snapshot the document on its owner thread; render only the selected
    // layers on a worker. Publication requires the same revision, frame and
    // complete layer selection, and retains the original layers hidden.
    void create_scene_3d_tiled_stack() {
        auto ticket=scene_3d_ticket(false);
        if (!ticket || !scene_3d_policy || !selected_group.empty() || current_artwork().layer_mask_selected()) {
            status("Select compatible layers before creating a tiled painting");return;
        }
        try {
            auto& art=current_artwork();const auto policy=*scene_3d_policy;const auto selected=art.selected_layers();
            auto plan=plan_scene_3d_layer_capture(art.document(),selected,art.selected(),ticket->canvas,
                policy.limits.maximum_nodes,policy.limits.maximum_texture_pixels,policy.maximum_render_work);
            if (!plan) {report_error(plan.error());return;}
            const auto budget=art.history_budget();SerializationLimits limits;
            limits.maximumContainerBytes=std::min<std::uint64_t>(limits.maximumContainerBytes,budget);
            limits.maximumEmbeddedCanvasBytes=std::min<std::uint64_t>(limits.maximumEmbeddedCanvasBytes,budget);
            limits.maximumTotalRasterPixels=std::min<std::uint64_t>(limits.maximumTotalRasterPixels,budget/sizeof(std::uint32_t));
            limits.maximumTotalAudioSamples=std::min<std::uint64_t>(limits.maximumTotalAudioSamples,budget/sizeof(std::int16_t));
            limits.maximumTimelineMediaBytes=std::min<std::uint64_t>(limits.maximumTimelineMediaBytes,budget);
            limits.maximumScene3DBytes=std::min<std::uint64_t>(limits.maximumScene3DBytes,budget);
            auto snapshot=encodeIisc(art.document(),limits);
            if (!snapshot.ok()) {report_error(snapshot.error.message.empty() ? "The document exceeds the tiled-painting snapshot budget" : snapshot.error.message);return;}
            const auto frame=editing_frame();const auto weak=weak_from_this();const auto executor=host->executor();
            const auto owner_closed=sequence_owner_closed;
            auto outcome=std::make_shared<std::expected<Scene3DPrepared,std::string>>(
                std::unexpected(std::string("The tiled painting did not complete")));
            scene_3d_pending=true;published_scene_3d_menu.reset();publish_scene_3d_menu();
            std::thread([weak,executor,owner_closed,outcome,ticket=*ticket,plan=std::move(*plan),
                         bytes=std::move(snapshot.bytes),limits,policy,frame]() mutable {
                try {
                    auto decoded=decodeIisc(bytes,limits);
                    if (!decoded.ok()) *outcome=std::unexpected(decoded.error.message);
                    else {
                        auto pixels=capture_scene_3d_layer_composite(decoded.document,frame,plan);
                        if (!pixels) *outcome=std::unexpected(pixels.error());
                        else *outcome=prepare_scene_3d_tiled_painting(*pixels,"Tiled painting",policy);
                    }
                } catch (const std::exception& error) {*outcome=std::unexpected(std::string(error.what()));}
                  catch (...) {*outcome=std::unexpected(std::string("Cannot prepare the tiled painting"));}
                try {
                    while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,outcome,ticket,plan,policy,frame] {
                            auto owner=weak.lock();if (!owner || owner->closed) return;
                            owner->scene_3d_pending=false;owner->published_scene_3d_menu.reset();
                            if ((!owner->test && !owner->license.local_edits_allowed()) ||
                                !owner->scene_3d_ticket_current(ticket,false) || owner->editing_frame()!=frame ||
                                owner->current_artwork().selected_layers()!=plan.layers || !owner->selected_group.empty())
                                owner->status("The document or layer selection changed; request the tiled painting again");
                            else if (!*outcome) owner->report_error(outcome->error());
                            else owner->result(owner->current_artwork().insert_scene_3d_over_layers(
                                std::move((**outcome).preview),std::move((**outcome).archive),plan.layers,plan.region,
                                policy.limits.maximum_nodes,policy.limits.maximum_texture_pixels,policy.maximum_render_work,
                                ticket.revision),"Tiled 3D painting created");
                            owner->publish_scene_3d_menu();owner->refresh_layer_menus();
                        });
                        if (submitted) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
            }).detach();
            status("Creating tiled 3D painting");
        } catch (const std::exception& error) {
            scene_3d_pending=false;published_scene_3d_menu.reset();publish_scene_3d_menu();report_error(error.what());
        }
    }
    void create_scene_3d_postcard(bool tiled=false) {
        if (tiled && !scene_3d_postcard_source()) {create_scene_3d_tiled_stack();return;}
        auto ticket=scene_3d_ticket(false);const auto* source=scene_3d_postcard_source();
        if (!ticket || !source) {status("Select one unlocked static raster layer");return;}
        try {
            ticket->asset=source->id;
            auto pixels=std::make_shared<const RasterLayer>(source->pixels);
            start_scene_3d_job(std::move(*ticket),tiled ? Scene3DOperation::tiled : Scene3DOperation::postcard,{}, {},std::move(pixels));
        } catch (const std::exception& error) {report_error(error.what());}
    }
    // The callback carries only a resource identity. The source raster and
    // preset are copied before a worker starts; publication rechecks the
    // document, history and layer ticket on the owner thread.
    void create_scene_3d_preset(std::string_view id) {
        if (placeholder || mobile_storage_pending || pending_ungroup_discard || canvas.quick_mask_active() ||
            canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
            status("Finish the current canvas interaction before creating a 3D mesh");return;
        }
        auto ticket=scene_3d_ticket(false);const auto* source=scene_3d_postcard_source();
        const auto preset=std::ranges::find(scene_3d_mesh_presets,id,&Scene3DMeshPreset::id);
        if (!ticket || !source || preset==scene_3d_mesh_presets.end()) {
            status("Select one unlocked static raster layer and an available mesh preset");return;
        }
        if (!test && !license.local_edits_allowed()) {status("Sign in to verify your Congregation license");return;}
        try {
            ticket->asset=source->id;
            auto pixels=std::make_shared<const RasterLayer>(source->pixels);
            start_scene_3d_job(std::move(*ticket),Scene3DOperation::preset,{}, {},std::move(pixels),*preset);
        } catch (const std::exception& error) {report_error(error.what());}
    }
    enum class Scene3DExtrusionKind {layer,path,selection};
    // Snapshot the selected source and current foreground on the owner
    // thread. Geometry generation and rendering run on a detached worker;
    // the resulting layer is published only against the captured revision.
    void create_scene_3d_extrusion(Scene3DExtrusionKind kind) {
        auto ticket=scene_3d_ticket(false);
        if(!ticket || !scene_3d_policy || !scene_3d_policy->maximum_extrusion_work || !main ||
           current_artwork().layer_mask_selected()) {
            status("Finish the current interaction before creating a 3D extrusion");return;
        }
        if(!test && !license.local_edits_allowed()) {status("Sign in to verify your Congregation license");return;}
        try {
            auto& art=current_artwork();const auto selection=art.selection_mask_handle();
            const auto tiled=art.tiled_selection_handle();
            const auto frame=editing_frame();const auto policy=*scene_3d_policy;
            const auto maximum=std::min(policy.limits.maximum_texture_pixels,art.history_budget()/8);
            const auto current=main->current_color.get();
            if(!std::isfinite(current.red)||!std::isfinite(current.green)||!std::isfinite(current.blue)||!std::isfinite(current.alpha))
                throw std::runtime_error("The current color is invalid");
            const auto component=[](double v){return std::uint32_t(std::lround(std::clamp(v,0.,1.)*255));};
            const auto color=(component(current.alpha)<<24)|(component(current.red)<<16)|(component(current.green)<<8)|component(current.blue);
            std::expected<Scene3DExtrusionInput,std::string> input=std::unexpected(std::string("The extrusion source is unavailable"));
            std::optional<Scene3DLayerCapturePlan> layer_plan;
            if(kind==Scene3DExtrusionKind::layer) {
                const auto* source=scene_3d_direct_extrusion_source();
                if(source) {
                    ticket->asset=source->id;
                    input=capture_scene_3d_extrusion_layer(art.document(),ticket->selected,frame,selection.get(),tiled.get(),maximum);
                } else {
                    const auto layers=art.selected_layers();
                    if (layers.size()!=1 || !selected_group.empty()) {status("Select one compatible layer");return;}
                    auto plan=plan_scene_3d_layer_capture(art.document(),layers,art.selected(),ticket->canvas,
                        policy.limits.maximum_nodes,maximum,policy.maximum_render_work);
                    if (!plan) {report_error(plan.error());return;}
                    input=capture_scene_3d_extrusion_composite(art.document(),frame,*plan,selection.get(),tiled.get(),maximum);
                    layer_plan=std::move(*plan);
                }
            } else if(kind==Scene3DExtrusionKind::selection)
                input=capture_scene_3d_extrusion_selection(art.document(),ticket->canvas,selection.get(),tiled.get(),color,maximum);
            else input=capture_scene_3d_extrusion_path(art.document(),ticket->canvas,color,maximum,policy.maximum_extrusion_work);
            if(!input) {report_error(input.error());return;}
            const auto weak=weak_from_this();const auto executor=host->executor();const auto owner_closed=sequence_owner_closed;
            auto outcome=std::make_shared<std::expected<Scene3DPrepared,std::string>>(
                std::unexpected(std::string("The 3D extrusion did not complete")));
            scene_3d_pending=true;published_scene_3d_menu.reset();publish_scene_3d_menu();
            std::thread([weak,executor,owner_closed,outcome,ticket=*ticket,input=std::move(*input),policy,kind,
                         layer_plan=std::move(layer_plan),selection,tiled,frame]() mutable {
                try {*outcome=prepare_scene_3d_extrusion(input.pixels,input.silhouette,"3D Extrusion",policy);}
                catch(const std::exception& error) {*outcome=std::unexpected(std::string(error.what()));}
                catch(...) {*outcome=std::unexpected(std::string("Cannot create the 3D extrusion"));}
                try {
                    while(!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,outcome,ticket,kind,layer_plan,policy,selection,tiled,frame] {
                            auto owner=weak.lock();if(!owner || owner->closed)return;
                            owner->scene_3d_pending=false;owner->published_scene_3d_menu.reset();
                            if((!owner->test && !owner->license.local_edits_allowed()) || !owner->scene_3d_ticket_current(ticket,false) ||
                               owner->editing_frame()!=frame || owner->current_artwork().selection_mask_handle()!=selection ||
                               owner->current_artwork().tiled_selection_handle()!=tiled ||
                               (layer_plan && (owner->current_artwork().selected_layers()!=layer_plan->layers || !owner->selected_group.empty())))
                                owner->status("The source or selection changed; request the 3D extrusion again");
                            else if(!*outcome)owner->report_error(outcome->error());
                            else if(kind==Scene3DExtrusionKind::layer && layer_plan)
                                owner->result(owner->current_artwork().insert_scene_3d_over_layers(std::move((**outcome).preview),
                                    std::move((**outcome).archive),layer_plan->layers,layer_plan->region,policy.limits.maximum_nodes,
                                    policy.limits.maximum_texture_pixels,policy.maximum_render_work,ticket.revision,"3D Extrusion"),"3D extrusion created");
                            else if(kind==Scene3DExtrusionKind::layer)
                                owner->result(owner->current_artwork().convert_raster_to_scene_3d(std::move((**outcome).preview),
                                    std::move((**outcome).archive),ticket.selected,ticket.asset,ticket.revision),"3D extrusion created");
                            else owner->result(owner->current_artwork().insert_scene_3d(std::move((**outcome).preview),
                                std::move((**outcome).archive),"3D Extrusion",ticket.canvas,ticket.revision),"3D extrusion created");
                            owner->publish_scene_3d_menu();owner->refresh_layer_menus();
                        });
                        if(submitted)break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch(...) {}
            }).detach();
            status("Creating 3D extrusion");
        } catch(const std::exception& error) {
            scene_3d_pending=false;published_scene_3d_menu.reset();publish_scene_3d_menu();report_error(error.what());
        }
    }
    // Capture the visible layer on its owning thread; the worker receives only
    // detached pixels and bounded policy. Publication returns to the owner and
    // rechecks the original document, layer, frame and history generation.
    void create_scene_3d_work_path() {
        const auto ticket=scene_3d_ticket(true,true);
        if (!ticket || !scene_3d_policy || !host) {status("Select a visible 3D layer first");return;}
        try {
            const auto allowance=current_artwork().history_budget()/4;
            AlphaPathTraceLimits limits{scene_3d_policy->path_minimum_alpha,
                std::min(scene_3d_policy->maximum_path_pixels,allowance/sizeof(std::uint32_t)),
                std::min(scene_3d_policy->maximum_path_edges,allowance/128),
                std::min(scene_3d_policy->maximum_path_commands,allowance/sizeof(PathCommand))};
            if (!limits.maximumPixels || !limits.maximumEdges || !limits.maximumCommands)
                throw std::runtime_error("The work path budget is too small");
            const auto frame=editing_frame();
            auto captured=capture_scene_3d_path_alpha(current_artwork().document(),ticket->selected,frame,
                                                      ticket->canvas,limits.maximumPixels);
            if (!captured) {report_error(captured.error());return;}
            auto pixels=std::make_shared<const RasterLayer>(std::move(*captured));
            auto outcome=std::make_shared<AlphaPathTraceResult>();
            const auto identity=congregation::uuid();const auto weak=weak_from_this();
            const auto executor=host->executor();const auto owner_closed=sequence_owner_closed;
            scene_3d_pending=true;published_scene_3d_menu.reset();publish_scene_3d_menu();
            std::thread([weak,executor,owner_closed,outcome,pixels,limits,identity,ticket=*ticket,frame] {
                *outcome=AlphaPathTrace{}.execute({*pixels,identity,limits});
                try {
                    while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        const auto queued=executor.post([weak,outcome,ticket,frame] {
                            auto owner=weak.lock();if (!owner || owner->closed) return;
                            owner->scene_3d_pending=false;
                            if ((!owner->test && !owner->license.local_edits_allowed()) ||
                                !owner->scene_3d_ticket_current(ticket,true,true) || owner->editing_frame()!=frame)
                                owner->status("The 3D layer or frame changed; request the work path again");
                            else if (!outcome->ok()) owner->report_error(outcome->error);
                            else owner->result(owner->current_artwork().publish_3d_work_path(
                                std::move(*outcome->asset),ticket.canvas.origin,ticket.selected,ticket.asset,
                                ticket.revision,ticket.history_generation),"Work path created from 3D layer");
                            owner->published_scene_3d_menu.reset();owner->refresh_layer_menus();
                        });
                        if (queued) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
            }).detach();
            status("Creating work path from 3D layer");
        } catch (const std::exception& error) {
            scene_3d_pending=false;published_scene_3d_menu.reset();publish_scene_3d_menu();report_error(error.what());
        }
    }
    // Snapshot selection context on the window owner. The worker receives no
    // window/document authority and the callback rejects stale selection or
    // scene state before publishing one selection-history entry.
    void select_scene_3d_paintable() {
        const auto ticket=scene_3d_ticket(true,true);
        if (!ticket || !scene_3d_policy || !scene_3d_policy->paintability.default_texture_width || !host) {
            status("Select a visible 3D layer first");return;
        }
        try {
            const auto budget=current_artwork().history_budget();
            const auto pixels=std::min(scene_3d_policy->maximum_path_pixels,budget/16);
            const auto frame=editing_frame();
            auto snapshot=snapshot_scene_3d_paintable(current_artwork().document(),ticket->selected,frame,pixels,budget/2);
            if (!snapshot) {report_error(snapshot.error());return;}
            TiledMaskLimits tileLimits;
            tileLimits.maximumDenseBytes=std::min(tileLimits.maximumDenseBytes,budget/4);
            tileLimits.maximumTiles=std::min(tileLimits.maximumTiles,budget/4096);
            const auto policy=*scene_3d_policy;const auto weak=weak_from_this();const auto executor=host->executor();
            const auto owner_closed=sequence_owner_closed;
            auto outcome=std::make_shared<std::expected<Scene3DPaintableSelection,std::string>>(
                std::unexpected(std::string("The paintable-area calculation did not complete")));
            scene_3d_pending=true;published_scene_3d_menu.reset();publish_scene_3d_menu();
            std::thread([weak,executor,owner_closed,outcome,ticket=*ticket,frame,policy,pixels,tileLimits,
                         snapshot=std::move(*snapshot)]() mutable {
                try {*outcome=prepare_scene_3d_paintable(std::move(snapshot),policy,tileLimits,pixels);}
                catch (...) {}
                try {
                    while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        const auto queued=executor.post([weak,outcome,ticket,frame] {
                            auto owner=weak.lock();if (!owner || owner->closed) return;
                            owner->scene_3d_pending=false;
                            if ((!owner->test && !owner->license.local_edits_allowed()) ||
                                !owner->scene_3d_ticket_current(ticket,true,true) || owner->editing_frame()!=frame)
                                owner->status("The 3D layer or selection changed; request the selection again");
                            else if (!*outcome) owner->report_error(outcome->error());
                            else if ((**outcome).dense)
                                owner->result(owner->current_artwork().apply_selection_mask(std::move(*(**outcome).dense)),"Paintable areas selected");
                            else if ((**outcome).tiled)
                                owner->result(owner->current_artwork().apply_tiled_selection_mask(std::move(*(**outcome).tiled)),"Paintable areas selected");
                            else owner->report_error("The paintable-area selection is unavailable");
                            owner->published_scene_3d_menu.reset();owner->refresh_layer_menus();
                        });
                        if (queued) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
            }).detach();
            status("Selecting paintable 3D areas");
        } catch (const std::exception& error) {
            scene_3d_pending=false;published_scene_3d_menu.reset();publish_scene_3d_menu();report_error(error.what());
        }
    }
    void merge_scene_3d_layers() {
        const auto ticket=scene_3d_ticket(false);
        if (!ticket || !scene_3d_policy) {status("Finish the current interaction before merging 3D layers");return;}
        try {
            auto plan=plan_scene_3d_merge(current_artwork().document(),current_artwork().selected_layers(),
                                          current_artwork().selected(),scene_3d_policy->limits.maximum_nodes);
            if (!plan) {status(plan.error());return;}
            const auto policy=*scene_3d_policy;const auto weak=weak_from_this();const auto executor=host->executor();
            const auto owner_closed=sequence_owner_closed;
            auto outcome=std::make_shared<std::expected<Scene3DPrepared,std::string>>(
                std::unexpected(std::string("The 3D merge did not complete")));
            scene_3d_pending=true;published_scene_3d_menu.reset();publish_scene_3d_menu();
            std::thread([weak,executor,owner_closed,outcome,ticket=*ticket,plan=std::move(*plan),policy]() mutable {
                try {*outcome=prepare_scene_3d_merge(plan.archives,plan.active_index,plan.width,plan.height,policy);}
                catch (const std::exception& error) {*outcome=std::unexpected(std::string(error.what()));}
                catch (...) {*outcome=std::unexpected(std::string("Cannot prepare the 3D merge"));}
                try {
                    while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,outcome,ticket,plan,policy] {
                            auto owner=weak.lock();if (!owner || owner->closed) return;
                            owner->scene_3d_pending=false;owner->published_scene_3d_menu.reset();
                            if (!owner->scene_3d_ticket_current(ticket,false) || owner->current_artwork().selected_layers()!=plan.layers)
                                owner->status("The 3D layer selection changed before the merge");
                            else if (!*outcome) owner->report_error(outcome->error());
                            else owner->result(owner->current_artwork().merge_scene_3d(std::move((**outcome).preview),
                                std::move((**outcome).archive),plan.layers,policy.limits.maximum_nodes,ticket.revision),"3D layers merged");
                            owner->publish_scene_3d_menu();owner->refresh_layer_menus();
                        });
                        if (submitted) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
            }).detach();
            status("Merging 3D layers");
        } catch (const std::exception& error) {
            scene_3d_pending=false;published_scene_3d_menu.reset();publish_scene_3d_menu();report_error(error.what());
        }
    }
    void request_scene_3d_import() {
        const auto ticket=scene_3d_ticket(false);
        if (!ticket) {status("Open a canvas and finish the current interaction first");return;}
        ii::gui::FileDialogOptions options;options.title="Choose a 3D asset";
        options.filters={{"3D assets",{"glb","gltf","obj","stl","ply","dae","fbx"}}};
        const auto weak=weak_from_this();
        good(host->choose_file(std::move(options),[weak,ticket=*ticket](auto chosen) {
            auto owner=weak.lock();if (!owner || owner->closed) return;
            if (!chosen) {owner->report_error(chosen.error().message);return;}
            if (chosen->canceled || chosen->paths.empty()) return;
            if (!owner->test && !owner->license.local_edits_allowed()) {owner->status("Sign in to verify your Congregation license");return;}
            if (!owner->scene_3d_ticket_current(ticket,false)) {owner->status("The document changed; choose the 3D file again");return;}
            owner->start_scene_3d_job(ticket,Scene3DOperation::load,native_path(chosen->paths.front()));
        }));
    }
    void request_video_import() {
        const auto ticket=video_import_ticket();
        if (!video_import_supported()) { status("Video import is unavailable in this build"); return; }
        if (!host || !ticket || video_import_interacting()) { status("Finish the current interaction before importing video"); return; }
        auto options=video_import_dialog_options(current_artwork().source().empty() ? std::string{} :
            path_text(current_artwork().source().parent_path()));
        const auto weak=weak_from_this();
        good(host->choose_file(std::move(options),[weak,ticket=*ticket](auto chosen) {
            auto owner=weak.lock();if (!owner || owner->closed) return;
            if (!chosen) { owner->report_error(chosen.error().message); return; }
            if (chosen->canceled || chosen->paths.empty()) return;
            if (!owner->test && !owner->license.local_edits_allowed()) {
                owner->status("Sign in to verify your Congregation license"); return;
            }
            const auto current=owner->video_import_ticket();
            if (!current || !video_import_ticket_is_current(ticket,*current,owner->video_import_interacting())) {
                owner->status("The document, frame or canvas changed; choose the video again"); return;
            }
            try {
                std::vector<std::filesystem::path> paths;paths.reserve(chosen->paths.size());
                for (const auto& path : chosen->paths) paths.push_back(native_path(path));
                auto selection=plan_video_import_selection(std::move(paths));
                if (!selection) { owner->report_error(selection.error()); return; }
                std::string warning;
                const bool video=selection->kind==VideoImportSelectionKind::video;
                const bool imported=video ? owner->current_artwork().import_video(selection->paths.front(),
                    ticket.canvas.origin.x,ticket.canvas.origin.y,ticket.frame,&warning)
                    : owner->current_artwork().import_image_sequence(std::move(selection->paths),
                    ticket.canvas.origin.x,ticket.canvas.origin.y,ticket.frame,&warning);
                const std::string message=video ? "Video layer imported" : "Image sequence imported";
                owner->result(imported,warning.empty() ? message : message+": "+warning);
            } catch (const std::exception& error) { owner->report_error(error.what()); }
        }));
    }
    // File acquisition and decoding happen on a detached worker. The ticket
    // and explicit paths own no UI or document references; only the window
    // executor can publish a complete result after rechecking the live owner.
    void request_video_replacement() {
        const auto ticket=video_import_ticket();
        if (!ticket || !video_replacement_available()) {
            status("Select an unlocked source video layer and finish the current interaction");return;
        }
        auto options=video_import_dialog_options(current_artwork().source().empty() ? std::string{} :
            path_text(current_artwork().source().parent_path()));
        options.title="Choose replacement video or image frames";
        const auto weak=weak_from_this();
        good(host->choose_file(std::move(options),[weak,ticket=*ticket](auto chosen) {
            auto owner=weak.lock();if (!owner || owner->closed) return;
            if (!chosen) {owner->report_error(chosen.error().message);return;}
            if (chosen->canceled || chosen->paths.empty()) return;
            if (!owner->test && !owner->license.local_edits_allowed()) {
                owner->status("Sign in to verify your Congregation license");return;
            }
            const auto current=owner->video_import_ticket();
            if (!current || !video_import_ticket_is_current(ticket,*current,owner->video_import_interacting()) ||
                !owner->video_replacement_available()) {
                owner->status("The document or video selection changed; choose the footage again");return;
            }
            try {
                VideoReplacementRequest request;request.image_frame_rate=owner->current_artwork().document().timeline.frameRate;
                request.paths.reserve(chosen->paths.size());
                for (const auto& path:chosen->paths) request.paths.push_back(native_path(path));
                const auto allowance=owner->current_artwork().history_budget()/2;
                request.video.limits.maxDecodedBytes=std::min<std::uint64_t>(request.video.limits.maxDecodedBytes,allowance);
                request.images.limits.maxDecodedBytes=std::min<std::uint64_t>(request.images.limits.maxDecodedBytes,allowance);
                const auto owner_closed=owner->sequence_owner_closed;
                request.video.cancelled=[owner_closed] {return owner_closed->load(std::memory_order_relaxed);};
                const auto executor=owner->host->executor();
                auto outcome=std::make_shared<std::expected<VideoReplacementResult,std::string>>(
                    std::unexpected(std::string("Video replacement did not complete")));
                owner->video_replacement_pending=true;owner->refresh_layer_menus();
                std::thread([weak,executor,owner_closed,outcome,ticket,request=std::move(request)]() mutable {
                    try {*outcome=prepare_video_replacement(std::move(request));}
                    catch (const std::exception& error) {*outcome=std::unexpected(std::string(error.what()));}
                    catch (...) {*outcome=std::unexpected(std::string("Cannot prepare the replacement footage"));}
                    try {
                        while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                            auto submitted=executor.post([weak,outcome,ticket] {
                                auto owner=weak.lock();if (!owner || owner->closed) return;
                                owner->video_replacement_pending=false;
                                const auto current=owner->video_import_ticket();
                                if ((!owner->test && !owner->license.local_edits_allowed()) || !current ||
                                    !video_import_ticket_is_current(ticket,*current,owner->video_import_interacting()) ||
                                    !owner->video_replacement_available())
                                    owner->status("The document or video selection changed; choose the footage again");
                                else if (!*outcome) owner->report_error(outcome->error());
                                else {
                                    std::string message="Video footage replaced";
                                    for (const auto& warning:(**outcome).warnings) message+="; "+warning;
                                    owner->result(owner->current_artwork().publish_video_replacement(
                                        std::move((**outcome).asset),ticket.layer,ticket.revision,ticket.generation),message);
                                }
                                owner->refresh_layer_menus();
                            });
                            if (submitted) break;
                            std::this_thread::sleep_for(std::chrono::milliseconds(20));
                        }
                    } catch (...) {}
                }).detach();
                owner->status("Replacing video footage");
            } catch (const std::exception& error) {
                owner->video_replacement_pending=false;owner->refresh_layer_menus();owner->report_error(error.what());
            }
        }));
    }
#endif
    // The primary host and its LVUI view may attach in either order. Both
    // receive one shared menu snapshot whose callbacks do not own the State.
    void prepare_global_menu()
    {
        if (!global_menu_items.empty()) return;
        const auto owner = weak_from_this();
        global_menu_items = application_menu([owner](Action action) {
            if (auto state = owner.lock()) state->act(action);
        }, ii::gui::host_capabilities().backend);
        configure_reverse_layers_menu(global_menu_items,[owner](Action action) {
            if (auto state=owner.lock();state && !state->closed) state->act(action);
        },false);
        configure_timeline_gap_menu(global_menu_items, [owner](Action action) {
            if (auto state = owner.lock(); state && !state->closed) state->act(action);
        }, false, false);
        configure_timeline_snap_menu(global_menu_items, [owner](Action action) {
            if (auto state = owner.lock(); state && !state->closed) state->act(action);
        }, true);
        configure_blank_video_menu(global_menu_items, [owner](Action action) {
            if (auto state = owner.lock(); state && !state->closed) state->act(action);
        }, false);
        configure_video_import_menu(global_menu_items, [owner](Action action) {
            if (auto state=owner.lock(); state && !state->closed) state->act(action);
        }, false);
        configure_video_frames_menu(global_menu_items, [owner](Action action) {
            if (auto state=owner.lock(); state && !state->closed) state->act(action);
        }, false);
        configure_combine_shapes_menu(global_menu_items, [owner](Action action) {
            if (auto state=owner.lock(); state && !state->closed) state->act(action);
        }, false);
        configure_layer_style_menu(global_menu_items, [owner](Action action) {
            if (auto state = owner.lock(); state && !state->closed) state->act(action);
        }, {});
#if CONGREGATION_DESKTOP_DOCUMENTS
        configure_scanned_photo_menu(global_menu_items,[owner](Action action) {
            if (auto state=owner.lock();state && !state->closed) state->act(action);
        },false);
        configure_proof_preview_menu(global_menu_items,[owner](Action action) {
            if (auto state=owner.lock();state && !state->closed) state->act(action);
        },{});
        configure_sequence_commands(global_menu_items,[owner](Action action) {
            if (auto state=owner.lock();state && !state->closed) state->act(action);
        },{});
        configure_scene_3d_menu(global_menu_items,[owner](Action action) {
            if (auto state=owner.lock();state && !state->closed) state->act(action);
        },false,false);
        published_scene_3d_menu.reset();
#endif
#if CONGREGATION_LAYER_SLICE_API
        configure_layer_slice_menu(global_menu_items,[owner](Action action) {
            if (auto state=owner.lock();state && !state->closed) state->act(action);
        },false,false,false);
        configure_guide_menu(global_menu_items,[owner](Action action) {
            if (auto state=owner.lock();state && !state->closed) state->act(action);
        },{});
#endif
        configure_immediate_adjustments_menu(global_menu_items, [owner](Action action) {
            if (auto state = owner.lock(); state && !state->closed) state->act(action);
        }, false);
        configure_paste_special_menu(global_menu_items, [owner](Action action) {
            if (auto state = owner.lock(); state && !state->closed) state->act(action);
        }, false, false);
        configure_purge_video_cache_menu(global_menu_items, [owner](Action action) {
            if (auto state = owner.lock(); state && !state->closed) state->act(action);
        }, true);
        configure_purge_clipboard_menu(global_menu_items, [owner](Action action) {
            if (auto state = owner.lock(); state && !state->closed) state->act(action);
        }, true);
        configure_remove_matte_menu(global_menu_items, [owner](Action action) {
            if (auto state = owner.lock(); state && !state->closed) state->act(action);
        }, true);
#if CONGREGATION_DESKTOP_SEMANTIC
        configure_defringe_menu(global_menu_items, [owner](Action action) {
            if (auto state=owner.lock();state && !state->closed) state->act(action);
        }, false);
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
        configure_purge_all_menu(global_menu_items, [owner](Action action) {
            if (auto state = owner.lock(); state && !state->closed) state->act(action);
        }, true);
        configure_snap_all_menu(global_menu_items, [owner](Action action) {
            if (auto state = owner.lock(); state && !state->closed) state->act(action);
        }, true);
        (void)set_menu_command_state(global_menu_items, "define-brush-preset", "Define Brush Preset…", false);
        (void)set_menu_command_state(global_menu_items, "define-pattern", "Define Pattern…", false);
        (void)set_menu_command_state(global_menu_items, "close", "Close", false);
        (void)set_menu_command_state(global_menu_items, "close-all", "Close All", false);
        (void)set_menu_command_state(global_menu_items, "close-others", "Close Others", false);
#if CONGREGATION_DESKTOP_PRINT
        (void)set_menu_command_state(global_menu_items, "print-one-copy", "Print One Copy", false);
#endif
#endif
    }
    // Reconcile the active layer set after selection, undo, redo or document
    // replacement; the command is a link/unlink toggle like the Layers panel.
    void set_selected_group(std::string id)
    {
        if (selected_group == id) return;
        selected_group = std::move(id);
        if (main) main->selected_group.set(selected_group);
        if (secondary) secondary->selected_group.set(selected_group);
        refresh_layer_menus();
#if CONGREGATION_DESKTOP_SEMANTIC
        refresh_feather_menu();
#endif
    }
#if CONGREGATION_LAYER_SLICE_API
    // Compute an immutable menu projection from this window's active document.
    // Neither native nor LVUI menus retain access to document ownership.
    void publish_guide_menu()
    {
        if (!main || global_menu_items.empty()) return;
        const auto& document=current_artwork().document();
        const bool available=!placeholder && !mobile_storage_pending && !current_artwork().recovery().empty();
        bool idle=available && !canvas.interaction_active() && !canvas.crop_active() &&
            !canvas.polygon_active() && !canvas.quick_mask_active() && !current_artwork().stroke_active();
#if CONGREGATION_DESKTOP_DOCUMENTS
        idle=idle && !pending_document_effect && !pending_save_replacement && !pending_equalize &&
            !timeline_model->sequence.get().active;
#endif
        const auto selected=current_artwork().selected_layers();
        const auto* layer=findLayer(document,current_artwork().selected());
        const auto board=layer ? layerProperties(*layer).artboardId.value_or(std::string{}) : std::string{};
        const bool has_board=!board.empty() && std::ranges::any_of(document.relations.guides,
            [&](const auto& guide){return guide.artboardId==board;});
        const bool has_canvas=std::ranges::any_of(document.relations.guides,
            [](const auto& guide){return guide.artboardId.empty();});
        const GuideMenuState menu{available,idle,!document.relations.guides.empty(),
            !canvas.selected_guides().empty(),has_board,has_canvas,
            layer && selected.size()==1 && selected_group.empty() && !current_artwork().layer_mask_selected(),
            main->guides_visible.get(),main->guides_locked.get()};
        if (published_guide_menu==menu) return;
        const auto weak=weak_from_this();
        configure_guide_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },menu);
        main->global_menu.replace(global_menu_items);
        if (host) install_menu();
        published_guide_menu=menu;
    }
    // Validate the current authority and revision before publishing the
    // caller-owned plan as one document-history transaction.
    bool apply_guide_request(const GuideRequest& request,std::uint64_t revision)
    {
        if ((!test && !license.local_edits_allowed()) || placeholder || mobile_storage_pending ||
            current_artwork().recovery().empty() || canvas.interaction_active() || canvas.crop_active() ||
            canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active()
#if CONGREGATION_DESKTOP_DOCUMENTS
            || pending_document_effect || pending_save_replacement || pending_equalize || timeline_model->sequence.get().active
#endif
            ) {status("Finish the current interaction and open an editable document");return false;}
        if (current_artwork().revision()!=revision) {status("The document changed; retry the guide edit");return false;}
        auto plan=plan_guide_edit(current_artwork().document(),request);
        if (!plan) {report_error(plan.error());return false;}
        if (!current_artwork().set_document_guides(std::move(plan->guides),revision,request.maximum_guides)) {
            report_error(current_artwork().error());return false;
        }
        canvas.render();publish_guide_menu();return true;
    }
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
    // The returned pointer is borrowed only on the owner thread. The worker
    // receives a separate asset value and cannot mutate the open document.
    const VectorAsset* merge_shape_source() const {
        if (!host || !shape_merge_policy || shape_merge_pending || placeholder || mobile_storage_pending ||
            (!test && !license.local_edits_allowed()) || current_artwork().recovery().empty() ||
            pending_document_effect || pending_save_replacement || pending_equalize ||
            canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() ||
            canvas.quick_mask_active() || current_artwork().stroke_active() ||
            !selected_group.empty() || current_artwork().layer_mask_selected() ||
            (timeline_model && timeline_model->sequence.get().active)) return nullptr;
        const auto selected=current_artwork().selected_layers();
        if (selected.size()!=1 || selected.front()!=current_artwork().selected()) return nullptr;
        const auto& document=current_artwork().document();
        const auto* layer=findLayer(document,selected.front());
        const auto* vector=layer ? std::get_if<StaticVectorLayer>(layer) : nullptr;
        const auto* asset=vector ? findVectorAsset(document,vector->content.assetId) : nullptr;
        const auto lock=document.relations.locks.effective(document,selected.front());
        if (!asset || !asset->shape || hasLayerLock(lock,LayerLock::Pixels) ||
            hasLayerLock(lock,LayerLock::Transparency) || hasLayerLock(lock,LayerLock::Structure)) return nullptr;
        return asset;
    }
    void start_shape_merge() {
        const auto* source=merge_shape_source();
        if (!source) {status("Select one unlocked compound shape and finish the current interaction");return;}
        try {
            auto limits=*shape_merge_policy;
            limits.maximumSegments=std::min(limits.maximumSegments,current_artwork().history_budget()/64);
            std::size_t commands=0;
            if (!limits.maximumSegments || source->shape->nodes.size()>limits.maximumNodes || source->paths.size()>limits.maximumNodes)
                throw std::runtime_error("Shape exceeds the merge work budget");
            for (const auto& path:source->paths) {
                if (path.commands.size()>limits.maximumSegments-commands)
                    throw std::runtime_error("Shape exceeds the merge work budget");
                commands+=path.commands.size();
            }
            commands=0;
            for (const auto& node:source->shape->nodes) if (node.kind==ShapeExpressionKind::Path) {
                if (node.first>=source->paths.size() || source->paths[node.first].commands.size()>limits.maximumSegments-commands)
                    throw std::runtime_error("Shape exceeds the merge work budget");
                commands+=source->paths[node.first].commands.size();
            }
            auto snapshot=std::make_shared<VectorAsset>(*source);
            const auto recovery=current_artwork().recovery();
            const auto layer=current_artwork().selected(),asset=source->id;
            const auto revision=current_artwork().revision(),generation=current_artwork().history_generation();
            const auto weak=weak_from_this();const auto executor=host->executor();const auto owner_closed=sequence_owner_closed;
            auto outcome=std::make_shared<ShapeCombinationResult>();
            outcome->error="The shape merge did not complete";
            shape_merge_pending=true;refresh_layer_menus();
            std::thread([weak,executor,owner_closed,outcome,snapshot,limits,recovery,layer,asset,revision,generation] {
                *outcome=ShapeMerge{}.execute({*snapshot,limits});
                try {
                    while (!owner_closed->load(std::memory_order_relaxed) && !weak.expired()) {
                        auto submitted=executor.post([weak,outcome,recovery,layer,asset,revision,generation] {
                            auto owner=weak.lock();if (!owner || owner->closed) return;
                            owner->shape_merge_pending=false;
                            const auto* current=owner->merge_shape_source();
                            if (!current || owner->current_artwork().recovery()!=recovery ||
                                owner->current_artwork().selected()!=layer || current->id!=asset ||
                                owner->current_artwork().revision()!=revision ||
                                owner->current_artwork().history_generation()!=generation)
                                owner->status("The document or shape changed; request the merge again");
                            else if (!outcome->ok()) owner->report_error(outcome->error);
                            else owner->result(owner->current_artwork().publish_merged_shape(
                                std::move(outcome->asset),layer,asset,revision),"Shape components merged");
                            owner->refresh_layer_menus();
                        });
                        if (submitted) break;
                        std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    }
                } catch (...) {}
            }).detach();
            status("Merging shape components");
        } catch (const std::exception& error) {
            shape_merge_pending=false;refresh_layer_menus();report_error(error.what());
        }
    }
#endif
    // Reversing requires two selected sibling rows. This cheap projection
    // grants a callback only; the SDK planner rechecks locks and clipping.
    bool reverse_layers_available(const std::vector<std::string>& nodes)
    {
        if (!main || placeholder || mobile_storage_pending || canvas.interaction_active() || canvas.crop_active() ||
            canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active() ||
            current_artwork().layer_mask_selected() || current_artwork().group_mask_selected()) return false;
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (pending_document_effect || pending_save_replacement || pending_equalize) return false;
#endif
        const auto& document=current_artwork().document();const auto& tree=document.relations.groups;
        std::unordered_set<std::string> scopes;
        for (const auto& id:nodes) {
            const auto* group=tree.find(id);
            if (!group && !findLayer(document,id)) return false;
            const auto scope=group ? std::string(group->parentId) : std::string(tree.groupOf(id));
            if (!scopes.insert(scope).second) return true;
        }
        return false;
    }
    void refresh_layer_menus()
    {
        if (!main || global_menu_items.empty()) return;
#if CONGREGATION_DESKTOP_DOCUMENTS
        reconcile_display_proof();
#endif
#if CONGREGATION_LAYER_SLICE_API
        publish_guide_menu();
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
        publish_sequence_menu();
        publish_scene_3d_menu();
#endif
        const auto selected = current_artwork().selected_layers();
        const auto selected_nodes=current_artwork().selected_layer_nodes();
        std::vector<std::string> selected_groups;
        for (const auto& id:selected_nodes)
            if (current_artwork().document().relations.groups.find(id)) selected_groups.push_back(id);
        const auto logical_group=selected_nodes.size()==1 && selected_groups.size()==1 ? selected_groups.front() : std::string{};
        if (selected_group!=logical_group) {
            selected_group=logical_group;
            main->selected_group.set(selected_group);
            if (secondary) secondary->selected_group.set(selected_group);
        }
        if (main && main->selected_group_ids.get()!=selected_groups) main->selected_group_ids.set(selected_groups);
        if (secondary && secondary->selected_group_ids.get()!=selected_groups) secondary->selected_group_ids.set(selected_groups);
        const auto state = layer_link_menu_state(current_artwork().document(), selected_nodes);
        const auto layout=layer_layout_menu_state(selected_nodes.size(),current_artwork().has_selection(),
                                                  current_artwork().layer_mask_selected());
        const auto grouping = layer_node_group_menu_state(current_artwork().document(), selected_nodes, selected_group,
                                                      current_artwork().layer_mask_selected(),bool(main));
        bool style_idle = !placeholder && !mobile_storage_pending && !canvas.interaction_active() && !canvas.crop_active() &&
                          !canvas.polygon_active() && !canvas.quick_mask_active() && !current_artwork().stroke_active();
#if CONGREGATION_DESKTOP_DOCUMENTS
        style_idle = style_idle && !pending_document_effect && !pending_save_replacement && !pending_equalize;
#endif
        const auto style = layer_style_menu_state(current_artwork().document(), selected, std::string_view(selected_group),
                                                  current_artwork().layer_mask_selected(), copied_layer_style.has_value()
#if CONGREGATION_DESKTOP_DOCUMENTS
                                                  || (!test && bool(host))
#endif
                                                  , style_idle);
        const bool reverse_available=reverse_layers_available(selected_nodes);
        const auto& document=current_artwork().document();
#if CONGREGATION_LAYER_SLICE_API
        const auto slice_state=layer_slice_menu_state(document,selected,
            current_artwork().layer_mask_selected() || !selected_group.empty(),style_idle,
            !placeholder && !mobile_storage_pending && !current_artwork().recovery().empty(),
            layer_slice_work_budget(current_artwork().history_budget()).maximum_slices,main->slices_locked.get());
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
        const bool scan_available=scanned_photo_available();
        const bool proof_available=bool(proof_resources) && style_idle;
        const bool rgb_proof_available=proof_rgb_available();
        const bool monitor_proof_available=bool(monitor_profile);
        const auto color_state=color_mode_menu_state();
        const auto sequence_window=timeline_model->sequence.get();
        const bool gap_sequence_available = style_idle && (sequence_window.active
            ? bool(document.sequenceProject) : document.timeline.frameCount != 0);
        const bool gap_tracks_available = gap_sequence_available && (sequence_window.active
            ? !sequence_window.target_track_ids.empty() : selected_group.empty() &&
              (!selected.empty() || findAudioTrack(document, current_artwork().selected())));
        const auto gap_state = std::pair{gap_sequence_available, gap_tracks_available};
#else
        const auto gap_state = std::pair{false, false};
#endif
        const bool blank_video_available = style_idle && !current_artwork().recovery().empty() &&
            timeline_model->frame() >= 0 && document.timeline.frameCount != 0;
#if CONGREGATION_DESKTOP_DOCUMENTS
        const bool video_import_available=blank_video_available && video_import_supported();
        const bool video_replacement_ready=video_replacement_available();
#else
        const bool video_import_available=false;
        const bool video_replacement_ready=false;
#endif
        const auto video_frame_state=blank_video_available
            ? video_frame_menu_state(document,selected,editing_frame(),true,
                                     !selected_group.empty(),current_artwork().layer_mask_selected())
            : VideoFrameMenuState{};
        const bool video_frames_available=video_frame_state.edit;
        const bool video_frame_remove_available=video_frame_state.remove;
        const bool video_frame_restore_available=video_frame_state.restore;
        const bool video_restore_all_available=video_frame_state.restore_all;
#if CONGREGATION_LAYER_SLICE_API
        const auto* path_target=selected.size()==1 ? findLayer(document,selected.front()) : nullptr;
        const auto path_locks=path_target ? document.relations.locks.effective(document,selected.front()) : LayerLock::None;
        bool group_path_mask_available=false;
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
        const auto* path_group=selected_group.empty() ? nullptr : document.relations.groups.find(selected_group);
        if (path_group && selected_nodes.size()==1) {
            const auto locks=document.relations.locks.effectiveGroup(document,selected_group);
            group_path_mask_available=!path_group->vectorMask &&
                !hasLayerLock(locks,LayerLock::Structure) && !hasLayerLock(locks,LayerLock::Pixels) &&
                !hasLayerLock(locks,LayerLock::Transparency);
        }
#endif
        const bool layer_path_mask_available=selected_group.empty() && path_target &&
            layerRole(*path_target)==LayerRole::Artwork && !layerProperties(*path_target).appearance.vectorMask &&
            !hasLayerLock(path_locks,LayerLock::Structure) && !hasLayerLock(path_locks,LayerLock::Pixels) &&
            !hasLayerLock(path_locks,LayerLock::Transparency);
        const bool path_mask_available=style_idle && !current_artwork().layer_mask_selected() &&
            !current_artwork().group_mask_selected() && document.workPathAssetId && (layer_path_mask_available || group_path_mask_available);
#else
        const bool path_mask_available=false;
#endif
        const bool combine_available=style_idle && selected_groups.empty() &&
            !current_artwork().layer_mask_selected() && !current_artwork().group_mask_selected() &&
            can_combine_shape_layers(document,selected);
#if CONGREGATION_DESKTOP_DOCUMENTS
        const bool merge_available=style_idle && merge_shape_source();
#else
        const bool merge_available=false;
#endif
        if (published_layer_link_state == state && published_layer_layout_state == layout &&
            published_reverse_layers_available == reverse_available &&
            published_layer_group_state == grouping && published_layer_style_state == style &&
            published_combine_shapes_available == combine_available && published_merge_shape_available == merge_available &&
            published_blank_video_available == blank_video_available &&
            published_video_frames_available == video_frames_available &&
            published_video_frame_remove_available == video_frame_remove_available &&
            published_video_frame_restore_available == video_frame_restore_available &&
            published_video_restore_all_available == video_restore_all_available &&
            published_video_import_available == video_import_available &&
            published_video_replacement_available == video_replacement_ready && published_timeline_gap_state == gap_state
            && published_work_path_mask_available == path_mask_available
#if CONGREGATION_DESKTOP_DOCUMENTS
            && published_scanned_photo_available == scan_available
            && published_proof_available == proof_available
            && published_proof_rgb_available == rgb_proof_available
            && published_monitor_profile_available == monitor_proof_available
            && published_color_mode_menu == color_state
#endif
#if CONGREGATION_LAYER_SLICE_API
            && published_layer_slice_state == slice_state
#endif
            ) return;
        const auto weak = weak_from_this();
        (void)set_menu_command_state(global_menu_items,"vector-mask-current-path","Current Path",path_mask_available);
        published_work_path_mask_available=path_mask_available;
        configure_timeline_gap_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, gap_state.first, gap_state.second);
        configure_layer_style_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, style);
        configure_combine_shapes_menu(global_menu_items, [weak](Action action) {
            if (auto owner=weak.lock(); owner && !owner->closed) owner->act(action);
        }, combine_available,merge_available);
        configure_blank_video_menu(global_menu_items, [weak](Action action) {
            if (auto owner=weak.lock(); owner && !owner->closed) owner->act(action);
        }, blank_video_available);
        configure_video_import_menu(global_menu_items, [weak](Action action) {
            if (auto owner=weak.lock(); owner && !owner->closed) owner->act(action);
        }, video_import_available,video_replacement_ready);
        configure_video_frames_menu(global_menu_items, [weak](Action action) {
            if (auto owner=weak.lock(); owner && !owner->closed) owner->act(action);
        }, video_frames_available, video_frame_remove_available,video_frame_restore_available,video_restore_all_available);
#if CONGREGATION_DESKTOP_DOCUMENTS
        configure_scanned_photo_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },scan_available);
        configure_proof_preview_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },{proof_available,main->proof_colors.get(),main->gamut_warning.get(),main->proof_mode.get(),
           proof_resources && proof_resources->policy.legacy_mac_gamma>0,rgb_proof_available,monitor_proof_available});
        configure_color_mode_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },color_state);
        published_color_mode_menu=color_state;
#endif
#if CONGREGATION_LAYER_SLICE_API
        configure_layer_slice_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },slice_state.create,slice_state.clear,slice_state.view,slice_state.locked);
#endif
        (void)set_menu_command_state(global_menu_items, "link-layers",
                                     state.unlink ? "Unlink Layers" : "Link Layers", state.enabled);
        (void)set_menu_command_state(global_menu_items, "select-linked-layers", "Select Linked Layers", state.selectable);
        configure_reverse_layers_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },reverse_available);
        published_reverse_layers_available=reverse_available;
        set_layer_layout_menu_state(global_menu_items, layout);
        (void)set_menu_command_state(global_menu_items, "group-layers", "Group Layers", grouping.group);
        (void)set_menu_command_state(global_menu_items, "ungroup-layers", "Ungroup Layers", grouping.ungroup);
        main->global_menu.replace(global_menu_items);
        if (host) install_menu();
        published_layer_link_state = state;
        published_layer_layout_state = layout;
        published_layer_group_state = grouping;
        published_layer_style_state = style;
        published_combine_shapes_available = combine_available;
        published_merge_shape_available = merge_available;
        published_blank_video_available = blank_video_available;
        published_video_frames_available = video_frames_available;
        published_video_frame_remove_available = video_frame_remove_available;
        published_video_frame_restore_available = video_frame_restore_available;
        published_video_restore_all_available = video_restore_all_available;
        published_video_import_available = video_import_available;
        published_video_replacement_available = video_replacement_ready;
        published_timeline_gap_state = gap_state;
#if CONGREGATION_DESKTOP_DOCUMENTS
        published_scanned_photo_available = scan_available;
        published_proof_available = proof_available;
        published_proof_rgb_available=rgb_proof_available;
        published_monitor_profile_available=monitor_proof_available;
#endif
#if CONGREGATION_LAYER_SLICE_API
        published_layer_slice_state = slice_state;
#endif
    }
    // Keep the native and LVUI menu copies consistent with the selected mask.
    void refresh_feather_menu()
    {
        if (!main || global_menu_items.empty()) return;
        const bool available = current_artwork().has_selection();
#if CONGREGATION_DESKTOP_DOCUMENTS
        const bool brush_available = available && brush_presets.loaded && !placeholder && !pending_document_effect;
        const bool pattern_available = pattern_presets.loaded && !placeholder && !pending_document_effect &&
            (available || current_artwork().document().canvasMode == CanvasMode::Finite);
        const bool shape_available = custom_shape_available();
        const bool rasterize_available = rasterize_shape_available();
        const bool video_available = rasterize_video_available();
        const bool vector_mask_available = rasterize_vector_mask_available();
        const std::array<bool,4> content_available{
            rasterize_content_available(LayerRasterizationMode::fill_content),
            rasterize_content_available(LayerRasterizationMode::smart_object),
            rasterize_content_available(LayerRasterizationMode::selected),
            rasterize_content_available(LayerRasterizationMode::all)};
        const bool type_available=rasterize_content_available(LayerRasterizationMode::type);
#if CONGREGATION_DESKTOP_SEMANTIC
        const bool object_available=object_mask_available();
        const bool defringe=defringe_available();
#endif
        if (published_feather_available == available && published_brush_available == brush_available &&
            published_pattern_available == pattern_available && published_shape_available == shape_available &&
            published_rasterize_shape_available == rasterize_available &&
            published_rasterize_video_available == video_available &&
            published_rasterize_vector_mask_available == vector_mask_available
            && published_rasterize_content_available == content_available
            && published_rasterize_type_available == type_available
#if CONGREGATION_DESKTOP_SEMANTIC
            && published_object_mask_available == object_available && published_defringe_available == defringe
#endif
            ) return;
        (void)set_menu_command_state(global_menu_items, "define-brush-preset", "Define Brush Preset…", brush_available);
        (void)set_menu_command_state(global_menu_items, "define-pattern", "Define Pattern…", pattern_available);
        const auto weak = weak_from_this();
        configure_paste_special_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, !placeholder && !pending_document_effect && !pending_save_replacement, available);
        configure_custom_shape_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, shape_available);
        configure_rasterize_shape_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, rasterize_available);
        published_brush_available = brush_available;
        published_pattern_available = pattern_available;
        published_shape_available = shape_available;
        published_rasterize_shape_available = rasterize_available;
        configure_rasterize_video_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, video_available);
        published_rasterize_video_available = video_available;
        configure_rasterize_vector_mask_menu(global_menu_items, [weak](Action action) {
            if (auto owner = weak.lock(); owner && !owner->closed) owner->act(action);
        }, vector_mask_available);
        published_rasterize_vector_mask_available = vector_mask_available;
        configure_rasterize_content_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },content_available,type_available);
        published_rasterize_content_available=content_available;
        published_rasterize_type_available=type_available;
#if CONGREGATION_DESKTOP_SEMANTIC
        configure_object_mask_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },object_available);
        published_object_mask_available=object_available;
        configure_defringe_menu(global_menu_items,[weak](Action action) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
        },defringe);
        published_defringe_available=defringe;
#endif
#else
        if (published_feather_available == available) return;
#endif
        (void)set_menu_command_state(global_menu_items, "select-modify-feather", "Feather…", available);
        (void)set_menu_command_state(global_menu_items, "select-modify-border", "Border…", available);
        (void)set_menu_command_state(global_menu_items, "select-modify-smooth", "Smooth…", available);
        (void)set_menu_command_state(global_menu_items, "select-modify-expand", "Expand…", available);
        (void)set_menu_command_state(global_menu_items, "select-modify-contract", "Contract…", available);
        main->global_menu.replace(global_menu_items);
        if (host) install_menu();
        published_feather_available = available;
    }
    void bind(ui::EditorBackend& backend, bool auxiliary)
    {
        if (auxiliary)
            secondary = &backend;
        else
            main = &backend;
#if CONGREGATION_DESKTOP_DOCUMENTS
        backend.saved_brushes = saved_brush_model;
        backend.saved_patterns = saved_pattern_model;
        backend.saved_shapes = saved_shape_model;
#if CONGREGATION_DESKTOP_SEMANTIC
        backend.generation = generation_panel;
        if (!auxiliary) {
            const auto weak = weak_from_this();
            generation_panel->refresh_models = [weak] { if (auto owner = weak.lock(); owner && !owner->closed) owner->refresh_generation_models(); };
            generation_panel->select_model = [weak](const std::string& key) { if (auto owner = weak.lock(); owner && !owner->closed) return owner->select_generation_model(key); return false; };
            generation_panel->mode_changed = [weak](bool video) { if (auto owner = weak.lock(); owner && !owner->closed) owner->generation_mode_changed(video); };
            generation_panel->generate = [weak] { if (auto owner = weak.lock(); owner && !owner->closed) owner->start_generation(); };
            generation_panel->cancel = [weak] { if (auto owner = weak.lock(); owner && !owner->closed) owner->cancel_generation(); };
            const iiLocalDiffusion::NativeGenerationRequest image;
            const iiLocalDiffusion::NativeVideoShot video;
            const iiLocalDiffusion::NativeVideoRequest video_request;
            generation_panel->width.set(std::to_string(image.width));
            generation_panel->height.set(std::to_string(image.height));
            generation_panel->steps.set(std::to_string(image.steps));
            generation_panel->seed.set(std::to_string(image.seed));
            generation_panel->guidance.set(std::to_string(video_request.guidanceScale));
            generation_panel->duration.set(std::to_string(double(video.frames) / video.fps));
            generation_panel->fps.set(std::to_string(video.fps));
            const auto defaults = iiLocalDiffusion::ImageParameters::defaults();
            generation_panel->strength.set(std::to_string(std::get<double>(defaults.values.at("imageStrength"))));
            generation_panel->available.set(true);
        }
#endif
        if (!auxiliary) {
            const auto weak = weak_from_this();
            shape_select_subscription = saved_shape_model->select_request->observe([weak](const auto& choice, auto) {
                if (auto owner = weak.lock(); owner && !owner->closed && !choice.id.empty())
                    owner->select_saved_shape(choice.id, choice.generation);
            });
            shape_apply_subscription = saved_shape_model->apply_request->observe([weak](const auto& choice, auto) {
                if (auto owner = weak.lock(); owner && !owner->closed && !choice.id.empty())
                    owner->apply_saved_shape(choice.id, choice.generation);
            });
            pattern_select_subscription = saved_pattern_model->select_request->observe([weak](const auto& choice, auto) {
                if (auto owner = weak.lock(); owner && !owner->closed && !choice.id.empty())
                    owner->select_saved_pattern(choice.id, choice.generation);
            });
            pattern_apply_subscription = saved_pattern_model->apply_request->observe([weak](const auto& choice, auto) {
                if (auto owner = weak.lock(); owner && !owner->closed && !choice.id.empty())
                    owner->apply_saved_pattern(choice.id, choice.generation);
            });
            brush_choice_subscription = saved_brush_model->request->observe([weak](const auto& choice, auto) {
                if (auto owner = weak.lock(); owner && !owner->closed && !choice.id.empty())
                    owner->select_saved_brush(choice.id, choice.generation);
            });
            // Choosing an existing built-in preset releases the sampled tip;
            // the normal brush-change callback then rebuilds the tool state.
            brush_label_subscription = backend.preset.observe([weak](const auto&, auto) {
                if (auto owner = weak.lock(); owner && !owner->closed && !owner->setting_sampled_preset_label &&
                    owner->active_sampled_brush) {
                    owner->active_sampled_brush.reset(); owner->active_sampled_brush_id.clear();
                    owner->publish_saved_brushes();
                }
            });
        }
#endif
        backend.selected_content = selected_content;
        backend.selected_group.set(selected_group);
        {
            std::vector<std::string> groups;
            for (const auto& id:current_artwork().selected_layer_nodes())
                if (current_artwork().document().relations.groups.find(id)) groups.push_back(id);
            backend.selected_group_ids.set(std::move(groups));
        }
        backend.set_presentation_lists(layer_source, member_source);
        const auto new_layer_owner = weak_from_this();
        backend.new_layer_requested = [new_layer_owner](NewLayerType type) {
            if (auto p = new_layer_owner.lock()) p->request_new_layer(type);
        };
        backend.set_color_model(color);
        backend.parameters = tool_settings;
        backend.timeline = timeline_model;
        if (!auxiliary) {
            const auto restored=ui::ToolPreferences(directory).load(backend);
            if (!restored) backend.status.set("Could not restore tool settings: " + restored.error());
        }
        backend.sync_parameter_fields();
        if (!auxiliary)
            canvas_tool_bindings = std::make_unique<CanvasToolBindings>(backend, canvas);
        if (!auxiliary) {
            canvas.rulers = backend.rulers_visible.get();
            canvas.grid = backend.grid_visible.get();
            canvas.snap_settings = backend.snap_settings.get();
            canvas.extras = backend.extras_visible.get();
            canvas.selection_edges = backend.selection_edges_visible.get();
            canvas.layer_edges = backend.layer_edges_visible.get();
            canvas.pixel_grid = backend.pixel_grid_visible.get();
#if CONGREGATION_LAYER_SLICE_API
            canvas.target_path = backend.target_path_visible.get();
            canvas.document_notes_visible = backend.document_notes_visible.get();
            canvas.artboard_names_visible = backend.artboard_names_visible.get();
            canvas.smart_guides_visible = backend.smart_guides_visible.get();
            canvas.count_visible = backend.count_visible.get();
#endif
#if CONGREGATION_LAYER_SLICE_API
            canvas.slices = backend.slices_visible.get();
            canvas.guides_visible=backend.guides_visible.get();
            canvas.canvas_guides_visible=backend.canvas_guides_visible.get();
            canvas.artboard_guides_visible=backend.artboard_guides_visible.get();
            canvas.guides_locked=backend.guides_locked.get();
#endif
            backend.view_flipped.set(canvas.view_flipped());
            backend.pattern_preview.set(canvas.pattern_preview());
            backend.pixel_aspect_correction.set(canvas.pixel_aspect_correction());
            const auto owner = weak_from_this();
#if CONGREGATION_LAYER_SLICE_API
            canvas.guide_edit_requested=[owner](const GuideRequest& request,std::uint64_t revision) {
                auto state=owner.lock();
                return state && !state->closed && state->apply_guide_request(request,revision);
            };
            canvas.guide_selection_changed=[owner] {
                if (auto state=owner.lock();state && !state->closed) state->publish_guide_menu();
            };
#endif
            canvas.pattern_preview_changed=[owner](bool enabled) {
                if (auto state=owner.lock();state && !state->closed && state->main)
                    state->main->pattern_preview.set(enabled);
            };
            pattern_preview_subscription=backend.pattern_preview.observe([owner](const bool& enabled,std::uint64_t) {
                if (auto state=owner.lock();state && !state->closed && state->main) {
                    try {
                        if (state->placeholder || !state->canvas.set_pattern_preview(enabled)) {
                            state->main->pattern_preview.set(state->canvas.pattern_preview());
                            state->status("Pattern Preview requires an idle, finite canvas without artboards");return;
                        }
                    } catch (...) {state->main->pattern_preview.set(state->canvas.pattern_preview());throw;}
                    state->prepare_global_menu();
                    (void)set_menu_checked(state->global_menu_items,"view-pattern-preview",enabled);
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            // The shared window timeline owns the value; menu and LVUI button
            // observe it without acquiring authority over the document.
            timeline_snap_subscription = timeline_model->snap_enabled.observe([owner](const bool& enabled, std::uint64_t) {
                if (auto state=owner.lock(); state && !state->closed && state->main) {
                    state->prepare_global_menu();
                    if (!set_menu_checked(state->global_menu_items,"sequence-snap",enabled)) {
                        state->report_error("Timeline snap menu command is unavailable");
                        return;
                    }
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            ruler_visibility_subscription = backend.rulers_visible.observe([owner](const bool& visible, std::uint64_t) {
                if (auto state = owner.lock(); state && !state->closed) {
                    state->canvas.rulers = visible;
                    state->canvas.render();
                }
            });
            // The view model owns grid visibility; every entry point publishes
            // the same state to the canvas and both desktop menu presentations.
            grid_visibility_subscription = backend.grid_visible.observe([owner](const bool& visible, std::uint64_t) {
                if (auto state = owner.lock(); state && !state->closed) {
                    state->canvas.grid = visible;
                    state->canvas.render();
                    state->prepare_global_menu();
                    if (!set_menu_checked(state->global_menu_items, "view-show-grid", visible)) {
                        state->report_error("Grid menu command is unavailable");
                        return;
                    }
                    if (state->main)
                        set_snap_menu_state(state->global_menu_items, state->main->snap_settings.get(),
                                            visible && state->main->extras_visible.get());
                    if (state->main) state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            // The view model owns this window's settings; publication updates
            // the canvas and both menu surfaces without editing a document.
            snap_settings_subscription = backend.snap_settings.observe([owner](const CanvasSnapSettings& settings, std::uint64_t) {
                if (auto state = owner.lock(); state && !state->closed && state->main) {
                    if (state->canvas.interaction_active() || state->canvas.crop_active() ||
                        state->canvas.polygon_active() || state->current_artwork().stroke_active()) {
                        state->main->snap_settings.set(state->canvas.snap_settings);
                        state->status("Finish the current canvas interaction before changing snapping");
                        return;
                    }
                    state->canvas.snap_settings = settings;
                    state->prepare_global_menu();
                    set_snap_menu_state(state->global_menu_items, settings,
                                        state->main->grid_visible.get() && state->main->extras_visible.get());
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            // A window's view model is the single source of truth for canvas
            // reflection and both menu presentations. A rejected in-flight
            // gesture restores the property through Observable's queued update.
            view_flip_subscription = backend.view_flipped.observe([owner](const bool& flipped, std::uint64_t) {
                if (auto state = owner.lock(); state && !state->closed && state->main) {
                    try {
                        if (!state->canvas.set_view_flipped(flipped)) {
                            state->main->view_flipped.set(state->canvas.view_flipped());
                            state->status("Finish the current canvas interaction before flipping the view");
                            return;
                        }
                    } catch (...) {
                        state->main->view_flipped.set(state->canvas.view_flipped());
                        throw;
                    }
                    state->prepare_global_menu();
                    if (!set_menu_checked(state->global_menu_items, "view-flip-horizontal", flipped)) {
                        state->report_error("View flip menu command is unavailable");
                        return;
                    }
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            // This belongs to the window rather than its document. Restore the
            // model if an active gesture or rendering failure rejects a toggle.
            pixel_aspect_correction_subscription = backend.pixel_aspect_correction.observe([owner](const bool& enabled, std::uint64_t) {
                if (auto state = owner.lock(); state && !state->closed && state->main) {
                    try {
                        if (!state->canvas.set_pixel_aspect_correction(enabled)) {
                            state->main->pixel_aspect_correction.set(state->canvas.pixel_aspect_correction());
                            state->status("Finish the current canvas interaction before changing pixel aspect correction");
                            return;
                        }
                    } catch (...) {
                        state->main->pixel_aspect_correction.set(state->canvas.pixel_aspect_correction());
                        throw;
                    }
                    state->prepare_global_menu();
                    if (!set_menu_checked(state->global_menu_items, "view-pixel-aspect-correction", enabled)) {
                        state->report_error("Pixel aspect correction menu command is unavailable");
                        return;
                    }
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            // Extras hides available non-printing overlays without changing
            // their settings or the current document and selection.
            extras_visibility_subscription = backend.extras_visible.observe([owner](const bool& visible, std::uint64_t) {
                if (auto state = owner.lock(); state && !state->closed) {
                    state->canvas.extras = visible;
                    state->canvas.render();
                    state->prepare_global_menu();
                    if (!set_menu_checked(state->global_menu_items, "view-extras", visible)) {
                        state->report_error("Extras menu command is unavailable");
                        return;
                    }
                    if (state->main)
                        set_snap_menu_state(state->global_menu_items, state->main->snap_settings.get(),
                                            visible && state->main->grid_visible.get());
                    if (state->main) state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            // One window-owned preference drives canvas visibility and both
            // menu presentations. It never mutates the selection or document.
            selection_edges_visibility_subscription = backend.selection_edges_visible.observe([owner](const bool& visible, std::uint64_t) {
                if (auto state = owner.lock(); state && !state->closed) {
                    state->canvas.selection_edges = visible;
                    state->canvas.render();
                    state->prepare_global_menu();
                    if (!set_menu_checked(state->global_menu_items, "view-show-selection-edges", visible)) {
                        state->report_error("Selection Edges menu command is unavailable");
                        return;
                    }
                    if (state->main) state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            layer_edges_visibility_subscription=backend.layer_edges_visible.observe([owner](const bool& visible,std::uint64_t) {
                if (auto state=owner.lock();state && !state->closed && state->main) {
                    state->canvas.layer_edges=visible;state->canvas.render();state->prepare_global_menu();
                    (void)set_menu_checked(state->global_menu_items,"view-show-layer-edges",visible);
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            pixel_grid_visibility_subscription=backend.pixel_grid_visible.observe([owner](const bool& visible,std::uint64_t) {
                if (auto state=owner.lock();state && !state->closed && state->main) {
                    state->canvas.pixel_grid=visible;state->canvas.render();state->prepare_global_menu();
                    (void)set_menu_checked(state->global_menu_items,"view-show-pixel-grid",visible);
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
#if CONGREGATION_LAYER_SLICE_API
            document_notes_visibility_subscription=backend.document_notes_visible.observe([owner](const bool& visible,std::uint64_t) {
                if (auto state=owner.lock();state && !state->closed && state->main) {
                    state->canvas.document_notes_visible=visible;state->canvas.render();state->prepare_global_menu();
                    (void)set_menu_checked(state->global_menu_items,"view-show-notes",visible);
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            artboard_names_visibility_subscription=backend.artboard_names_visible.observe([owner](const bool& visible,std::uint64_t) {
                if (auto state=owner.lock();state && !state->closed && state->main) {
                    state->canvas.artboard_names_visible=visible;state->canvas.render();state->prepare_global_menu();
                    (void)set_menu_checked(state->global_menu_items,"view-show-artboard-names",visible);
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            smart_guides_visibility_subscription=backend.smart_guides_visible.observe([owner](const bool& visible,std::uint64_t) {
                if (auto state=owner.lock();state && !state->closed && state->main) {
                    state->canvas.smart_guides_visible=visible;state->canvas.render();state->prepare_global_menu();
                    (void)set_menu_checked(state->global_menu_items,"view-show-smart-guides",visible);
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            count_visibility_subscription=backend.count_visible.observe([owner](const bool& visible,std::uint64_t) {
                if (auto state=owner.lock();state && !state->closed && state->main) {
                    state->canvas.count_visible=visible;state->canvas.render();state->prepare_global_menu();
                    (void)set_menu_checked(state->global_menu_items,"view-show-count",visible);
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            target_path_visibility_subscription=backend.target_path_visible.observe([owner](const bool& visible,std::uint64_t) {
                if (auto state=owner.lock();state && !state->closed && state->main) {
                    state->canvas.target_path=visible;state->canvas.render();state->prepare_global_menu();
                    (void)set_menu_checked(state->global_menu_items,"view-show-target-path",visible);
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            slices_visibility_subscription = backend.slices_visible.observe([owner](const bool& visible,std::uint64_t) {
                if (auto state=owner.lock();state && !state->closed && state->main) {
                    state->canvas.slices=visible;
                    state->canvas.render();
                    state->prepare_global_menu();
                    if (!set_menu_checked(state->global_menu_items,"view-show-slices",visible)) {
                        state->report_error("Slice visibility menu command is unavailable"); return;
                    }
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            slices_lock_subscription=backend.slices_locked.observe([owner](const bool&,std::uint64_t) {
                if (auto state=owner.lock();state && !state->closed) state->refresh_layer_menus();
            });
            guides_visibility_subscription=backend.guides_visible.observe([owner](const bool& visible,std::uint64_t) {
                if (auto state=owner.lock();state && !state->closed && state->main) {
                    state->canvas.guides_visible=visible;
                    state->canvas.render();state->publish_guide_menu();
                }
            });
            canvas_guides_visibility_subscription=backend.canvas_guides_visible.observe([owner](const bool& visible,std::uint64_t) {
                if (auto state=owner.lock();state && !state->closed && state->main) {
                    state->canvas.canvas_guides_visible=visible;state->canvas.render();state->prepare_global_menu();
                    (void)set_menu_checked(state->global_menu_items,"view-show-canvas-guides",visible);
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            artboard_guides_visibility_subscription=backend.artboard_guides_visible.observe([owner](const bool& visible,std::uint64_t) {
                if (auto state=owner.lock();state && !state->closed && state->main) {
                    state->canvas.artboard_guides_visible=visible;state->canvas.render();state->prepare_global_menu();
                    (void)set_menu_checked(state->global_menu_items,"view-show-artboard-guides",visible);
                    state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
            guides_lock_subscription=backend.guides_locked.observe([owner](const bool& locked,std::uint64_t) {
                if (auto state=owner.lock();state && !state->closed && state->main) {
                    state->canvas.guides_locked=locked;
                    state->publish_guide_menu();
                }
            });
#endif
            // The same session-only state drives both the timeline projection
            // and the native/LVUI menu checkmark on the owner thread.
            layer_isolation_subscription = backend.isolated_layer_filter.observe([owner](const bool& enabled, std::uint64_t) {
                if (auto state = owner.lock(); state && !state->closed) {
                    state->prepare_global_menu();
                    if (!set_menu_checked(state->global_menu_items, "isolate-layers", enabled)) {
                        state->report_error("Layer isolation menu command is unavailable");
                        return;
                    }
                    if (state->main) state->main->global_menu.replace(state->global_menu_items);
                    if (state->host) state->install_menu();
                }
            });
        }
        if (!auxiliary)
        {
            std::error_code ec;
            if (std::filesystem::is_regular_file(directory / "asset-library.path", ec))
                backend.asset_root.set(
                    iiFileProvider::native::File::read(directory / "asset-library.path", 8192));
        }
        backend.licensed.set(test || license.licensed);
        backend.society_local_record.set(path_text(std::filesystem::absolute(directory/".society-container-selection-v1.json")));
#if CONGREGATION_DESKTOP_DOCUMENTS
        backend.society_storage_revision.set(test || society_recovery==SocietyRecoveryPhase::connected ? 1 : 0);
#endif
        backend.needs_license.set(!test && !license.workspace_visible());
        backend.start_recent.set(preferences.start_recent);
        backend.start_new.set(!preferences.start_recent);
        backend.can_invite.set(preferences.invitations_allowed);
        backend.discover.set(preferences.discover_nearby);
        backend.display_name.set(preferences.profile_name);
        backend.profile_avatar.set(avatar);
        if (!auxiliary) {
            const auto platform=ii::gui::host_capabilities().backend;
            const auto chrome=ii::gui::window_chrome_presentation(platform);
            backend.custom_titlebar_visible.set(chrome.titlebar);
            backend.native_titlebar_controls.set(chrome.native_controls);
            backend.client_titlebar_controls.set(chrome.client_controls);
            backend.global_menu_visible.set(ui::windowed_global_application_menu(platform));
            prepare_global_menu();
            (void)set_menu_checked(global_menu_items, "view-show-grid", backend.grid_visible.get());
            (void)set_menu_checked(global_menu_items, "sequence-snap", timeline_model->snap_enabled.get());
            set_snap_menu_state(global_menu_items, backend.snap_settings.get(),
                                backend.grid_visible.get() && backend.extras_visible.get());
            (void)set_menu_checked(global_menu_items, "view-extras", backend.extras_visible.get());
            (void)set_menu_checked(global_menu_items, "view-show-selection-edges", backend.selection_edges_visible.get());
            (void)set_menu_checked(global_menu_items, "view-show-layer-edges", backend.layer_edges_visible.get());
            (void)set_menu_checked(global_menu_items, "view-show-pixel-grid", backend.pixel_grid_visible.get());
#if CONGREGATION_LAYER_SLICE_API
            (void)set_menu_checked(global_menu_items, "view-show-target-path", backend.target_path_visible.get());
            (void)set_menu_checked(global_menu_items, "view-show-notes", backend.document_notes_visible.get());
            (void)set_menu_checked(global_menu_items, "view-show-artboard-names", backend.artboard_names_visible.get());
            (void)set_menu_checked(global_menu_items, "view-show-smart-guides", backend.smart_guides_visible.get());
            (void)set_menu_checked(global_menu_items, "view-show-count", backend.count_visible.get());
            (void)set_menu_checked(global_menu_items, "view-show-canvas-guides", backend.canvas_guides_visible.get());
            (void)set_menu_checked(global_menu_items, "view-show-artboard-guides", backend.artboard_guides_visible.get());
#endif
#if CONGREGATION_LAYER_SLICE_API
            (void)set_menu_checked(global_menu_items, "view-show-slices", backend.slices_visible.get());
#endif
            (void)set_menu_checked(global_menu_items, "view-flip-horizontal", backend.view_flipped.get());
            (void)set_menu_checked(global_menu_items, "view-pattern-preview", backend.pattern_preview.get());
            (void)set_menu_checked(global_menu_items, "view-pixel-aspect-correction", backend.pixel_aspect_correction.get());
#if CONGREGATION_DESKTOP_DOCUMENTS
            project_pixel_ratio_menu();
#else
            set_pixel_aspect_menu_checked(global_menu_items, current_artwork().document().pixelAspectRatio);
#endif
            (void)set_menu_checked(global_menu_items, "isolate-layers", backend.isolated_layer_filter.get());
            const auto nodes=current_artwork().selected_layer_nodes();
            const bool reverse_available=reverse_layers_available(nodes);
            configure_reverse_layers_menu(global_menu_items,[weak=weak_from_this()](Action action) {
                if (auto owner=weak.lock();owner && !owner->closed) owner->act(action);
            },reverse_available);
            published_reverse_layers_available=reverse_available;
            std::vector<std::string> groups;
            for (const auto& id:nodes) if (current_artwork().document().relations.groups.find(id)) groups.push_back(id);
            backend.selected_group_ids.set(groups);
            const auto link_state = layer_link_menu_state(current_artwork().document(), nodes);
            (void)set_menu_command_state(global_menu_items, "link-layers",
                                         link_state.unlink ? "Unlink Layers" : "Link Layers", link_state.enabled);
            (void)set_menu_command_state(global_menu_items, "select-linked-layers", "Select Linked Layers", link_state.selectable);
            published_layer_link_state = link_state;
            const auto layout_state=layer_layout_menu_state(nodes.size(),current_artwork().has_selection(),
                                                            current_artwork().layer_mask_selected());
            set_layer_layout_menu_state(global_menu_items, layout_state);
            published_layer_layout_state = layout_state;
            const bool feather_available = current_artwork().has_selection();
            (void)set_menu_command_state(global_menu_items, "select-modify-feather", "Feather…", feather_available);
            (void)set_menu_command_state(global_menu_items, "select-modify-border", "Border…", feather_available);
            (void)set_menu_command_state(global_menu_items, "select-modify-smooth", "Smooth…", feather_available);
            (void)set_menu_command_state(global_menu_items, "select-modify-expand", "Expand…", feather_available);
            (void)set_menu_command_state(global_menu_items, "select-modify-contract", "Contract…", feather_available);
            published_feather_available = feather_available;
            const auto group_state = layer_node_group_menu_state(current_artwork().document(), nodes,
                                                             selected_group, current_artwork().layer_mask_selected(),bool(main));
            (void)set_menu_command_state(global_menu_items, "group-layers", "Group Layers", group_state.group);
            (void)set_menu_command_state(global_menu_items, "ungroup-layers", "Ungroup Layers", group_state.ungroup);
            published_layer_group_state = group_state;
            const auto menu_owner=weak_from_this();
#if CONGREGATION_DESKTOP_DOCUMENTS
            const bool scan_available=scanned_photo_available();
            configure_scanned_photo_menu(global_menu_items,[menu_owner](Action action) {
                if (auto state=menu_owner.lock();state && !state->closed) state->act(action);
            },scan_available);
            published_scanned_photo_available=scan_available;
            const bool proof_available=bool(proof_resources) && !placeholder && !mobile_storage_pending &&
                !canvas.interaction_active() && !canvas.crop_active() && !canvas.polygon_active() &&
                !canvas.quick_mask_active() && !current_artwork().stroke_active() &&
                !pending_document_effect && !pending_save_replacement && !pending_equalize;
            configure_proof_preview_menu(global_menu_items,[menu_owner](Action action) {
                if (auto state=menu_owner.lock();state && !state->closed) state->act(action);
            },{proof_available,backend.proof_colors.get(),backend.gamut_warning.get(),backend.proof_mode.get(),
               proof_resources && proof_resources->policy.legacy_mac_gamma>0,proof_rgb_available(),bool(monitor_profile)});
            published_proof_available=proof_available;
            published_proof_rgb_available=proof_rgb_available();
            published_monitor_profile_available=bool(monitor_profile);
            const auto color_state=color_mode_menu_state();
            configure_color_mode_menu(global_menu_items,[menu_owner](Action action) {
                if (auto state=menu_owner.lock();state && !state->closed) state->act(action);
            },color_state);
            published_color_mode_menu=color_state;
#endif
#if CONGREGATION_LAYER_SLICE_API
            const bool slice_idle=!placeholder && !mobile_storage_pending && !canvas.interaction_active() &&
                !canvas.crop_active() && !canvas.polygon_active() && !canvas.quick_mask_active() &&
                !current_artwork().stroke_active()
#if CONGREGATION_DESKTOP_DOCUMENTS
                && !pending_document_effect && !pending_save_replacement && !pending_equalize
#endif
                ;
            const auto slices=layer_slice_menu_state(current_artwork().document(),current_artwork().selected_layers(),
                current_artwork().layer_mask_selected() || !selected_group.empty(),slice_idle,
                !placeholder && !mobile_storage_pending && !current_artwork().recovery().empty(),
                layer_slice_work_budget(current_artwork().history_budget()).maximum_slices,backend.slices_locked.get());
            configure_layer_slice_menu(global_menu_items,[menu_owner](Action action) {
                if (auto state=menu_owner.lock();state && !state->closed) state->act(action);
            },slices.create,slices.clear,slices.view,slices.locked);
            published_layer_slice_state=slices;
#endif
            backend.global_menu.replace(global_menu_items);
#if CONGREGATION_LAYER_SLICE_API
            published_guide_menu.reset();publish_guide_menu();
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
            published_sequence_menu.reset();publish_sequence_menu();
#endif
            backend.global_menu_open=[menu_owner](const std::string& id) {
                if (auto p=menu_owner.lock()) p->open_global_menu(id);
            };
            backend.global_menu.on_open=backend.global_menu_open;
        }
        backend.account_email.set(license.signed_in ? license.email : "Not connected");
#if defined(__APPLE__) && TARGET_OS_IOS
        backend.account_title.set("Connect your iisacc account");
        backend.account_description.set("Sign in to verify your Congregation license.");
        backend.account_button.set("Sign in with iisacc");
        backend.account_guide.set("Your iisacc account verifies your Congregation license.");
        backend.account_status.set(account_message(license));
#endif
        if (auxiliary && main)
        {
            backend.spacing_pixels.set(main->spacing_pixels.get());
            backend.flow.set(main->flow.get());
            backend.hardness.set(main->hardness.get());
            backend.spacing.set(main->spacing.get());
            backend.stabilizer.set(main->stabilizer.get());
            backend.pressure_enabled.set(main->pressure_enabled.get());
            backend.pressure_min.set(main->pressure_min.get());
            backend.pressure_mid.set(main->pressure_mid.get());
            backend.pressure_max.set(main->pressure_max.get());
        }
        const auto weak = weak_from_this();
        if (!auxiliary) {
            backend.agent_present=[weak] {
                if (auto p=weak.lock();p && !p->closed && p->view) p->popup("agent-popup","titlebar-agent");
            };
            backend.agent_dismiss=[weak] {
                if (auto p=weak.lock();p && p->view)
                    if (auto popup=p->view->widgets().find("agent-popup")) (void)popup->close_popup();
            };
            backend.agent_submit=[weak](std::string prompt) {
                auto p=weak.lock();
                if (!p || p->closed || !p->main || !p->host) return;
                const auto executor=p->host->executor();
                const auto generation=++p->agent_generation;
                try {
                    p->agent_worker=std::jthread([weak,executor,generation,prompt=std::move(prompt)](std::stop_token stop) {
                        auto deliver=[weak,executor,generation,prompt,stop](WorkspaceAgentUpdate update) {
                            while (!stop.stop_requested() && !weak.expired()) {
                                auto submitted=executor.post([weak,generation,prompt,update] {
                                    if (auto owner=weak.lock();owner && !owner->closed && owner->main && owner->agent_generation==generation)
                                        owner->main->receive_agent_update(update,prompt);
                                });
                                if (submitted || (submitted.error!=ii::runtime::SubmitError::full &&
                                                  submitted.error!=ii::runtime::SubmitError::overloaded)) return;
                                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                            }
                        };
                        try { WorkspaceAgentClient(society_agent_command).run(prompt,deliver,stop); }
                        catch (...) { deliver({WorkspaceAgentUpdate::Phase::failed,"The Society agent request failed.",{}}); }
                    });
                } catch (...) {
                    p->main->receive_agent_update({WorkspaceAgentUpdate::Phase::failed,"Could not start the agent request.",{}},prompt);
                }
            };
        }
        if (!auxiliary) backend.titlebar_drag = [weak]() -> ii::core::Result<void> {
            auto owner=weak.lock();
            if(!owner || !owner->host) return ii::core::fail(ii::core::ErrorCode::closed,"Window is closed");
            return owner->host->begin_window_drag();
        };
        backend.tool_selected = [weak](std::string name)
        {
            if (auto p = weak.lock())
                p->select_native_tool(std::move(name));
        };
        backend.asset_inserted = [weak](std::filesystem::path path)
        {
            if (auto p = weak.lock())
            {
                p->result(p->current_artwork().import_image(path));
            }
        };
        backend.builtin_asset_inserted = [weak](std::string key)
        {
            if (auto p = weak.lock())
                p->insert_builtin_asset(key);
        };
        backend.layer_opacity_changed = [weak](std::string key, double value)
        {
            if (auto p = weak.lock())
                p->result(p->current_artwork().opacity(std::move(key), value));
        };
        backend.layer_mode_changed = [weak](std::string key)
        {
            if (auto p = weak.lock())
                p->result(p->current_artwork().cycle_blend(std::move(key)));
        };
        backend.frame_rate_changed = [weak](int rate)
        {
            if (auto p = weak.lock())
                p->result(p->current_artwork().timing(
                    rate, int(std::round(p->timeline_model->state.get().duration * rate))));
        };
        backend.command = [weak](std::string name)
        {
            if (auto p = weak.lock())
                p->workspace_command(std::move(name));
        };
        backend.perform = [weak](Action action)
        {
            if (auto p = weak.lock())
                p->act(action);
        };
        backend.selected = [weak](std::string key)
        {
            if (auto p = weak.lock())
            {
                const bool was_mask = p->current_artwork().layer_mask_selected();
                auto anchor = key;
                const bool selected = p->current_artwork().select(std::move(key));
                p->result(selected, was_mask ? "Layer content selected" : "");
                if (selected) { p->layer_selection_anchor = std::move(anchor); p->set_selected_group({}); }
            }
        };
#if CONGREGATION_DESKTOP_DOCUMENTS
        backend.sequence_clip_selection_requested=[weak](std::string track,std::string clip,bool additive) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->select_sequence_clip(track,clip,additive);
        };
        backend.sequence_track_target_requested=[weak](std::string track,bool additive) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->target_sequence_track(track,additive);
        };
        backend.sequence_move_begin=[weak] {
            if (auto owner=weak.lock();owner && !owner->closed) return owner->begin_sequence_move();
            return false;
        };
        backend.sequence_move_preview=[weak](double delta,double scale,double tolerance) -> std::optional<SequenceMovePreview> {
            if (auto owner=weak.lock();owner && !owner->closed) return owner->preview_sequence_move(delta,scale,tolerance);
            return {};
        };
        backend.sequence_move_commit=[weak](double delta,double scale,double tolerance) {
            if (auto owner=weak.lock();owner && !owner->closed) owner->commit_sequence_move(delta,scale,tolerance);
        };
        backend.sequence_track_move_preview=[weak](double delta,double scale,double tolerance,std::string source,std::string target)
            -> std::optional<SequenceMovePreview> {
            if (auto owner=weak.lock();owner && !owner->closed)
                return owner->preview_sequence_move(delta,scale,tolerance,source,target);
            return {};
        };
        backend.sequence_track_move_commit=[weak](double delta,double scale,double tolerance,std::string source,std::string target) {
            if (auto owner=weak.lock();owner && !owner->closed)
                owner->commit_sequence_move(delta,scale,tolerance,source,target);
        };
        backend.sequence_move_cancel=[weak] {
            if (auto owner=weak.lock();owner && !owner->closed) owner->sequence_move_gesture.reset();
        };
#endif
        const auto select_layer_node = [weak](std::string key, bool shift, bool toggle, std::vector<std::string> visible)
        {
            if (auto p = weak.lock()) {
                if (p->canvas.quick_mask_active() || p->canvas.interaction_active() || p->canvas.crop_active() ||
                    p->canvas.polygon_active() || p->current_artwork().stroke_active()) {
                    p->status("Finish the current canvas interaction before selecting layers"); return;
                }
                auto selected_ids = p->current_artwork().selected_layer_nodes();
                auto active = p->current_artwork().active_layer_node();
                if (std::ranges::find(selected_ids, active) == selected_ids.end()) active.clear();
                auto anchor = active.empty() ? std::string{} : p->layer_selection_anchor;
                auto plan = plan_layer_selection({std::move(visible), std::move(selected_ids),
                    std::move(active), std::move(anchor), std::move(key), shift, toggle});
                if (!plan) { p->report_error("The layer selection changed; try again"); return; }
                anchor = plan->anchor;
                const bool selected = p->current_artwork().select_layer_nodes(std::move(plan->ids), std::move(plan->active));
                p->result(selected);
                if (selected) {
                    p->layer_selection_anchor = std::move(anchor);
                    const auto nodes=p->current_artwork().selected_layer_nodes();
                    const auto group=nodes.size()==1 && p->current_artwork().document().relations.groups.find(nodes.front())
                        ? nodes.front() : std::string{};
                    p->set_selected_group(group);
                    p->refresh_layer_menus();
                }
            }
        };
        backend.layer_selection_requested=select_layer_node;
        backend.group_node_selection_requested=select_layer_node;
        backend.group_selection_requested=[select_layer_node](std::string id) {
            auto visible=std::vector<std::string>{id};
            select_layer_node(std::move(id),false,false,std::move(visible));
        };
        backend.group_visibility_requested = [weak](std::string id, bool visible)
        {
            if (auto p = weak.lock()) {
                if (!p->test && !p->license.local_edits_allowed()) {
                    p->status("Sign in to verify your Congregation license"); return;
                }
                if (p->canvas.quick_mask_active() || p->canvas.interaction_active() || p->canvas.crop_active() ||
                    p->canvas.polygon_active() || p->current_artwork().stroke_active()) {
                    p->status("Finish the current canvas interaction before changing group visibility"); return;
                }
                p->result(p->current_artwork().set_group_visible(std::move(id), visible));
            }
        };
        backend.mask_selected = [weak](std::string key)
        {
            if (auto p = weak.lock()) {
                if (p->canvas.quick_mask_active()) { p->status("Apply or cancel quick mask before selecting a layer mask"); return; }
                const bool is_group=p->current_artwork().document().relations.groups.find(key)!=nullptr;
                const auto group=is_group ? key : std::string{};
                const bool selected = p->current_artwork().select_layer_mask(std::move(key));
                p->result(selected, "Layer mask selected for painting");
                if (selected) p->set_selected_group(group);
            }
        };
        backend.renamed = [weak](std::string key, std::string name)
        {
            if (auto p = weak.lock())
                p->result(execute_edit_command(p->current_artwork(), {.operation=EditOperation::rename_layer, .layer_id=std::move(key), .name=std::move(name)}).ok);
        };
        backend.moved = [weak](std::string key, std::string parent, std::string before)
        {
            if (auto p = weak.lock())
            {
                if (!parent.empty())
                {
                    p->result(p->current_artwork().move_layer_into_group(std::move(key),std::move(parent)));
                    return;
                }
                p->result(p->current_artwork().move(std::move(key), std::move(before)));
            }
        };
        backend.checked = [weak](std::string key, bool value)
        {
            if (auto p = weak.lock())
                p->result(p->current_artwork().visible(std::move(key), value));
        };
        backend.member_selected = [weak](std::string key)
        {
            if (auto p = weak.lock())
            {
                p->selected_member = key;
                if (key.starts_with("nearby-"))
                    for (const auto& item : p->discovery.canvases())
                    {
                        auto peer = object(item);
                        if (key == "nearby-" + text(field(peer, "sessionId")) && p->secondary)
                            p->secondary->session_address.set(
                                text(field(peer, "sessionId")) + "@" +
                                text(field(peer, "address")) + ":" +
                                std::to_string(int(number(field(peer, "port")))));
                    }
            }
        };
        backend.pressure_input=[weak](const ii::gui::WidgetInput& e)->ii::core::Result<bool>{
            auto p=weak.lock();if(!p||!p->main)return false;
            auto widget=take(p->view->widgets().find("pressure-curve"));
            using K=ii::gui::WidgetInputKind;
            const auto bounds=take(widget.snapshot()).bounds;
            const auto x=e.x-bounds.x,y=e.y-bounds.y;
            if(e.kind==K::pointer_down){p->pressure_handle=editor::pressure_point(x,bounds.width);good(widget.focus());}
            if(e.kind==K::focus_lost||e.kind==K::pointer_leave){p->pressure_handle=-1;return false;}
            if((e.kind==K::pointer_down||e.kind==K::pointer_move||e.kind==K::pointer_up)&&p->pressure_handle>=0){
                const auto value=editor::pressure_value(y,bounds.height);
                if(p->pressure_handle==0)p->main->set_pressure_min(value);
                else if(p->pressure_handle==1)p->main->set_pressure_mid(value);
                else p->main->set_pressure_max(value);
                if(e.kind==K::pointer_up)p->pressure_handle=-1;
                return true;
            }
            return false;
        };
        backend.input = [weak](const ii::gui::WidgetInput& event) -> ii::core::Result<bool>
        {
            if (auto p = weak.lock())
            {
                if (!p->test && !p->license.local_edits_allowed()) {
                    using K = ii::gui::WidgetInputKind;
                    const bool completing = p->license_rejection_deferred && p->canvas.interaction_active() &&
                        (event.kind==K::pointer_move || event.kind==K::pointer_up ||
                         event.kind==K::pointer_cancel || event.kind==K::focus_lost);
                    if (!completing) return false;
                }
                if (p->placeholder) {
                    p->status(p->storage_error);
                    return false;
                }
                auto local = p->canvas.localize_input(event);
                if (event.kind == ii::gui::WidgetInputKind::drop && event.content &&
                    !event.content->url.empty() && event.content->image.empty() &&
                    event.content->files.empty())
                {
                    p->fetch_image(event.content->url, p->canvas.document_point(local.x, local.y));
                    return true;
                }
                const auto previous_scale = p->canvas.viewport().scale;
                auto result = p->canvas.input(local);
                p->synchronize_airbrush_timer();
                if (p->license_rejection_deferred && !p->canvas.interaction_active())
                    p->synchronize_license();
#if CONGREGATION_DESKTOP_DOCUMENTS
                if (p->society_onboarding && !p->canvas.interaction_active()) p->publish_society_recovery();
#endif
                if (p->main && p->canvas.viewport().scale != previous_scale)
                    p->main->zoom.set(
                        ii::core::format_decimal(std::round(p->canvas.viewport().scale * 100)) +
                        "%");
                return result;
            }
            return false;
        };
        backend.resized = [weak](ii::gui::Rect bounds)
        {
            if (auto p = weak.lock())
            {
                const auto previous_scale = p->canvas.viewport().scale;
                p->canvas.resize(bounds);
                if (p->main && p->canvas.viewport().scale != previous_scale)
                    p->main->zoom.set(
                        ii::core::format_decimal(std::round(p->canvas.viewport().scale * 100)) + "%");
            }
        };
        backend.name_changed = [weak, &backend]
        {
            if (auto p = weak.lock())
            {
                p->preferences.set_profile_name(backend.display_name.get());
                p->session.set_profile(p->preferences.profile_name);
                if (p->main)
                    p->main->display_name.set(p->preferences.profile_name);
            }
        };
        backend.brush_changed = [weak, &backend]
        {
            if (auto p = weak.lock())
                p->apply_brush(backend);
        };
        backend.preference_changed = [weak, &backend]
        {
            if (auto p = weak.lock())
            {
                p->preferences.set_start_recent(backend.start_recent.get());
                p->preferences.set_invitations_allowed(backend.can_invite.get());
                p->session.set_invitations(backend.can_invite.get());
                p->preferences.set_discover_nearby(backend.discover.get());
                if (!p->test)
                {
                    if (backend.discover.get())
                        p->discovery.start();
                    else
                        p->discovery.stop();
                }
            }
        };
    }
    std::expected<void, std::string> save_tool_preferences()
    {
        if (!main) return std::unexpected("The tool panel is unavailable");
        return ui::ToolPreferences(directory).save(*main);
    }
    void choose_asset_library()
    {
        const auto weak = weak_from_this();
        good(host->choose_file({.mode = ii::gui::FileDialogMode::directory,
                                .title = "Choose Society Asset Library folder"},
                               [weak](auto selected)
                               {
                                   if (auto p = weak.lock())
                                   {
                                       if (!selected)
                                       {
                                           p->report_error(selected.error().message);
                                           return;
                                       }
                                       if (selected->canceled || selected->paths.empty())
                                           return;
                                       const auto path = selected->paths.front();
                                       p->main->asset_root.set(path);
                                       iiFileProvider::native::File::write(
                                           p->directory / "asset-library.path", path);
                                       p->status("Society Asset Library folder connected");
                                   }
                               }));
    }
    void select_native_tool(std::string name)
    {
        if (name == "quick-mask") {
            if (!test && !license.local_edits_allowed()) { status("Sign in to verify your Congregation license"); return; }
            if (canvas.quick_mask_active()) {
                if (canvas.commit_quick_mask()) status("Quick mask applied");
            } else {
                if (canvas.tool != "brush" && canvas.tool != "eraser") {
                    canvas.cancel_interaction(); canvas.tool="brush"; main->selected_tool.set("brush"); apply_brush(*main);
                }
                if (canvas.begin_quick_mask()) status("Quick mask: paint to exclude; erase to restore");
            }
            return;
        }
        if (canvas.quick_mask_active() && name != "brush" && name != "pencil" && name != "dry-brush" &&
            name != "mixer-brush" && name != "bristle-brush" && name != "smudge" &&
            name != "eraser" && name != "hand" && name != "imagezoomIn" && name != "rulers") {
            status("Apply or cancel quick mask before selecting another tool"); return;
        }
        const std::map<std::string, Action, std::less<>> actions{
            {"brush", Action::brush},
            {"pencil", Action::brush},
            {"dry-brush", Action::brush},
            {"mixer-brush", Action::brush},
            {"bristle-brush", Action::brush},
            {"smudge", Action::brush},
            {"eraser", Action::eraser},
            {"paint-bucket", Action::fill},
            {"rectangle", Action::rectangle},
            {"ellipse", Action::ellipse},
            {"area-text", Action::text},
            {"move", Action::select},
            {"direct-select", Action::select},
            {"hand", Action::pan},
            {"imagezoomIn", Action::zoom_tool},
            {"color-picker", Action::eyedropper}};
        if (name == "clone-stamp" || name == "rect-marquee" || name == "ellipse-marquee" || name == "lasso" || name == "polygon-lasso" || name == "magnetic-lasso" || name == "crop" || name == "perspective-crop" || name == "magic-wand" || name == "gradient" || name == "polygon") {
            if (!test && !license.local_edits_allowed()) {
                status("Sign in to verify your Congregation license");
                return;
            }
            canvas.cancel_interaction(); canvas.tool = name; main->selected_tool.set(name); if(name=="clone-stamp")apply_brush(*main); return;
        }
        if (name == "rulers")
        {
            main->rulers_visible.set(!main->rulers_visible.get());
            return;
        }
        if (auto item = actions.find(name); item != actions.end())
        {
            if (!test && !license.local_edits_allowed()) {
                status("Sign in to verify your Congregation license");
                return;
            }
            act(item->second);
            main->selected_tool.set(std::move(name));
            apply_brush(*main);
        }
        else
            status("The " + name + " tool is not available in this document editor yet");
    }
    void insert_builtin_asset(const std::string& key)
    {
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (key == "oil" || key == "graphite") {
            active_sampled_brush.reset(); active_sampled_brush_id.clear(); publish_saved_brushes();
        }
#endif
        using P = ToolParameter;
        if (key == "oil")
        {
            main->parameters->reset();
            main->preset.set("Textured oil · Normal");
            main->sync_parameter_fields();
            apply_brush(*main);
            return;
        }
        if (key == "graphite")
        {
            main->parameters->reset();
            main->set_parameter(P::size, 24);
            main->set_parameter(P::hardness, 100);
            main->set_parameter(P::wetness, 0);
            main->preset.set("Graphite pencil · Normal");
            return;
        }
        if (key == "palette")
        {
            good(color->set_color({.94, .36, .22, 1}));
            status("Warm dusk palette selected");
            return;
        }
        if (key == "guide")
        {
            main->grid_visible.set(true);
            status("Perspective guide selected");
            return;
        }
        if (key == "linen" || key == "paper")
        {
            auto pixels = makeRasterLayer(2048, 2048, 0);
            std::uint32_t seed = 1;
            for (int y = 0; y < 2048; ++y)
                for (int x = 0; x < 2048; ++x)
                {
                    seed = seed * 1664525u + 1013904223u;
                    const auto noise = (seed >> 24) % 18;
                    const unsigned shade = key == "linen"
                                               ? 210 + ((x % 4 == 0 || y % 4 == 0) ? 10 : 0) + noise
                                               : 226 + noise;
                    pixels.pixels[std::size_t(y) * 2048 + x] =
                        0xff000000u | (shade << 16) | (shade << 8) | shade;
                }
            const auto origin = current_artwork().active_canvas_origin();
            result(current_artwork().import_pixels(std::move(pixels),
                                         key == "linen" ? "Linen grain" : "Paper fibers", origin.x, origin.y));
        }
    }
    void workspace_command(std::string name)
    {
        if (name == "rulers")
        {
            main->rulers_visible.set(!main->rulers_visible.get());
            return;
        }
        if (name == "grid")
        {
            if (!main->grid_visible.get()) main->extras_visible.set(true);
            main->grid_visible.set(!main->grid_visible.get());
            return;
        }
        if (name == "snap")
        {
            act(Action::toggle_snap);
            return;
        }
        if (name == "update-view")
        {
            canvas.grid = main->grid_visible.get();
            canvas.render();
            return;
        }
        if (name == "reset-view")
        {
            canvas.fit();
            update_document_info();
            return;
        }
        if (name == "symmetry-paint")
        {
            auto& symmetry = canvas.settings.engineState->rasterizer.symmetry;
            symmetry.mode = symmetry.mode == BrushSymmetryMode::None ? BrushSymmetryMode::Vertical
                                                                     : BrushSymmetryMode::None;
            symmetry.center = {double(current_artwork().document().extent.width) / 2,
                               double(current_artwork().document().extent.height) / 2};
            status(symmetry.mode == BrushSymmetryMode::None ? "Symmetry off" : "Vertical symmetry");
            return;
        }
        const std::map<std::string, LayerTransform, std::less<>> transforms{
            {"flip-horizontal", LayerTransform::flip_horizontal},
            {"flip-vertical", LayerTransform::flip_vertical},
            {"rotate-left", LayerTransform::rotate_left},
            {"rotate-right", LayerTransform::rotate_right}};
        if (const auto found = transforms.find(name); found != transforms.end())
        {
            result(current_artwork().transform(found->second));
            return;
        }
        status("The " + name + " command requires an editable compatible layer");
    }
    void apply_brush(ui::EditorBackend& backend)
    {
        backend.size_label.set(ii::core::format_decimal(std::round(backend.brush_size.get()))+" px");
        backend.flow_label.set(ii::core::format_decimal(std::round(backend.flow.get()*100))+"%");
        backend.opacity_label.set(ii::core::format_decimal(std::round(backend.opacity.get()*100))+"%");
        backend.hardness_label.set(ii::core::format_decimal(std::round(backend.hardness.get()*100))+"%");
        const auto effective_spacing = backend.spacing_pixels.get() > 0 ? backend.spacing_pixels.get() :
                                       backend.brush_size.get() * backend.spacing.get();
        backend.spacing_label.set(ii::core::format_decimal(effective_spacing)+" px");
        backend.spacing_ratio_label.set(ii::core::format_decimal(std::round(backend.spacing.get()*100))+"%");
        backend.pressure_min_label.set(ii::core::format_decimal(std::round(backend.pressure_min.get()*100))+"%");
        backend.pressure_mid_label.set(ii::core::format_decimal(std::round(backend.pressure_mid.get()*100))+"%");
        backend.pressure_max_label.set(ii::core::format_decimal(std::round(backend.pressure_max.get()*100))+"%");
        backend.stabilizer_label.set(ii::core::format_decimal(std::round(backend.stabilizer.get()*100))+"%");
        using P = ToolParameter;
        canvas.settings = backend.parameters->brush(backend.selected_tool.get());
        canvas.taper = {backend.parameters->value(P::start) / 100., backend.parameters->value(P::end) / 100.,
                        backend.parameters->value(P::minimum_size) / 100., backend.parameters->value(P::taper) / 100.};
        canvas.snap_brush_to_pixels = backend.selected_tool.get() == "pencil" && backend.parameters->value(P::pencil_snap) != 0;
        canvas.pencil_auto_erase = backend.selected_tool.get() == "pencil" && backend.parameters->value(P::pencil_auto_erase) != 0;
        canvas.mixer_brush = backend.selected_tool.get() == "mixer-brush";
        canvas.mixer_sample_all_layers = canvas.mixer_brush && backend.parameters->value(P::mixer_sample_all) != 0;
        canvas.mixer_clean_after = backend.parameters->value(P::mixer_clean_after) != 0;
        canvas.mixer_load_after = backend.parameters->value(P::mixer_load_after) != 0;
        canvas.settings.spacing=backend.spacing_pixels.get();
        paint_tools();
        canvas.settings.flow = backend.flow.get();
        canvas.settings.hardness = backend.hardness.get();
        canvas.settings.spacingRatio = backend.spacing.get();
        canvas.settings.pressureToOpacityEnabled = backend.pressure_enabled.get();
        BrushState engine = *canvas.settings.engineState;
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (active_sampled_brush && backend.selected_tool.get() == "brush") {
            if (auto sampled = apply_sampled_brush_tip(engine, *active_sampled_brush)) engine = std::move(*sampled);
            else { active_sampled_brush.reset(); active_sampled_brush_id.clear(); report_error(sampled.error()); publish_saved_brushes(); }
        }
#endif
        engine.rasterizer.symmetry.center = {double(current_artwork().document().extent.width) / 2,
                                              double(current_artwork().document().extent.height) / 2};
        engine.rasterizer.smoothing = backend.stabilizer.get();
        configure_pressure_opacity(engine,backend.pressure_enabled.get(),backend.pressure_min.get(),
                                   backend.pressure_mid.get(),backend.pressure_max.get(),
                                   backend.parameters->value(P::transfer_opacity_jitter)/100.);
        canvas.settings.engineState = std::move(engine);
        canvas.refresh_pointer();
        if (main && &backend != main)
        {
            main->spacing_pixels.set(backend.spacing_pixels.get());
            main->flow.set(backend.flow.get());
            main->hardness.set(backend.hardness.get());
            main->spacing.set(backend.spacing.get());
            main->stabilizer.set(backend.stabilizer.get());
            main->pressure_enabled.set(backend.pressure_enabled.get());
            main->pressure_min.set(backend.pressure_min.get());
            main->pressure_mid.set(backend.pressure_mid.get());
            main->pressure_max.set(backend.pressure_max.get());
        }
    }
    void fetch_image(std::string url, Point point)
    {
        if (!url.starts_with("https://") && !url.starts_with("http://"))
        {
            status("Choose an HTTP or HTTPS image URL");
            return;
        }
        image_http.cancel();
        ii::network::HttpRequest request;
        request.url = std::move(url);
        request.maximum_bytes = 16 * 1024 * 1024;
        request.follow_redirects = true;
        request.maximum_redirects = 3;
        request.timeout = std::chrono::seconds(15);
        const auto document = current_artwork().recovery();
        auto weak = weak_from_this();
        if (!image_http.start(
                std::move(request),
                [weak, document, point](auto response)
                {
                    if (auto p = weak.lock(); p && !p->closed)
                    {
                        if (p->current_artwork().recovery() != document)
                            return;
                        if (!response.ok())
                        {
                            p->report_error(response.error.empty() ? "The image download failed"
                                                             : response.error);
                            return;
                        }
                        auto decoded = decodeBitmap(
                            {reinterpret_cast<const std::uint8_t*>(response.body.data()),
                             response.body.size()});
                        if (!decoded.ok())
                        {
                            p->report_error(decoded.result.message);
                            return;
                        }
                        if (!p->current_artwork().select_canvas_at(point, p->timeline_model->state.get().frame)) {
                            p->report_error(p->current_artwork().error());
                            return;
                        }
                        p->result(p->current_artwork().import_pixels(std::move(decoded.asset.pixels),
                                                           "Dropped web image", point.x, point.y));
                    }
                }))
            report_error("The image download could not start");
    }
    void publish_avatar()
    {
        if (main) main->profile_avatar.set(avatar);
        if (preferences_view && secondary) secondary->profile_avatar.set(avatar);
    }
    void set_avatar(const std::filesystem::path& path)
    {
        auto bytes = iiFileProvider::native::File::read(path, 64 * 1024 * 1024);
        auto decoded =
            ii::image::decode({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
        if (!decoded)
        {
            report_error(decoded.error().message);
            return;
        }
        auto circle = ii::image::thumbnail(decoded->view(), 256, true);
        if (!circle)
        {
            report_error(circle.error().message);
            return;
        }
        auto converted = ii::image::to_srgb(*circle);
        if (!converted)
        {
            report_error(converted.error().message);
            return;
        }
        auto png = ii::image::encode_png(circle->view());
        if (!png)
        {
            report_error(png.error().message);
            return;
        }
        iiFileProvider::native::writeCompatible(
            directory / "profile.png", {reinterpret_cast<const char*>(png->data()), png->size()});
        avatar = take(
            ii::gui::rgba_image(converted->width, converted->height, std::move(converted->rgba)));
        publish_avatar();
        status("Profile photo updated");
    }
    // The default action creates a document; the overload also supports the
    // separate Add Canvas command without losing the active child mode.
    void open_setup() { open_setup(false); }
    void open_setup(bool add_to_document)
    {
        if (setup_host)
        {
            auto current = setup_host->snapshot();
            if (current && !current->closed)
            {
                if (setup_add_canvas != add_to_document)
                    status("Finish or close the current canvas setup first");
                good(setup_host->window_action(ii::gui::WindowAction::raise));
                return;
            }
        }
        setup_add_canvas = add_to_document;
        setup_target_document = add_to_document ? current_artwork().recovery() : std::filesystem::path{};
        const auto generation = setup_generation.begin();
        setup = nullptr;
        // Detach both slots before releasing either previous owner.
        [[maybe_unused]] auto previous_view = std::move(setup_view);
        [[maybe_unused]] auto previous_host = std::move(setup_host);
        setup_view = std::make_shared<CanvasSetupView>();
        auto options = CanvasSetupView::options();
        options.title = add_to_document ? "Add canvas" : "New document";
        options.renderer = renderer;
        options.event_loop = &app.event_loop();
        setup_host = std::make_shared<ii::gui::Host>(options);
        const auto opening_host = setup_host;
        const auto weak = weak_from_this();
        auto shown = opening_host->show(
            *host, {.opened =
                        [weak, generation]
                    {
                        if (auto p = weak.lock(); p && p->setup_generation.accepts(generation))
                        {
                            auto window = p->setup_host;
                            auto view = p->setup_view;
                            if (!window || !view) return;
                            auto attached = view->attach(*window,
                                                       [weak, generation](CanvasSetupView::Scope& scope)
                                                       {
                                                           auto p = weak.lock();
                                                           if (!p || !p->setup_generation.accepts(generation)) return;
                                                           p->setup = &scope.backend_0;
                                                           scope.backend_0.add_to_document = p->setup_add_canvas;
                                                           scope.backend_0.status.set("");
                                                           scope.backend_0.create_requested = [weak, generation]
                                                           {
                                                               if (auto p = weak.lock(); p && p->setup_generation.accepts(generation))
                                                                   p->act(Action::create_canvas);
                                                           };
                                                           scope.backend_0.close_requested = [weak, generation]
                                                           {
                                                               if (auto p = weak.lock(); p && p->setup_generation.accepts(generation))
                                                                   p->act(Action::cancel_canvas);
                                                           };
                                                       });
                            if (!attached && p->setup_generation.owns(generation)) p->setup = nullptr;
                            good(std::move(attached));
                            if (!p->setup_generation.accepts(generation)) return;
                            if (p->test && p->after_setup)
                            {
                                auto call = std::exchange(p->after_setup, {});
                                check(bool(p->host->executor().post(std::move(call))),
                                      "Setup test continuation was rejected");
                            }
                        }
                    },
                    .closed =
                        [weak, generation]
                    {
                        if (auto p = weak.lock(); p && p->setup_generation.close(generation)) {
                            p->setup = nullptr;
                            (void)p->setup_generation.retire(generation);
                        }
                    }});
        if (!shown && setup_generation.retire(generation)) {
            setup = nullptr;
            [[maybe_unused]] auto failed_view = std::move(setup_view);
            [[maybe_unused]] auto failed_host = std::move(setup_host);
        }
        good(std::move(shown));
    }

    // Each Artwork owns its callbacks. Inactive documents retain their own
    // history but must not refresh or publish edits through the active view.
    // The weak window reference does not extend either owner's lifetime.
    void bind_artwork(Artwork& document)
    {
        const auto weak = weak_from_this();
        auto* identity = &document;
        document.document_prepared = [weak, identity](const auto& change, const auto& before, const auto& after) {
            if (auto p = weak.lock(); p && p->active_artwork == identity) p->canvas.prepare_change(change, before, after);
        };
        document.document_changed = [weak, identity](const DocumentChange& change) {
            if (auto p = weak.lock(); p && p->active_artwork == identity) {
                try { p->changed(change); }
                catch (const std::exception& error) { p->report_error(error.what()); }
            }
        };
        document.pixel_selection_applied = [weak, identity] {
            if (auto p = weak.lock(); p && p->active_artwork == identity && p->main) {
                try { p->main->selection_edges_visible.set(true); }
                catch (const std::exception& error) { p->report_error(error.what()); }
            }
        };
    }

    void start()
    {
        const auto weak = weak_from_this();
        selected_content->set_resolver([weak](const SelectedContent& selection, const SelectedContentVisitor& visitor) {
            auto owner = weak.lock();
            if (!owner || owner->closed || selection.frame != static_cast<iiSharedCanvas::FrameIndex>(owner->timeline_model->frame())) return false;
            return visit_selected_content(owner->current_artwork(), selection, visitor, owner->selection_document_generation);
        });
        collaboration = std::make_unique<CanvasCollaboration>(session, CanvasCollaboration::DocumentPort{
            [weak] { if (auto p = weak.lock()) return p->current_artwork().snapshot(); return std::string{}; },
            [weak](std::string_view bytes) { if (auto p = weak.lock()) return p->current_artwork().receive(bytes); return false; },
            [weak](std::string_view bytes) { if (auto p = weak.lock()) return p->current_artwork().receive_edit(bytes); return false; }
        });
        collaboration->received = [weak](bool received) {
            if (auto p = weak.lock()) {
                p->result(received);
                if (received) {
                    p->placeholder = false; p->startup_pending = false;
#if CONGREGATION_DESKTOP_DOCUMENTS
                    p->adopt_startup_document();
#endif
                }
            }
        };
        collaboration->status = [weak](std::string message) { if (auto p = weak.lock()) p->status(std::move(message)); };
        bind_artwork(current_artwork());
        canvas.status = [weak](std::string message)
        {
            if (auto p = weak.lock())
                p->status(std::move(message));
        };
        canvas.error = [weak](std::string message)
        {
            if (auto p = weak.lock()) p->report_error(std::move(message));
        };
#if CONGREGATION_DESKTOP_DOCUMENTS && CONGREGATION_LAYER_SLICE_API
        if(scene_3d_policy && scene_3d_policy->maximum_paint_bytes)
            canvas.scene_3d_stroke_maximum_pixels=scene_3d_policy->maximum_paint_bytes/(8*(sizeof(ii::render3d::Color)+1));
        canvas.scene_3d_paint_allowed=[weak] {
            const auto owner=weak.lock();return owner && !owner->closed && !owner->scene_3d_pending &&
                !owner->placeholder && !owner->pending_duplicate && owner->session.state==CanvasSession::State::idle &&
                !(owner->timeline_model && owner->timeline_model->sequence.get().active) &&
                (owner->test || owner->license.local_edits_allowed());
        };
        canvas.scene_3d_paint_requested=[weak](std::unique_ptr<Scene3DStroke> stroke,RasterLayer pixels) {
            if(auto owner=weak.lock();owner && !owner->closed)owner->paint_scene_3d(std::move(stroke),std::move(pixels));
        };
        canvas.scene_3d_preview_changed=[weak] {
            if(auto owner=weak.lock();owner && !owner->closed)owner->request_scene_3d_live_preview();
        };
#endif
        canvas.quick_mask_changed = [weak](bool active) {
            if (auto p=weak.lock(); p && p->main) {
                p->main->quick_mask_mode.set(active);
                p->refresh_layer_menus();
            }
        };
        // Pointer shortcuts and panel controls edit the same active brush settings.
        canvas.brush_parameter_requested = [weak](ToolParameter parameter, double value)
        {
            if (auto p = weak.lock(); p && p->main)
                p->main->set_parameter(parameter, value);
        };
        canvas.color_picked = [weak](std::uint32_t value)
        {
            if (auto p = weak.lock())
            {
                good(p->color->set_color({double((value >> 16) & 255) / 255,
                                          double((value >> 8) & 255) / 255,
                                          double(value & 255) / 255, double(value >> 24) / 255}));
                if (p->main)
                    p->main->tool.set(p->canvas.tool);
                p->status("Canvas color sampled");
            }
        };
        const auto mounted=view->widgets();
        good(bind_scoped_context_menus(
            take(mounted.find("workspace")), take(mounted.find("root")),
            {{"layers", take(mounted.find("layer-menu"))}}));
        good(bind_scoped_context_menus(
            take(mounted.find("tool-rail")), take(mounted.find("root")),
            {{"shape", take(mounted.find("shape-menu"))}}));
        good(bind_scoped_context_menus(
            take(mounted.find("toolbar")), take(mounted.find("root")),
            {{"brush-color", take(mounted.find("color-actions"))}}));
        timeline_subscription = timeline_model->state.observe(
            [weak](const TimelinePosition& value, std::uint64_t)
            {
                if (auto p = weak.lock(); p && !p->applying_document_timing) {
#if CONGREGATION_DESKTOP_DOCUMENTS
                    if (p->timeline_model->sequence.get().active) {
                        p->synchronize_sequence_audio(value);
                        p->follow_sequence_playhead(value.frame);
                        p->request_sequence_frame(value.frame);
                        p->view->refresh_frame(p->current_artwork().document(),value.frame);
                        p->refresh_layer_menus();
                        return;
                    }
#endif
                    p->canvas.set_frame(value.frame);
                    p->publish_selection();
                    p->view->refresh_frame(p->current_artwork().document(), value.frame);
                    p->refresh_feather_menu();
                    p->refresh_layer_menus();
                }
            });
        canvas.attach(take(mounted.find("canvas")), take(mounted.find("canvas-paint-layers")));
        if (auto window=host->snapshot()) update_global_menu_size(window->size);
        present_error();
        refresh();
        good(take(view->widgets().find("root"))
                 .set_input_handler(
                     [weak](const ii::gui::WidgetInput& event) -> ii::core::Result<bool>
                     {
                         if (auto p = weak.lock())
                             return p->shortcut(event);
                         return false;
                     }));
        install_menu();
        apply_brush(*main);
        session.set_profile(preferences.profile_name);
        session.set_invitations(preferences.invitations_allowed);
        if (!test)
        {
            std::error_code ec;
            if (std::filesystem::is_regular_file(directory / "profile.png", ec))
                try
                {
                    set_avatar(directory / "profile.png");
                }
                catch (const std::exception& error)
                {
                    report_error(error.what());
                }
        }
        license.open_society_action = [weak] {
            if(auto p=weak.lock()) {
                auto opened=open_society_account(ii::gui::open_external_url);
                if(!opened) {
                    const std::string message="Could not open Society. Open it on this device and try again.";
                    for (auto* backend : {p->main,p->secondary}) if (backend) backend->account_status.set(message);
                    p->report_error(message);
                }
            }
        };
        license.open_browser_action = [weak](std::string url) {
            if(auto p=weak.lock()) {
                auto opened=ii::gui::open_external_url(url);
                if(!opened) { p->license.cancel(); p->report_error("The sign-in page could not be opened."); }
            }
        };
        license.changed = [weak](LicenseService::Notice) { if(auto p=weak.lock()) p->synchronize_license(); };
        license.validated = [weak](bool valid) {
            if(auto p=weak.lock()) {
                if(valid) p->status("Congregation license verified");
            }
        };
        license.device_ready = [weak](std::string id) {
            if (auto p=weak.lock()) {
#if CONGREGATION_DESKTOP_DOCUMENTS
                p->society_device=id;
                if (p->society_recovery==SocietyRecoveryPhase::waiting_account) p->start_society_account_recovery();
#endif
                if (!p->update_feed) {
                    p->update_feed=std::make_unique<SocietyUpdateFeed>(p->app.event_loop(),std::move(id));
                    p->updater.setUpdateFeed(p->update_feed.get());
                }
            }
        };
        updater.upToDate = [weak](std::string version)
        {
            if (auto p = weak.lock())
                p->update_status("Congregation " + version + " is up to date");
        };
        updater.updateAvailable = [weak](std::string version, std::string)
        {
            if (auto p = weak.lock())
                p->update_status("Update available: " + version);
        };
        updater.checkFailed = [weak](auto, std::string message)
        {
            if (auto p = weak.lock()) {
                p->update_status(message);
                p->report_error(std::move(message));
            }
        };
        updater.updateFailed = [weak](auto, std::string message)
        {
            if (auto p = weak.lock()) {
                p->update_status(message);
                p->report_error(std::move(message));
            }
        };
        updater.installerLaunched = [weak](std::string)
        {
            if (auto p = weak.lock())
                good(p->app.quit());
        };
        session.changed = [weak](auto notice)
        {
            if (auto p = weak.lock()) {
                p->participants();
                if (notice==CanvasSession::Notice::error && !p->session.error.empty()) p->report_error(p->session.error);
                if (p->collaboration) p->collaboration->session_changed(notice);
            }
        };
        session.advertise = [weak](std::uint16_t port)
        {
            if (auto p = weak.lock())
                p->discovery.set_port(port);
        };
        discovery.changed = [weak]
        {
            if (auto p = weak.lock())
                p->participants();
        };
        discovery.invited = [weak](Object invitation)
        {
            if (auto p = weak.lock())
            {
                p->session.receive_invitation(std::move(invitation));
                p->status("A canvas invitation is waiting in Preferences");
            }
        };
        observe_paint_presentations();
        if (!test)
        {
            // Keep the workspace through its first submitted frame, even if a
            // local denial arrives before the renderer has presented it.
            await_first_presentation();
            auto scheduled = host->executor().post([weak] {
                if (auto p = weak.lock()) p->license.restore();
            });
            check(bool(scheduled), "Cannot schedule license verification");
            if (preferences.discover_nearby)
                discovery.start();
        }
        check(bool(engine.start([] {})), "Core engine startup was rejected");
        if (device_evidence)
        {
            const auto capture = host->executor().after(std::chrono::seconds(3), [weak] {
                if (auto p = weak.lock()) p->capture_evidence(*p->host, "startup");
            });
            check(bool(capture), "Cannot schedule device startup evidence");
        }
#if CONGREGATION_DESKTOP_DOCUMENTS
        load_recent_documents();
        if (auto loaded=execute_measurement_scale(measurement_scales,{});!loaded)
            report_error("Cannot load measurement scales: "+loaded.error());
        if (auto loaded=execute_measurement_data_points(measurement_data_points,{});!loaded)
            report_error("Cannot load measurement data points: "+loaded.error());
        load_pixel_ratios();
        load_brush_presets();
        load_pattern_presets();
        load_shape_presets();
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (!test) start_society_recovery();
#endif
        if(!prepare_mobile_storage())finish_document_startup();
        if (test)
        {
            auto submitted = host->executor().post(
                [weak]
                {
                    if (auto p = weak.lock()) {
                        if(p->reference_image.empty())p->self_test();else p->reference_capture();
                    }
                });
            check(bool(submitted), "Self-test admission failed");
        }
    }
    void update_status(std::string message)
    {
        if (main)
            main->update_status.set(message);
        if (secondary)
            secondary->update_status.set(message);
        status(std::move(message));
    }
    void participants()
    {
        std::vector<ui::PresentationRow> rows;
        rows.push_back({session.peer_id, preferences.profile_name + " (you)", "", false, false});
        for (const auto& item : session.profiles)
        {
            auto profile = object(item);
            rows.push_back({text(field(profile, "peerId")), text(field(profile, "profileName")), "",
                            true, false});
        }
        for (const auto& item : discovery.canvases())
        {
            auto peer = object(item);
            rows.push_back({"nearby-" + text(field(peer, "sessionId")),
                            text(field(peer, "address")) + ":" +
                                std::to_string(int(number(field(peer, "port")))),
                            "", true, false});
        }
        publish_rows(member_source, std::move(rows));
        if (!session.error.empty())
            status(session.error);
    }
    void open_preferences()
    {
        if (preferences_host)
        {
            auto current = preferences_host->snapshot();
            if (current && !current->closed)
            {
                good(preferences_host->window_action(ii::gui::WindowAction::raise));
                return;
            }
        }
        const auto generation = preferences_generation.begin();
        secondary = nullptr;
        [[maybe_unused]] auto previous_view = std::move(preferences_view);
        [[maybe_unused]] auto previous_host = std::move(preferences_host);
        auto options = PreferencesView::options();
        options.renderer = renderer;
        options.event_loop = &app.event_loop();
        preferences_host = std::make_shared<ii::gui::Host>(options);
        preferences_view = std::make_shared<PreferencesView>();
        const auto opening_host = preferences_host;
        auto weak = weak_from_this();
        auto shown = opening_host->show(
            *host, {.opened =
                        [weak, generation]
                    {
                        if (auto p = weak.lock(); p && p->preferences_generation.accepts(generation))
                        {
                            auto window = p->preferences_host;
                            auto view = p->preferences_view;
                            if (!window || !view) return;
                            auto attached = view->attach(*window,
                                [weak, generation](PreferencesView::Scope& scope) {
                                    if (auto p = weak.lock(); p && p->preferences_generation.accepts(generation))
                                        p->bind(scope.backend_0, true);
                                });
                            if (!attached && p->preferences_generation.owns(generation)) p->secondary = nullptr;
                            good(std::move(attached));
                            if (!p->preferences_generation.accepts(generation)) return;
                            editor::panel(take(view->widgets().find("preferences-root")),editor::workspace);
                            if (!p->preferences_generation.accepts(generation)) return;
                            p->preference_tab(Action::general_tab);
                            if (!p->preferences_generation.accepts(generation)) return;
                            if (p->test && p->after_preferences)
                            {
                                auto call = std::exchange(p->after_preferences, {});
                                check(bool(p->host->executor().post(std::move(call))),
                                      "Preferences test continuation was rejected");
                            }
                        }
                    },
                    .resized = [weak, generation](ii::gui::Size size) { if(auto p=weak.lock();p&&p->preferences_generation.accepts(generation)&&p->preferences_view) if(auto root=p->preferences_view->widgets().find("preferences-root"))good(root->set_extent(size)); },
                    .closed =
                        [weak, generation]
                    {
                        if (auto p = weak.lock(); p && p->preferences_generation.close(generation))
                        {
                            p->secondary = nullptr;
                            auto submitted = p->host->executor().post(
                                [weak, generation]
                                {
                                    if (auto p = weak.lock(); p && p->preferences_generation.retire(generation))
                                    {
                                        [[maybe_unused]] auto retired_view = std::move(p->preferences_view);
                                        [[maybe_unused]] auto retired_host = std::move(p->preferences_host);
                                    }
                                });
                            (void) submitted;
                        }
                    }});
        if (!shown && preferences_generation.retire(generation)) {
            secondary = nullptr;
            [[maybe_unused]] auto failed_view = std::move(preferences_view);
            [[maybe_unused]] auto failed_host = std::move(preferences_host);
        }
        good(std::move(shown));
    }
    // A single choice identifies the dialog contract and its completion
    // behavior; the caller retains document and storage ownership.
    enum class FileChoice { open, export_image, save_as, save_copy };
    void choose(FileChoice choice)
    {
        const bool export_file = choice == FileChoice::export_image;
        const bool save_as = choice == FileChoice::save_as;
        const bool save_copy = choice == FileChoice::save_copy;
        const bool save_document = save_as || save_copy;
        ii::gui::FileDialogOptions options;
        std::filesystem::path selected_root;
        if (save_document) {
#if defined(__APPLE__) && TARGET_OS_IOS
            // The current UIKit adapter asks only for a folder and silently
            // appends Canvas.iisc. That cannot satisfy an explicit filename.
            status("Choosing a Society canvas filename is not yet available on iPad");
            return;
#endif
            const auto files = society_files();
            if (!files) { report_error(files.error()); return; }
            selected_root = files->root();
            options.initial_directory = path_text(selected_root);
        }
        options.mode =
            export_file || save_document ? ii::gui::FileDialogMode::save : ii::gui::FileDialogMode::open;
        options.title = export_file ? "Export canvas" : save_copy ? "Save a copy" : save_as ? "Save canvas" : "Open canvas";
        options.filename = export_file ? "Canvas.png" : save_copy ? "Canvas copy.iisc" : save_as ? "Canvas.iisc" : "";
        options.filters =
            save_copy ? std::vector<ii::gui::FileFilter>{
                            {"Congregation canvas", {"iisc"}}, {"Photoshop", {"psd"}},
                            {"Images", {"png", "jpg", "jpeg", "bmp", "tga", "webp", "tif", "tiff"}}}
            : save_as ? std::vector<ii::gui::FileFilter>{{"Congregation canvas", {"iisc"}}}
            : export_file ? std::vector<ii::gui::FileFilter>{{"Images",
                                                            {"png", "jpg", "jpeg", "bmp", "tga",
                                                             "webp", "tif", "tiff", "psd"}}}
                        : std::vector<ii::gui::FileFilter>{
                              {"Canvas and images",
                               {"vrc", "iisc", "psd", "ora", "png", "jpg", "jpeg", "bmp", "gif",
                                "tga", "webp", "tif", "tiff"}}};
        auto weak = weak_from_this();
        const auto document = current_artwork().recovery();
        auto result =
            host->choose_file(std::move(options),
                              [weak, export_file, save_as, save_copy, selected_root, document](auto result)
                              {
                                  if (auto p = weak.lock(); p && !p->closed)
                                  {
                                      if (!result)
                                      {
                                          p->report_error(result.error().message);
                                          return;
                                      }
                                      if (result->canceled || result->paths.empty())
                                          return;
                                      auto path = native_path(result->paths[0]);
                                      if (export_file)
                                      {
                                          auto extension = lower(path.extension().string());
                                          if (!extension.empty())
                                              extension.erase(0, 1);
                                          p->result(p->current_artwork().export_image(path, extension),
                                                    "Exported " + path_text(path.filename()));
                                      }
                                      else if (save_as || save_copy)
                                      {
                                          const auto files = p->society_files();
                                          if (!files || files->root() != selected_root || p->current_artwork().recovery() != document) {
                                              p->status("The canvas or Society storage changed while choosing a path");
                                              return;
                                          }
                                          const auto destination = files->destination(path, save_copy ? SocietyDestination::copy : SocietyDestination::document);
                                          if (!destination) { p->report_error(destination.error()); return; }
                                          if (save_copy) {
                                              const auto format=save_copy_format_for_path(*destination);
                                              if (!format) { p->status("Choose a supported copy format"); return; }
                                              const auto saved=execute_edit_command(p->current_artwork(), {.operation=EditOperation::save_copy, .destination=*destination, .format=*format});
                                              std::string message="Canvas copy saved";
                                              for (const auto& warning:saved.warnings) message+=" — "+warning;
                                              p->result(saved.ok,std::move(message));
                                          }
                                          else
                                              p->result(p->current_artwork().has_society_temporary()
                                                            ? p->current_artwork().save_in_society(*destination)
                                                            : p->current_artwork().save(*destination), "Canvas saved");
                                      }
                                      else
                                      {
#if CONGREGATION_DESKTOP_DOCUMENTS
                                          p->open_document_path(std::filesystem::absolute(path));
#else
                                          const bool opened = p->current_artwork().open(path);
                                          p->result(opened);
                                          if (opened) { p->placeholder = false; p->startup_pending = false; }
                                          p->canvas.fit();
                                          p->update_document_info();
#endif
                                      }
                                  }
                              });
        if (!result)
            report_error(result.error().message);
    }
    // Dispatch tool shortcuts through the same settings and selection paths
    // as the panel. Input that only ends a numeric sequence stays unhandled.
    ii::core::Result<bool> shortcut(const ii::gui::WidgetInput& event)
    {
        using Input = ii::gui::WidgetInputKind;
        if (event.kind != Input::key_down)
        {
            if (event.kind == Input::pointer_down || event.kind == Input::focus_lost || event.kind == Input::key_cancel)
                (void)tool_shortcuts.resolve(event, {});
            return false;
        }
        if (main && resolve_rulers_shortcut(command_registry, event, true).status == ii::command::Status::ok)
        {
            // The intercepted key still ends an in-progress two-digit opacity entry.
            (void)tool_shortcuts.resolve(event, main->selected_tool.get());
            act(Action::toggle_rulers);
            return true;
        }
#if CONGREGATION_DESKTOP_DOCUMENTS
        // In sequence mode a bare timeline command has priority over paint
        // tools. Text fields retain all characters, including shifted letters.
        if (main && timeline_model->sequence.get().active && !event.text_input_active &&
            !event.control && !event.meta && !event.alt) {
            if (event.key==ii::gui::WidgetKey::enter && !event.shift) {
                act(Action::sequence_render_effects);return true;
            }
            const auto sequence=std::ranges::find_if(global_menu_items,[](const auto& item){return item.id=="sequence";});
            if (sequence!=global_menu_items.end()) {
                auto command=resolve_menu_shortcut(sequence->children,event,ii::gui::host_capabilities().backend);
                if (command.status==MenuShortcutStatus::conflict) {
                    status("This sequence shortcut is assigned to multiple commands");return true;
                }
                if (command.status==MenuShortcutStatus::matched) {command.action();return true;}
            }
        }
#endif
        if (main)
            if (const auto command = tool_shortcuts.resolve(event, main->selected_tool.get()))
            {
                using Kind = ToolShortcutCommand::Kind;
                switch (command->kind)
                {
                case Kind::select_tool:
                    main->select_tool(std::string(command->tool));
                    tool_shortcuts.observe_selection(main->selected_tool.get());
                    break;
                case Kind::toggle_symmetry: main->symmetry_paint(); break;
                case Kind::brush_size: act(command->step > 0 ? Action::size_plus : Action::size_minus); break;
                case Kind::brush_opacity:
                    main->set_parameter(ToolParameter::opacity, command->opacity_percent);
                    break;
                }
                return true;
            }
        if (event.text_input_active)
        {
            // Native hosts deliver their modified menu equivalents before the
            // widget. Wayland has no such service, so permit only the resolver's
            // explicitly text-safe display and layer-search commands while leaving editing
            // keys and ambiguous bindings with the focused widget.
            if (ii::gui::host_capabilities().backend == ii::gui::HostBackend::wayland) {
                const auto text_safe_commands = text_safe_menu_shortcuts();
                auto command = resolve_menu_shortcut(global_menu_items, event, ii::gui::HostBackend::wayland,
                                                     text_safe_commands);
                if (command.status == MenuShortcutStatus::matched) {
                    command.action();
                    return true;
                }
            }
            return false;
        }
        if ((canvas.polygon_active() || canvas.crop_active()) && (event.key == ii::gui::WidgetKey::enter || event.key == ii::gui::WidgetKey::escape))
            return canvas.input(event);
        if (event.key == ii::gui::WidgetKey::delete_forward ||
            event.key == ii::gui::WidgetKey::backspace)
        {
#if CONGREGATION_DESKTOP_DOCUMENTS
            if (timeline_model->sequence.get().active) {
                status("Use sequence editing commands for the selected clips");return true;
            }
#endif
            if (canvas.polygon_active()) return canvas.input(event);
            act(delete_key_action(current_artwork().has_selection()));
            return true;
        }
        if (event.key == ii::gui::WidgetKey::escape)
        {
            if (canvas.quick_mask_active()) { canvas.cancel_interaction(); status("Quick mask canceled"); return true; }
            if(canvas.presentation) { act(Action::presentation); return true; }
            canvas.cancel_interaction();
            return false;
        }
        // Wayland has no native app-menu accelerator service. Resolve against
        // the exact tree displayed in the window and never choose a conflict.
        if (ii::gui::host_capabilities().backend == ii::gui::HostBackend::wayland) {
            auto command = resolve_menu_shortcut(global_menu_items, event, ii::gui::HostBackend::wayland);
            if (command.status == MenuShortcutStatus::conflict) {
                status("This shortcut is assigned to multiple menu commands");
                return true;
            }
            if (command.status == MenuShortcutStatus::matched) {
                command.action();
                return true;
            }
            // Copy and Paste deliberately have no menu accelerator because
            // focused text widgets own those keys. Preserve the canvas path
            // only when no text editor owns the unmodified command key.
            if (event.control && !event.meta && !event.alt && !event.shift) {
                const auto key = lower(event.text);
                if (key == "c" || key == "v") {
                    act(key == "c" ? Action::copy : Action::paste);
                    return true;
                }
            }
            return false;
        }
        // Native menu key equivalents omit bare characters so text fields
        // retain them. Dispatch those commands here after the text guard.
        if (!event.control && !event.meta && !event.alt && !event.shift) {
            auto command = resolve_menu_shortcut(global_menu_items, event, ii::gui::host_capabilities().backend);
            if (command.status == MenuShortcutStatus::conflict) {
                status("This shortcut is assigned to multiple menu commands");
                return true;
            }
            if (command.status == MenuShortcutStatus::matched) {
                command.action();
                return true;
            }
        }
        std::string key = lower(event.text);
        if (event.meta || event.control)
        {
            if (event.alt)
                return false;
            if (key == "n")
                act(Action::new_document);
            else if (key == "o")
                act(Action::open);
            else if (key == "s")
                act(event.shift ? Action::save_as : Action::save);
            else if (key == "z")
                act(event.shift ? Action::redo : Action::undo);
            else if (key == "d")
                act(event.shift ? Action::reselect : Action::clear_selection);
            else if (key == "a" && !event.shift)
                act(Action::select_all);
            else if (key == "i" && event.shift)
                act(Action::invert_selection);
            else if (key == "i" && !event.shift)
                act(Action::image_adjust_invert);
            else if (key == "u" && event.shift)
                act(Action::image_adjust_desaturate);
            else if (key == "c")
                act(Action::copy);
            else if (key == "v")
                act(Action::paste);
            else if (key == "+" || key == "=")
                act(Action::zoom_in);
            else if (key == "-")
                act(Action::zoom_out);
            else if (key == "1" && !event.shift)
                act(Action::zoom_100);
            else
                return false;
            return true;
        }
        return false;
    }
    // Keep the compact representation usable when the titlebar becomes narrow.
    void update_global_menu_size(ii::gui::Size size)
    {
        if (!main) return;
        main->global_menu_compact.set(size.width < Metric::windowMinimumWidth);
        const auto available=std::max(0.0,size.height-Metric::space40-2*Metric::space16);
        main->global_menu.set_capacity(std::size_t(available/(Metric::size24+Metric::space2)));
    }
    // Open the same menu tree below the selected titlebar control.
    void open_global_menu(const std::string& id)
    {
        if (!main || !view || closed) return;
        auto mount=view->widgets();
        auto popup=mount.find("global-application-menu-popup");
        auto root=mount.find("root");
        if (!popup || !root) return;
        ii::core::Result<ii::gui::Widget> anchor=mount.find("global-menu-compact");
        if (!id.empty()) {
            const auto& heads=main->global_menu_heads.get();
            const auto found=std::ranges::find_if(heads,[&](const auto& head){return head->id==id;});
            if (found==heads.end()) return;
            auto snapshots=mount.snapshot();
            if (!snapshots) return;
            for (const auto& node:*snapshots)
                if (node.id.ends_with("/global-menu-button") && node.text==(*found)->label && node.visible) {
                    anchor=mount.find(node.id);break;
                }
        }
        if (!anchor) return;
        auto position=anchor->snapshot();
        if (!position || !position->visible) return;
        (void)open_scoped_popup_for(*root,*popup,*anchor,0,position->bounds.height);
    }
    void install_menu()
    {
        prepare_global_menu();
        auto installed=host->set_app_menu(menu_without_unmodified_native_shortcuts(global_menu_items));
        if (!installed && installed.error().code!=ii::core::ErrorCode::unsupported) good(std::move(installed));
    }
    void act(Action action)
    {
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (action==Action::reconnect_society_container) { start_society_recovery(); return; }
        if (action==Action::choose_society_container) { choose_society_container(); return; }
        if (action==Action::dismiss_society_onboarding) {
            society_onboarding=false; publish_society_recovery(); synchronize_license(); return;
        }
#endif
        // License recovery does not change a document and must remain usable
        // when the activation sheet appears above a pending document decision.
        if(action==Action::activate) { license.sign_in(); return; }
        if(action==Action::open_society) { license.open_society(); return; }
        if(action==Action::dismiss_license) {
            license_sheet_dismissed=true;
            synchronize_license();
            return;
        }
        if(action==Action::restore_license) {
            license_check_requested=true;
            license_check_started=false;
            for (auto* backend : {main,secondary}) if (backend)
#if defined(__APPLE__) && TARGET_OS_IOS
                backend->account_status.set("Checking your Congregation license…");
#else
                backend->account_status.set("Checking your license through Society…");
#endif
            license.retry();
            return;
        }
        if(action==Action::cancel_sign_in) { license.cancel(); return; }
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (action==Action::confirm_color_mode || action==Action::cancel_color_mode) {
            auto ticket=std::exchange(pending_color_mode_confirmation,std::nullopt);
            if (main) main->color_mode_confirmation.set(false);
            published_color_mode_menu.reset();refresh_layer_menus();
            if (!ticket || action==Action::cancel_color_mode) return;
            if (!test && !license.local_edits_allowed()) {status("Sign in to verify your Congregation license");return;}
            start_color_mode_job(std::move(*ticket));return;
        }
        if (pending_color_mode_confirmation) {status("Complete the color conversion decision first");return;}
#endif
        if (action==Action::cancel_ungroup_discard || action==Action::confirm_ungroup_discard) {
            const auto ticket=std::exchange(pending_ungroup_discard,std::nullopt);
            if (main) main->ungroup_discard_confirmation.set(false);
            if (!ticket || action==Action::cancel_ungroup_discard) return;
            auto& artwork=current_artwork();
            if ((!test && !license.local_edits_allowed()) || placeholder || mobile_storage_pending ||
                canvas.quick_mask_active() || canvas.interaction_active() || canvas.crop_active() ||
                canvas.polygon_active() || artwork.stroke_active() || artwork.layer_mask_selected() ||
                artwork.recovery()!=ticket->recovery || artwork.revision()!=ticket->revision ||
                artwork.history_generation()!=ticket->generation || artwork.selected_layer_nodes()!=ticket->groups) {
                status("The group or document changed; request ungrouping again");return;
            }
            const bool ungrouped=artwork.ungroup_layers(ticket->groups,true,true);
            result(ungrouped,"Layers ungrouped");
            if (ungrouped) set_selected_group({});
            return;
        }
        if (pending_ungroup_discard) {status("Complete the ungroup decision first");return;}
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (action == Action::cancel_purge_all) {
            pending_purge_all.reset();
            if (main) main->purge_all_confirmation.set(false);
            return;
        }
        if (action == Action::confirm_purge_all) {
            const auto ticket = std::exchange(pending_purge_all, std::nullopt);
            if (main) main->purge_all_confirmation.set(false);
            if (!ticket) return;
            try {
                const auto current_clipboard = purge_all_clipboard_identity();
                const auto valid = validate_purge_all(document_workspace, *ticket, current_clipboard,
                    purge_all_interaction_active(), purge_all_decision_pending());
                if (!valid) { report_error(valid.error()); return; }
                // No callback or I/O occurs between this preflight and the
                // owner-thread releases. Histories are released first.
                const auto histories = execute_workspace_history_purge(document_workspace, ticket->history);
                if (!histories) { report_error(histories.error()); return; }
                if (auto* owner = active_workspace_artwork(document_workspace)) {
                    const auto removed = canvas.purge_video_cache(owner->document(), owner->stroke_active());
                    if (!removed) { report_error("Histories were cleared, but the video cache could not be cleared"); return; }
                }
                (void)purge_clipboard_image(clipboard_image);
                copied_layer_style.reset();
                refresh_layer_menus();
                status("Histories and owned caches purged");
            } catch (const std::exception& error) { report_error(error.what()); }
            return;
        }
        if (action == Action::cancel_purge_histories) {
            pending_workspace_history_purge.reset(); pending_history_purge.reset();
            if (main) main->purge_histories_confirmation.set(false);
            return;
        }
        if (action == Action::confirm_define_brush_preset) { finish_brush_definition(true); return; }
        if (action == Action::cancel_define_brush_preset) { finish_brush_definition(false); return; }
        if (action == Action::confirm_define_pattern_preset) { finish_pattern_definition(true); return; }
        if (action == Action::cancel_define_pattern_preset) { finish_pattern_definition(false); return; }
        if (action == Action::confirm_define_custom_shape_preset) { finish_custom_shape_definition(true); return; }
        if (action == Action::cancel_define_custom_shape_preset) { finish_custom_shape_definition(false); return; }
        if (pending_brush_definition) { status("Complete the brush name first"); return; }
        if (pending_pattern_definition) { status("Complete the pattern name first"); return; }
        if (pending_shape_definition) { status("Complete the shape name first"); return; }
        if (preset_migration_pending && (action == Action::define_brush_preset ||
            action == Action::define_pattern_preset || action == Action::define_custom_shape_preset ||
            action == Action::migrate_presets)) {
            status("Wait for preset migration to finish"); return;
        }
        if (action == Action::confirm_pixel_aspect_custom) { finish_custom_pixel_ratio(true); return; }
        if (action == Action::cancel_pixel_aspect_custom) { finish_custom_pixel_ratio(false); return; }
        if (action == Action::append_pixel_aspect_defaults) { finish_pixel_ratio_reset(PixelRatioSessionOperation::reset_append); return; }
        if (action == Action::replace_pixel_aspect_defaults) { finish_pixel_ratio_reset(PixelRatioSessionOperation::reset_replace); return; }
        if (action == Action::cancel_pixel_aspect_reset) { finish_pixel_ratio_reset(std::nullopt); return; }
        if (action == Action::confirm_image_duplicate) { finish_image_duplicate(true); return; }
        if (action == Action::cancel_image_duplicate) { finish_image_duplicate(false); return; }
        if (action == Action::confirm_document_replacement) { decide_document_replacement(true); return; }
        if (action == Action::cancel_document_replacement) { decide_document_replacement(false); return; }
        if (action == Action::save_before_close) { decide_document_close(ii::document::Decision::save); return; }
        if (action == Action::discard_before_close) { decide_document_close(ii::document::Decision::discard); return; }
        if (action == Action::cancel_close_document) { decide_document_close(ii::document::Decision::cancel); return; }
        if (action == Action::cancel_equalize || action == Action::equalize_selected_area ||
            action == Action::equalize_entire_layer) {
            const auto ticket=std::move(pending_equalize);
            pending_equalize.reset();
            if (main) main->equalize_selection_open.set(false);
            if (action==Action::cancel_equalize || !ticket) return;
            if (!test && !license.local_edits_allowed()) {
                status("Sign in to verify your Congregation license"); return;
            }
            const auto current=equalize_ticket();
            const bool interacting=placeholder || pending_document_effect || pending_save_replacement ||
                document_close_guard.pending || canvas.interaction_active() || canvas.crop_active() ||
                canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active();
            if (!current || !object_mask_ticket_is_current(*ticket,*current,interacting)) {
                status("The document, selection, frame or layer changed; request Equalize again"); return;
            }
            const auto target=action==Action::equalize_selected_area
                ? EqualizeTarget::selected_area : EqualizeTarget::entire_layer;
            result(current_artwork().equalize_image(target,static_cast<FrameIndex>(ticket->selection.frame)),
                   "Equalize applied");
            return;
        }
        if (pending_purge_all && (action == Action::copy_layer_style_command ||
            action == Action::paste_layer_style_command || action == Action::clear_layer_style_command)) {
            status("Complete the current purge decision first"); return;
        }
        if (pending_save_replacement) { status("Complete the current replacement decision first"); return; }
        if (pending_document_effect) { status("Complete the current document decision first"); return; }
        if (action==Action::sequence_render_effects || action==Action::sequence_render_work_area ||
            action==Action::sequence_render_selection || action==Action::sequence_render_audio || action==Action::sequence_delete_render_files ||
            action==Action::sequence_delete_work_area_render_files || action==Action::sequence_cancel_render) {
            perform_sequence_cache_action(action);return;
        }
        if (action==Action::toggle_sequence_timeline || action==Action::sequence_linked_selection ||
            action==Action::sequence_selection_follows || action==Action::sequence_show_through ||
            action==Action::sequence_add_edit || action==Action::sequence_add_edit_all ||
            action==Action::sequence_extend_edit || action==Action::sequence_close_gap ||
            action==Action::sequence_lift || action==Action::sequence_extract ||
            action==Action::sequence_make_subsequence || action==Action::sequence_set_work_start ||
            action==Action::sequence_set_work_end || action==Action::sequence_video_transition ||
            action==Action::sequence_audio_transition || action==Action::sequence_default_transitions ||
            action==Action::sequence_add_caption ||
            action==Action::sequence_split_caption || action==Action::sequence_next_caption ||
            action==Action::sequence_previous_caption || action==Action::sequence_show_caption_tracks ||
            action==Action::sequence_hide_caption_tracks || action==Action::sequence_show_targeted_caption_tracks ||
            action==Action::sequence_merge_captions) {
            perform_sequence_action(action);return;
        }
#endif
        if (action == Action::cancel_selection_resize) {
            pending_selection_resize.reset(); selection_resize_operation.reset(); selection_refinement_operation.reset();
#if CONGREGATION_DESKTOP_SEMANTIC
            pending_defringe_ticket.reset();
#endif
            if (main) main->selection_resize_open.set(false);
            return;
        }
#if CONGREGATION_DESKTOP_SEMANTIC
        if (action==Action::confirm_selection_resize && pending_defringe_ticket) {
            if (!main || !pending_selection_resize) return;
            if (!test && !license.local_edits_allowed()) {
                pending_defringe_ticket.reset();pending_selection_resize.reset();main->selection_resize_open.set(false);
                status("Sign in to verify your Congregation license");return;
            }
            const auto current=semantic_selection_ticket();
            if (!current || !defringe_available() ||
                !object_mask_ticket_is_current(*pending_defringe_ticket,{*current,current_artwork().selected()},
                                               semantic_selection_interacting())) {
                pending_defringe_ticket.reset();pending_selection_resize.reset();main->selection_resize_open.set(false);
                status("The document, frame or layer changed; request defringe again");return;
            }
            const auto value=main->selection_resize_radius.get();
            const auto first=value.find_first_not_of(" \t\r\n"),last=value.find_last_not_of(" \t\r\n");
            const auto parsed=first==std::string::npos ? std::optional<double>{} :
                ii::core::parse_decimal(std::string_view(value).substr(first,last-first+1));
            if (!parsed || !std::isfinite(*parsed) || *parsed<1 || *parsed>255 || std::floor(*parsed)!=*parsed) {
                main->selection_resize_error.set("Enter a whole number from 1 to 255 pixels");return;
            }
            const auto frame=static_cast<FrameIndex>(pending_defringe_ticket->selection.frame);
            if (!current_artwork().defringe_layer(static_cast<std::size_t>(*parsed),frame)) {
                main->selection_resize_error.set(current_artwork().error());return;
            }
            pending_defringe_ticket.reset();pending_selection_resize.reset();main->selection_resize_open.set(false);
            status("Layer edges defringed");return;
        }
#endif
        if (action == Action::confirm_selection_resize) {
            if (!main || !pending_selection_resize || (!selection_resize_operation && !selection_refinement_operation)) return;
            if (!test && !license.local_edits_allowed()) {
                pending_selection_resize.reset(); selection_resize_operation.reset(); selection_refinement_operation.reset();
                main->selection_resize_open.set(false);
                status("Sign in to verify your Congregation license"); return;
            }
            const bool interacting = placeholder || canvas.quick_mask_active() || canvas.interaction_active() ||
                                     canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active();
            if (!history_purge_request_is_current(*pending_selection_resize, current_artwork().recovery(),
                                                   current_artwork().history_generation(), interacting) || !current_artwork().has_selection()) {
                pending_selection_resize.reset(); selection_resize_operation.reset(); selection_refinement_operation.reset();
                main->selection_resize_open.set(false);
                status("The document or selection changed; request the operation again"); return;
            }
            const auto value=main->selection_resize_radius.get();
            const auto first=value.find_first_not_of(" \t\r\n");
            const auto last=value.find_last_not_of(" \t\r\n");
            const auto parsed=first==std::string::npos ? std::optional<double>{} :
                ii::core::parse_decimal(std::string_view(value).substr(first,last-first+1));
            const auto maximum=selection_refinement_operation==SelectionRefinement::Border ? 200 : 100;
            if (!parsed || !std::isfinite(*parsed) || *parsed<1 || *parsed>maximum || std::floor(*parsed)!=*parsed) {
                main->selection_resize_error.set(maximum==200 ? "Enter a whole number from 1 to 200 pixels"
                                                              : "Enter a whole number from 1 to 100 pixels"); return;
            }
            const auto amount=static_cast<std::uint32_t>(*parsed);
            const bool success=selection_refinement_operation
                ? current_artwork().refine_selection(*selection_refinement_operation,amount)
                : current_artwork().resize_selection(*selection_resize_operation,amount);
            if (!success) {
                main->selection_resize_error.set(current_artwork().error()); return;
            }
            const auto message=selection_refinement_operation
                ? (*selection_refinement_operation==SelectionRefinement::Border ? "Selection border created" : "Selection smoothed")
                : (*selection_resize_operation==SelectionResize::Expand ? "Selection expanded" : "Selection contracted");
            pending_selection_resize.reset(); selection_resize_operation.reset(); selection_refinement_operation.reset();
            main->selection_resize_open.set(false); status(message); return;
        }
        if (action == Action::cancel_selection_feather) {
            pending_selection_feather.reset();
            if (main) main->selection_feather_open.set(false);
            return;
        }
        if (action == Action::confirm_selection_feather) {
            if (!main || !pending_selection_feather) return;
            if (!test && !license.local_edits_allowed()) {
                pending_selection_feather.reset(); main->selection_feather_open.set(false);
                status("Sign in to verify your Congregation license"); return;
            }
            const bool interacting = placeholder || canvas.quick_mask_active() || canvas.interaction_active() ||
                                     canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active();
            if (!history_purge_request_is_current(*pending_selection_feather, current_artwork().recovery(),
                                                   current_artwork().history_generation(), interacting) || !current_artwork().has_selection()) {
                pending_selection_feather.reset(); main->selection_feather_open.set(false);
                status("The document or selection changed; request feather again"); return;
            }
            const auto value = main->selection_feather_radius.get();
            const auto first = value.find_first_not_of(" \t\r\n");
            const auto last = value.find_last_not_of(" \t\r\n");
            const auto parsed = first == std::string::npos ? std::optional<double>{} :
                ii::core::parse_decimal(std::string_view(value).substr(first, last-first+1));
            if (!parsed || !std::isfinite(*parsed) || *parsed < 0 || *parsed > 256) {
                main->selection_feather_error.set("Enter a radius from 0 to 256 pixels"); return;
            }
            if (!current_artwork().feather_selection(*parsed)) { main->selection_feather_error.set(current_artwork().error()); return; }
            pending_selection_feather.reset(); main->selection_feather_open.set(false);
            status("Selection feathered"); return;
        }
        if (action == Action::cancel_arbitrary_rotation) {
            pending_arbitrary_rotation.reset();
            if (main) main->arbitrary_rotation_open.set(false);
            return;
        }
        if (action == Action::confirm_arbitrary_rotation) {
            if (!main || !pending_arbitrary_rotation) return;
            if (!test && !license.local_edits_allowed()) {
                pending_arbitrary_rotation.reset(); main->arbitrary_rotation_open.set(false);
                status("Sign in to verify your Congregation license"); return;
            }
            const bool interacting = placeholder || canvas.quick_mask_active() || canvas.interaction_active() ||
                                     canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active();
            if (!history_purge_request_is_current(*pending_arbitrary_rotation, current_artwork().recovery(),
                                                   current_artwork().history_generation(), interacting)) {
                pending_arbitrary_rotation.reset(); main->arbitrary_rotation_open.set(false);
                status("The document or selection changed; request rotation again"); return;
            }
            const auto value = main->arbitrary_rotation_angle.get();
            const auto first = value.find_first_not_of(" \t\r\n");
            const auto last = value.find_last_not_of(" \t\r\n");
            const auto parsed = first == std::string::npos ? std::optional<double>{} :
                ii::core::parse_decimal(std::string_view(value).substr(first, last - first + 1));
            if (!parsed || !std::isfinite(*parsed) || std::abs(*parsed) > 359.99) {
                main->arbitrary_rotation_error.set("Enter an angle from -359.99 to 359.99 degrees"); return;
            }
            const double degrees = main->arbitrary_rotation_clockwise.get() ? *parsed : -*parsed;
            if (!current_artwork().rotate_canvas(degrees)) { main->arbitrary_rotation_error.set(current_artwork().error()); return; }
            pending_arbitrary_rotation.reset(); main->arbitrary_rotation_open.set(false);
            canvas.fit(); status("Canvas orientation changed"); return;
        }
        if (action == Action::cancel_purge_histories) {
            pending_history_purge.reset();
#if CONGREGATION_DESKTOP_DOCUMENTS
            pending_workspace_history_purge.reset();
#endif
            if (main) main->purge_histories_confirmation.set(false);
            return;
        }
        if (action == Action::confirm_purge_histories) {
#if CONGREGATION_DESKTOP_DOCUMENTS
            const auto ticket = std::exchange(pending_workspace_history_purge, std::nullopt);
#else
            const auto ticket = std::exchange(pending_history_purge, std::nullopt);
#endif
            if (main) main->purge_histories_confirmation.set(false);
            if (!ticket) return;
            if (!test && !license.local_edits_allowed()) {
                status("Sign in to verify your Congregation license");
                return;
            }
            const bool interacting = placeholder || canvas.quick_mask_active() || canvas.interaction_active() ||
                                     canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active();
#if CONGREGATION_DESKTOP_DOCUMENTS
            if (interacting) { status("Finish the current canvas interaction before purging histories"); return; }
            const auto purged = execute_workspace_history_purge(document_workspace, *ticket);
            if (!purged) { report_error(purged.error()); return; }
            status("Undo and redo histories purged for all open documents");
#else
            if (!history_purge_request_is_current(*ticket, current_artwork().recovery(), current_artwork().history_generation(), interacting)) {
                status("The document or history changed; request history purge again");
                return;
            }
            result(current_artwork().purge_histories(), "Undo and redo histories purged");
#endif
            return;
        }
        if (menu_action_respects_text_focus(action))
        {
            for (const auto& current :
                 {view->widgets().native(),
                  preferences_view ? preferences_view->widgets() : ii::gui::WidgetMount{}})
            {
                auto snapshots = current.snapshot();
                if (snapshots)
                    for (const auto& widget : *snapshots)
                        if (widget.focused && widget.text_input)
                        {
                            if (action == Action::cut) {
                                auto routed = route_text_cut(widget,
                                    [this](const ii::gui::ClipboardContent& content) {
                                        auto written = ii::gui::write_clipboard(content);
                                        if (written) (void)purge_clipboard_image(clipboard_image);
                                        return written;
                                    },
                                    [&](const ii::gui::WidgetInput& input) {
                                        return current.dispatch_input(input);
                                    });
                                if (!routed) report_error(routed.error().message);
                                return;
                            }
                            if (auto input = text_input_for_menu_action(action)) {
                                auto forwarded = current.dispatch_input(*input);
                                if (!forwarded) report_error(forwarded.error().message);
                            }
                            return;
                        }
            }
        }
        // Text controls have already received their own commands. Restrict
        // only operations which would otherwise treat group children as
        // independently selected rows; document and view actions still work.
        if (menu_action_requires_individual_layer_nodes(action)) {
            const auto nodes=current_artwork().selected_layer_nodes();
            if (nodes.size()>1 && std::ranges::any_of(nodes,[&](const auto& id) {
                    return current_artwork().document().relations.groups.find(id)!=nullptr;
                })) {status("Select individual layers or a single group for this command");return;}
        }
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (action == Action::purge_all) {
            if (!main || pending_purge_all) return;
            try {
                auto ticket = prepare_purge_all(document_workspace, purge_all_clipboard_identity(),
                    purge_all_interaction_active(), purge_all_decision_pending());
                if (!ticket) { report_error(ticket.error()); return; }
                pending_purge_all = std::move(*ticket);
                main->purge_all_confirmation.set(true);
            } catch (const std::exception& error) { report_error(error.what()); }
            return;
        }
#endif
        if (action == Action::quit)
        {
            good(app.quit());
            return;
        }
        if(action==Action::window_close || action==Action::window_minimize || action==Action::window_toggle_maximize) {
            auto window=host;
            if(!window){report_error("Window is unavailable");return;}
            auto outcome=action==Action::window_close ? window->request_close() :
                window->window_action(action==Action::window_minimize ? ii::gui::WindowAction::minimize : ii::gui::WindowAction::toggle_maximize);
            if(!outcome)report_error(outcome.error().message);
            return;
        }
        if (action == Action::preferences)
        {
            open_preferences();
            return;
        }
        if (action == Action::toggle_rulers)
        {
            // The registry resolves the same command for menu and shortcut; the host owns execution.
            const auto resolution = resolve_rulers_menu(command_registry, main != nullptr);
            if (resolution.status == ii::command::Status::ok && resolution.matches.size() == 1 &&
                resolution.matches.front().target == "main-editor") main->choose_tool_rulers();
            return;
        }
        if (action == Action::toggle_grid)
        {
            if (main) main->toggle_grid();
            return;
        }
        if (action == Action::toggle_snap || action == Action::snap_to_grid ||
            action == Action::snap_to_document_bounds || action == Action::snap_to_layers || action == Action::snap_to_slices || action == Action::snap_to_guides ||
            action == Action::snap_to_all || action == Action::snap_to_none)
        {
            if (!main) return;
            const auto operation = action == Action::toggle_snap ? SnapSettingsAction::toggle :
                action == Action::snap_to_grid ? SnapSettingsAction::grid :
                action == Action::snap_to_layers ? SnapSettingsAction::layers :
                action == Action::snap_to_slices ? SnapSettingsAction::slices :
                action == Action::snap_to_guides ? SnapSettingsAction::guides :
                action == Action::snap_to_all ? SnapSettingsAction::all :
                action == Action::snap_to_document_bounds ? SnapSettingsAction::document_bounds : SnapSettingsAction::none;
            const auto next = update_snap_settings({main->snap_settings.get(), operation,
                main->grid_visible.get() && main->extras_visible.get(),
#if CONGREGATION_LAYER_SLICE_API
                !placeholder && !current_artwork().recovery().empty() &&
                    current_artwork().document().canvasMode==CanvasMode::Finite,
                !placeholder && !current_artwork().recovery().empty()
#else
                false, false
#endif
                });
            if (!next) { status(std::string(next.error())); return; }
            main->snap_settings.set(*next);
            return;
        }
#if CONGREGATION_DESKTOP_DOCUMENTS
        const auto requested_proof_mode=proof_mode_for_action(action);
        if (requested_proof_mode || action==Action::toggle_proof_colors ||
            action==Action::toggle_gamut_warning)
        {
            if (!main || !proof_resources || placeholder || mobile_storage_pending || pending_document_effect ||
                pending_save_replacement || pending_equalize) {
                status("A document and valid proof resources are required"); return;
            }
            bool proof=main->proof_colors.get(),gamut=main->gamut_warning.get();
            auto mode=main->proof_mode.get();
            if (requested_proof_mode) {
                if (*requested_proof_mode==ProofMode::legacy_mac_rgb && proof_resources->policy.legacy_mac_gamma<=0) {
                    status("The legacy Macintosh RGB proof is unavailable");return;
                }
                proof=true;
                mode=*requested_proof_mode;
            }
            else if (action==Action::toggle_proof_colors) proof=!proof;
            else gamut=!gamut;
            if (proof && proof_mode_requires_rgb_numbers(mode) && !proof_rgb_available()) {
                status("This RGB proof is unavailable for CMYK or Lab documents");return;
            }
            if (proof && mode==ProofMode::monitor_rgb && !monitor_profile) {
                status("The current display ICC profile is unavailable");return;
            }
            std::optional<ProofPreviewSettings> next;
            if (proof || gamut) {
                next=proof_resources->settings;
                next->proof_colors=proof;next->gamut_warning=gamut;
                next->mode=mode;
                if (mode==ProofMode::monitor_rgb) next->monitor_profile=monitor_profile;
                if (mode==ProofMode::protanopia) next->vision_matrix=proof_resources->policy.protanopia_matrix;
                else if (mode==ProofMode::deuteranopia) next->vision_matrix=proof_resources->policy.deuteranopia_matrix;
            }
            const auto applied=canvas.set_proof_preview(std::move(next));
            if (!applied) { report_error(applied.error()); return; }
            main->proof_colors.set(proof);main->gamut_warning.set(gamut);main->proof_mode.set(mode);
            prepare_global_menu();
            const auto weak=weak_from_this();
            configure_proof_preview_menu(global_menu_items,[weak](Action selected) {
                if (auto owner=weak.lock();owner && !owner->closed) owner->act(selected);
            },{true,proof,gamut,mode,proof_resources->policy.legacy_mac_gamma>0,proof_rgb_available(),bool(monitor_profile)});
            main->global_menu.replace(global_menu_items);
            if (host) install_menu();
            if (action==Action::toggle_gamut_warning) status(gamut ? "Gamut warning enabled" : "Gamut warning disabled");
            else {
                const auto label=mode==ProofMode::working_cmyk ? proof_resources->policy.proof_label :
                    std::string(proof_mode_label(mode));
                status(proof ? "Proof colors enabled: "+label : "Proof colors disabled");
            }
            return;
        }
#endif
        if (action == Action::view_flip_horizontal)
        {
            if (main) main->view_flipped.set(!main->view_flipped.get());
            return;
        }
        if (action == Action::toggle_pattern_preview)
        {
            if (main && !placeholder) main->pattern_preview.set(!main->pattern_preview.get());
            return;
        }
        if (action == Action::toggle_pixel_aspect_correction)
        {
            if (main) main->pixel_aspect_correction.set(!main->pixel_aspect_correction.get());
            return;
        }
        if (action == Action::toggle_extras)
        {
            if (main) main->extras_visible.set(!main->extras_visible.get());
            return;
        }
        if (action==Action::show_all_extras || action==Action::show_no_extras) {
            if (!main || canvas.interaction_active()) return;
            const bool visible=action==Action::show_all_extras;
            main->layer_edges_visible.set(visible);
            main->selection_edges_visible.set(visible);
            main->target_path_visible.set(visible);
            main->document_notes_visible.set(visible);
            main->artboard_names_visible.set(visible);
            main->smart_guides_visible.set(visible);
            main->count_visible.set(visible);
            main->grid_visible.set(visible);
            main->pixel_grid_visible.set(visible);
            main->slices_visible.set(visible);
            main->canvas_guides_visible.set(visible);
            main->artboard_guides_visible.set(visible);
            main->guides_visible.set(visible);
            main->extras_visible.set(visible);
            return;
        }
        if (action==Action::toggle_layer_edges || action==Action::toggle_pixel_grid) {
            if (main) {
                auto& property=action==Action::toggle_layer_edges ? main->layer_edges_visible : main->pixel_grid_visible;
                const bool visible=!property.get();
                if (visible && !main->extras_visible.get()) main->extras_visible.set(true);
                property.set(visible);
            }
            return;
        }
#if CONGREGATION_LAYER_SLICE_API
        if (action==Action::toggle_artboard_names || action==Action::toggle_smart_guides) {
            if (main && !canvas.interaction_active()) {
                auto& property=action==Action::toggle_artboard_names ? main->artboard_names_visible : main->smart_guides_visible;
                const bool visible=!property.get();
                if (visible) main->extras_visible.set(true);
                property.set(visible);
            }
            return;
        }
        if (action==Action::toggle_count) {
            if (main && !canvas.interaction_active()) {
                const bool visible=!main->count_visible.get();
                if (visible) main->extras_visible.set(true);
                main->count_visible.set(visible);
            }
            return;
        }
        if (action==Action::toggle_document_notes) {
            if (main && !canvas.interaction_active()) {
                const bool visible=!main->document_notes_visible.get();
                if (visible) main->extras_visible.set(true);
                main->document_notes_visible.set(visible);
            }
            return;
        }
        if (action==Action::toggle_canvas_guides || action==Action::toggle_artboard_guides) {
            if (main && !canvas.interaction_active()) {
                auto& property=action==Action::toggle_canvas_guides ? main->canvas_guides_visible : main->artboard_guides_visible;
                const bool visible=!property.get();
                if (visible) {main->extras_visible.set(true);main->guides_visible.set(true);}
                property.set(visible);
            }
            return;
        }
        if (action==Action::toggle_slice_lock) {
            if (main && !placeholder && !current_artwork().recovery().empty() && !canvas.interaction_active())
                main->slices_locked.set(!main->slices_locked.get());
            return;
        }
        if (action == Action::toggle_guides || action == Action::toggle_guide_lock) {
            if (main && !placeholder && !current_artwork().recovery().empty() && !canvas.interaction_active()) {
                if (action==Action::toggle_guides) {
                    const bool visible=!main->guides_visible.get();
                    if (visible && !main->extras_visible.get()) main->extras_visible.set(true);
                    if (visible && !main->canvas_guides_visible.get() && !main->artboard_guides_visible.get()) {
                        main->canvas_guides_visible.set(true);main->artboard_guides_visible.set(true);
                    }
                    main->guides_visible.set(visible);
                } else main->guides_locked.set(!main->guides_locked.get());
            }
            return;
        }
        if (action == Action::toggle_slices)
        {
            if (main && !placeholder && current_artwork().document().canvasMode==CanvasMode::Finite) {
                const bool visible=!main->slices_visible.get();
                if (visible && !main->extras_visible.get()) main->extras_visible.set(true);
                main->slices_visible.set(visible);
            }
            return;
        }
#endif
        if (action == Action::toggle_selection_edges)
        {
            if (main) {
                const bool visible = !main->selection_edges_visible.get();
                if (visible && !main->extras_visible.get()) main->extras_visible.set(true);
                main->selection_edges_visible.set(visible);
            }
            return;
        }
#if CONGREGATION_LAYER_SLICE_API
        if (action==Action::toggle_target_path) {
            if (main) {
                const bool visible=!main->target_path_visible.get();
                if (visible && !main->extras_visible.get()) main->extras_visible.set(true);
                main->target_path_visible.set(visible);
            }
            return;
        }
#endif
        if (action == Action::isolate_layers)
        {
            if (!main || placeholder) return;
            const bool enabled = main->isolated_layer_filter.get();
            if (!enabled && !iiSharedCanvas::findLayer(current_artwork().document(), current_artwork().selected())) {
                status("Select a layer before isolating layers");
                return;
            }
            if (!enabled) {
                main->layer_name_search_active.set(false);
                main->layer_name_search_query.set(std::string{});
            }
            main->isolated_layer_filter.set(!enabled);
            return;
        }
        if (action == Action::find_layers)
        {
            if (!main || placeholder) return;
            main->isolated_layer_filter.set(false);
            main->layer_name_search_active.set(true);
            main->layer_name_search_focus.set(main->layer_name_search_focus.get() + 1);
            return;
        }
        if(action==Action::forget_license) { license.forget(); return; }
        if (action == Action::profile)
        {
            license.open_society();
            return;
        }
        // Releasing app-owned clipboard memory never edits a document and is
        // safe even while a text field or quick mask owns interaction.
        if (action == Action::purge_clipboard) {
            const auto released = purge_clipboard_image(clipboard_image);
            const bool style_released = copied_layer_style.has_value();
            copied_layer_style.reset();
            refresh_layer_menus();
            status(released || style_released ? "Copied content memory cleared" : "No copied content memory to clear");
            return;
        }
        if (!test && !license.local_edits_allowed())
        {
            status("Sign in to verify your Congregation license");
            return;
        }
        if (!test && !license.licensed && (action==Action::host_session || action==Action::join_session)) {
            status("Wait for license verification before sharing a canvas");
            return;
        }
        if(mobile_storage_pending && (action==Action::new_document || action==Action::create_canvas || action==Action::open)) {
            status("Preparing Society storage…");
            return;
        }
        if (placeholder && action != Action::new_document && action != Action::create_canvas &&
            action != Action::cancel_canvas && action != Action::open) {
            status(storage_error);
            return;
        }
        if (action == Action::toggle_quick_mask) {
            if (main) main->choose_tool_quick_mask();
            return;
        }
        if (canvas.quick_mask_active() && !quick_mask_allows_action(action)) {
            status("Apply or cancel quick mask before editing the document");
            return;
        }
#if CONGREGATION_DESKTOP_SEMANTIC
        if (action == Action::mask_all_objects) {start_object_masking();return;}
        if (action==Action::defringe_layer) {
            if (!main || !defringe_available()) {status("Select one editable bitmap layer before defringing");return;}
            const auto ticket=semantic_selection_ticket();
            if (!ticket) {status("Open a document before defringing");return;}
            if (!main->selection_resize_open.get()) {
                pending_selection_resize=HistoryPurgeTicket{current_artwork().recovery(),current_artwork().history_generation()};
                pending_defringe_ticket=ObjectMaskTicket{*ticket,current_artwork().selected()};
                selection_resize_operation.reset();selection_refinement_operation.reset();
                main->selection_resize_sheet_title.set("Defringe");
                main->selection_resize_input_accessibility.set("Defringe width in pixels");
                main->selection_resize_title.set("Width");main->selection_resize_radius.set("1");
                main->selection_resize_error.set("");main->selection_resize_open.set(true);
            }
            return;
        }
        if (action == Action::select_subject || action == Action::select_sky) {
            start_semantic_selection(action == Action::select_subject ? SemanticSelectionKind::subject : SemanticSelectionKind::sky);
            return;
        }
#endif
        if (action == Action::expand_selection || action == Action::contract_selection ||
            action == Action::border_selection || action == Action::smooth_selection) {
            if (!main) { status("The editor is unavailable"); return; }
            if (!current_artwork().has_selection()) { status("Make a pixel selection before resizing it"); return; }
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before resizing the selection"); return;
            }
            if (!main->selection_resize_open.get()) {
                pending_selection_resize=HistoryPurgeTicket{current_artwork().recovery(),current_artwork().history_generation()};
                selection_resize_operation.reset(); selection_refinement_operation.reset();
                main->selection_resize_sheet_title.set("Modify Selection");
                main->selection_resize_input_accessibility.set("Selection distance in pixels");
                if (action==Action::expand_selection || action==Action::contract_selection)
                    selection_resize_operation=action==Action::expand_selection ? SelectionResize::Expand : SelectionResize::Contract;
                else selection_refinement_operation=action==Action::border_selection ? SelectionRefinement::Border : SelectionRefinement::Smooth;
                main->selection_resize_title.set(action==Action::expand_selection ? "Expand Selection" :
                    action==Action::contract_selection ? "Contract Selection" :
                    action==Action::border_selection ? "Border Selection" : "Smooth Selection");
                main->selection_resize_radius.set("1"); main->selection_resize_error.set("");
                main->selection_resize_open.set(true);
            }
            return;
        }
        if (action == Action::feather_selection) {
            if (!main) { status("The editor is unavailable"); return; }
            if (!current_artwork().has_selection()) { status("Make a pixel selection before feathering"); return; }
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before feathering"); return;
            }
            if (!main->selection_feather_open.get()) {
                pending_selection_feather = HistoryPurgeTicket{current_artwork().recovery(), current_artwork().history_generation()};
                main->selection_feather_radius.set("1"); main->selection_feather_error.set("");
                main->selection_feather_open.set(true);
            }
            return;
        }
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (action==Action::script_delete_empty_layers) {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active() ||
                pending_document_effect || pending_save_replacement || timeline_model->sequence.get().active) {
                status("Finish the current interaction before cleaning empty layers");return;
            }
#if CONGREGATION_LAYER_SLICE_API
            result(current_artwork().delete_empty_layers(empty_layer_cleanup_limits(current_artwork().history_budget())),"Empty layers removed");
#endif
            return;
        }
        if (action==Action::script_flatten_layer_effects || action==Action::script_flatten_masks) {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active() ||
                pending_document_effect || pending_save_replacement || timeline_model->sequence.get().active) {
                status("Finish the current interaction before flattening layer appearance");return;
            }
#if CONGREGATION_LAYER_SLICE_API
            const auto kind=action==Action::script_flatten_masks ? iiSharedCanvas::AppearanceBakeKind::Masks :
                iiSharedCanvas::AppearanceBakeKind::Effects;
            const auto skipped=current_artwork().flatten_layer_appearance(kind,appearance_bake_limits(current_artwork().history_budget()));
            if (!skipped) result(false);
            else {
                auto message=action==Action::script_flatten_masks ? std::string("Layer masks flattened") : std::string("Layer effects flattened");
                if (*skipped) message+="; "+std::to_string(*skipped)+" locked layer(s) skipped";
                status(std::move(message));
            }
#endif
            return;
        }
        if (action==Action::measurement_scale_default || action==Action::measurement_scale_catalog_apply) {
            std::optional<iiSharedCanvas::DocumentMeasurementScale> selected_scale;
            if (action==Action::measurement_scale_catalog_apply) {
                const auto id=std::exchange(pending_measurement_scale_selection,std::nullopt);
                if (!id) return;
                const auto selected=std::ranges::find(measurement_scales.entries,*id,&MeasurementScalePreset::id);
                if (!measurement_scales.loaded || selected==measurement_scales.entries.end()) {
                    status("The measurement scale is no longer available");return;
                }
                selected_scale=selected->scale;
            }
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before changing measurement scale");return;
            }
            result(current_artwork().set_measurement_scale(std::move(selected_scale)),"Measurement scale changed");
            return;
        }
        if (action == Action::pixel_aspect_catalog_apply) {
            const auto identity = std::exchange(pending_pixel_ratio_selection, std::nullopt);
            if (!identity) return;
            const auto& choices = pixel_ratios.loaded ? pixel_ratios.entries : pixel_ratios.defaults;
            const auto selected = std::ranges::find(choices, *identity, &PixelRatioEntry::id);
            if (selected == choices.end()) { status("The pixel ratio is no longer available"); return; }
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before changing pixel aspect ratio"); return;
            }
            result(current_artwork().set_pixel_aspect_ratio({selected->numerator, selected->denominator}), "Pixel aspect ratio changed");
            return;
        }
#endif
        if (const auto ratio = pixel_aspect_ratio_for_action(action)) {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before changing pixel aspect ratio");
                return;
            }
            result(current_artwork().set_pixel_aspect_ratio(*ratio), "Pixel aspect ratio changed");
            return;
        }
        if (const auto layout = layer_layout_command_for_action(action)) {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before arranging layers"); return;
            }
            result(current_artwork().layout_selected_layers(*layout, static_cast<FrameIndex>(timeline_model->frame()),
                                                            selected_group));
            return;
        }
#if CONGREGATION_LAYER_SLICE_API
        if (action==Action::clear_guides || action==Action::clear_selected_guides ||
            action==Action::clear_artboard_guides || action==Action::clear_canvas_guides ||
            action==Action::new_guides_from_shape) {
            if (!main || canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() ||
                canvas.quick_mask_active() || current_artwork().stroke_active()
#if CONGREGATION_DESKTOP_DOCUMENTS
                || pending_document_effect || pending_save_replacement || pending_equalize || timeline_model->sequence.get().active
#endif
                ) {status("Finish the current interaction before editing guides");return;}
            const auto revision=current_artwork().revision();
            constexpr auto maximum=SerializationLimits{}.maximumGuides;
            if (action==Action::new_guides_from_shape) {
                if (!selected_group.empty()) {status("Select one visible layer");return;}
                result(current_artwork().new_guides_from_selected_layer(static_cast<FrameIndex>(editing_frame()),
                    "guide-shape-"+std::to_string(revision),64ULL*1024*1024,maximum),"Guides created from layer");
                canvas.render();publish_guide_menu();return;
            }
            GuideRequest request;request.maximum_guides=maximum;
            std::vector<std::string> ids;
            if (action==Action::clear_guides) request.operation=GuideOperation::clear_all;
            else if (action==Action::clear_canvas_guides) request.operation=GuideOperation::clear_canvas;
            else if (action==Action::clear_selected_guides) {
                request.operation=GuideOperation::remove;ids=canvas.selected_guides();request.ids=ids;
            } else {
                request.operation=GuideOperation::clear_artboard;
                const auto* layer=findLayer(current_artwork().document(),current_artwork().selected());
                request.artboard=layer ? layerProperties(*layer).artboardId.value_or(std::string{}) : std::string{};
            }
            if (apply_guide_request(request,revision)) {
                if (action==Action::clear_selected_guides || action==Action::clear_guides) canvas.clear_guide_selection();
                status("Guides cleared");
            }
            return;
        }
        if (action == Action::new_layer_based_slice || action == Action::clear_slices) {
            const bool idle=!canvas.interaction_active() && !canvas.crop_active() && !canvas.polygon_active() &&
                !canvas.quick_mask_active() && !current_artwork().stroke_active()
#if CONGREGATION_DESKTOP_DOCUMENTS
                && !pending_document_effect && !pending_save_replacement && !pending_equalize
#endif
                ;
            const auto budget=layer_slice_work_budget(current_artwork().history_budget());
            const auto state=layer_slice_menu_state(current_artwork().document(),current_artwork().selected_layers(),
                current_artwork().layer_mask_selected() || !selected_group.empty(),idle,
                !placeholder && !mobile_storage_pending && !current_artwork().recovery().empty(),budget.maximum_slices,
                main && main->slices_locked.get());
            if (action==Action::clear_slices) {
                if (!state.clear) { status("No editable slices are available"); return; }
                result(current_artwork().clear_layer_slices(),"Slices cleared");
            } else {
                if (!state.create) { status("Select one layer without an existing slice"); return; }
                const auto id=next_layer_slice_identity(current_artwork().document(),budget.maximum_slices);
                if (!id) { status("Cannot allocate a slice identity"); return; }
                result(current_artwork().new_layer_based_slice(*id,budget),"Layer-based slice created");
            }
            return;
        }
#endif
        if (action == Action::group_layers || action == Action::ungroup_layers) {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before editing groups"); return;
            }
            const auto state = layer_node_group_menu_state(current_artwork().document(), current_artwork().selected_layer_nodes(),
                                                       selected_group, current_artwork().layer_mask_selected(),bool(main));
            if (action == Action::group_layers) {
                if (!state.group) { status("Select compatible layers to group"); return; }
                const auto identity = next_layer_group_identity(current_artwork().document());
                const bool grouped = current_artwork().group_selected_layers(identity.id, identity.name);
                result(grouped, "Layers grouped");
                if (grouped) {
                    if (current_artwork().select_layer_nodes({identity.id},identity.id))
                        set_selected_group(identity.id);
                    else report_error(current_artwork().error());
                }
            } else {
                if (!state.ungroup) { status("Select a compatible group to ungroup"); return; }
                const auto groups=current_artwork().selected_layer_nodes();
                const bool needs_discard=std::ranges::any_of(groups,[&](const auto& id) {
                    return !plan_layer_node_ungroup(current_artwork().document(),id,false,true);
                });
                if (needs_discard) {
                    if (!main) {status("Cannot confirm removal of the group properties");return;}
                    auto& artwork=current_artwork();
                    pending_ungroup_discard=UngroupDiscardTicket{artwork.recovery(),groups,artwork.revision(),artwork.history_generation()};
                    main->ungroup_discard_confirmation.set(true);return;
                }
                const bool ungrouped = current_artwork().ungroup_layers(groups,false,true);
                result(ungrouped, "Layers ungrouped");
                if (ungrouped) set_selected_group({});
            }
            return;
        }
        if (action == Action::link_layers || action == Action::select_linked_layers) {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before editing layer links"); return;
            }
            const auto state = layer_link_menu_state(current_artwork().document(), current_artwork().selected_layer_nodes());
            if (action == Action::select_linked_layers) {
                if (!state.selectable) { status("Select a linked layer first"); return; }
                const bool selected=current_artwork().select_linked_layers();
                result(selected);
                if (selected) {
                    const auto nodes=current_artwork().selected_layer_nodes();
                    set_selected_group(nodes.size()==1 && current_artwork().document().relations.groups.find(nodes.front())
                                           ? nodes.front() : std::string{});
                    refresh_layer_menus();
                }
            } else {
                if (!state.enabled) { status("Select at least two layers to link"); return; }
                result(current_artwork().set_selected_layers_linked(!state.unlink),
                       state.unlink ? "Layers unlinked" : "Layers linked");
            }
            return;
        }
        const std::map<Action, const char*> active_tools{{Action::brush, "brush"},
                                                         {Action::eraser, "eraser"},
                                                         {Action::fill, "paint-bucket"},
                                                         {Action::select, "move"},
                                                         {Action::pan, "hand"},
                                                         {Action::zoom_tool, "imagezoomIn"},
                                                         {Action::eyedropper, "color-picker"},
                                                         {Action::text, "area-text"},
                                                         {Action::rectangle, "rectangle"},
                                                         {Action::ellipse, "ellipse"},
                                                         {Action::triangle, "triangle"}};
        if (main)
            if (const auto tool = active_tools.find(action); tool != active_tools.end())
            {
                if (canvas.airbrush_active()) canvas.cancel_airbrush_stroke();
                if (canvas.polygon_active() || canvas.crop_active()) canvas.cancel_interaction();
                main->selected_tool.set(tool->second);
                apply_brush(*main);
            }
        switch (action)
        {
#if CONGREGATION_DESKTOP_DOCUMENTS
        case Action::crop_and_straighten_photos:
            split_scanned_photo_documents();break;
        case Action::script_browse:
            request_script();break;
        case Action::import_document_notes:
            request_document_note_import();break;
        case Action::scene_3d_import:
            request_scene_3d_import();break;
        case Action::scene_3d_postcard:
            create_scene_3d_postcard();break;
        case Action::scene_3d_tiled_painting:
            create_scene_3d_postcard(true);break;
        case Action::scene_3d_extrude_layer:
            create_scene_3d_extrusion(Scene3DExtrusionKind::layer);break;
        case Action::scene_3d_extrude_path:
            create_scene_3d_extrusion(Scene3DExtrusionKind::path);break;
        case Action::scene_3d_extrude_selection:
            create_scene_3d_extrusion(Scene3DExtrusionKind::selection);break;
        case Action::scene_3d_merge:
            merge_scene_3d_layers();break;
        case Action::scene_3d_group_all:
        case Action::scene_3d_group:
        case Action::scene_3d_ground:
        case Action::scene_3d_pack:
        case Action::scene_3d_split_extrusion:
        case Action::scene_3d_unify:
        case Action::scene_3d_render:
        {
            const auto ticket=scene_3d_ticket(true);
            if (!ticket) {status("Select an unlocked 3D layer and finish the current interaction");break;}
            const auto operation=action==Action::scene_3d_group_all ? Scene3DOperation::group_all :
                action==Action::scene_3d_group ? Scene3DOperation::group : action==Action::scene_3d_ground ? Scene3DOperation::ground :
                action==Action::scene_3d_pack ? Scene3DOperation::pack :
                action==Action::scene_3d_split_extrusion ? Scene3DOperation::split :
                action==Action::scene_3d_unify ? Scene3DOperation::unify : Scene3DOperation::render;
            if ((operation==Scene3DOperation::group || operation==Scene3DOperation::ground ||
                 operation==Scene3DOperation::pack || operation==Scene3DOperation::split) &&
                (scene_3d_inspected!=std::optional{scene_3d_key(*ticket)} || scene_3d_selection.empty())) {
                status("Select 3D objects from the 3D menu first");break;
            }
            std::vector<ii::scene3d::Id> selected(scene_3d_selection.begin(),scene_3d_selection.end());
            start_scene_3d_job(*ticket,operation,{},std::move(selected));
            break;
        }
        case Action::scene_3d_rasterize:
            if (!scene_3d_ticket(true)) status("Select an unlocked 3D layer first");
            else result(current_artwork().rasterize_selected_scene_3d(),"3D layer rasterized");
            break;
        case Action::scene_3d_make_work_path:
            create_scene_3d_work_path();
            break;
        case Action::scene_3d_select_paintable:
            select_scene_3d_paintable();
            break;
#endif
#if CONGREGATION_DESKTOP_PRINT
        case Action::print_one_copy:
            start_print_one_copy();break;
#endif
        case Action::save_tool_settings:
            if (const auto saved=save_tool_preferences(); saved)
                status("Tool settings saved");
            else
                report_error("Could not save tool settings: " + saved.error());
            break;
        case Action::purge_video_cache: {
            if (!main) { status("The editor is unavailable"); break; }
            const auto& document = current_artwork();
            const auto removed = canvas.purge_video_cache(document.document(), document.stroke_active());
            if (!removed) status("Finish the current canvas interaction before purging the video cache");
            else if (*removed == 0) status("No video preview cache to purge");
            else status("Video preview cache purged");
            break;
        }
        case Action::purge_histories:
            if (!main) { status("The editor is unavailable"); break; }
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before purging histories");
                break;
            }
            if (!main->purge_histories_confirmation.get()) {
#if CONGREGATION_DESKTOP_DOCUMENTS
                auto ticket = prepare_workspace_history_purge(document_workspace);
                if (!ticket) { report_error(ticket.error()); break; }
                if (!ticket->any_history) { status("No histories to purge"); break; }
                pending_workspace_history_purge = std::move(*ticket);
#else
                if (!current_artwork().can_undo() && !current_artwork().can_redo()) { status("No histories to purge"); break; }
                pending_history_purge = HistoryPurgeTicket{current_artwork().recovery(), current_artwork().history_generation()};
#endif
                main->purge_histories_confirmation.set(true);
            }
            break;
        case Action::choose_texture:
        {
            ii::gui::FileDialogOptions options;
            options.title = "Choose brush texture";
            options.filters = {{"Images", {"png", "jpg", "jpeg", "bmp", "webp", "tif", "tiff"}}};
            auto weak = weak_from_this();
            good(host->choose_file(std::move(options), [weak](auto result) {
                if (auto p = weak.lock(); p && result && !result->canceled && !result->paths.empty() && p->main) {
                    try {
                        auto path = native_path(result->paths[0]);
                        auto bytes = iiFileProvider::native::File::read(path, 64 * 1024 * 1024);
                        auto image = take(ii::image::to_srgb(take(ii::image::decode(
                            {reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()}))));
                        std::vector<std::uint8_t> mask(std::size_t(image.width) * image.height);
                        for (std::size_t i = 0; i < mask.size(); ++i) {
                            const auto* px = image.rgba.data() + 4 * i;
                            mask[i] = std::uint8_t(((std::uint32_t(px[0])*54 + std::uint32_t(px[1])*183 + std::uint32_t(px[2])*19) * px[3]) / (256 * 255));
                        }
                        p->main->parameters->set_texture(path_text(path.filename()), image.width, image.height, std::move(mask));
                        p->apply_brush(*p->main);
                        p->status("Brush texture loaded");
                    } catch (const std::exception& error) { p->report_error(error.what()); }
                }
            }));
            break;
        }
        case Action::choose_asset_library:
            choose_asset_library();
            break;
        case Action::open_asset_library:
        {
            auto opened = ii::gui::open_external_url("society://storage/asset-library");
            if (!opened)
                status("Choose the Society Asset Library folder to browse local assets");
            break;
        }
        case Action::close_notice:
            if (auto notice = view->widgets().find("status-notice")) (void)notice->close_popup();
            error_notifications.dismiss();
            present_error();
            break;
        case Action::toggle_layer_visibility:
            result(current_artwork().toggle_selected_layer_nodes_visible());
            break;
        case Action::open_join:
            if(preferences_view) {
                auto mount=preferences_view->widgets();auto anchor=take(mount.find("join-session"));
                good(take(mount.find("join-popup")).open_for(anchor,0,take(anchor.snapshot()).bounds.height));
            }
            break;
        case Action::general_tab: case Action::profile_tab: case Action::members_tab:
            preference_tab(action);break;
        case Action::open_avatar:
            if(preferences_view) {
                auto mount = preferences_view->widgets();
                auto anchor = take(mount.find("profile-image"));
                good(take(mount.find("avatar-menu")).open_for(anchor, 0, take(anchor.snapshot()).bounds.height));
            }
            break;
        case Action::size_minus: main->set_brush_size(std::max(1.,main->brush_size.get()-1));break;
        case Action::size_plus:
            main->set_brush_size(std::min(main->brush_size_limit.get(), main->brush_size.get() + 1));
            break;
        case Action::open_shapes: popup("shape-menu","shape");break;
        case Action::zoom_tool: canvas.tool="zoom";break;
        case Action::presentation:
            canvas.presentation=!canvas.presentation;
            canvas.refresh_pointer();
            main->chrome_visible.set(!canvas.presentation);
            good(host->window_action(ii::gui::WindowAction::toggle_fullscreen));
            break;
        case Action::remove_member:
            if (session.state != CanvasSession::State::hosting || selected_member.empty() ||
                !session.remove(selected_member))
                status("Select a connected member while hosting this canvas");
            break;
        case Action::eyedropper:
            canvas.tool = "eyedropper";
            good(take(view->widgets().find("color-popup")).close_popup());
            status("Click the canvas to sample a color");
            break;
        case Action::open_color:
        {
            auto mount = view->widgets();
            auto anchor = take(mount.find("brush-color"));
            good(open_scoped_popup_for(take(mount.find("root")), take(mount.find("color-popup")),
                                      anchor, 0, take(anchor.snapshot()).bounds.height));
            break;
        }
        case Action::close_color:
            good(take(view->widgets().find("color-popup")).close_popup());
            break;
        case Action::new_document:
            open_setup();
            break;
        case Action::add_canvas:
            open_setup(true);
            break;
        case Action::cancel_canvas:
            if (setup_host)
                good(setup_host->request_close());
            break;
        case Action::create_canvas:
        {
            if (!setup)
                break;
            const auto definition = setup->specification();
            if (!definition) { setup->creation_error(definition.error()); break; }
            if (setup_add_canvas) {
                if (setup_target_document != current_artwork().recovery()) {
                    setup->creation_error("The active document changed. Reopen Add canvas for the current document.");
                    break;
                }
                if (!current_artwork().add_canvas(*definition)) { setup->creation_error(current_artwork().error()); break; }
            } else {
#if CONGREGATION_DESKTOP_DOCUMENTS
                if (!prepare_empty_document_window() || session.state != CanvasSession::State::idle ||
                    canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() ||
                    canvas.quick_mask_active() || current_artwork().stroke_active()) {
                    setup->creation_error("Finish the current interaction or collaboration first");
                    break;
                }
                if (execute_document_workspace(document_workspace, {}).session.effect.kind != ii::document::EffectKind::none) {
                    setup->creation_error("Complete the current document decision first");
                    break;
                }
                auto owner = std::make_unique<Artwork>(directory / "recovery");
                bool created = false;
                if (test || society_recovery!=SocietyRecoveryPhase::connected) created = owner->create(*definition);
                else {
                    const auto files = society_files();
                    created = files ? owner->create_in_society(*definition, *files) : owner->create(*definition);
                }
                if (!created) { setup->creation_error(owner->error()); break; }
                WorkspaceRequest request;
                request.operation = WorkspaceOperation::adopt;
                request.id = allocate_document_id();
                request.adopted_artwork = &owner;
                request.adopted_dirty = true;
                auto opened = transition_document(request);
                if (!opened.error.empty() || opened.session.status != ii::document::Status::ok) {
                    setup->creation_error(opened.error.empty() ? "Cannot open the new document" : opened.error);
                    break;
                }
#else
                if (test) {
                    if (!current_artwork().create(*definition)) { setup->creation_error(current_artwork().error()); break; }
                } else {
                const auto files = society_files();
                if (!files) { setup->creation_error(files.error()); break; }
                if (!current_artwork().create_in_society(*definition, *files)) { setup->creation_error(current_artwork().error()); break; }
                }
#endif
            }
            placeholder = false;
            startup_pending = false;
            canvas.fit();
            good(setup_host->request_close());
            break;
        }
        case Action::choose_profile:
        {
            ii::gui::FileDialogOptions options;
            options.title = "Choose profile photo";
            options.filters = {{"Images", {"png", "jpg", "jpeg", "bmp", "webp", "tif", "tiff"}}};
            auto weak = weak_from_this();
            auto picker = preferences_host ? preferences_host : host;
            good(picker->choose_file(std::move(options),
                                     [weak](auto chosen)
                                     {
                                         if (auto p = weak.lock())
                                         {
                                             if (!chosen)
                                             {
                                                 p->report_error(chosen.error().message);
                                                 return;
                                             }
                                             if (chosen->canceled || chosen->paths.empty())
                                                 return;
                                             p->set_avatar(native_path(chosen->paths.front()));
                                         }
                                     }));
            break;
        }
        case Action::clear_profile:
        {
            avatar.reset();
            std::error_code ec;
            if (std::filesystem::exists(directory / "profile.png", ec))
                (void) iiFileProvider::native::File::remove(directory / "profile.png");
            publish_avatar();
            break;
        }
        case Action::diamond:
            canvas.tool = "diamond";
            break;
        case Action::star:
            canvas.tool = "star";
            break;
        case Action::rectanglebubble:
            canvas.tool = "rectanglebubble";
            break;
        case Action::ellipsebubble:
            canvas.tool = "ellipsebubble";
            break;
        case Action::open:
            choose(FileChoice::open);
            break;
        case Action::open_as:
#if CONGREGATION_DESKTOP_DOCUMENTS
        {
            // The menu callback can be executing inside another popup. Post
            // the next popup after that menu's active rows have been retired.
            const auto weak = weak_from_this();
            const auto queued = host->executor().post([weak] {
                if (auto owner = weak.lock(); owner && !owner->closed) owner->show_open_as_formats();
            });
            if (!queued) report_error("Cannot show available document formats");
            break;
        }
#else
            status("Open As is available on desktop");
            break;
#endif
        case Action::close_document:
#if CONGREGATION_DESKTOP_DOCUMENTS
            close_documents(WorkspaceOperation::close);
#endif
            break;
        case Action::close_all_documents:
#if CONGREGATION_DESKTOP_DOCUMENTS
            close_documents(WorkspaceOperation::close_all);
#endif
            break;
        case Action::close_other_documents:
#if CONGREGATION_DESKTOP_DOCUMENTS
            close_documents(WorkspaceOperation::close_others);
#endif
            break;
        case Action::save:
#if CONGREGATION_DESKTOP_DOCUMENTS
            save_active_document(false);
#else
            if (current_artwork().source().empty())
                choose(FileChoice::save_as);
            else {
                const auto files = society_files();
                if (!files) report_error(files.error());
                else if (!files->destination(current_artwork().source())) choose(FileChoice::save_as);
                else result(current_artwork().has_society_temporary()
                                ? current_artwork().save_in_society(current_artwork().source())
                                : current_artwork().save(current_artwork().source()), "Canvas saved");
            }
#endif
            break;
        case Action::save_as:
#if CONGREGATION_DESKTOP_DOCUMENTS
            save_active_document(true);
#else
            choose(FileChoice::save_as);
#endif
            break;
        case Action::save_copy_document:
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active())
                status("Finish the current canvas interaction before saving a copy");
            else
                choose(FileChoice::save_copy);
            break;
        case Action::revert_document:
        {
            if (canvas.interaction_active() || canvas.crop_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before reverting");
                break;
            }
            const auto before = canvasRegion(current_artwork().document());
            if (current_artwork().revert_to_saved()) {
                if (before != canvasRegion(current_artwork().document())) canvas.fit();
                status("Canvas reverted to its saved state");
            } else report_error(current_artwork().error());
            break;
        }
        case Action::export_document:
            choose(FileChoice::export_image);
            break;
        case Action::undo:
            if (canvas.quick_mask_active()) { if (!canvas.quick_mask_undo()) status("No quick mask undo available"); }
            else result(execute_edit_command(current_artwork(), {.operation=EditOperation::undo}).ok);
            break;
        case Action::redo:
            if (canvas.quick_mask_active()) { if (!canvas.quick_mask_redo()) status("No quick mask redo available"); }
            else result(execute_edit_command(current_artwork(), {.operation=EditOperation::redo}).ok);
            break;
        case Action::toggle_last_state:
            if (canvas.quick_mask_active()) { if (!canvas.quick_mask_toggle_last_state()) status("No quick mask history state available"); }
            else result(current_artwork().toggle_last_state());
            break;
        case Action::apply_crop:
            canvas.apply_crop();
            break;
        case Action::image_reveal_all:
        {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before revealing all content");
                break;
            }
            if (current_artwork().reveal_all()) { canvas.fit(); status("All supported content revealed"); }
            else report_error(current_artwork().error());
            break;
        }
        case Action::pixel_aspect_custom:
#if CONGREGATION_DESKTOP_DOCUMENTS
            request_custom_pixel_ratio();
#endif
            break;
        case Action::pixel_aspect_delete:
#if CONGREGATION_DESKTOP_DOCUMENTS
        {
            const auto weak = weak_from_this();
            const auto queued = host->executor().post([weak] {
                if (auto owner = weak.lock(); owner && !owner->closed) owner->show_pixel_ratio_delete_choices();
            });
            if (!queued) report_error("Cannot show pixel ratios");
            break;
        }
#else
            break;
#endif
        case Action::pixel_aspect_reset:
#if CONGREGATION_DESKTOP_DOCUMENTS
            request_pixel_ratio_reset();
#endif
            break;
        case Action::define_brush_preset:
#if CONGREGATION_DESKTOP_DOCUMENTS
            request_brush_definition();
#else
            status("Defining a brush preset is available on desktop");
#endif
            break;
        case Action::migrate_presets:
#if CONGREGATION_DESKTOP_DOCUMENTS
            request_preset_migration();
#else
            status("Preset migration is available on desktop");
#endif
            break;
        case Action::define_pattern_preset:
#if CONGREGATION_DESKTOP_DOCUMENTS
            request_pattern_definition();
#else
            status("Defining a pattern preset is available on desktop");
#endif
            break;
        case Action::define_custom_shape_preset:
#if CONGREGATION_DESKTOP_DOCUMENTS
            request_custom_shape_definition();
#else
            status("Defining a shape preset is available on desktop");
#endif
            break;
        case Action::image_duplicate:
#if CONGREGATION_DESKTOP_DOCUMENTS
            request_image_duplicate();
#else
            status("Image duplication is available on desktop");
#endif
            break;
        case Action::image_mode_grayscale:
        case Action::image_mode_rgb:
        case Action::image_mode_cmyk:
        case Action::image_mode_lab:
        case Action::image_mode_multichannel:
        case Action::image_depth_8:
        case Action::image_depth_16:
        case Action::image_depth_32:
#if CONGREGATION_DESKTOP_DOCUMENTS
            request_color_mode(action);
#else
            status("Color mode conversion is available on desktop");
#endif
            break;
        case Action::image_auto_tone:
        case Action::image_auto_contrast:
        case Action::image_auto_color:
        {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before automatic adjustment");
                break;
            }
            const auto operation = action == Action::image_auto_tone ? AutoAdjustment::tone :
                action == Action::image_auto_contrast ? AutoAdjustment::contrast : AutoAdjustment::color;
            result(execute_edit_command(current_artwork(), {.operation=EditOperation::auto_adjust, .frame=static_cast<FrameIndex>(timeline_model->frame()), .adjustment=operation}).ok, "Automatic adjustment applied");
            break;
        }
        case Action::filter_sharpen:
        case Action::filter_sharpen_more:
        case Action::filter_sharpen_edges:
        {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before sharpening");
                break;
            }
            const auto operation = action == Action::filter_sharpen ? SharpenFilter::sharpen :
                action == Action::filter_sharpen_more ? SharpenFilter::more : SharpenFilter::edges;
            result(execute_edit_command(current_artwork(), {.operation=EditOperation::sharpen, .frame=static_cast<FrameIndex>(timeline_model->frame()), .sharpening=operation}).ok, "Sharpening applied");
            break;
        }
        case Action::filter_clouds:
        case Action::filter_difference_clouds:
        {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before applying a filter");
                break;
            }
            if (!main) { report_error("The current color is unavailable"); break; }
            const auto current = main->current_color.get();
            if (!std::isfinite(current.red) || !std::isfinite(current.green) ||
                !std::isfinite(current.blue) || !std::isfinite(current.alpha)) {
                report_error("The current color is invalid"); break;
            }
            const auto channel = [](double value) {
                return std::uint32_t(std::lround(std::clamp(value, 0., 1.) * 255));
            };
            const auto foreground = (channel(current.alpha) << 24) | (channel(current.red) << 16) |
                                    (channel(current.green) << 8) | channel(current.blue);
            const CloudRenderRequest request{
                action == Action::filter_clouds ? CloudRenderKind::clouds : CloudRenderKind::difference_clouds,
                foreground, tool_settings->background(), ++cloud_seed_sequence};
            result(current_artwork().render_clouds(request, static_cast<FrameIndex>(timeline_model->frame())),
                   "Cloud filter applied");
            break;
        }
        case Action::image_adjust_equalize:
        {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() ||
                current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before Equalize"); break;
            }
            const bool selected=bool(current_artwork().selection_mask_handle()) ||
                                bool(current_artwork().tiled_selection_handle());
            if (!selected) {
                result(current_artwork().equalize_image(EqualizeTarget::entire_layer,editing_frame()),
                       "Equalize applied");
                break;
            }
#if CONGREGATION_DESKTOP_DOCUMENTS
            if (!main) { report_error("The Equalize choice is unavailable"); break; }
            if (!main->equalize_selection_open.get()) {
                const auto ticket=equalize_ticket();
                if (!ticket) { status("Open an editable document before Equalize"); break; }
                pending_equalize=*ticket;
                main->equalize_selection_open.set(true);
            }
#else
            status("Equalize with a selection is unavailable on this platform");
#endif
            break;
        }
        case Action::filter_average:
        case Action::filter_blur:
        case Action::filter_blur_more:
        case Action::filter_despeckle:
        case Action::filter_facet:
        case Action::filter_fragment:
        case Action::filter_find_edges:
        case Action::filter_solarize:
        case Action::filter_ntsc_colors:
        case Action::remove_black_matte:
        case Action::remove_white_matte:
        case Action::image_adjust_invert:
        case Action::image_adjust_desaturate:
        {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before applying a filter");
                break;
            }
            auto operation = ImmediateRasterFilter::blur;
            switch (action) {
            case Action::filter_average: operation = ImmediateRasterFilter::average; break;
            case Action::filter_blur: operation = ImmediateRasterFilter::blur; break;
            case Action::filter_blur_more: operation = ImmediateRasterFilter::blur_more; break;
            case Action::filter_despeckle: operation = ImmediateRasterFilter::despeckle; break;
            case Action::filter_facet: operation = ImmediateRasterFilter::facet; break;
            case Action::filter_fragment: operation = ImmediateRasterFilter::fragment; break;
            case Action::filter_find_edges: operation = ImmediateRasterFilter::find_edges; break;
            case Action::filter_solarize: operation = ImmediateRasterFilter::solarize; break;
            case Action::filter_ntsc_colors: operation = ImmediateRasterFilter::ntsc_colors; break;
            case Action::remove_black_matte: operation = ImmediateRasterFilter::remove_black_matte; break;
            case Action::remove_white_matte: operation = ImmediateRasterFilter::remove_white_matte; break;
            case Action::image_adjust_invert: operation = ImmediateRasterFilter::invert; break;
            case Action::image_adjust_desaturate: operation = ImmediateRasterFilter::desaturate; break;
            default: break;
            }
            result(execute_edit_command(current_artwork(), {.operation=EditOperation::raster_filter, .frame=editing_frame(), .filter=operation}).ok,
                   action == Action::remove_black_matte || action == Action::remove_white_matte ? "Matte removed" :
                   action == Action::image_adjust_invert || action == Action::image_adjust_desaturate ? "Color adjustment applied" :
                   "Filter applied");
            break;
        }
        case Action::crop_to_selection:
        {
            if (canvas.interaction_active() || canvas.crop_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before cropping");
                break;
            }
            const auto dense = current_artwork().selection_mask_handle();
            const auto tiled = current_artwork().tiled_selection_handle();
            const auto bounds = selection_crop_bounds({{canvasOrigin(current_artwork().document()), current_artwork().document().extent},
                                                       dense.get(), tiled.get()});
            if (!bounds) { report_error(bounds.error()); break; }
            if (current_artwork().reframe_canvas(*bounds)) {
                canvas.fit();
                status("Canvas cropped to selection");
            } else report_error(current_artwork().error());
            break;
        }
        case Action::transform_fixed_180:
        case Action::transform_fixed_clockwise:
        case Action::transform_fixed_counterclockwise:
        case Action::transform_fixed_horizontal:
        case Action::transform_fixed_vertical:
        {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before transforming layers");
                break;
            }
            const auto operation = action == Action::transform_fixed_180 ? FixedLayerTransform::rotate_180 :
                action == Action::transform_fixed_clockwise ? FixedLayerTransform::rotate_clockwise :
                action == Action::transform_fixed_counterclockwise ? FixedLayerTransform::rotate_counterclockwise :
                action == Action::transform_fixed_horizontal ? FixedLayerTransform::flip_horizontal : FixedLayerTransform::flip_vertical;
            result(current_artwork().transform_fixed_active_target(operation, static_cast<FrameIndex>(timeline_model->frame()),tool_settings->background()),
                   "Selected layers transformed");
            break;
        }
        case Action::image_rotate_arbitrary:
            if (!main) { status("The editor is unavailable"); break; }
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before changing orientation"); break;
            }
            if (!main->arbitrary_rotation_open.get()) {
                pending_arbitrary_rotation = HistoryPurgeTicket{current_artwork().recovery(), current_artwork().history_generation()};
                main->arbitrary_rotation_angle.set("0"); main->arbitrary_rotation_error.set("");
                main->arbitrary_rotation_clockwise.set(true); main->arbitrary_rotation_open.set(true);
            }
            break;
        case Action::image_rotate_180:
        case Action::image_rotate_clockwise:
        case Action::image_rotate_counterclockwise:
        case Action::image_flip_horizontal:
        case Action::image_flip_vertical:
        {
            if (canvas.interaction_active() || canvas.crop_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before changing orientation");
                break;
            }
            const auto operation = action == Action::image_rotate_180 ? CanvasOrientation::rotate_180 :
                action == Action::image_rotate_clockwise ? CanvasOrientation::rotate_clockwise :
                action == Action::image_rotate_counterclockwise ? CanvasOrientation::rotate_counterclockwise :
                action == Action::image_flip_horizontal ? CanvasOrientation::flip_horizontal : CanvasOrientation::flip_vertical;
            if (current_artwork().orient_canvas(operation)) { canvas.fit(); status("Canvas orientation changed"); }
            else report_error(current_artwork().error());
            break;
        }
        case Action::cancel_crop:
            canvas.cancel_crop();
            break;
        case Action::clear_selection:
            result(current_artwork().clear_selection());
            break;
        case Action::select_all:
            if (canvas.quick_mask_active()) status("Finish Quick Mask before changing the selection");
            else result(current_artwork().select_all());
            break;
        case Action::select_all_layers:
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active())
                status("Finish the current canvas interaction before selecting layers");
            else result(current_artwork().select_all_layers());
            break;
        case Action::deselect_layers:
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before deselecting layers");
                break;
            }
            result(current_artwork().deselect_layers());
            break;
        case Action::grow_selection:
        case Action::select_similar:
        {
            if (current_artwork().stroke_active()) { status("Finish the current stroke before changing the selection"); break; }
            const auto dense = current_artwork().selection_mask_handle();
            const auto tiled = current_artwork().tiled_selection_handle();
            auto expanded = expand_selection_colors({current_artwork().document(), current_artwork().selected(),
                static_cast<FrameIndex>(timeline_model->frame()), dense.get(), tiled.get(), canvas.wand_tolerance,
                canvas.wand_current_layer, canvas.selection_antialias, action == Action::grow_selection});
            if (!expanded) { report_error(expanded.error()); break; }
            result(std::visit([&](auto&& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, RasterMask>) return current_artwork().apply_selection_mask(std::move(value));
                else return current_artwork().apply_tiled_selection_mask(std::move(value));
            }, std::move(*expanded)));
            break;
        }
        case Action::reselect:
            if (canvas.quick_mask_active()) status("Finish Quick Mask before changing the selection");
            else result(current_artwork().reselect());
            break;
        case Action::invert_selection:
            result(current_artwork().invert_selection());
            break;
        case Action::add_layer:
            result(execute_edit_command(current_artwork(), {.operation=EditOperation::add_layer, .name="Paint layer"}).ok);
            break;
        case Action::new_blank_video_layer:
            if (mobile_storage_pending || current_artwork().recovery().empty() || timeline_model->frame() < 0 ||
                canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() ||
                canvas.quick_mask_active() || current_artwork().stroke_active()) {
                status("Finish the current interaction before creating a video layer"); break;
            }
#if CONGREGATION_DESKTOP_DOCUMENTS
            if (pending_equalize || pending_save_replacement || pending_document_effect) {
                status("Complete the current document decision first"); break;
            }
#endif
            result(current_artwork().add_blank_video_layer(editing_frame()),
                   "Blank video layer created");
            break;
        case Action::new_video_layer_from_file:
#if CONGREGATION_DESKTOP_DOCUMENTS
            request_video_import();
#else
            status("Video import is unavailable in this build");
#endif
            break;
        case Action::replace_video_footage:
#if CONGREGATION_DESKTOP_DOCUMENTS
            request_video_replacement();
#else
            status("Video replacement is unavailable in this build");
#endif
            break;
        case Action::insert_blank_video_frame:
        case Action::duplicate_video_frame:
        case Action::delete_video_frame:
        {
            if (mobile_storage_pending || !selected_group.empty() || current_artwork().recovery().empty() ||
                timeline_model->frame()<0 || canvas.interaction_active() || canvas.crop_active() ||
                canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active()) {
                status("Select a video layer and finish the current interaction"); break;
            }
#if CONGREGATION_DESKTOP_DOCUMENTS
            if (pending_equalize || pending_save_replacement || pending_document_effect) {
                status("Complete the current document decision first"); break;
            }
#endif
            const auto operation=action==Action::insert_blank_video_frame ? VideoFrameOperation::insert_blank :
                action==Action::duplicate_video_frame ? VideoFrameOperation::duplicate : VideoFrameOperation::remove;
            result(current_artwork().edit_video_frame(operation,editing_frame()),
                   "Video frame updated");
            break;
        }
        case Action::restore_video_frame:
        case Action::restore_all_video_frames:
#if CONGREGATION_LAYER_SLICE_API
            if (mobile_storage_pending || !selected_group.empty() || current_artwork().recovery().empty() ||
                timeline_model->frame()<0 || canvas.interaction_active() || canvas.crop_active() ||
                canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active()) {
                status("Select a video layer and finish the current interaction");break;
            }
            result(current_artwork().restore_video_frames(action==Action::restore_video_frame
                ? std::optional<FrameIndex>{editing_frame()} : std::nullopt,current_artwork().revision()),"Video frames restored");
#else
            status("Restoring video frames is available on desktop");
#endif
            break;
        case Action::open_new_layer_menu:
        {
            auto mount = view->widgets();
            auto menu = take(mount.find("new-layer-menu"));
            auto anchor = take(mount.find("add-layer"));
            good(open_new_layer_popup(take(mount.find("root")), menu, anchor));
            break;
        }
        case Action::duplicate_layer:
            result(execute_edit_command(current_artwork(), {.operation=EditOperation::duplicate_layer}).ok);
            break;
        case Action::delete_layer:
            result(execute_edit_command(current_artwork(), {.operation=EditOperation::delete_layer}).ok);
            break;
        case Action::combine_shapes_union:
        case Action::combine_shapes_subtract:
        case Action::combine_shapes_intersect:
        case Action::combine_shapes_xor:
        {
            if (!selected_group.empty() || canvas.interaction_active() || canvas.crop_active() ||
                canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active()) {
                status("Select shape layers and finish the current interaction"); break;
            }
            const auto operation=action==Action::combine_shapes_union ? ShapeBooleanOperation::Union :
                action==Action::combine_shapes_subtract ? ShapeBooleanOperation::Subtract :
                action==Action::combine_shapes_intersect ? ShapeBooleanOperation::Intersect : ShapeBooleanOperation::ExclusiveOr;
            result(current_artwork().combine_selected_shapes(operation),"Shapes combined");
            break;
        }
        case Action::combine_shapes_merge_components:
#if CONGREGATION_DESKTOP_DOCUMENTS
            start_shape_merge();
#else
            status("Shape component merging is available on desktop");
#endif
            break;
        case Action::copy_layer_style_command:
        case Action::paste_layer_style_command:
        case Action::clear_layer_style_command:
        {
            const bool idle = !canvas.interaction_active() && !canvas.crop_active() && !canvas.polygon_active() &&
                              !canvas.quick_mask_active() && !current_artwork().stroke_active();
            const auto selection = current_artwork().selected_layers();
            const auto allowed = layer_style_menu_state(current_artwork().document(), selection, std::string_view(selected_group),
                current_artwork().layer_mask_selected(), copied_layer_style.has_value()
#if CONGREGATION_DESKTOP_DOCUMENTS
                || (!test && bool(host))
#endif
                , idle);
            if (action == Action::copy_layer_style_command) {
                if (!allowed.copy) { status("Select one layer and finish the current interaction"); break; }
                auto copied = current_artwork().copy_layer_style(selected_group);
                if (!copied) { report_error(copied.error()); break; }
#if CONGREGATION_DESKTOP_DOCUMENTS
                if (auto written=write_style_clipboard(*copied);!written) {report_error(written.error());break;}
#endif
                copied_layer_style = std::move(*copied);
                refresh_layer_menus(); status("Layer style copied");
            } else if (action == Action::paste_layer_style_command) {
                if (!allowed.paste) { status("Select unlocked layers before pasting a style"); break; }
#if CONGREGATION_DESKTOP_DOCUMENTS
                auto clipboard=read_style_clipboard();
                if (!clipboard) {report_error(clipboard.error());break;}
                if (!*clipboard) {status("Copy a layer style first");break;}
                result(current_artwork().paste_layer_style(**clipboard,selected_group), "Layer style pasted");
#else
                if (!copied_layer_style) {status("Copy a layer style first");break;}
                result(current_artwork().paste_layer_style(*copied_layer_style,selected_group), "Layer style pasted");
#endif
            } else {
                if (!allowed.clear) { status("Select unlocked layers with effects"); break; }
                result(current_artwork().clear_layer_style(selected_group), "Layer style cleared");
            }
            break;
        }
        case Action::rasterize_shape:
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active())
                status("Finish the current canvas interaction before rasterizing shapes");
            else result(current_artwork().rasterize_selected_shapes(), "Shapes rasterized");
            break;
        case Action::rasterize_fill_content:
        case Action::rasterize_smart_object:
        case Action::rasterize_layer:
        case Action::rasterize_type:
        case Action::rasterize_all_layers: {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before rasterizing layers");break;
            }
            const auto frame=timeline_model->frame();
            if (frame<0) {status("The current frame is unavailable");break;}
            const auto mode=action==Action::rasterize_fill_content ? LayerRasterizationMode::fill_content :
                action==Action::rasterize_smart_object ? LayerRasterizationMode::smart_object :
                action==Action::rasterize_type ? LayerRasterizationMode::type :
                action==Action::rasterize_all_layers ? LayerRasterizationMode::all : LayerRasterizationMode::selected;
            result(current_artwork().rasterize_layer_content(mode,static_cast<FrameIndex>(frame)),"Layer content rasterized");
            break;
        }
        case Action::rasterize_video:
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active())
                status("Finish the current canvas interaction before rasterizing videos");
            else result(current_artwork().rasterize_selected_videos(static_cast<FrameIndex>(timeline_model->frame())),
                        "Video frames rasterized");
            break;
        case Action::rasterize_vector_mask:
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active())
                status("Finish the current canvas interaction before rasterizing masks");
            else result(current_artwork().rasterize_selected_vector_masks(), "Vector masks rasterized");
            break;
        case Action::flatten_image:
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active())
                status("Finish the current canvas interaction before flattening");
            else result(current_artwork().flatten_image(), "Image flattened");
            break;
        case Action::merge_layers:
        case Action::merge_visible_layers:
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active())
                status("Finish the current canvas interaction before merging layers");
            else result(action == Action::merge_layers ? current_artwork().merge_selected_layers() : current_artwork().merge_visible(), "Layers merged");
            break;
        case Action::quick_export_jpg:
        {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before exporting");
                break;
            }
            const auto selection = current_artwork().selected_layers();
            auto targets = quick_export_targets(current_artwork().document(), selection, selected_group);
            if (!targets) { report_error(targets.error()); break; }
            const auto frame = static_cast<FrameIndex>(timeline_model->frame());
            const QuickExportTicket ticket{current_artwork().recovery(), current_artwork().revision(), selection, selected_group, frame};
            const auto configured = preferences.quick_export;
            const QuickExportSettings settings{.quality = configured.quality, .matte_argb = configured.matte_argb};
            auto weak = weak_from_this();
            auto complete = [weak, ticket, frame, settings,
                             targets = std::move(*targets)](const std::filesystem::path& directory) {
                    const auto p = weak.lock();
                    if (!p || p->closed) return;
                    const auto current_selection = p->current_artwork().selected_layers();
                    const bool interacting = p->canvas.interaction_active() || p->canvas.crop_active() ||
                                             p->canvas.polygon_active() || p->current_artwork().stroke_active();
                    if (!quick_export_request_is_current(ticket, p->current_artwork().recovery(), p->current_artwork().revision(),
                                                         current_selection, p->selected_group,
                                                         static_cast<FrameIndex>(p->timeline_model->frame()), interacting)) {
                        p->status("The document or layer selection changed while choosing a folder");
                        return;
                    }
                    auto images = quick_export_jpg(p->current_artwork().document(), frame, targets, settings);
                    if (!images) { p->report_error(images.error()); return; }
                    const auto published = publish_quick_export(directory, *images);
                    if (!published.ok()) {
                        std::string message = published.error;
                        for (const auto& path : published.written) message += " — already exported: " + path_text(path);
                        p->report_error(std::move(message));
                        return;
                    }
                    std::string message = "Exported " + std::to_string(published.written.size()) + " layer JPG file(s)";
                    if (!images->empty()) for (const auto& warning : images->front().warnings) message += " — " + warning;
                    p->status(std::move(message));
                };
            if (!configured.directory.empty()) {
                complete(configured.directory);
                break;
            }
            ii::gui::FileDialogOptions options;
            options.mode = ii::gui::FileDialogMode::directory;
            options.title = "Choose a folder for layer JPG files";
            if (!current_artwork().source().empty()) options.initial_directory = path_text(current_artwork().source().parent_path());
            auto chosen = host->choose_file(std::move(options),
                [weak, complete = std::move(complete)](auto choice) {
                    const auto p = weak.lock();
                    if (!p || p->closed) return;
                    if (!choice) { p->report_error(choice.error().message); return; }
                    if (choice->canceled || choice->paths.empty()) return;
                    complete(native_path(choice->paths.front()));
                });
            if (!chosen) report_error(chosen.error().message);
            break;
        }
        case Action::copy_layer_css:
        {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before copying CSS");
                break;
            }
            if (current_artwork().selected_layers().size() > 1) { status("Select one layer for this export"); break; }
            auto css = layer_css_export(current_artwork().document(), current_artwork().selected(),
                                        static_cast<FrameIndex>(timeline_model->frame()));
            if (!css) { report_error(css.error()); break; }
            const auto written = ii::gui::write_clipboard({.text = css->declarations});
            if (!written) { report_error(written.error().message); break; }
            (void)purge_clipboard_image(clipboard_image);
            if (css->losses.empty()) status("Layer CSS copied");
            else {
                std::string message = "Layer CSS copied with limitations: ";
                for (std::size_t i = 0; i < css->losses.size(); ++i) {
                    if (i) message += ", ";
                    message += css->losses[i];
                }
                status(std::move(message));
            }
            break;
        }
        case Action::copy_layer_svg:
        {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before copying SVG");
                break;
            }
            if (current_artwork().selected_layers().size() > 1) { status("Select one layer for this export"); break; }
            auto svg = layer_svg_export(current_artwork().document(), current_artwork().selected(),
                                        static_cast<FrameIndex>(timeline_model->frame()), current_artwork().active_canvas_region());
            if (!svg) { report_error(svg.error()); break; }
            const auto written = ii::gui::write_clipboard({.text = svg->svg});
            if (!written) { report_error(written.error().message); break; }
            (void)purge_clipboard_image(clipboard_image);
            status(svg->rasterized ? "Layer SVG copied with embedded raster content" : "Layer SVG copied");
            break;
        }
        case Action::rename_layer_command:
            if (canvas.interaction_active() || canvas.crop_active() || current_artwork().stroke_active())
                status("Finish the current canvas interaction before renaming a layer");
            else if (current_artwork().selected_layers().size() > 1) status("Select one layer to rename");
            else if (!view->begin_layer_rename()) status("Select a layer to rename");
            break;
        case Action::layer_arrange_front:
        case Action::layer_arrange_forward:
        case Action::layer_arrange_backward:
        case Action::layer_arrange_back:
        case Action::layer_arrange_reverse:
        {
            if (current_artwork().stroke_active()) { status("Finish the current stroke before arranging layers"); break; }
            const auto direction = action == Action::layer_arrange_front ? LayerArrangement::Front :
                action == Action::layer_arrange_forward ? LayerArrangement::Forward :
                action == Action::layer_arrange_backward ? LayerArrangement::Backward :
                action == Action::layer_arrange_reverse ? LayerArrangement::Reverse : LayerArrangement::Back;
            const auto revision = current_artwork().revision();
            const auto selected = current_artwork().selected_layer_nodes();
            auto plan = LayerArrangementPlanner{}(current_artwork().document(),selected,direction);
            if (!plan.ok()) { report_error(plan.error); break; }
            result(current_artwork().apply_layer_arrangement(std::move(plan),revision,selected));
            break;
        }
        case Action::create_layer_mask:
        {
            const auto nodes=current_artwork().selected_layer_nodes();
            const bool group=nodes.size()==1 && current_artwork().document().relations.groups.find(nodes.front());
            result(current_artwork().create_layer_mask(static_cast<iiSharedCanvas::FrameIndex>(timeline_model->frame())),
                   group ? "Group mask ready; select a layer to paint" : "Layer mask selected for painting");
            break;
        }
        case Action::layer_mask_reveal_all:
        case Action::layer_mask_hide_all:
        case Action::layer_mask_reveal_selection:
        case Action::layer_mask_hide_selection:
        {
            const auto mode = action == Action::layer_mask_reveal_all ? LayerMaskInitialization::reveal_all :
                action == Action::layer_mask_hide_all ? LayerMaskInitialization::hide_all :
                action == Action::layer_mask_reveal_selection ? LayerMaskInitialization::reveal_selection :
                    LayerMaskInitialization::hide_selection;
            result(current_artwork().create_layer_mask(static_cast<FrameIndex>(timeline_model->frame()), mode),
                   "Layer mask created");
            break;
        }
        case Action::layer_mask_delete:
            result(current_artwork().remove_layer_mask(), "Layer mask removed");
            break;
        case Action::layer_mask_from_transparency:
            result(current_artwork().create_mask_from_transparency(), "Layer transparency converted to a mask");
            break;
        case Action::layer_mask_apply:
            result(current_artwork().apply_layer_mask(), "Layer mask applied");
            break;
        case Action::layer_mask_disable:
        case Action::layer_mask_enable:
            result(current_artwork().set_layer_mask_enabled(action == Action::layer_mask_enable), "Layer mask updated");
            break;
        case Action::vector_mask_reveal_all:
        case Action::vector_mask_hide_all:
        case Action::vector_mask_current_path:
        case Action::vector_mask_delete:
        case Action::vector_mask_disable:
        case Action::vector_mask_enable:
        {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() || current_artwork().stroke_active()) {
                status("Finish the current canvas interaction before changing a vector mask");
                break;
            }
            if (action == Action::vector_mask_current_path) {
#if CONGREGATION_LAYER_SLICE_API
                result(current_artwork().create_vector_mask_from_work_path(congregation::uuid()), "Vector mask created from work path");
#endif
            } else if (action == Action::vector_mask_reveal_all || action == Action::vector_mask_hide_all) {
                const auto mode = action == Action::vector_mask_reveal_all ? VectorMaskInitialization::reveal_all
                                                                          : VectorMaskInitialization::hide_all;
                result(current_artwork().create_vector_mask(mode, congregation::uuid()), "Vector mask created");
            } else if (action == Action::vector_mask_delete)
                result(current_artwork().remove_vector_mask(), "Vector mask removed");
            else
                result(current_artwork().set_vector_mask_enabled(action == Action::vector_mask_enable), "Vector mask updated");
            break;
        }
        case Action::create_clipping_mask:
            result(current_artwork().set_clipping_mask(true), "Clipping mask applied");
            break;
        case Action::toggle_clipping_mask:
            result(current_artwork().toggle_clipping_mask(), "Clipping mask updated");
            break;
        case Action::delete_timeline_target:
            if (current_artwork().layer_mask_selected()) result(current_artwork().remove_layer_mask(), "Layer mask removed");
            else result(execute_edit_command(current_artwork(), {.operation=EditOperation::delete_layer}).ok);
            break;
        case Action::brush:
            main->option_tab.set(0);
            canvas.tool = "brush";
            break;
        case Action::eraser:
            canvas.tool = "eraser";
            break;
        case Action::line:
            canvas.tool = "line";
            break;
        case Action::rectangle:
            canvas.tool = "rectangle";
            break;
        case Action::ellipse:
            canvas.tool = "ellipse";
            break;
        case Action::triangle:
            canvas.tool = "triangle";
            break;
        case Action::fill:
            canvas.tool = "fill";
            break;
        case Action::text:
            canvas.tool = "text";
            popup("text-popup","text");
            break;
        case Action::select:
            canvas.tool = "select";
            break;
        case Action::pan:
            canvas.tool = "pan";
            break;
        case Action::zoom_in:
            canvas.zoom(1.25);
            break;
        case Action::zoom_out:
            canvas.zoom(.8);
            break;
        case Action::zoom_100:
            canvas.set_zoom(1.0);
            break;
        case Action::zoom_200:
            canvas.set_zoom(2.0);
            break;
        case Action::view_print_size:
        case Action::view_actual_size:
        {
#if CONGREGATION_DESKTOP_DOCUMENTS && defined(IIGUI_HOST_DISPLAY_PHYSICAL_API)
            if (placeholder || !host || timeline_model->sequence.get().active) {
                status("Open a canvas with a known print resolution first");
                break;
            }
            const auto ppi=current_artwork().document().pixelsPerInch;
            if (!ppi) {status("The document has no recorded print resolution");break;}
            const auto pixels=host->display_pixels();
            if (!pixels) {report_error(pixels.error().message);break;}
            const auto size=host->display_physical_size();
            if (!size) {report_error(size.error().message);break;}
            const auto window=host->snapshot();
            if (!window) {report_error(window.error().message);break;}
            const auto scale=physical_zoom({*ppi,double(pixels->height),size->height_mm,window->backing_scale});
            if (!scale) {report_error(scale.error());break;}
            if (*scale<1./64 || *scale>editor::maximum_canvas_zoom) {
                status("Physical size exceeds the available canvas zoom range");break;
            }
            canvas.set_zoom(*scale);
            status("Physical size estimated from the display's reported dimensions");
#else
            status("Physical display dimensions are unavailable on this platform");
#endif
            break;
        }
        case Action::timeline_zoom_in:
            (void)timeline_model->set_zoom(timeline_model->zoom.get() * 2.0);
            break;
        case Action::timeline_zoom_out:
            (void)timeline_model->set_zoom(timeline_model->zoom.get() / 2.0);
            break;
#if CONGREGATION_DESKTOP_DOCUMENTS
        case Action::timeline_gap_next_sequence:
        case Action::timeline_gap_previous_sequence:
        case Action::timeline_gap_next_track:
        case Action::timeline_gap_previous_track:
        {
            if (placeholder || mobile_storage_pending || canvas.interaction_active() || canvas.crop_active() ||
                canvas.polygon_active() || canvas.quick_mask_active() || current_artwork().stroke_active()) {
                status("Finish the current interaction before navigating the timeline");
                break;
            }
            const bool tracks = action == Action::timeline_gap_next_track || action == Action::timeline_gap_previous_track;
            const bool previous = action == Action::timeline_gap_previous_sequence || action == Action::timeline_gap_previous_track;
            const auto sequence_window=timeline_model->sequence.get();
            if (sequence_window.active) {
                const auto& document=current_artwork().document();
                if (!document.sequenceProject || timeline_model->frame()<0) {
                    status("The sequence playhead is unavailable");break;
                }
                const auto found=navigate_sequence_gap({*document.sequenceProject,sequence_window.sequence_id,
                    sequence_window.target_track_ids,std::uint64_t(timeline_model->frame()),!tracks,previous,
                    sequence_window.maximum_items});
                if (!found) {report_error(found.error());break;}
                if (!*found) {status("No sequence gap in that direction");break;}
                const auto timing=timeline_model->state.get();
                const auto time=timeline_gap_seek_time(static_cast<FrameIndex>(**found),timing.rate,timing.duration);
                if (time) timeline_model->playing(false);
                if (!time || !timeline_model->scrub(time ? *time : 0.)) {
                    report_error(time ? "The timeline playhead could not move to the gap" : std::string(time.error()));break;
                }
                status("Moved to sequence gap");break;
            }
            auto selected = tracks && selected_group.empty() ? current_artwork().selected_layers() : std::vector<std::string>{};
            if (tracks && selected.empty() && selected_group.empty() &&
                findAudioTrack(current_artwork().document(), current_artwork().selected()))
                selected.push_back(current_artwork().selected());
            const auto frame = timeline_model->frame();
            if (frame < 0) { status("The timeline position is invalid"); break; }
            const auto result = find_timeline_gap({current_artwork().document(), selected,
                static_cast<FrameIndex>(frame), tracks ? TimelineGapScope::tracks : TimelineGapScope::sequence,
                previous ? TimelineGapDirection::previous : TimelineGapDirection::next,
                current_artwork().history_budget() / sizeof(iiSharedCanvas::TimelineVideoClip)});
            if (!result) { report_error(result.error()); break; }
            if (!*result) { status("No timeline gap in that direction"); break; }
            const auto timing = timeline_model->state.get();
            const auto time = timeline_gap_seek_time(**result, timing.rate, timing.duration);
            if (!time) { report_error(std::string(time.error())); break; }
            if (!timeline_model->scrub(*time)) {
                report_error("The timeline playhead could not move to the gap");
                break;
            }
            status("Moved to timeline gap");
            break;
        }
#endif
        case Action::toggle_timeline_snap:
            timeline_model->snap_enabled.set(!timeline_model->snap_enabled.get());
            break;
        case Action::fit:
            canvas.fit();
            break;
        case Action::fit_layer:
        {
            auto& artwork=current_artwork();
            std::uint64_t remaining=artwork.history_budget();
            auto bounds=try_unclipped_layer_bounds(artwork.document(),artwork.selected(),
                static_cast<FrameIndex>(timeline_model->frame()),remaining);
            if (!bounds) bounds=selected_layer_content_bounds(artwork.document(),artwork.selected(),
                static_cast<FrameIndex>(timeline_model->frame()),artwork.active_canvas_region(),
                static_cast<std::size_t>(std::min<std::uint64_t>(remaining,std::numeric_limits<std::size_t>::max())));
            if (!bounds->ok() || !bounds->bounds || !canvas.fit_layer(*bounds->bounds))
                status(bounds->error.empty() ? "Cannot fit the selected layer in the current view" : bounds->error);
            break;
        }
        case Action::fit_artboard:
            if (!canvas.fit_artboard()) status("Select a layer on an available artboard to fit it on screen");
            break;
        case Action::image:
        {
            ii::gui::FileDialogOptions options;
            options.title = "Place image";
            options.filters = {
                {"Images", {"png", "jpg", "jpeg", "bmp", "gif", "tga", "webp", "tif", "tiff"}}};
            auto weak = weak_from_this();
            good(host->choose_file(
                std::move(options),
                [weak](auto result)
                {
                    if (auto p = weak.lock();
                        p && result && !result->canceled && !result->paths.empty())
                        p->result(p->current_artwork().import_image(native_path(result->paths[0])));
                }));
            break;
        }
        case Action::cut:
        {
            auto prepared = current_artwork().prepare_selected_pixels(editing_frame(), true,tool_settings->background());
            if (!prepared) { result(false); break; }
            const bool has_pixels = prepared->clipboard.width > 0 && prepared->clipboard.height > 0;
            if (has_pixels) {
                auto png = encodeBitmap(prepared->clipboard);
                if (!png.ok()) { report_error(png.result.message); break; }
                ii::gui::ClipboardContent content{.image_mime = "image/png", .image = std::move(png.bytes)};
                auto written = ii::gui::write_clipboard(content);
                if (!written) { report_error(written.error().message); break; }
                const auto origin = clipboard_relative_origin(prepared->clipboard_origin,
                                                               current_artwork().active_canvas_region().origin);
                remember_clipboard_image(std::move(prepared->clipboard), content, origin);
            }
            result(current_artwork().commit_selected_pixels(std::move(*prepared)), has_pixels ? "Pixels cut" : "");
            break;
        }
        case Action::clear_pixels:
        {
            auto prepared = current_artwork().prepare_selected_pixels(editing_frame(), false,tool_settings->background());
            if (!prepared) { result(false); break; }
            result(current_artwork().commit_selected_pixels(std::move(*prepared)));
            break;
        }
        case Action::copy:
        {
            auto copied = current_artwork().copy_selected_pixels(editing_frame());
            if (!copied) { result(false); break; }
            auto png = encodeBitmap(copied->pixels);
            if (!png.ok()) { report_error(png.result.message); break; }
            ii::gui::ClipboardContent content{.image_mime = "image/png", .image = std::move(png.bytes)};
            auto written = ii::gui::write_clipboard(content);
            if (!written) { report_error(written.error().message); break; }
            const auto origin = clipboard_relative_origin(copied->origin,
                                                           current_artwork().active_canvas_region().origin);
            remember_clipboard_image(std::move(copied->pixels), content, origin);
            status("Selected pixels copied");
            break;
        }
        case Action::copy_merged:
        {
            auto rendered = renderFrame(current_artwork().document(), editing_frame());
            if (!rendered.ok())
            {
                report_error(rendered.message);
                break;
            }
            auto png = encodeBitmap(rendered.pixels);
            if (!png.ok())
            {
                report_error(png.result.message);
                break;
            }
            ii::gui::ClipboardContent content{.image_mime = "image/png", .image = std::move(png.bytes)};
            auto written = ii::gui::write_clipboard(content);
            if (!written) { report_error(written.error().message); break; }
            const auto origin = clipboard_relative_origin(canvasOrigin(current_artwork().document()),
                                                           current_artwork().active_canvas_region().origin);
            remember_clipboard_image(std::move(rendered.pixels), content, origin);
            status("Canvas copied");
            break;
        }
        case Action::paste_in_place:
        case Action::paste_into:
        case Action::paste_outside:
        {
            if (canvas.interaction_active() || canvas.crop_active() || canvas.polygon_active() ||
                current_artwork().stroke_active() || session.state != CanvasSession::State::idle) {
                status("Finish the current interaction before pasting");
                break;
            }
            const auto mode = action == Action::paste_in_place ? PasteSpecialMode::in_place :
                              action == Action::paste_into ? PasteSpecialMode::into_selection :
                                                           PasteSpecialMode::outside_selection;
            if (mode != PasteSpecialMode::in_place && !current_artwork().has_selection()) {
                status("Select pixels before pasting into or outside a selection");
                break;
            }
            auto content = take(ii::gui::read_clipboard());
            const auto* retained = cached_clipboard_image(content);
            if (content.image.empty()) { status("Copy an image before pasting"); break; }
            ::RasterLayer pixels;
            if (retained) pixels = *retained;
            else {
                auto decoded = decodeBitmap(content.image);
                if (!decoded.ok()) { report_error(decoded.result.message); break; }
                pixels = std::move(decoded.asset.pixels);
            }
            const auto region = current_artwork().active_canvas_region();
            Point position{double(region.origin.x), double(region.origin.y)};
            if (mode == PasteSpecialMode::in_place && retained && clipboard_image.image &&
                clipboard_image.image->relative_origin) {
                const auto origin = clipboard_absolute_origin(*clipboard_image.image->relative_origin, region.origin);
                if (!origin) { status("The copied position exceeds the document coordinate range"); break; }
                position = {double(origin->x), double(origin->y)};
            } else if (mode != PasteSpecialMode::in_place) {
                const auto bounds = current_artwork().selected_pixel_bounds();
                if (!bounds) { status("Select pixels before pasting into or outside a selection"); break; }
                position.x = std::floor(double(bounds->origin.x) + (double(bounds->extent.width) - pixels.width) / 2);
                position.y = std::floor(double(bounds->origin.y) + (double(bounds->extent.height) - pixels.height) / 2);
            }
            result(current_artwork().paste_special_pixels(std::move(pixels), "Pasted image", position, mode));
            break;
        }
        case Action::paste:
        {
            auto content = take(ii::gui::read_clipboard());
            const auto* retained = cached_clipboard_image(content);
            if (!content.image.empty())
            {
                if (retained) {
                    const auto origin = current_artwork().active_canvas_origin();
                    result(current_artwork().import_pixels(*retained, "Pasted image", origin.x, origin.y));
                } else {
                    auto decoded = decodeBitmap(content.image);
                    if (decoded.ok()) {
                        const auto origin = current_artwork().active_canvas_origin();
                        result(current_artwork().import_pixels(std::move(decoded.asset.pixels), "Pasted image", origin.x,
                                                     origin.y));
                    } else report_error(decoded.result.message);
                }
            }
            for (const auto& path : content.files)
                result(current_artwork().import_image(native_path(path)));
            break;
        }
        case Action::check_update:
            if (!license.licensed && license.local_edits_allowed()) update_status("Wait for license verification before checking for updates.");
            else if (!license.licensed) { license.open_society(); update_status("Sign in to verify your license."); }
            else if (!updater.checkForUpdates()) update_status("An update request is already in progress.");
            break;
        case Action::install_update:
            if (!license.licensed && license.local_edits_allowed()) update_status("Wait for license verification before installing updates.");
            else if (!license.licensed) { license.open_society(); update_status("Sign in to verify your license."); }
            else if (!updater.updateNow()) update_status("Check for an update first.");
            break;
        case Action::host_session:
            if (session.host(secondary ? secondary->display_name.get() : "Host"))
            {
                session.set_invitations(true);
                if (session.initialize(current_artwork().snapshot()))
                    status("Canvas sharing is active on port " + std::to_string(session.port()));
                else if (session.error.empty())
                    report_error("The canvas could not be shared.");
            }
            else
                status(session.error);
            break;
        case Action::join_session:
        {
            const auto input = secondary ? secondary->session_address.get() : "";
            auto last = input.rfind(':');
            if (last == input.npos)
            {
                status("Enter session-id@host:port");
                break;
            }
            auto at = input.find('@');
            if (at == input.npos)
            {
                status("Enter session-id@host:port");
                break;
            }
            int port = 0;
            auto part = std::string_view(input).substr(last + 1);
            auto parsed = std::from_chars(part.data(), part.data() + part.size(), port);
            if (parsed.ec != std::errc{} || parsed.ptr != part.data() + part.size() || at >= last ||
                port < 1 || port > 65535)
            {
                status("Invitation port is invalid");
                break;
            }
            if (!session.join(input.substr(0, at), input.substr(at + 1, last - at - 1), port,
                              secondary->display_name.get()))
                status(session.error);
            else if(preferences_view)good(take(preferences_view->widgets().find("join-popup")).close_popup());
            break;
        }
        case Action::leave_session:
            session.stop();
            status("Canvas sharing stopped");
            break;
        case Action::invite:
            if (session.state == CanvasSession::State::hosting)
            {
                std::string lan = "127.0.0.1";
                for (const auto& item : ii::network::interfaces())
                    if (!item.loopback && item.family == ii::network::AddressFamily::ipv4 &&
                        ii::network::local_address(item.address))
                    {
                        lan = item.address;
                        break;
                    }
                auto address = session.session + "@" + lan + ":" + std::to_string(session.port());
                good(ii::gui::write_clipboard({.text = address}));
                (void)purge_clipboard_image(clipboard_image);
                status("Invitation copied");
            }
            else
                status("Host a canvas before copying an invitation");
            break;
        case Action::accept_invite:
            if (!session.pending.empty())
            {
                auto invite = object(session.pending.front());
                session.respond(true, text(field(invite, "id")));
            }
            break;
        case Action::reject_invite:
            if (!session.pending.empty())
            {
                auto invite = object(session.pending.front());
                session.respond(false, text(field(invite, "id")));
            }
            break;
        default:
            break;
        }
        if (main)
        {
            main->title.set(current_artwork().source().empty() ? (current_artwork().creation() ? current_artwork().creation()->name : "Untitled")
                                                     : path_text(current_artwork().source().filename()));
            if (main->tool.set(canvas.tool)) canvas.refresh_pointer();
            paint_tools();
            main->zoom.set(
                ii::core::format_decimal(std::round(canvas.viewport().scale * 1000) / 10) + "%");
        }
    }
    void popup(std::string_view id,std::string_view anchor_id)
    {
        auto mount=view->widgets();auto anchor=take(mount.find(anchor_id));
        good(open_scoped_popup_for(take(mount.find("root")), take(mount.find(id)),
                                   anchor, 0, take(anchor.snapshot()).bounds.height));
    }
    void paint_tools()
    {
        if(!main)return;
        auto mount=view->widgets();
        if(auto curve=mount.find("pressure-curve"))editor::pressure_curve(*curve,main->pressure_min.get(),main->pressure_mid.get(),main->pressure_max.get());
    }
    void preference_tab(Action action)
    {
        if(!secondary||!preferences_view)return;
        auto view = preferences_view;
        auto* backend = secondary;
        backend->general_visible.set(action==Action::general_tab);
        if (preferences_view != view || secondary != backend) return;
        backend->profile_visible.set(action==Action::profile_tab);
        if (preferences_view != view || secondary != backend) return;
        backend->members_visible.set(action==Action::members_tab);
        if (preferences_view != view || secondary != backend) return;
    }
    void capture(ii::gui::Host& window,std::string name)
    {
        auto image=take(window.capture_canvas());
        auto png=ii::image::encode_png({image.width,image.height,ii::image::PixelFormat::rgba8,0,image.rgba});
        check(bool(png),"Cannot encode UI reference capture");
        iiFileProvider::native::File::create(directory/name,{reinterpret_cast<const char*>(png->data()),png->size()});
    }
    // A self-test owns only its isolated temporary documents. Close through
    // the normal document guard and explicitly discard those test documents
    // instead of leaving a save confirmation waiting after the test finishes.
    void close_isolated_self_test()
    {
        check(test && host, "Self-test close requires its isolated host");
        good(host->request_close());
#if CONGREGATION_DESKTOP_DOCUMENTS
        for (int remaining = 32; !closed && main && main->close_document_confirmation.get() && remaining > 0;
             --remaining)
            act(Action::discard_before_close);
        check(closed || !main || !main->close_document_confirmation.get(),
              "Self-test could not resolve its document close confirmations");
#endif
    }
    void reference_capture()
    {
        check(test && !reference_image.empty(),
              "Reference capture requires isolated self-test storage");
        good(host->set_content_size({1999, 1080}));
        const auto bytes=iiFileProvider::native::File::read(reference_image,64*1024*1024);
        auto decoded=take(ii::image::decode({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()}));
        auto image=take(ii::image::to_srgb(decoded));
        auto pixels=makeRasterLayer(image.width,image.height,0);
        for(std::size_t i=0;i<pixels.pixels.size();++i) {
            const auto* c=image.rgba.data()+i*4;
            pixels.pixels[i]=(std::uint32_t(c[3])<<24)|(std::uint32_t(c[0])<<16)|(std::uint32_t(c[1])<<8)|c[2];
        }
        check(current_artwork().create(image.width,image.height),current_artwork().error());
        check(current_artwork().import_pixels(std::move(pixels), "Base painting", 0, 0), current_artwork().error());
        auto document = current_artwork().document();
        const auto image_id = staticLayerSource(document.layers.back())->assetId;
        document.assets.emplace_back(RasterAsset{"reference-empty", makeRasterLayer(1, 1, 0)});
        document.layers.clear();
        const std::array<const char*, 10> names{
            "Painting",      "Highlights", "Color strokes", "Linework", "Shadows",
            "Base painting", "Sky wash",   "Color balance", "Camera",   "Audio"};
        for (std::size_t index = names.size(); index-- > 0;)
        {
            LayerProperties properties{"reference-" + std::to_string(index), names[index]};
            if (index == 1)
            {
                properties.opacity = .72;
                properties.blendMode = RasterBlendMode::Screen;
            }
            if (index == 4)
            {
                properties.opacity = .68;
                properties.blendMode = RasterBlendMode::Multiply;
            }
            document.layers.emplace_back(StaticBitmapLayer{
                std::move(properties), StaticSource{index == 5 ? image_id : "reference-empty"}});
        }
        document.timeline = {{24, 1}, 48};
        check(current_artwork().replace(std::move(document)), current_artwork().error());
        check(current_artwork().select("reference-2"), current_artwork().error());
        timeline_model->set_rate(24);
        timeline_model->set_duration(2);
        timeline_model->scrub(1);
        canvas.fit();
        refresh();
        auto mount=view->widgets();
        const auto bounds = [&](std::string_view id)
        { return take(take(mount.find(id)).snapshot()).bounds; };
        const auto canvas_bounds = bounds("canvas"), toolbar_bounds = bounds("toolbar");
        const auto center_bounds = bounds("canvas-and-timeline");
        const auto inspector_rail_bounds = bounds("inspector-rail-host");
        const auto canvas_footer_bounds = bounds("canvas-footer");
        const auto timeline_bounds = bounds("timeline");
        // The declarative inspector rail owns part of the window width; keep
        // checking that the canvas fills the remaining center without a sidebar.
        check(canvas_bounds.x == center_bounds.x && canvas_bounds.y == center_bounds.y &&
                  canvas_bounds.width == center_bounds.width && canvas_bounds.height > 0 &&
                  canvas_bounds.y + canvas_bounds.height == canvas_footer_bounds.y &&
                  canvas_footer_bounds.y + canvas_footer_bounds.height == timeline_bounds.y &&
                  timeline_bounds.y + timeline_bounds.height == center_bounds.y + center_bounds.height,
              "Canvas did not reclaim the removed asset sidebar width: canvas=" +
                  std::to_string(canvas_bounds.x) + "," + std::to_string(canvas_bounds.y) + "," +
                  std::to_string(canvas_bounds.width) + "," + std::to_string(canvas_bounds.height) +
                  " center=" + std::to_string(center_bounds.x) + "," + std::to_string(center_bounds.width));
        check(!mount.find("sidebar") && !mount.find("asset-results") &&
                  toolbar_bounds.height == 28 && bounds("tool-rail").x == 0 &&
                  bounds("tool-rail").width == 54 && bounds("inspector").width == 352 &&
                  center_bounds.x == 54 && center_bounds.x + center_bounds.width == inspector_rail_bounds.x &&
                  inspector_rail_bounds.width == 22 &&
                  inspector_rail_bounds.x + inspector_rail_bounds.width == bounds("inspector").x &&
                  bounds("timeline").x == center_bounds.x && bounds("timeline").width == center_bounds.width &&
                  bounds("timeline").height == 296,
              "Toolbar-only workspace geometry changed");
        capture(*host, "editor-initial.png");
        iiFileProvider::native::File::create(directory/"layout.json", "{\"canvasX\":"+std::to_string(canvas_bounds.x)+",\"canvasY\":"+std::to_string(canvas_bounds.y)+",\"canvasWidth\":"+std::to_string(canvas_bounds.width)+",\"canvasHeight\":"+std::to_string(canvas_bounds.height)+",\"toolbarHeight\":"+std::to_string(toolbar_bounds.height)+",\"paperX\":"+std::to_string(canvas.viewport().x)+",\"paperY\":"+std::to_string(canvas.viewport().y)+",\"scale\":"+std::to_string(canvas.viewport().scale)+"}\n");
        const auto revision=current_artwork().revision();
        const auto saved = current_artwork().snapshot();
        using K = ii::gui::WidgetInputKind;
        const auto size = bounds("brush-size");
        const auto previous_size = main->parameters->value(ToolParameter::size);
        const double x = size.x + 9 + (size.width - 18) * .7, y = size.y + size.height / 2;
        good(mount.dispatch_input({.kind = K::pointer_down, .x = x, .y = y, .buttons = 1}));
        good(mount.dispatch_input({.kind = K::pointer_move, .x = x, .y = y, .buttons = 1}));
        good(mount.dispatch_input({.kind = K::pointer_up, .x = x, .y = y}));
        const auto moved_size = main->parameters->value(ToolParameter::size);
        const auto moved_position = main->parameters->normalized(ToolParameter::size);
        check(moved_size != previous_size && std::abs(moved_position - .7) < .03,
              "Native slider drag did not adjust logarithmic brush size: value=" +
                  std::to_string(moved_size) + " position=" + std::to_string(moved_position));
        main->reset_parameters();
        auto scroll = take(mount.find("tool-scroll"));
        const auto scroll_bounds = bounds("tool-scroll");
        good(mount.dispatch_input({.kind = K::scroll,
                                   .x = scroll_bounds.x + 100,
                                   .y = scroll_bounds.y + 100,
                                   .scroll_y = 850}));
        check(take(scroll.snapshot()).scroll_offset > 0,
              "Tool panel did not accept native wheel input");
        capture(*host, "tool-dynamics.png");
        good(scroll.set_scroll_offset(5000));
        capture(*host, "tool-taper.png");
        const auto taper = bounds("parameter-taper");
        check(taper.y + taper.height <= scroll_bounds.y + scroll_bounds.height + .01,
              "The final Tool parameter is inaccessible");
        good(scroll.set_scroll_offset(0));
        const auto inspector_segment = [&](int index)
        {
            for (const auto& node : take(mount.snapshot()))
                if (node.id.ends_with("/inspector-segment") &&
                    node.accessibility_name == inspector_segments[std::size_t(index)].name)
                    return take(mount.find(node.id));
            throw std::runtime_error("The expected LVUI inspector segment is missing");
        };
        for (int tab = 1; tab < 4; ++tab)
        {
            good(inspector_segment(tab).activate());
            capture(*host, "options-" + std::to_string(tab) + ".png");
        }
        good(inspector_segment(inspector_tool).activate());
        const auto ruler = bounds("timeline-ruler");
        const double tick_x = ruler.x + 416 + (ruler.width - 416) * .625;
        good(mount.dispatch_input(
            {.kind = K::pointer_down, .x = tick_x, .y = ruler.y + 30, .buttons = 1}));
        good(mount.dispatch_input({.kind = K::pointer_up, .x = tick_x, .y = ruler.y + 30}));
        // LVUI InputField rasterizes its text, but exposes the value through
        // the native text provider used by platform accessibility services.
        const auto time_label =
            take(take(mount.find("timeline-time")).text_content({0, 9})).text;
        check(timeline_model->frame() == 30 &&
                  time_label == "00:01.250",
              "Timeline did not snap time to frame ticks");
        check(current_artwork().revision() == revision && current_artwork().snapshot() == saved,
              "Tool, panel or timeline navigation changed saved document data");
        good(mount.dispatch_input(
            {.kind = K::pointer_down, .x = tick_x, .y = ruler.y + 30, .alt = true, .buttons = 1}));
        good(mount.dispatch_input(
            {.kind = K::pointer_move, .x = tick_x, .y = ruler.y + 6, .alt = true, .buttons = 1}));
        good(mount.dispatch_input(
            {.kind = K::pointer_up, .x = tick_x, .y = ruler.y + 6, .alt = true}));
        check(current_artwork().document().timeline.frameRate.numerator == 30 &&
                  current_artwork().revision() == revision + 1,
              "Timeline tick rate adjustment did not commit one document edit");
        check(current_artwork().undo(), current_artwork().error());
        timeline_model->set_rate(24);
        timeline_model->scrub(1);
        refresh();
        auto layer_surface = take(mount.find("layers"));
        good(layer_surface.focus());
        good(mount.dispatch_input({.kind = K::key_down, .key = ii::gui::WidgetKey::enter}));
        check(take(take(mount.find("rename-layer")).snapshot()).opened,
              "Timeline layer rename did not open");
        good(take(mount.find("layer-name")).focus());
        good(mount.dispatch_input({.kind = K::key_down, .key = ii::gui::WidgetKey::select_all}));
        good(mount.dispatch_input({.kind = K::text, .text = "Verified layer"}));
        good(take(mount.find("commit-layer-name")).activate());
        const auto renamed =
            std::ranges::find_if(current_artwork().document().layers, [](const auto& layer)
                                 { return layerProperties(layer).id == "reference-2"; });
        check(renamed != current_artwork().document().layers.end() &&
                  layerProperties(*renamed).name == "Verified layer",
              "Timeline rename did not commit to the document");
        check(current_artwork().undo(), current_artwork().error());
        const auto layer_bounds = bounds("layers");
        good(mount.dispatch_input({.kind = K::pointer_down,
                                   .x = layer_bounds.x + 100,
                                   .y = layer_bounds.y + 2 * 22 + 11,
                                   .buttons = 1}));
        good(mount.dispatch_input({.kind = K::pointer_move,
                                   .x = layer_bounds.x + 100,
                                   .y = layer_bounds.y + 4 * 22 + 11,
                                   .buttons = 1}));
        good(mount.dispatch_input(
            {.kind = K::pointer_up, .x = layer_bounds.x + 100, .y = layer_bounds.y + 4 * 22 + 11}));
        check(layerProperties(current_artwork().document().layers[5]).id == "reference-2",
              "Timeline layer drag did not preserve the displayed compositing order");
        check(current_artwork().undo(), current_artwork().error());
        capture(*host, "editor.png");
        const auto before_play = timeline_model->frame();
        const auto play_revision = current_artwork().revision();
        good(host->window_action(ii::gui::WindowAction::raise));
        good(take(mount.find("timeline-play")).activate());
        verify_reference_playback(before_play, play_revision,
                                  ii::runtime::Clock::now() + std::chrono::seconds(15));
    }
    void verify_reference_playback(int before_play, std::uint64_t revision,
                                   ii::runtime::Clock::time_point limit)
    {
        check(current_artwork().revision() == revision, "Playback changed the saved document revision");
        if (timeline_model->frame() != before_play)
        {
            timeline_model->playing(false);
            std::cout << "CONGREGATION_FIGMA_UI_OK size=1999x1080 parameters=22 drag=true "
                         "scroll=true time=true rate=true playback=true "
                         "navigation_revision=false qt=false captures="
                      << path_text(directory) << '\n';
            close_isolated_self_test();
            return;
        }
        check(ii::runtime::Clock::now() < limit,
              "Native display frames did not advance timeline playback; callbacks=" +
                  std::to_string(take(host->stats()).display_callbacks));
        const auto weak = weak_from_this();
        const auto completion = host->executor().after(std::chrono::milliseconds(100),
                                                       [weak, before_play, revision, limit]
                                                       {
                                                           if (auto p = weak.lock())
                                                               p->verify_reference_playback(
                                                                   before_play, revision, limit);
                                                       });
        check(bool(completion), "Cannot schedule native playback verification");
    }
    void capture_evidence(ii::gui::Host& source, std::string_view name)
    {
        const auto image = take(source.capture_canvas());
        const auto graphics = take(source.graphics_info());
        const auto window = take(source.snapshot());
        const auto png = take(ii::image::encode_png(
            {image.width, image.height, ii::image::PixelFormat::rgba8, 0, image.rgba}));
        const auto output = test ? directory : directory / "device-diagnostics";
        iiFileProvider::native::File::createDirectories(output);
        iiFileProvider::native::File::write(output / (std::string(name) + ".png"),
            {reinterpret_cast<const char*>(png.data()), png.size()});
        iiFileProvider::native::File::write(output / (std::string(name) + ".json"), json(Value(Object{
            {"mode", Value(test ? "isolated-test" : "normal")}, {"visible", Value(window.visible)},
            {"logical_width", Value(window.size.width)}, {"logical_height", Value(window.size.height)},
            {"pixel_width", Value(image.width)}, {"pixel_height", Value(image.height)},
            {"renderer", Value(graphics.api == ii::gui::GraphicsApi::vulkan ? "Vulkan" : "Metal")},
            {"adapter", Value(graphics.adapter)}, {"hardware", Value(graphics.hardware)},
            {"presentations", Value(graphics.presentations)}, {"licensed", Value(license.licensed)}})));
    }
    void self_test()
    {
        check(test && main, "Isolated self-test state missing");
        const auto license_revision = current_artwork().revision();
        main->licensed.set(false);
        main->needs_license.set(true);
        view->refresh_document(current_artwork().document(), current_artwork().selected());
        capture_evidence(*host, "unlicensed");
        good(take(view->widgets().find("dismiss-license")).activate());
        check(!main->needs_license.get(), "License explanation did not dismiss");
        capture_evidence(*host, "dismissed-license");
        main->licensed.set(true);
        main->needs_license.set(false);
        view->refresh_document(current_artwork().document(), current_artwork().selected());
        check(current_artwork().revision() == license_revision, "License screen changed the document");
#if defined(__APPLE__) && TARGET_OS_IOS
        check(iisacc::updates::native::platform_key() == "ios-arm64", "Wrong iPad update platform");
#endif
        const auto mount = view->widgets();
        check(take(host->snapshot()).visible, "Native window is not visible");
        check(&engine.events() == &app.event_loop(), "Engine created a second Core event loop");
#if defined(__APPLE__)
        constexpr auto primary_api = ii::gui::GraphicsApi::metal;
#elif defined(_WIN32)
        constexpr auto primary_api = ii::gui::GraphicsApi::direct3d11;
#else
        constexpr auto primary_api = ii::gui::GraphicsApi::vulkan;
#endif
        check(take(host->graphics_info()).api == (renderer == ii::gui::Renderer::vulkan
                                                      ? ii::gui::GraphicsApi::vulkan
                                                      : primary_api),
              "Requested renderer was not used");
        const auto original = current_artwork().snapshot();
        result(current_artwork().open(directory/"missing-ui-test.iisc"));
        check(take(take(mount.find("status-notice")).snapshot()).opened&&current_artwork().snapshot()==original,"Rejected file open must report an error without altering the canvas");
        act(Action::close_notice);
        auto weak = weak_from_this();
        after_setup = [weak, original]
        {
            if (auto p = weak.lock())
            {
                check(p->setup && p->setup_host, "Canvas child did not open for cancellation");
                auto child = p->setup_host;
                p->act(Action::new_document);
                check(p->setup_host == child, "Repeated New created a duplicate child window");
                p->setup->custom_size();
                p->setup->set_background("Black");
                p->act(Action::cancel_canvas);
                check(take(child->snapshot()).closed && p->current_artwork().snapshot() == original,
                      "Cancel changed the existing document");
                p->after_setup = [weak, original] {
                    if (auto next = weak.lock()) next->self_test_editor(original);
                };
                p->act(Action::new_document);
            }
        };
        auto timeout = host->executor().after(
            std::chrono::seconds(240),
            [] { throw std::runtime_error("Native self-test did not finish"); });
        check(bool(timeout), "Self-test timeout admission failed");
        deadline = timeout.token;
        act(Action::new_document);
    }
    void self_test_editor(const std::string& original)
    {
        const auto mount = view->widgets();
        check(setup && setup_host, "Native canvas setup did not open");
        capture_evidence(*setup_host, "new-canvas");
        setup->set_new_width("0");
        check(!take(take(setup_view->widgets().find("create-canvas")).snapshot()).enabled,"Invalid canvas size did not disable Create");
        act(Action::create_canvas);
        check(current_artwork().snapshot() == original && !take(setup_host->snapshot()).closed,
              "Rejected canvas setup changed the document");
        setup->set_new_width("128");
        setup->set_new_height("96");
        check(take(take(setup_view->widgets().find("create-canvas")).snapshot()).enabled,"Valid canvas size did not enable Create");
        act(Action::create_canvas);
        check(current_artwork().document().extent == CanvasExtent{128, 96} &&
                  take(setup_host->snapshot()).closed,
              "Native canvas setup failed");
        check(current_artwork().creation() && current_artwork().creation()->background == "White" &&
                  current_artwork().document().layers.size() == 2, "New canvas did not apply its default background");
        const auto initial_layers = current_artwork().document().layers.size();
        good(take(mount.find("brush-color")).activate());
        check(take(take(mount.find("color-popup")).snapshot()).opened,
              "Native color picker did not open");
        take(host->capture_canvas());
        good(take(mount.find("color-popup")).close_popup());
        good(take(mount.find("brush")).activate());
        good(take(mount.find("brush-popup")).close_popup());
        main->set_brush_size(12);
        good(color->set_color({.1, .2, 1, 1}));
        const auto revision = current_artwork().revision();
        auto bounds = take(take(mount.find("canvas")).snapshot()).bounds;
        auto point = [&](double x, double y, ii::gui::WidgetInputKind kind)
        {
            auto v = canvas.viewport();
            return ii::gui::WidgetInput{.kind = kind,
                                        .x = bounds.x + v.x + x * v.scale,
                                        .y = bounds.y + v.y + y * v.scale,
                                        .device = ii::gui::PointerDevice::pen,
                                        .pressure = .5,
                                        .device_id = 42,
                                        .buttons = 1};
        };
        // Dispatch the modified drags through the mounted native canvas. The
        // command must reach the active profile without opening a paint gesture.
        const auto original_hardness = main->parameters->value(ToolParameter::hardness);
        main->set_parameter(ToolParameter::hardness, 50);
        const auto adjust_brush = [&](double dx, double dy)
        {
            using Kind = ii::gui::WidgetInputKind;
            auto input = point(64, 48, Kind::pointer_down);
            input.device = ii::gui::PointerDevice::mouse;
            input.device_id = 0;
            input.pressure = 1;
            input.meta = input.alt = true;
            good(mount.dispatch_input(input));
            input.kind = Kind::pointer_move;
            input.x += dx;
            input.y += dy;
            good(mount.dispatch_input(input));
            input.kind = Kind::pointer_up;
            input.buttons = 0;
            good(mount.dispatch_input(input));
        };
        adjust_brush(24, 0);
        check(main->brush_size.get() == 36 && main->hardness.get() == .5,
              "Right drag did not increase only the brush size");
        adjust_brush(-24, 0);
        check(main->brush_size.get() == 12 && main->hardness.get() == .5,
              "Left drag did not decrease only the brush size");
        adjust_brush(0, -25);
        check(main->hardness.get() == .25 && main->brush_size.get() == 12,
              "Upward drag did not decrease only the brush hardness");
        adjust_brush(0, 25);
        check(main->hardness.get() == .5 && main->brush_size.get() == 12 &&
                  !canvas.interaction_active() && current_artwork().revision() == revision,
              "Downward drag did not restore brush hardness without a canvas edit");
        main->set_parameter(ToolParameter::hardness, original_hardness);
        std::cout << "NATIVE_BRUSH_POINTER_OK size_px=12,36,12 hardness_pct=50,25,50" << std::endl;
        const auto loop_before = app.event_loop().stats();
        const auto status_before = main->status.stats();
        good(mount.dispatch_input(point(12, 12, ii::gui::WidgetInputKind::pointer_down)));
        for (int sample = 1; sample < 32; ++sample)
        {
            const double progress = double(sample) / 32;
            auto move = point(12 + 36 * progress, 12 + 18 * progress, ii::gui::WidgetInputKind::pointer_move);
            move.pressure = .2 + .6 * progress;
            move.timestamp = progress;
            good(mount.dispatch_input(move));
        }
        good(mount.dispatch_input(point(48, 30, ii::gui::WidgetInputKind::pointer_up)));
        const auto loop_after = app.event_loop().stats();
        const auto status_after = main->status.stats();
        std::cout << "NATIVE_INPUT_TRACE synthetic_events=33 loop_executed_delta="
                  << loop_after.executed - loop_before.executed
                  << " loop_submitted_delta=" << loop_after.submitted - loop_before.submitted
                  << " status_revision_delta=" << status_after.revision - status_before.revision
                  << " status_pending=" << status_after.pending
                  << " status_dispatching=" << status_after.dispatching << std::endl;
        check(current_artwork().revision() == revision + 1,
              "Native pen stroke did not produce one durable edit");
        auto pixels = renderFrame(current_artwork().document(), 0).pixels.pixels;
        check(std::ranges::any_of(pixels, [](auto p) { return p != 0xffffffffU; }),
              "Native canvas did not paint over its white background");
        const auto stroke_pixels=renderFrame(current_artwork().document(),0).pixels;
        check(stroke_pixels.pixels[12*stroke_pixels.width+12] != 0xffffffffU,"Surface coordinates were not mapped to the canvas stroke origin");
        check(stroke_pixels.pixels[21*stroke_pixels.width+30] != 0xffffffffU,"Repeated pen input did not paint along the stroke");
        auto canceled = current_artwork().snapshot();
        auto canceled_revision = current_artwork().revision();
        good(mount.dispatch_input(point(60, 35, ii::gui::WidgetInputKind::pointer_down)));
        good(mount.dispatch_input({.kind = ii::gui::WidgetInputKind::focus_lost}));
        check(current_artwork().snapshot() == canceled && current_artwork().revision() == canceled_revision,
              "Native focus cancellation persisted preview pixels");
        popup("text-popup","text");
        good(take(mount.find("text-value")).focus());
        act(Action::undo);
        check(current_artwork().snapshot() == canceled, "Text editing menu action undid the canvas");
        good(take(mount.find("text-popup")).close_popup());
        good(take(mount.find("brush")).focus());
        auto saved = current_artwork().snapshot();
        const auto before_pan = current_artwork().revision();
        good(take(mount.find("pan")).activate());
        auto down = point(20, 20, ii::gui::WidgetInputKind::pointer_down);
        good(mount.dispatch_input(down));
        down.kind = ii::gui::WidgetInputKind::pointer_move;
        down.x += 30;
        down.y += 12;
        good(mount.dispatch_input(down));
        down.kind = ii::gui::WidgetInputKind::pointer_up;
        good(mount.dispatch_input(down));
        act(Action::zoom_in);
        check(current_artwork().revision() == before_pan && current_artwork().snapshot() == saved,
              "Navigation changed saved artwork");
        const auto before_gesture = canvas.viewport().scale;
        good(mount.dispatch_input({.kind = ii::gui::WidgetInputKind::key_down,
                                   .key = ii::gui::WidgetKey::space,
                                   .control = true}));
        auto gesture = point(20, 20, ii::gui::WidgetInputKind::pointer_down);
        gesture.control = true;
        good(mount.dispatch_input(gesture));
        gesture.kind = ii::gui::WidgetInputKind::pointer_move;
        gesture.x += 20;
        good(mount.dispatch_input(gesture));
        gesture.kind = ii::gui::WidgetInputKind::pointer_up;
        good(mount.dispatch_input(gesture));
        good(mount.dispatch_input(
            {.kind = ii::gui::WidgetInputKind::key_up, .key = ii::gui::WidgetKey::space}));
        check(canvas.viewport().scale != before_gesture && current_artwork().snapshot() == saved,
              "Temporary zoom changed saved artwork or did not zoom");
        good(mount.dispatch_input({.kind = ii::gui::WidgetInputKind::key_down,
                                   .key = ii::gui::WidgetKey::character,
                                   .text = "z",
                                   .meta = true}));
        check(renderFrame(current_artwork().document(), 0).pixels.pixels != pixels,
              "Native Undo action failed");
        good(mount.dispatch_input({.kind = ii::gui::WidgetInputKind::key_down,
                                   .key = ii::gui::WidgetKey::character,
                                   .shift = true,
                                   .text = "z",
                                   .meta = true}));
        check(renderFrame(current_artwork().document(), 0).pixels.pixels == pixels,
              "Native Redo action failed");
        act(Action::add_layer);
        check(current_artwork().document().layers.size() == initial_layers + 1, "Layer action failed");
        result(current_artwork().rename(current_artwork().selected(), "검증 레이어"));
        check(!layer_source->rows()->empty() && layer_source->rows()->front().label == "검증 레이어",
              "Reactive layer list did not update");
        auto placed = encodeBitmap(makeRasterLayer(2, 2, 0xff22cc66));
        check(placed.ok(), placed.result.message);
        auto dropped = std::make_shared<ii::gui::ClipboardContent>();
        dropped->image_mime = "image/png";
        dropped->image = std::move(placed.bytes);
        auto drop = point(90, 70, ii::gui::WidgetInputKind::drop);
        drop.content = std::move(dropped);
        good(mount.dispatch_input(drop));
        check(layerProperties(current_artwork().document().layers.back()).name == "Dropped image",
              "Native image drop was not placed");
        main->text_value.set("한글\nNative");
        act(Action::text);
        good(take(mount.find("text-popup")).close_popup());
        good(mount.dispatch_input(point(8, 65, ii::gui::WidgetInputKind::pointer_down)));
        check(layerProperties(current_artwork().document().layers.back()).name.starts_with("Text: 한글"),
              "Native multiline text was not placed");
        const auto text_layer_id = layerProperties(current_artwork().document().layers.back()).id;
        const auto picked_revision = current_artwork().revision();
        canvas.tool = "eyedropper";
        good(mount.dispatch_input(point(90, 70, ii::gui::WidgetInputKind::pointer_down)));
        check(current_artwork().revision() == picked_revision && canvas.tool == "brush",
              "Color sampling modified the saved document");
        check(current_artwork().shape("ellipse", {20, 20}, {70, 60}, 0xffee4400, 2, false), current_artwork().error());
        check(current_artwork().save(directory / "native.iisc"), current_artwork().error());
        check(current_artwork().export_image(directory / "native.png", "png"), current_artwork().error());
        auto expected = renderFrame(current_artwork().document(), 0).pixels.pixels;
        const auto before_psd = current_artwork().snapshot();
        // The native writer refuses to discard editable text silently. Verify
        // that contract before explicitly rasterizing only the text for PSD.
        check(!current_artwork().export_image(directory / "native.psd", "psd") &&
                  current_artwork().error().find("PSD cannot preserve editable text sources") != std::string::npos &&
                  current_artwork().snapshot() == before_psd,
              "PSD export must preserve editable text by rejecting an implicit rasterization");
        check(current_artwork().select(text_layer_id), current_artwork().error());
        check(current_artwork().rasterize_layer_content(LayerRasterizationMode::type, 0), current_artwork().error());
        check(renderFrame(current_artwork().document(), 0).pixels.pixels == expected,
              "Explicit text rasterization changed the rendered canvas");
        check(current_artwork().export_image(directory / "native.psd", "psd"), current_artwork().error());
        check(current_artwork().open(directory / "native.iisc"), current_artwork().error());
        check(renderFrame(current_artwork().document(), 0).pixels.pixels == expected,
              "Save/reopen changed final pixels");
        refresh();
        auto weak = weak_from_this();
        after_preferences = [weak]
        {
            if (auto p = weak.lock())
                p->self_test_finish();
        };
        act(Action::preferences);
    }
    void self_test_finish()
    {
        check(bool(preferences_host) && secondary, "Secondary native window did not open");
        const auto preferences_revision = current_artwork().revision();
        secondary->set_name("Native Artist 한글");
        secondary->set_flow(.7);
        secondary->set_stabilizer(.2);
        set_avatar(directory / "native.png");
        check(avatar && avatar->rgba()[3] == 0 &&
                  preferences.profile_name == "Native Artist 한글" && canvas.settings.flow == .7,
              "Native profile or brush preferences failed");
        check(current_artwork().revision() == preferences_revision, "Preferences changed saved artwork");
        ++self_test_preference_round;
        if (self_test_preference_round < 6)
        {
            const auto weak = weak_from_this();
            after_preferences = [weak] { if (auto p = weak.lock()) p->self_test_finish(); };
            good(preferences_host->request_close());
            act(Action::preferences);
            return;
        }
        std::cout << "NATIVE_VIEWMODEL_TRACE preference_openings=" << self_test_preference_round << std::endl;
        good(preferences_host->request_close());
        auto capture = take(host->capture_canvas());
        const auto graphics = take(host->graphics_info());
        const auto used_api = graphics.api;
        auto png = ii::image::encode_png(
            {capture.width, capture.height, ii::image::PixelFormat::rgba8, 0, capture.rgba});
        check(bool(png), "Cannot encode native evidence image");
        iiFileProvider::native::File::create(
            directory / (used_api == ii::gui::GraphicsApi::vulkan       ? "vulkan.png"
                         : used_api == ii::gui::GraphicsApi::direct3d11 ? "direct3d11.png"
                                                                        : "metal.png"),
            {reinterpret_cast<const char*>(png->data()), png->size()});
        iiFileProvider::native::File::write(directory / "success.json", json(Value(Object{
            {"status", Value("passed")}, {"qt", Value(false)}, {"new_canvas", Value(true)},
            {"unlicensed_shell", Value(true)},
            {"cancel_preserves_document", Value(true)}, {"pen_route", Value(true)},
            {"physical_pencil_tested", Value(false)}, {"save_reopen", Value(true)},
            {"renderer", Value(used_api == ii::gui::GraphicsApi::vulkan ? "Vulkan" : "Metal")},
            {"adapter", Value(graphics.adapter)}, {"hardware", Value(graphics.hardware)},
            {"pixel_width", Value(capture.width)}, {"pixel_height", Value(capture.height)},
            {"presentations", Value(graphics.presentations)}})));
        std::cout << "CONGREGATION_NATIVE_OK qt=false lvui=html-inline lvrs=false core_loop=shared "
                     "pen=true cancel=true undo=true layers=true navigation_readonly=true "
                     "save_reopen=true png=true psd=true secondary=true setup=true popup=true "
                     "profile=true image_drop=true text=true eyedropper=true "
                     "text_shortcut_guard=true renderer="
                  << (used_api == ii::gui::GraphicsApi::vulkan       ? "Vulkan"
                      : used_api == ii::gui::GraphicsApi::direct3d11 ? "Direct3D11"
                                                                     : "Metal")
                  << " tiles=" << canvas.viewport().visible_tiles
                  << " captures=" << path_text(directory) << std::endl;
        close_isolated_self_test();
    }
};
} // namespace congregation::native

ii::core::Result<void> ii::runtime::configure_application(Application& app)
{
    using namespace congregation::native;
#if defined(__APPLE__) && !TARGET_OS_IPHONE
    // Resolve the actual executable through the OS, then retain its shared
    // update lease until the application and all attachments have retired.
    std::uint32_t executableSize = 0;
    (void)_NSGetExecutablePath(nullptr, &executableSize);
    if (!executableSize || executableSize > 1024 * 1024)
        return core::fail(core::ErrorCode::failed, "Cannot identify the application for update coordination");
    std::vector<char> executable(executableSize);
    if (_NSGetExecutablePath(executable.data(), &executableSize) != 0)
        return core::fail(core::ErrorCode::failed, "Cannot identify the application for update coordination");
    auto protectedRun = iisacc::updates::native::protect_application_run(executable.data(), "congregation");
    if (!protectedRun)
        return core::fail(core::ErrorCode::failed, "Update recovery is required. Open Society to continue.");
    auto updateLease = std::make_shared<std::optional<iisacc::updates::native::ApplicationLease>>(std::move(*protectedRun));
    auto retained = app.attach_before_driver({"society-update-gate",
        [updateLease](Application&) -> core::Result<void> { return {}; },
        [updateLease]() -> core::Result<void> { return {}; }});
    if (!retained) return retained;
#endif
    if (app.arguments().size() > 1 && app.arguments()[1] == "--mask-agent") {
        auto root = std::filesystem::temp_directory_path();
        if (app.arguments().size() == 4 && app.arguments()[2] == "--mask-agent-root")
            root = native_path(app.arguments()[3]);
        else if (app.arguments().size() != 2)
            return core::fail(core::ErrorCode::invalid_argument, "Usage: Congregation --mask-agent [--mask-agent-root directory]");
        if (!std::filesystem::is_directory(root))
            return core::fail(core::ErrorCode::invalid_argument, "Mask agent temporary root must be an existing directory");
        return app.set_driver({
            .run = [root](const ApplicationStart& start) -> core::Result<void> {
                if (auto started = start(); !started) return started;
                if (!serve_mask_agent(std::cin, std::cout, root))
                    return core::fail(core::ErrorCode::failed, "Mask agent stream failed");
                return {};
            },
            .request_close = []() -> core::Result<void> { return {}; }
        });
    }
    bool test = false, device_evidence = false;
    std::filesystem::path directory, initial_file, reference_image;
    ii::gui::Renderer renderer = ii::gui::Renderer::automatic;
    for (std::size_t i = 1; i < app.arguments().size(); ++i)
    {
        const auto& arg = app.arguments()[i];
        if (arg == "--self-test" && i + 1 < app.arguments().size())
        {
            test = true;
            directory = native_path(app.arguments()[++i]);
        }
        else if (arg == "--device-self-test")
        {
            test = true;
            directory = congregation::application_data() / "device-tests";
            iiFileProvider::native::File::createDirectories(directory);
        }
        else if (arg == "--device-evidence") device_evidence = true;
        else if(arg == "--ui-reference" && i+1<app.arguments().size()) reference_image=native_path(app.arguments()[++i]);
        else if (arg == "--renderer" && i + 1 < app.arguments().size())
        {
            const auto& value = app.arguments()[++i];
            if (value == "vulkan")
                renderer = ii::gui::Renderer::vulkan;
            else if (value == "native")
                renderer = ii::gui::Renderer::native;
            else if (value == "auto")
                renderer = ii::gui::Renderer::automatic;
            else
                return core::fail(core::ErrorCode::invalid_argument,
                                  "Renderer must be auto, native or vulkan");
        }
        else if (!arg.starts_with("-") && initial_file.empty())
            initial_file = native_path(arg);
        else
            return core::fail(core::ErrorCode::invalid_argument,
                              "Usage: Congregation [document] [--renderer native|vulkan] "
                              "[--self-test existing-directory | --device-self-test] "
                              "[--ui-reference image]");
    }
    if(!reference_image.empty()&&!test) return core::fail(core::ErrorCode::invalid_argument,"UI reference capture requires --self-test");
    if (test)
    {
        if (directory.empty() || !std::filesystem::is_directory(directory))
            return core::fail(core::ErrorCode::invalid_argument,
                              "Self-test requires an existing isolated directory");
        auto child = directory / ("congregation-" + congregation::uuid());
        iiFileProvider::native::File::createDirectories(child);
        directory = std::move(child);
    }
    else
        directory = congregation::application_data();
    auto state = std::make_shared<State>(app, test, directory);
    state->device_evidence = device_evidence;
    state->renderer = renderer;
    state->reference_image=std::move(reference_image);
    state->initial_file = std::move(initial_file);
    auto weak = std::weak_ptr<State>(state);
    auto options = MainView::options();
    options.renderer = renderer;
    options.event_loop = &app.event_loop();
    options.frame_loop = &app.frame_loop();
    state->host = take(
        gui::attach_application(app, options,
                                {.opened =
                                     [weak]
                                 {
                                     if (auto p = weak.lock()) {
                                         p->start();
#if CONGREGATION_DESKTOP_DOCUMENTS
                                         p->refresh_display_profile();
#endif
                                     }
                                 },
                                 .resized = [weak](ii::gui::Size size) { if(auto p=weak.lock();p&&p->view) { if(auto root=p->view->widgets().find("root"))good(root->set_extent(size)); p->update_global_menu_size(size); p->present_error(true); } },
                                 .close_requested =
                                     [weak]
                                 {
#if CONGREGATION_DESKTOP_DOCUMENTS
                                     if (auto p = weak.lock()) {
                                         try { return p->request_window_close(); }
                                         catch (const std::exception& error) {
                                             p->document_close_guard.pending = false;
                                             try { p->report_error(error.what()); } catch (...) {}
                                         } catch (...) {
                                             p->document_close_guard.pending = false;
                                         }
                                     }
                                     // A failing close callback must never authorize destruction.
                                     return false;
#else
                                     return true;
#endif
                                 },
                                 .closed =
                                     [weak]
                                 {
                                     if (auto p = weak.lock())
                                     {
                                         p->closed = true;
#if CONGREGATION_DESKTOP_DOCUMENTS
                                         p->sequence_owner_closed->store(true,std::memory_order_relaxed);
                                         if (p->sequence_render_cancel)
                                             p->sequence_render_cancel->store(true,std::memory_order_relaxed);
                                         if (p->sequence_batch_cancel)
                                             p->sequence_batch_cancel->store(true,std::memory_order_relaxed);
#endif
#if CONGREGATION_DESKTOP_PRINT
                                         if (p->print_stop) p->print_stop->store(true,std::memory_order_relaxed);
#endif
#if CONGREGATION_DESKTOP_SEMANTIC
                                         if (p->generation_stop) p->generation_stop->store(true,std::memory_order_relaxed);
#endif
                                         p->selected_content->set_resolver({});
                                         p->selected_content->publish({});
                                         p->agent_worker.request_stop();
                                         p->current_artwork().close_temporary();
                                         p->current_artwork().cancel();
                                         p->session.stop();
                                         p->discovery.stop();
                                         p->updater.cancelUpdate();
                                         p->image_http.cancel();
                                     }
                                 },
                                 .files_opened =
                                     [weak](std::vector<std::string> paths)
                                 {
                                     if (auto p = weak.lock(); p && !p->test && !paths.empty())
                                     {
#if CONGREGATION_DESKTOP_DOCUMENTS
                                         // OS file-open events use the same owner-preserving
                                         // path as the File menu, including multiple files.
                                         try {
                                             for (const auto& path : paths)
                                                 p->open_document_path(std::filesystem::absolute(native_path(path)));
                                         } catch (const std::exception& error) { p->report_error(error.what()); }
#else
                                         const bool opened = p->current_artwork().open(native_path(paths.front()));
                                         p->result(opened);
                                         if (opened) { p->placeholder = false; p->startup_pending = false; }
                                         p->canvas.fit();
                                         p->update_document_info();
#endif
                                     }
                                 }}));
#if CONGREGATION_DESKTOP_DOCUMENTS
    good(state->host->set_display_profile_handler([weak] {
        if (auto owner=weak.lock();owner && !owner->closed) {
            try {owner->refresh_display_profile();}
            catch (const std::exception& error) {owner->report_error(error.what());}
        }
    }));
#endif
    auto cleanup =
        app.attach({"native-state", [](Application&) -> core::Result<void> { return {}; },
                    [state]() -> core::Result<void>
                    {
                        state->canvas_tool_bindings.reset();
                        state->main = nullptr;
                        state->secondary = nullptr;
                        state->engine.stop();
                        if (state->test && !state->closed)
                            return core::fail(core::ErrorCode::failed, "Native host did not close");
                        return {};
                    }});
    if (!cleanup)
        return cleanup;
    return app.attach(gui::view_attachment(
        "main-lvui", state->host, state->view,
        std::function<void(MainView::Scope&)>{[weak](MainView::Scope& scope)
                                              {
                                                  if (auto p = weak.lock())
                                                      p->bind(scope.backend_0, false);
                                              }}));
}
