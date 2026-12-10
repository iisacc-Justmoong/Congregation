#pragma once
#include "CanvasMirror.h"
#include "Artwork.h"
#include "CanvasTilePolicy.h"
#include "QuickMask.h"
#include "SnapLayerTargets.h"
#include "SnapSolver.h"
#include "SmartGuides.h"
#include "ProofPreview.h"
#if CONGREGATION_LAYER_SLICE_API
#include "LayerSlicePlan.h"
#include "GuidePlan.h"
#include "Scene3DStroke.h"
#endif
#include "Tools/StrokeProfile.h"
#include <iiGUI>
#include <chrono>
#include <cstddef>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

namespace congregation::native
{
enum class ToolParameter : std::size_t;
class CanvasPointerDrawing;

struct Viewport final
{
    double scale = 1, x = 0, y = 0, width = 1, height = 1;
    std::size_t visible_tiles = 0;
    std::uint64_t uploads = 0;
    // Successful CPU composition calls, independent of the number of tiles.
    std::uint64_t composition_batches = 0;
};
#if CONGREGATION_LAYER_SLICE_API
// An immutable preview request owns brush pixels and shared archive/selection
// snapshots. Epoch and revision let the view reject stale worker results.
struct Scene3DStrokePreview final {
    std::filesystem::path recovery;
    std::uint64_t revision=0,generation=0,epoch=0;
    std::string layer,asset;
    iiSharedCanvas::FrameIndex frame=0;
    bool erase=false;
    std::shared_ptr<const std::vector<std::uint8_t>> archive;
    std::shared_ptr<const iiSharedCanvas::RasterMask> selection;
    std::shared_ptr<const iiSharedCanvas::TiledMask> tiled_selection;
    ::RasterLayer pixels;
};
#endif
class CanvasView final
{
  public:
    explicit CanvasView(Artwork& artwork, std::size_t layer_budget = canvas_tile_layer_budget);
    ~CanvasView();
    CanvasView(const CanvasView&) = delete;
    CanvasView& operator=(const CanvasView&) = delete;
    // Rebind the caller-owned document only when neither document has a live
    // input and this view has no unfinished crop, polygon or quick mask. The
    // caller keeps both owners alive until return, serializes all access, and
    // retains the new owner while the view is attached. A successful switch
    // clears document-specific previews, selects frame zero and fits the new
    // extent without editing either document or its history.
    [[nodiscard]] bool switch_document(Artwork&);
    // The borrowed owner remains externally managed; no access is extended.
    [[nodiscard]] bool references_document(const Artwork& value) const noexcept { return artwork_ == &value; }
    void attach(ii::gui::Widget, ii::gui::Widget paint_host = {});
    void resize(ii::gui::Rect);
    void initialize_document();
    void prepare_change(const DocumentChange&, const iiSharedCanvas::Document& before,
                        const iiSharedCanvas::Document& after);
    void refresh_change(const DocumentChange&);
    void render();
    // Release recomputable frame-composite cache entries that can contain
    // video. Current drawing owners retain their image until replacement;
    // document data and history are untouched. The caller supplies the same
    // borrowed document represented by the cache and its stroke state, and
    // serializes access on the owner thread. An active interaction returns
    // nullopt without changing the cache.
    [[nodiscard]] std::optional<std::size_t> purge_video_cache(
        const iiSharedCanvas::Document& document, bool document_stroke_active) noexcept;
    [[nodiscard]] bool paint_profiling_enabled() const noexcept { return stroke_profile_.enabled(); }
    void presentation_queued(std::chrono::steady_clock::time_point timestamp) noexcept;
    void fit();
    // Fit an externally calculated document-space layer rectangle. Invalid
    // geometry leaves the viewport unchanged; the view never owns the source
    // document or bounds query. Calls run on the owner thread.
    [[nodiscard]] bool fit_layer(iiSharedCanvas::CanvasRegion);
    // Fit the selected layer's owning artboard in the current viewport. A
    // missing artboard or invalid viewport returns false without mutation.
    // This is view state only; document, selection and history remain owned by
    // Artwork. Calls must be serialized with the owner-thread view updates.
    [[nodiscard]] bool fit_artboard();
    void zoom(double factor, double x = -1, double y = -1);
    // Set a finite positive absolute scale around the viewport center. Invalid
    // input leaves the viewport unchanged; normal zoom limits still apply.
    void set_zoom(double scale);
    // A window-local view reflection. The owner serializes calls with input;
    // active gestures are rejected without editing document or history.
    [[nodiscard]] bool set_view_flipped(bool flipped);
    [[nodiscard]] bool view_flipped() const noexcept { return view_flipped_; }
    // Toggle the window-local non-square-pixel preview around the viewport
    // center. Active gestures are rejected; document and history are not edited.
    [[nodiscard]] bool set_pixel_aspect_correction(bool enabled);
    [[nodiscard]] bool pixel_aspect_correction() const noexcept { return pixel_aspect_correction_; }
    // A window-local repeating presentation for a finite, single canvas.
    // Switching rejects active gestures; painting folds supported raster
    // strokes into one undo entry. The caller serializes view and document use.
    [[nodiscard]] bool set_pattern_preview(bool enabled);
    [[nodiscard]] bool pattern_preview() const noexcept { return pattern_preview_; }
    // Atomically replace this view's detached proof settings and recompute only
    // composed image tiles. Invalid profiles, an active gesture or a render
    // failure retain the prior settings and visible drawing. The caller owns
    // scheduling on the window thread; the document and history are untouched.
    [[nodiscard]] std::expected<void,std::string> set_proof_preview(std::optional<ProofPreviewSettings>);
    [[nodiscard]] const std::optional<ProofPreviewSettings>& proof_preview() const noexcept { return proof_preview_; }
#if CONGREGATION_LAYER_SLICE_API
    // Present an immutable, externally rendered sequence frame. A null value
    // restores the preceding canvas viewport. The caller owns the pixels and
    // serializes publication with input; invalid data or render errors leave
    // the previous image and viewport unchanged and never edit the document.
    [[nodiscard]] std::expected<void,std::string> set_sequence_preview(
        std::shared_ptr<const RasterLayer> pixels,double pixel_aspect=1);
    [[nodiscard]] bool sequence_preview_active() const noexcept { return bool(sequence_pixels_); }
    // The window owns this mode and serializes changes with canvas gestures.
    // It prevents editing the underlying artwork while a frame is pending.
    [[nodiscard]] bool set_sequence_navigation_only(bool enabled) noexcept;
    // Worker previews replace only presentation tiles while the same gesture
    // remains active. The document and its history stay untouched.
    [[nodiscard]] std::expected<Scene3DStrokePreview,std::string> scene_3d_preview_snapshot() const;
    [[nodiscard]] bool publish_scene_3d_preview(std::uint64_t epoch,::RasterLayer);
#endif
    // Convert a widget-local point to document coordinates using the same
    // window-local viewport and reflection as pointer input. The view borrows
    // no event or external state; callers serialize access on its owner thread.
    [[nodiscard]] iiSharedCanvas::Point document_point(double x, double y) const { return world(x, y); }
    void set_frame(int);
    ii::gui::WidgetInput localize_input(const ii::gui::WidgetInput&) const;
    ii::core::Result<bool> input(const ii::gui::WidgetInput&);
    const Viewport& viewport() const { return viewport_; }
    bool begin_quick_mask();
    bool commit_quick_mask();
    bool quick_mask_active() const noexcept { return bool(quick_mask_); }
    [[nodiscard]] std::optional<SelectionPreview> clone_preview() const;
    bool quick_mask_undo();
    bool quick_mask_redo();
    // Toggle the quick-mask session history without changing document history.
    bool quick_mask_toggle_last_state();
    std::optional<iiSharedCanvas::RasterMask> quick_mask_preview() const { return quick_mask_ ? quick_mask_->mask() : std::nullopt; }
    bool polygon_active() const noexcept { return polygon_active_; }
    bool crop_active() const noexcept { return crop_.has_value() || perspective_.has_value(); }
    // A pending license denial must not discard an in-flight pointer gesture.
    bool interaction_active() const noexcept {
        return drag_ || brush_pointer_.has_value()
#if CONGREGATION_LAYER_SLICE_API
            || guide_gesture_.has_value()
#endif
            ;
    }
    bool apply_crop();
    void cancel_crop() { if (crop_ || perspective_) cancel(); }
    void cancel_interaction() { cancel(); }
    // Release a brush shortcut when its original tool profile is no longer active.
    // Parameter edits already delivered to the profile are retained.
    void cancel_brush_pointer() noexcept { brush_pointer_.reset(); }
    // Repaint the pointer after the active tip, zoom or input state changes.
    void refresh_pointer();
    // Hide cursor feedback immediately when the workspace becomes unavailable.
    void clear_pointer();
    std::string tool = "brush", text = "Text";
    std::uint32_t color = 0xff1a1a1a;
    double brush_size = 2, opacity = 1;
    bool snap_brush_to_pixels = false, pencil_auto_erase = false;
    bool mixer_brush = false, mixer_sample_all_layers = false;
    bool mixer_clean_after = false, mixer_load_after = true;
    // elapsed is monotonic seconds since the active airbrush gesture began.
    [[nodiscard]] bool airbrush_active() const;
    [[nodiscard]] bool airbrush_tick(double elapsed);
    void cancel_airbrush_stroke();
    [[nodiscard]] std::uint64_t airbrush_generation() const { return airbrush_generation_; }
    bool presentation = false;
    bool grid = false;
    // Snapping preferences belong to this view and never alter document state
    // until a supported gesture is explicitly committed by its owner.
    CanvasSnapSettings snap_settings;
    // Master display switch for non-printing overlays. It does not own or
    // change their individual settings or the document's selection.
    bool extras = true;
    // Window-local pixel-selection outline preference; independent of the
    // selection and document. Extras remains its master visibility gate.
    bool selection_edges = true;
    // Presentation-only choices. Pixel grid is drawn only when pixels are
    // large enough to distinguish; layer edges use bounded detached bounds.
    bool layer_edges = false, pixel_grid = false;
    // The current work path belongs to the document; visibility is per view.
    bool target_path = true;
    // A non-printing annotation overlay; window-local and subordinate to Extras.
    bool document_notes_visible = true;
    // Non-printing labels and alignment hints are window-owned presentation.
    bool artboard_names_visible = true, smart_guides_visible = true, count_visible = true;
    // Slice display is independent from the Extras master switch.
    bool slices = true;
#if CONGREGATION_LAYER_SLICE_API
    bool guides_visible=true, guides_locked=false;
    bool canvas_guides_visible=true, artboard_guides_visible=true;
    [[nodiscard]] const std::vector<std::string>& selected_guides() const noexcept {return selected_guides_;}
    void clear_guide_selection();
    // Synchronous owner callback: the borrowed request remains alive through
    // return, and the observed revision must still match before publication.
    std::function<bool(const GuideRequest&,std::uint64_t)> guide_edit_requested;
    std::function<void()> guide_selection_changed;
#endif
    // Rulers belong to the selected canvas and move with the viewport.
    bool rulers = true;
    PolygonOptions polygon_options;
    double selection_feather = 0, magnetic_radius = 12, crop_aspect = 0;
    bool selection_antialias = true, crop_destructive = false;
    double wand_tolerance = 0;
    bool wand_contiguous = true, wand_current_layer = false;
    bool clone_aligned = true, clone_current_layer = true;
    double fill_tolerance = 0;
    bool fill_contiguous = true, fill_current_layer = false, fill_target_current = false, fill_preserve_alpha = false, fill_antialias = false;
    std::vector<iiSharedCanvas::GradientStop> gradient_stops;
    iiSharedCanvas::GradientKind gradient_kind = iiSharedCanvas::GradientKind::Linear;
    iiSharedCanvas::GradientSpread gradient_spread = iiSharedCanvas::GradientSpread::Pad;
    RasterBlendMode gradient_blend = RasterBlendMode::SourceOver;
    iiSharedCanvas::BitmapBrush settings;
    StrokeTaper taper;
    std::function<void(std::string)> status;
    // Deliver operation failures separately from ordinary canvas status updates.
    std::function<void(std::string)> error;
    std::function<void(std::uint32_t)> color_picked;
    // Request an edit through the active tool's parameter model. Size is in
    // document pixels and hardness is in percentage points (0–100).
    std::function<void(ToolParameter, double)> brush_parameter_requested;
    std::function<void(bool)> quick_mask_changed;
    // Notifies the owner when a document change retires periodic presentation.
    std::function<void(bool)> pattern_preview_changed;
#if CONGREGATION_LAYER_SLICE_API
    // The window owns policy, asynchronous projection and publication. This
    // view delivers a detached completed gesture and never changes a scene.
    std::size_t scene_3d_stroke_maximum_pixels=0;
    std::function<bool()> scene_3d_paint_allowed;
    std::function<void(std::unique_ptr<Scene3DStroke>,::RasterLayer)> scene_3d_paint_requested;
    std::function<void()> scene_3d_preview_changed;
#endif

  private:
    // Preserve the existing status text and notify the owning application.
    void report_error(std::string message) {
        if (status) status(message);
        if (error && !message.empty()) error(std::move(message));
    }
    [[nodiscard]] double horizontal_scale() const noexcept;
    // Resolve a point against the explicit targets captured for this gesture.
    // The caller handles an error before committing any document edit.
    [[nodiscard]] std::expected<iiSharedCanvas::Point, std::string_view>
    snapped_point(iiSharedCanvas::Point) const noexcept;
    // Each span is caller-owned until return. The result is one adjustment for
    // the complete moving object, preserving its size and relative geometry.
    [[nodiscard]] std::expected<iiSharedCanvas::Point, std::string_view>
    snapped_translation(std::span<const double>, std::span<const double>) const noexcept;
    // Resolve occupied bounds for the linked moving layers. Unsupported or
    // over-budget content is reported before any document transaction starts.
    [[nodiscard]] std::expected<iiSharedCanvas::Point, std::string>
    snapped_layer_point(iiSharedCanvas::Point, std::span<const std::string>, bool) const;
    // Snapshot caller-selected exclusions on the owner thread once per drag.
    // A failed bounded collection leaves no live target snapshot.
    [[nodiscard]] bool prepare_layer_snap(std::span<const std::string> excluded);
    // Capture bounded geometry for transient hints. Failure omits hints and
    // never cancels or changes the underlying editing gesture.
    void prepare_smart_guides(std::span<const std::string> moving) noexcept;
    iiSharedCanvas::Point world(double x, double y) const;
    // The painter constructs an unreflected scene before its final reflection.
    iiSharedCanvas::Point unreflected_world(double x, double y) const;
    // Intercept a modified primary-pointer gesture before it can start paint.
    [[nodiscard]] bool brush_pointer_shortcut(const ii::gui::WidgetInput&);
    // Handle document gestures after recording the viewport-local pointer.
    ii::core::Result<bool> handle_input(const ii::gui::WidgetInput&);
#if CONGREGATION_LAYER_SLICE_API
    // Nullopt passes the event to the ordinary canvas tools; true owns it.
    [[nodiscard]] std::optional<bool> handle_guide_input(const ii::gui::WidgetInput&);
#endif
    // Publish only the pointer drawing and keep the system pointer in sync.
    void present_pointer(std::optional<ii::gui::ImageRun>, bool hide_system = false);
    // Sample one composited pixel at the document point on the visible frame.
    void sample_canvas_color(iiSharedCanvas::Point);
    bool hit(iiSharedCanvas::Point);
    void cancel();
    void finish_polygon(bool manual = false);
    [[nodiscard]] bool update_crop(iiSharedCanvas::Point);
    void update_perspective(iiSharedCanvas::Point);
    void schedule_stroke_render();
    void schedule_damage(const StrokeDamage&);
    void invalidate_stroke_tiles(const StrokeDamage&);
    void resize_paint_layers();
    void present_drawing(ii::gui::WidgetDrawing, std::size_t tile_count);
    [[nodiscard]] std::optional<iiSharedCanvas::CanvasRegion> stroke_tile_region(const StrokeDamage&) const;
    void render_stroke(std::optional<iiSharedCanvas::CanvasRegion>);
    std::optional<std::vector<iiSharedCanvas::Point>> magnetic_segment(iiSharedCanvas::Point, bool manual);
    ::StrokePoint stroke_sample(const ii::gui::WidgetInput&, iiSharedCanvas::Point, bool first);
#if CONGREGATION_LAYER_SLICE_API
    [[nodiscard]] bool scene_3d_stroke_current() const;
    void clear_scene_3d_live_preview();
    std::unique_ptr<Scene3DStroke> scene_3d_stroke_;
    std::filesystem::path scene_3d_stroke_document_;
    std::uint64_t scene_3d_stroke_revision_=0,scene_3d_stroke_generation_=0,scene_3d_stroke_epoch_=0;
    std::optional<SelectionPreview> scene_3d_live_preview_;
#endif
    Artwork* artwork_; // Borrowed from the externally managed active document.
    std::size_t paint_layer_budget_;
    StrokeProfile stroke_profile_;
    std::unique_ptr<QuickMask> clone_mask_;
    std::optional<::RasterLayer> clone_reference_;
    std::optional<iiSharedCanvas::Point> clone_source_;
    std::optional<iiSharedCanvas::CanvasOrigin> clone_aligned_offset_;
    iiSharedCanvas::CanvasOrigin clone_offset_{};
    iiSharedCanvas::CanvasExtent clone_source_extent_{};
    std::string clone_source_layer_, clone_selected_;
    std::filesystem::path clone_document_;
    std::uint64_t clone_revision_ = 0;
    std::shared_ptr<const iiSharedCanvas::RasterMask> clone_selection_;
    std::shared_ptr<const iiSharedCanvas::TiledMask> clone_tiled_selection_;
    std::unique_ptr<QuickMask> quick_mask_;
    std::shared_ptr<const iiSharedCanvas::RasterMask> quick_mask_dense_before_;
    std::shared_ptr<const iiSharedCanvas::TiledMask> quick_mask_tiled_before_;
    std::uint64_t quick_mask_revision_ = 0;
    ii::gui::Widget widget_;
    ii::gui::Widget paint_host_, paint_overlay_, pointer_overlay_;
    std::vector<ii::gui::Widget> paint_layers_;
    std::vector<std::vector<ii::gui::ImageRun>> presented_tiles_;
    std::unique_ptr<CanvasPointerDrawing> pointer_graphics_;
    std::optional<ii::gui::ImageRun> presented_pointer_;
    std::optional<ii::gui::WidgetPoint> mouse_position_;
    std::optional<std::string> hovered_note_id_;
    std::uint64_t hovered_note_revision_ = 0;
    bool native_pointer_hidden_ = false;
    std::shared_ptr<int> frame_lifetime_ = std::make_shared<int>(0);
    Viewport viewport_;
    // Images and entries are borrowed/weak; the document and renderer retain
    // their own data. Retiring this view does not mutate either owner.
    CanvasMirrorCache mirror_cache_;
    bool view_flipped_ = false;
    bool pixel_aspect_correction_ = true;
    std::optional<ProofPreviewSettings> proof_preview_;
#if CONGREGATION_LAYER_SLICE_API
    std::shared_ptr<const RasterLayer> sequence_pixels_;
    std::shared_ptr<const ii::gui::RasterImage> sequence_image_;
    bool sequence_navigation_only_=false;
    double sequence_pixel_aspect_=1;
    std::optional<Viewport> pre_sequence_viewport_;
    bool pre_sequence_fitted_=false;
#endif
    // A ratio change is staged during document preparation and applied only
    // after its matching durable event is published by the owning Artwork.
    std::optional<std::pair<double, double>> pending_aspect_change_;
    using TileKey = std::tuple<int, int, int, int>;
    std::map<TileKey, std::shared_ptr<const ii::gui::RasterImage>> cache_;
    std::optional<StrokeDamage> clone_preview_damage_, live_preview_damage_;
    std::weak_ptr<const iiSharedCanvas::IiscEditImpact> prepared_impact_;
    std::vector<TileKey> prepared_tiles_;
    bool prepared_render_ = false;
    std::optional<bool> stroke_preview_available_;
    std::optional<iiSharedCanvas::CanvasRegion> stroke_preview_region_;
    struct OutlineKey final {
        std::shared_ptr<const iiSharedCanvas::RasterMask> mask;
        std::shared_ptr<const iiSharedCanvas::TiledMask> tiled;
        double x=0,y=0,scale=0,scale_x=0,width=0,height=0;
        int origin_x=0,origin_y=0;
        friend bool operator==(const OutlineKey&,const OutlineKey&)=default;
    };
    std::optional<OutlineKey> outline_key_;
    std::shared_ptr<const ii::gui::RasterImage> outline_image_;
    std::optional<std::string> work_path_overlay_error_;
    // Bounds are retained only while the borrowed document, frame and
    // selection generation agree; they never own or mutate source layers.
    struct LayerEdgeSnapshot final {
        std::uint64_t revision=0, generation=0;
        int frame=0;
        std::vector<std::string> selected;
        std::vector<iiSharedCanvas::CanvasRegion> bounds;
        std::string error;
        bool reported=false;
    };
    std::optional<LayerEdgeSnapshot> layer_edge_snapshot_;
    int frame_ = 0;
    bool fitted_ = true, attached_ = false, drag_ = false, panning_ = false, zooming_ = false, space_ = false,
         selecting_ = false;
    bool pattern_preview_=false;
    iiSharedCanvas::Point pattern_gesture_offset_{};
    bool frame_handler_ready_ = false, stroke_render_pending_ = false, committing_stroke_ = false,
         stroke_preview_unbounded_ = false;
    // Snapshot the press in logical viewport coordinates so screen motion has
    // the same effect at every zoom level. One axis owns the drag after slop.
    struct BrushPointerGesture final {
        enum class Mode { sample_color, choose_axis, size, hardness };
        Mode mode;
        ii::gui::WidgetPoint origin;
        double size;
        double hardness_percent;
        ii::gui::PointerDevice device = ii::gui::PointerDevice::mouse;
        std::uint64_t device_id = 0;
        struct Comparison { std::uint32_t sampled, previous; };
        std::optional<Comparison> comparison;
    };
    std::optional<BrushPointerGesture> brush_pointer_;
    iiSharedCanvas::Point down_{}, last_{};
    // A detached endpoint keeps the displayed gesture preview and its
    // eventual commit on the same snap target throughout a drag.
    std::optional<iiSharedCanvas::Point> snap_preview_;
    // These detached target coordinates are valid only while this owner keeps
    // the document revision and frame unchanged during the pointer gesture.
    struct LayerSnapSnapshot final {
        SnapLayerTargets targets;
        std::uint64_t revision;
        int frame;
        std::vector<std::string> excluded;
        bool targets_ready = true;
    };
    std::optional<LayerSnapSnapshot> snap_layer_snapshot_;
    struct SmartGuideSnapshot final {
        SnapLayerTargets targets;
        std::optional<LayerContentBounds> moving;
        std::uint64_t revision = 0;
        int frame = 0;
    };
    std::optional<SmartGuideSnapshot> smart_guide_snapshot_;
    bool smart_guide_bypass_ = false;
#if CONGREGATION_LAYER_SLICE_API
    // Cached owned geometry is valid only for one document and history
    // generation. A failed derivation is cached too, so repainting does not
    // repeatedly scan a large or unsupported layer.
    struct SliceGeometrySnapshot final {
        std::uint64_t revision,generation;
        std::expected<DerivedLayerSlices,std::string> value;
        bool reported=false;
    };
    std::optional<SliceGeometrySnapshot> slice_geometry_;
    struct GuideGesture final {
        bool creating=false;
        std::vector<iiSharedCanvas::DocumentGuide> original;
        iiSharedCanvas::Point down,current;
        std::uint64_t revision=0;
        ii::gui::PointerDevice device=ii::gui::PointerDevice::mouse;
        std::uint64_t device_id=0;
    };
    std::vector<std::string> selected_guides_;
    std::optional<GuideGesture> guide_gesture_;
#endif
    bool polygon_regular_preview_ = false;
    std::vector<iiSharedCanvas::Point> lasso_path_, polygon_path_, magnetic_preview_;
    std::vector<std::size_t> magnetic_anchors_;
    struct CropRect { double left=0,top=0,right=0,bottom=0; };
    enum class CropDrag { None, Resize, Move };
    std::optional<CropRect> crop_, crop_saved_;
    std::optional<std::array<iiSharedCanvas::Point,4>> perspective_, perspective_saved_;
    // -3 idle, -2 creating, -1 moving, 0..3 dragging one corner.
    int perspective_drag_ = -3;
    CropDrag crop_drag_ = CropDrag::None;
    iiSharedCanvas::Point crop_anchor_{}, crop_drag_start_{};
    std::uint64_t crop_revision_ = 0;
    std::optional<RasterLayer> magnetic_reference_;
    bool magnetic_tiled_ = false;
    std::uint64_t magnetic_revision_ = 0;
    iiSharedCanvas::Point polygon_cursor_{};
    iiSharedCanvas::MaskOperation polygon_operation_ = iiSharedCanvas::MaskOperation::Replace;
    double polygon_last_time_ = 0, polygon_last_x_ = 0, polygon_last_y_ = 0;
    bool polygon_active_ = false;
    double stroke_clock_ = 0, stroke_native_elapsed_ = 0, stroke_last_timestamp_ = 0;
    ::StrokePoint last_stroke_sample_{};
    std::uint32_t mixer_reservoir_ = 0;
    bool mixer_reservoir_initialized_ = false, active_mixer_stroke_ = false;
    std::uint64_t airbrush_generation_ = 0;
    bool airbrush_stroke_ = false;
};
} // namespace congregation::native
