#pragma once
#include "CanvasDefinition.h"
#include "LayerFixedTransform.h"
#include "LayerAlignment.h"
#include "LayerRasterization.h"
#include "Shapes.h"
#include "Document/LayerCreation.h"
#include "Document/DocumentChange.h"
#include "Storage/SocietyFiles.h"
#include "Shared/SaveCopyFormat.h"
#include <iiSharedCanvas>
#include <Stroke/StrokePoint.h>
#include <array>
#include <cstdint>
#include <filesystem>
#include <expected>
#include <deque>
#include <functional>
#include <memory>
#include <map>
#include <span>
#include <vector>
#include <variant>
#include <string_view>

namespace congregation::native
{
struct LayerSliceBudgets;
struct CapturedCustomShape;
struct ColorModeConversionPlan;
struct ImportedDocumentNote;
std::filesystem::path native_path(std::string_view);
std::string path_text(const std::filesystem::path&);
// Explicit initial coverage for a new raster layer mask. The automatic
// mode preserves the timeline button's selection-aware legacy behavior.
enum class LayerMaskInitialization {
    automatic, reveal_all, hide_all, reveal_selection, hide_selection
};
// Whole-plane initial coverage for an explicitly identified vector mask asset.
enum class VectorMaskInitialization { reveal_all, hide_all };
// The caller supplies the clipboard pixels and document-space position.
// Selection-based modes retain an editable copy of the destination coverage.
enum class PasteSpecialMode { in_place, into_selection, outside_selection };
enum class LayerTransform
{
    flip_horizontal,
    flip_vertical,
    rotate_left,
    rotate_right
};
// Document-wide, immediate orientation operations. The caller selects one;
// arbitrary-angle input belongs to a separate interactive workflow.
enum class CanvasOrientation {
    rotate_180, rotate_clockwise, rotate_counterclockwise, flip_horizontal, flip_vertical
};
// Immediate color corrections performed on one selected raster frame.
enum class AutoAdjustment { tone, contrast, color };
// The owner selects whether the selection-derived transfer is blended only
// through the current selection or applied across the complete raster.
enum class EqualizeTarget { selected_area, entire_layer };
// Immediate, parameter-free spatial filters on one raster frame.
enum class SharpenFilter { sharpen, more, edges };
// Parameter-free raster filters. All operations consume one detached frame;
// the owner supplies selection, alpha-lock and history publication.
enum class ImmediateRasterFilter {
    sharpen, sharpen_more, sharpen_edges, average, blur, blur_more, despeckle,
    facet, fragment, find_edges, solarize, ntsc_colors, remove_black_matte, remove_white_matte,
    // Pointwise color adjustments reuse the same bounded, undoable raster transaction.
    invert, desaturate
};
// The caller supplies both colors and the random seed for a single detached
// render. The operation does not obtain color or randomness from global state.
enum class CloudRenderKind { clouds, difference_clouds };
struct CloudRenderRequest final {
    CloudRenderKind kind;
    std::uint32_t foreground_argb, background_argb, seed;
};
// Direction of a pixel-selection boundary adjustment. The caller supplies a
// whole-pixel distance; the operation never grants access to document pixels.
enum class SelectionResize { Expand, Contract };
// A centered boundary band or median smoothing of the existing selection.
// The caller owns the requested whole-pixel width or radius.
enum class SelectionRefinement { Border, Smooth };
// The caller selects one timeline edit and an explicit document frame. These
// values carry no document ownership or implicit access to the playhead.
enum class VideoFrameOperation { insert_blank, duplicate, remove };
// Synchronous borrowed tile views: pixel storage remains owned by this value.
struct SelectionOptions final { bool antialias = true; double feather = 0; };
// Start and end lengths are fractions of the configured brush diameter.
struct StrokeTaper final { double start = 0, end = 0, minimum = 1, strength = 0; };
// A conservative, half-open document-space rectangle affected by a stroke.
struct StrokeDamage final { double left = 0, top = 0, right = 0, bottom = 0; };
class StreamingBrush;
struct StrokeInputSample;
struct FloodOptions final { double tolerance = 0; bool contiguous = true; bool current_layer = false; bool target_current = false; bool preserve_alpha = false; bool antialias = false; };
struct SelectionPreview final
{
    SelectionPreview() = default;
    SelectionPreview(const SelectionPreview&) = delete;
    SelectionPreview& operator=(const SelectionPreview&) = delete;
    SelectionPreview(SelectionPreview&&) noexcept = default;
    SelectionPreview& operator=(SelectionPreview&&) noexcept = default;
    std::string asset_id;
    std::string layer_id;
    std::vector<std::vector<std::uint32_t>> pixels;
    std::vector<iiSharedCanvas::BitmapPreviewTile> tiles;
};
struct SelectionPixelEditData;
// Detached selected-layer pixels and their upper-left document coordinate.
// The caller owns the returned buffer; no system clipboard is accessed.
struct SelectionClipboardPixels final {
    ::RasterLayer pixels;
    iiSharedCanvas::CanvasOrigin origin{};
};
// Detached result of preparing a pixel edit. The clipboard is caller-owned;
// only the originating Artwork may validate and publish the opaque edit data.
// Access is serialized by the application owner thread.
struct SelectionPixelEdit final
{
    ::RasterLayer clipboard;
    iiSharedCanvas::CanvasOrigin clipboard_origin{};
  private:
    std::shared_ptr<const SelectionPixelEditData> prepared_;
    friend class Artwork;
};
// A detached, value-owned style clipboard. It contains only layer-wide
// effects and blending attributes, never masks, pixels, names or transforms.
// The caller controls its lifetime and serializes publication to documents.
struct CopiedLayerStyle final {
    double opacity = 1;
    RasterBlendMode blend_mode = RasterBlendMode::SourceOver;
    double fill_opacity = 1;
    bool blend_clipped_as_group = true;
    std::optional<iiSharedCanvas::BlendIf> blend_if;
    iiSharedCanvas::LayerStyleStack effects;
    // True only for a copied pass-through group; ordinary layers always use
    // an explicit blend mode. It is inert when pasted onto a layer.
    bool pass_through = false;
};
// Product editing policy. Canonical storage/rasterization remain SDK services.
class Artwork final
{
  public:
    explicit Artwork(std::filesystem::path recovery_directory, std::size_t history_budget = 64 * 1024 * 1024);
    ~Artwork();
    bool create(int width = 1024, int height = 768, bool infinite = false);
    bool create(const CanvasDefinition&);
    // Internal, non-editable bootstrap while the native display is identified.
    bool create_startup_placeholder();
    bool create_in_society(const CanvasDefinition&, const SocietyFiles&);
    const std::optional<CanvasDefinition>& creation() const { return creation_; }
    // When a warnings receiver is supplied, PSD Smart Object caches may be
    // imported as raster layers and the loss of editable source is returned.
    // Without a receiver the original strict import contract remains in force.
    bool open(const std::filesystem::path&, std::vector<std::string>* warnings = nullptr);
    // Open with the caller's explicit decoder regardless of filename suffix.
    // Invalid or mismatched data and active input leave the current owner,
    // selection, source and undo history unchanged. Imported non-native
    // documents require a later explicit native save. Calls are serialized by
    // the owner and may read only the supplied absolute path.
    bool open_as(const std::filesystem::path&, std::string_view format);
    bool recover(const std::filesystem::path&);
    bool replace(iiSharedCanvas::Document);
    bool save(const std::filesystem::path&);
    // Publish the committed native document to an absolute .iisc path. An
    // absent expected value requires a new file; a present value is the exact
    // previous on-disk bytes and permits only a matching atomic replacement.
    // The caller decides whether replacement was authorized and serializes
    // all edits. Active input, aliases of the working file, encoding errors or
    // concurrent destination changes leave the source association and editing
    // history unchanged. The file provider owns the actual publication.
    bool save_checked(const std::filesystem::path&, std::optional<std::string_view> expected);
    // Atomically publish a native copy or an explicitly requested frame-zero
    // projection without changing source, selection, revision or history.
    // An absolute path with a matching extension is required. Symlinks and
    // aliases of the source, imported source or working file are rejected.
    // Encode, validation and write failures preserve the existing destination.
    // On success an optional caller-owned output receives projection warnings;
    // on failure that output is left untouched. The caller serializes access.
    bool save_copy(const std::filesystem::path&, SaveCopyFormat format = SaveCopyFormat::native,
                   std::vector<std::string>* warnings = nullptr);
    // Read the current saved source and publish its state as one undoable edit.
    // The source is never written; missing, invalid or stale working files fail
    // without changing document, selection or history. Calls are owner-thread only.
    bool revert_to_saved();
    bool save_in_society(const std::filesystem::path&);
    [[nodiscard]] bool has_society_temporary() const noexcept { return society_temporary_.has_value(); }
    void close_temporary() noexcept;
    bool export_image(const std::filesystem::path&, std::string format);
    bool import_image(const std::filesystem::path&);
    bool import_image(const std::filesystem::path&, double x, double y = 0,
                      std::optional<std::string> target_artboard = std::nullopt);
    // Insert the explicitly supplied repeating tile as one undoable raster
    // layer at the requested frame. Current selection coverage is respected;
    // the caller owns the tile and serializes access to this document. Invalid
    // input, an active stroke or an exhausted budget leaves history unchanged.
    bool apply_pattern(const ::RasterLayer&, iiSharedCanvas::FrameIndex, std::size_t maximum_samples);
    // Insert one detached vector preset at a document-space origin and frame,
    // using the caller's current color. The caller retains the preset. A bad
    // shape, active stroke, excessive selection or failed history commit leaves the
    // document and redo history unchanged; access is owner-thread serialized.
    bool insert_custom_shape(const CapturedCustomShape&, iiSharedCanvas::Point origin,
                             std::uint32_t color, iiSharedCanvas::FrameIndex);
    // Atomically replace selected static vector shapes with detached pixels,
    // retaining identities, relationships, masks and undo/redo history.
    // Unsupported or over-budget selections leave the document unchanged.
    bool rasterize_selected_shapes();
    // Freeze the selected videos at an explicit timeline frame in one
    // reversible edit. The owner serializes access; unsupported or over-budget
    // inputs leave document, selection and redo unchanged.
    bool rasterize_selected_videos(iiSharedCanvas::FrameIndex frame);
    // Convert selected vector-mask geometry in one owner-thread history edit.
    // Invalid geometry, locks and budget failures preserve all document state.
    bool rasterize_selected_vector_masks();
    // Replace the selected or document-wide supported content in one history
    // transaction. Failed preparation leaves the document and redo intact.
    bool rasterize_layer_content(LayerRasterizationMode,iiSharedCanvas::FrameIndex);
    // Import one local image or video at document coordinates and the current
    // timeline frame. Warnings describe successful imports with omitted data.
    bool import_media(const std::filesystem::path&, double x, double y,
                      iiSharedCanvas::FrameIndex frame, std::string* warning = nullptr,
                      std::optional<std::string> target_artboard = std::nullopt);
    // Import only a supported local video path at explicit document coordinates
    // and frame. The owner supplies file authority and serializes access; an
    // invalid path, unavailable decoder or failed transaction changes nothing.
    bool import_video(const std::filesystem::path&, double x, double y,
                      iiSharedCanvas::FrameIndex frame, std::string* warning = nullptr,
                      std::optional<std::string> target_artboard = std::nullopt);
    // Insert already-generated, caller-owned frames as one undoable video
    // asset. The owner serializes document access; no external file is read.
    // Invalid geometry, timing or incomplete frames leave the document intact.
    bool import_generated_video(std::vector<::RasterLayer>, std::uint32_t fps, double x, double y,
                                iiSharedCanvas::FrameIndex frame,
                                std::optional<std::string> target_artboard = std::nullopt);
    // Decode only the caller's absolute image paths into independent raster
    // frames and publish one undoable dynamic layer at the specified frame and
    // document coordinates. The caller owns file authority and serializes the
    // session; invalid input or a failed edit preserves document and history.
    bool import_image_sequence(std::vector<std::filesystem::path>, double x, double y,
                               iiSharedCanvas::FrameIndex frame, std::string* warning = nullptr,
                               std::optional<std::string> target_artboard = std::nullopt);
    // Create a bitmap layer at a document position, optionally on a specific canvas.
    bool import_pixels(::RasterLayer, std::string name, double x, double y,
                       std::optional<std::string> target_artboard = std::nullopt
#if defined(IISHAREDCANVAS_TEXT_LAYER_API)
                       ,std::optional<iiSharedCanvas::TextRasterSource> text_source = std::nullopt
#endif
                       );
#if defined(IISHAREDCANVAS_TEXT_LAYER_API)
    // Replace one selected text layer's source and detached preview in one
    // undoable transaction. The caller renders fonts and supplies a revision;
    // shared original assets remain owned by their other references.
    bool replace_text_layer(::RasterLayer,iiSharedCanvas::TextRasterSource,std::uint64_t expected_revision);
#endif
#if CONGREGATION_LAYER_SLICE_API
    // Publish a complete detached color plan only against its captured source
    // revision. The session retains one undo entry and owns no ICC resources.
    bool apply_color_mode_plan(ColorModeConversionPlan);
    // Publish a detached scene and its matching preview as one new static
    // layer. The caller supplies the captured document revision and owns all
    // decoding/render work; the session owns the archive after publication.
    // Conflicts, active input, invalid previews or budget failures publish no
    // layer or history entry. The owner serializes all calls on its thread.
    bool insert_scene_3d(::RasterLayer, std::vector<std::uint8_t>, std::string name,
                         iiSharedCanvas::CanvasRegion target, std::uint64_t expected_revision);
    // Replace one selected static raster source with a caller-prepared 3D
    // archive and equal-sized preview. Layer identity, transform and effects
    // remain intact. Stale selection, locks or invalid input publish nothing.
    bool convert_raster_to_scene_3d(::RasterLayer, std::vector<std::uint8_t>, std::string_view layer_id,
                                    std::string_view asset_id, std::uint64_t expected_revision);
    // Hide a compatible contiguous source stack and insert a prepared scene at
    // the same stacking position in one revision-bound undo transaction. The
    // original layers and assets stay in the document for later editing.
    bool insert_scene_3d_over_layers(::RasterLayer,std::vector<std::uint8_t>,std::span<const std::string> layers,
                               iiSharedCanvas::CanvasRegion,std::size_t maximum_layers,std::size_t maximum_pixels,
                               std::uint64_t maximum_work,std::uint64_t expected_revision,
                               std::string name = "Tiled 3D painting");
    // Replace one selected, unshared scene and its matching raster together.
    // Layer identity and properties survive; stale state and locked sources
    // are rejected before the one reversible publication.
    bool update_scene_3d(::RasterLayer, std::vector<std::uint8_t>, std::string_view layer_id,
                         std::string_view asset_id, std::uint64_t expected_revision);
    // Replace selected 3D layers with independent ordinary raster assets,
    // keeping layer identities and shared sources intact. One undo restores
    // all original scenes; no partial replacement is published on failure.
    bool rasterize_selected_scene_3d();
    // Replace the explicitly selected compatible 3D layers by the supplied
    // combined scene and preview in one undoable, revision-bound transaction.
    // The caller prepared both values and controls the selection/work limit.
    bool merge_scene_3d(::RasterLayer, std::vector<std::uint8_t>, std::span<const std::string> layers,
                        std::size_t maximum_layers, std::uint64_t expected_revision);
#endif
    // Publish the supplied image and, when requested, a detached selection mask
    // as one undoable document edit. The caller owns the original pixels and
    // serializes document access. Invalid data, missing selection, an active
    // stroke or resource limits leave both document and history unchanged.
    bool paste_special_pixels(::RasterLayer, std::string name, iiSharedCanvas::Point position,
                              PasteSpecialMode);
    // Resolve a drop position without requiring an editable paint layer.
    bool import_canvas_at(iiSharedCanvas::Point, std::optional<std::string>& target_artboard);
    [[nodiscard]] iiSharedCanvas::Point active_canvas_origin() const noexcept;
    // The selected layer's artboard, or the document canvas if it has none.
    [[nodiscard]] iiSharedCanvas::CanvasRegion active_canvas_region() const noexcept;
    // Add an independent, finite canvas to the open document as one undoable edit.
    bool add_canvas(const CanvasDefinition&);
    // Resolve the editable layer at a canvas-space point. Gaps are not paintable.
    bool select_canvas_at(iiSharedCanvas::Point, iiSharedCanvas::FrameIndex frame = 0);
    bool add_layer(std::string name = "Paint layer");
    bool add_layer(NewLayerType, std::string name = {});
    // Insert a transparent dynamic bitmap at the caller-owned playhead. The
    // owner serializes document access; an invalid frame or history failure
    // leaves the document, selection and undo/redo state unchanged.
    bool add_blank_video_layer(iiSharedCanvas::FrameIndex frame, std::string name = {});
    // Edit one selected dynamic bitmap layer in a single owner-thread history
    // transaction. Unsupported content, locks, stale frames and allocation or
    // budget failures leave the document, selection and history unchanged.
    bool edit_video_frame(VideoFrameOperation, iiSharedCanvas::FrameIndex frame);
    bool add_layer_from_file(NewLayerType, const std::filesystem::path&);
    bool duplicate_layer();
    bool remove_layer();
    // Render every finite-canvas frame over white and replace the document's
    // layers with one raster layer as a single undoable edit. The caller owns
    // orchestration on the document thread. Active strokes, artboards, locks,
    // invalid frames and work/history budget failures leave all state intact.
    bool flatten_image();
    // Merge the selected bitmap with its immediately lower visible bitmap.
    // The owner thread validates all-frame bounds and a detached SDK render
    // before publishing one undoable edit. Unsupported content, active input,
    // locks, budget exhaustion and failure leave the source and history intact.
    bool merge_down();
    // Merge the full visual selection, or the adjacent layer when only one
    // is selected. All frames and composite are validated before publication.
    // Combine selected static vector layers into one exact, owned Boolean
    // expression. Sources, document ownership and shared assets remain with the
    // caller; unsupported relationships or failed edits publish nothing.
    bool combine_selected_shapes(iiSharedCanvas::ShapeBooleanOperation operation);
    bool merge_selected_layers();
    // Move the selected visual set as one revision-bound transaction. Locked,
    // invalid or missing layers cause rollback without partial movement.
    bool translate_selected_layers(double dx, double dy);
    // Set the explicitly selected logical layer/group rows together. Group
    // visibility changes leave descendant visibility flags intact. The owner
    // publishes one undoable edit or restores every value on failure.
    bool set_selected_layer_nodes_visible(bool visible);
    // Hide when any selected row is visible, otherwise show the selected rows.
    bool toggle_selected_layer_nodes_visible();
    // Align or distribute selected visual layers as one owner-thread edit.
    // A pixel selection supplies the alignment reference; rejected or unchanged
    // plans leave the document, selection and undo history untouched.
    bool layout_selected_layers(LayerLayoutCommand command, iiSharedCanvas::FrameIndex frame);
    bool layout_selected_layers(LayerLayoutCommand command, iiSharedCanvas::FrameIndex frame,
                                std::string_view group_id);
    // Merge visible artwork, groups and effects while retaining hidden layers
    // and their order. Detached bounds, all frames and publication are bounded.
    bool merge_visible();
    // Analyze and correct the selected raster frame, respecting pixel
    // selection coverage. The owner thread publishes at most one history entry;
    // unsupported input, locks and failed publication leave all state unchanged.
    bool auto_adjust(AutoAdjustment, iiSharedCanvas::FrameIndex frame);
    // Filter a detached complete raster neighborhood, then blend the current
    // pixel selection and publish at most one owner-thread history entry.
    // Unsupported input or failure leaves document, selection and redo intact.
    bool sharpen(SharpenFilter, iiSharedCanvas::FrameIndex frame);
    // Apply a parameter-free filter to one complete raster neighborhood and
    // blend its result through the active selection. Transparency locks retain
    // source alpha. Owner-thread only; failures never publish partial state.
    bool apply_immediate_filter(ImmediateRasterFilter, iiSharedCanvas::FrameIndex frame);
    // Equalize one frame using a single histogram sampled from the current
    // selection. The caller owns the target decision and serializes access;
    // errors and unchanged pixels never publish a partial history entry.
    bool equalize_image(EqualizeTarget, iiSharedCanvas::FrameIndex frame);
    // Replace a bounded alpha-edge band with same-component interior colors.
    // Width is 1..255 pixels; the owner serializes the document and selection.
    // A changed result is one history edit. Invalid inputs, locks, resource
    // exhaustion or a failed edit leave source, selection and redo intact.
    bool defringe_layer(std::size_t width, iiSharedCanvas::FrameIndex frame);
    // Render one raster frame with explicit colors and seed. Selection, locks,
    // ownership, failure atomicity and owner-thread rules match other filters.
    bool render_clouds(const CloudRenderRequest&, iiSharedCanvas::FrameIndex frame);
    // Create a non-destructive mask on the single selected layer or group.
    // Automatic uses the current selection and selects an existing layer mask;
    // explicit modes reject existing masks and selection modes require one.
    // Group coverage is stored and painted independently of child layers.
    // Owner-thread only; failure leaves the document and history unchanged.
    bool create_layer_mask(iiSharedCanvas::FrameIndex frame = 0,
                           LayerMaskInitialization initialization = LayerMaskInitialization::automatic);
    // Enable or disable the selected layer or group's mask as one undoable
    // edit; repeating the current state leaves history and revision unchanged.
    bool set_layer_mask_enabled(bool enabled);
    // Add an editable vector mask with the caller-supplied unique asset ID.
    // Calls are serialized by the owner; locks, collisions, allocation or file
    // failures leave document, selection and history unchanged.
    bool create_vector_mask(VectorMaskInitialization, std::string asset_id);
    // Toggle or remove the selected layer's vector mask as a reversible edit.
    // Shared assets are retained; identical enable requests do not add history.
    bool set_vector_mask_enabled(bool enabled);
    bool remove_vector_mask();
    // Select an existing raster mask without changing the selected layer content.
    bool select_layer_mask(std::string key);
    // Remove only the selected layer or group's raster mask as one reversible edit.
    bool remove_layer_mask();
    // Bake the selected layer's supported raster mask into a private bitmap.
    // The owner serializes this operation; shared assets, selection and one
    // atomic undo entry are preserved. Unsupported input and failures leave
    // the document and history unchanged.
    bool apply_layer_mask();
    // Move the selected bitmap's alpha into a new editable mask, retaining
    // straight RGB and the visible composite. Shared assets and selection
    // remain untouched; the owner serializes the one undoable transaction.
    bool create_mask_from_transparency();
    // Set exact physical pixel width/height as one owner-thread document edit.
    // Zero components, an active stroke or a failed publication preserve the
    // document, selection and history; identical requests are no-ops.
    bool set_pixel_aspect_ratio(iiSharedCanvas::DocumentPixelAspectRatio ratio);
#if CONGREGATION_LAYER_SLICE_API
    // Replace the document's owned spatial calibration in a single undoable
    // publication. Null restores the default pixel scale; invalid values leave
    // document, selection and history unchanged.
    bool set_measurement_scale(std::optional<iiSharedCanvas::DocumentMeasurementScale> scale);
    // Publish a detached traced vector and document-space origin as a single
    // revision-checked history entry without altering the source 3D layer.
    bool publish_3d_work_path(iiSharedCanvas::VectorAsset path,iiSharedCanvas::CanvasOrigin origin,
        std::string_view layer,std::string_view source,std::uint64_t expected_revision,std::uint64_t expected_generation);
    // Copy the current work path into a new independent mask for the selected
    // unlocked layer, preserving the path if the mask is later edited.
    bool create_vector_mask_from_work_path(std::string asset_id);
    // Remove only planner-proven empty, unlocked and unlinked layers/groups.
    // Every removal and orphan-asset cleanup belongs to one undo transaction.
    bool delete_empty_layers(const iiSharedCanvas::EmptyLayerCleanupLimits& limits);
    // Flatten the requested appearance across eligible artwork in one
    // history entry. The optional result is the number of locked layers
    // skipped; an error leaves the document and selection unchanged.
    [[nodiscard]] std::optional<std::size_t> flatten_layer_appearance(
        iiSharedCanvas::AppearanceBakeKind,const iiSharedCanvas::AppearanceBakeLimits&);
#endif
    // Toggle the selected layer's clipping relationship to the valid base below.
    bool toggle_clipping_mask();
    // Set clipping explicitly; requesting the current state leaves history untouched.
    bool set_clipping_mask(bool enabled);
    // The active paint target is session state and is not serialized.
    [[nodiscard]] bool layer_mask_selected() const noexcept;
    // A group target is distinct from its projected child and remains session
    // state; it becomes invalid as soon as its logical row or mask changes.
    [[nodiscard]] bool group_mask_selected() const;
    bool rename(std::string key, std::string name);
    bool visible(std::string key, bool);
    bool opacity(std::string key, double);
    bool cycle_blend(std::string key);
    bool timing(int rate, int frames);
    bool move(std::string key, std::string before);
    // Atomically publish an externally planned bottom-to-top layer order.
    // The caller owns the plan and must supply the revision it was computed
    // from together with the active layer. Stale plans, active strokes and
    // invalid or locked structures are rejected without changing the document
    // or history. All borrowed inputs are used only for this owner-thread call.
    bool apply_layer_order(std::span<const std::string> order, std::uint64_t expected_revision,
                           std::string_view expected_selected_layer);
    // Publish a logical-row arrangement and its optional empty-group anchors
    // together. Revision and row identities reject stale plans, including a
    // selection consisting solely of empty groups. The caller owns the plan.
    bool apply_layer_arrangement(iiSharedCanvas::LayerArrangementResult plan,std::uint64_t expected_revision,
                                 std::span<const std::string> expected_nodes);
    bool transform(::AffineTransform);
    bool transform(LayerTransform);
    // Apply a fixed rotation or reflection to whole selected layers. Pixel and
    // mask targets are rejected; this keeps the layer-only contract stable.
    // The owner serializes access and a failed edit leaves history untouched.
    bool transform_fixed_layers(FixedLayerTransform, iiSharedCanvas::FrameIndex);
    // Apply the menu's fixed transform to the active pixel selection, mask, or
    // whole layers, in that order. The caller supplies a background for masked
    // pixel edits. Success is one undoable transaction; failure is atomic.
    bool transform_fixed_active_target(FixedLayerTransform, iiSharedCanvas::FrameIndex,
                                       std::optional<std::uint32_t> mask_background_argb = {});
    bool begin(::DocumentPoint, double, iiSharedCanvas::BitmapBrush,
               iiSharedCanvas::FrameIndex frame = 0);
    bool extend(::DocumentPoint, double);
    bool end(::DocumentPoint, double);
    // Periodic strokes require an untransformed full-canvas raster target.
    // They fold deposits across the canvas edge into the same undo entry.
    bool begin_input(::StrokePoint, iiSharedCanvas::BitmapBrush, iiSharedCanvas::FrameIndex frame = 0, StrokeTaper taper = {}, StrokeInputSample* profile = nullptr, bool sample_all_layers = false, bool periodic = false);
    bool extend_input(::StrokePoint, StrokeInputSample* profile = nullptr);
    bool end_input(::StrokePoint, StrokeInputSample* profile = nullptr);
    void cancel();
    [[nodiscard]] std::optional<StrokeDamage> take_stroke_damage() noexcept;
    bool shape(std::string kind, iiSharedCanvas::Point from, iiSharedCanvas::Point to,
               std::uint32_t color, double width, bool filled, PolygonOptions polygon = {},
               iiSharedCanvas::FrameIndex frame = 0);
    bool styled_shape(std::string kind, iiSharedCanvas::Point from, iiSharedCanvas::Point to, std::uint32_t color, ShapeStyle, iiSharedCanvas::FrameIndex frame = 0);
    // Immutable source snapshot in document coordinates for a clone gesture.
    bool clone_reference(iiSharedCanvas::FrameIndex, bool current_layer, ::RasterLayer&);
    bool clone_stamp(const ::RasterLayer& source, const iiSharedCanvas::RasterMask& stroke,
                     iiSharedCanvas::CanvasOrigin source_offset, iiSharedCanvas::FrameIndex);
    [[nodiscard]] std::optional<SelectionPreview> clone_preview(const ::RasterLayer& source, const ::RasterLayer& stroke,
                     iiSharedCanvas::CanvasOrigin source_offset, iiSharedCanvas::FrameIndex, ::DevicePixelRect dirty) const;
    bool gradient(iiSharedCanvas::GradientDefinition, iiSharedCanvas::FrameIndex frame = 0,
                  RasterBlendMode blend = RasterBlendMode::SourceOver);
    bool fill(std::uint32_t color);
    bool fill_at(iiSharedCanvas::Point, std::uint32_t color,
                 iiSharedCanvas::FrameIndex frame = 0, FloodOptions options = {});
    // Selection is session state: selection-only history does not change document revision.
    bool set_selection(iiSharedCanvas::SelectionGeometry, iiSharedCanvas::Point, iiSharedCanvas::Point,
                       iiSharedCanvas::MaskOperation = iiSharedCanvas::MaskOperation::Replace, SelectionOptions = {});
    bool set_polygon_selection(std::span<const iiSharedCanvas::Point>,
                               iiSharedCanvas::MaskOperation = iiSharedCanvas::MaskOperation::Replace, SelectionOptions = {});
    bool set_wand_selection(iiSharedCanvas::Point, iiSharedCanvas::FrameIndex, double tolerance, bool contiguous,
                            iiSharedCanvas::MaskOperation = iiSharedCanvas::MaskOperation::Replace,
                            bool current_layer = false, SelectionOptions options = {false, 0});
    bool apply_selection_mask(iiSharedCanvas::RasterMask);
    bool apply_tiled_selection_mask(iiSharedCanvas::TiledMask);
    // Feather the active pixel selection in document coordinates. The caller
    // supplies a finite radius and serializes access. The document and file
    // are not changed; one selection-history entry is published on success.
    // Missing selection, an active stroke, invalid radius or work/history
    // limits fail without partial state. A zero radius preserves redo history.
    bool feather_selection(double radius);
    // Resize the active pixel selection by 1..100 pixels with one undo entry.
    // The caller serializes access. Invalid input, an active stroke or work /
    // history limits fail without changing the selection, document or redo.
    // Dense and sparse inputs use the same bounded square-neighborhood kernel.
    bool resize_selection(SelectionResize operation, std::uint32_t pixels);
    // Replace the active selection with a centered border (width 1..200) or a
    // median-smoothed mask (radius 1..100). Access is serialized by the owner.
    // The document remains untouched; one selection-history entry is committed
    // only after all validation, bounded computation and allocation succeed.
    bool refine_selection(SelectionRefinement operation, std::uint32_t pixels);
    // Prepare an immutable edit for the active frame without publishing it.
    // When requested, the detached clipboard uses document coordinates. A
    // failed preparation leaves document, selection and history unchanged.
    // A selected mask additionally requires the caller's background color.
    [[nodiscard]] std::optional<SelectionPixelEdit> prepare_selected_pixels(
        iiSharedCanvas::FrameIndex frame, bool include_clipboard,
        std::optional<std::uint32_t> mask_background_argb = {});
    // Render the selected layer and optional pixel selection into owned pixels.
    // The owner serializes access; failure never publishes a document or history
    // change. Bounds, frame, selection and allocation budgets are validated.
    [[nodiscard]] std::optional<SelectionClipboardPixels> copy_selected_pixels(
        iiSharedCanvas::FrameIndex frame);
    // Publish a still-current prepared edit as one undoable document change.
    // Stale plans or failed file commits leave document and history unchanged.
    bool commit_selected_pixels(SelectionPixelEdit);
    // Replace the selection with the current document bounds. Selection is
    // session state and participates in selection history, not file revision.
    // An active stroke rejects the request without changing either state.
    bool select_all();
    bool reframe_canvas(iiSharedCanvas::CanvasRegion);
    // Expand a finite canvas to preserve every supported layer's visible data.
    // The owner serializes calls; an unsupported or over-budget document is
    // rejected without publishing any document, selection or history change.
    bool reveal_all();
    // Transform the document and its active selection as one reversible edit.
    // The owner serializes calls; rejected or over-budget edits publish nothing.
    bool orient_canvas(CanvasOrientation);
    // Rotate the entire canvas by caller-supplied signed clockwise degrees.
    // Zero and whole turns preserve revision, history and selection; non-finite
    // angles, active strokes and unsupported documents fail without publication.
    // The owner serializes calls and retains document and selection ownership.
    bool rotate_canvas(double degrees);
    bool perspective_crop(const std::array<iiSharedCanvas::Point, 4>&, iiSharedCanvas::CanvasExtent, bool discard_replaced_assets = false);
    bool clear_selection();
    // Restore the last explicitly cleared selection in this document session.
    // Active selections, changed canvas bounds and active strokes are rejected
    // without altering the document, selection or undo history.
    bool reselect();
    bool invert_selection();
    [[nodiscard]] bool has_selection() const noexcept;
    // Read the conservative document-space extent without transferring or
    // materializing selection storage. The owner serializes access.
    [[nodiscard]] std::optional<iiSharedCanvas::CanvasRegion> selected_pixel_bounds() const noexcept {
        return selection_bounds();
    }
    [[nodiscard]] const iiSharedCanvas::RasterMask* selection_mask() const noexcept;
    [[nodiscard]] std::shared_ptr<const iiSharedCanvas::RasterMask> selection_mask_handle() const noexcept;
    [[nodiscard]] std::shared_ptr<const iiSharedCanvas::TiledMask> tiled_selection_handle() const noexcept;
    [[nodiscard]] std::optional<SelectionPreview> selection_preview(
        std::optional<iiSharedCanvas::CanvasRegion> document_region = std::nullopt) const;
    // The read-only preview uses the last acknowledged document after a
    // conflict. With no retained working file, draft_ is the owned fallback;
    // neither branch grants permission to publish a further edit.
    const iiSharedCanvas::Document& committed_document() const {
#if defined(IISHAREDCANVAS_LAST_ACKNOWLEDGED_DOCUMENT_API)
        if (const auto* saved = file_.lastAcknowledgedDocument()) return *saved;
#else
        if (const auto* saved = file_.document()) return *saved;
#endif
        return draft_;
    }
    bool undo();
    bool redo();
    // Irreversibly release both owner-thread history branches without changing
    // the working document, selection or source. An active stroke is rejected.
    // Repeating the request on an empty history is a successful no-op.
    bool purge_histories();
    // A non-mutating preflight for an external multi-document coordinator.
    // The owner thread must prevent the working file or stroke from changing
    // until the subsequent purge; this method owns no external resources.
    [[nodiscard]] bool history_purge_ready() const;
    // Reverse the latest successful history movement. A new edit discards its
    // redo branch and makes the next toggle undo that edit. Failure preserves
    // document, selection and the last successful toggle direction.
    bool toggle_last_state();
    // Copy one selected visual layer's style as an independent value. The
    // owner serializes access; invalid selection or active input returns an
    // error without touching history, pixels, or any system clipboard.
    [[nodiscard]] std::expected<CopiedLayerStyle, std::string> copy_layer_style(std::string_view group = {}) const;
    // Apply a caller-owned style to every selected visual layer as one undoable
    // edit. A locked or invalid target rejects the entire edit. The caller
    // guarantees that the style remains valid only for this synchronous call.
    bool paste_layer_style(const CopiedLayerStyle& style, std::string_view group = {});
    // Remove selected layers' effects without altering blending, content or
    // masks. Failed preflight or publication leaves all targets unchanged.
    bool clear_layer_style(std::string_view group = {});
    bool select(std::string key);
    // Select every visual layer without modifying the document, pixel mask or
    // history. Retains a visual active layer; audio and an active stroke are
    // excluded. The owner serializes calls and observers.
    bool select_all_layers();
    // Replace the visual selection atomically using existing IDs. The active
    // ID must belong to the set; neither document nor history is modified.
    // Calls and selection observers are serialized by the owning session.
    bool select_layers(std::vector<std::string> ids, std::string active);
    // Select logical layer/group rows in one session-only transition. Group
    // descendants are projected into the existing visual selection; overlapping
    // descendants are represented by their selected ancestor only. IDs and the
    // active row are owned values. Invalid or stale identities change nothing.
    bool select_layer_nodes(std::vector<std::string> ids, std::string active);
    // Return the current logical rows and active row. If a document edit has
    // invalidated the projection, fall back to the current visual selection.
    [[nodiscard]] std::vector<std::string> selected_layer_nodes() const;
    [[nodiscard]] std::string active_layer_node() const;
    // Edit only the selected layers' persistent link relationships as one
    // transaction. Unlink removes edges incident to the selected IDs.
    // Group the selected sibling visual layers using a caller-owned identity
    // and display name. The document owner serializes this call; order and
    // relationships publish together or not at all as one undoable edit.
    bool group_selected_layers(std::string group_id, std::string name);
    // Create one document-owned slice for the single selected visual layer.
    // The caller owns the ID and finite work authority; an unavailable layer,
    // active interaction or failed plan leaves content and history unchanged.
    bool new_layer_based_slice(std::string slice_id,const LayerSliceBudgets&);
    // Remove all slice relationships as one reversible edit, preserving the
    // layers, pixels and other document relationships. An empty set is a no-op.
    bool clear_layer_slices();
#if CONGREGATION_LAYER_SLICE_API
    // Append detached non-printing notes as one revision-checked undo entry.
    // The owner assigns unique identities and bounds storage; stale state,
    // active input or failed persistence leaves the complete document intact.
    bool append_document_notes(std::vector<ImportedDocumentNote>,std::uint64_t expected_revision,
                               std::uint64_t expected_generation,std::size_t maximum_notes);
    // Replace detached document count groups in one revision-checked undo edit.
    // The document owner serializes access; failed validation publishes nothing.
    bool set_document_count_groups(std::vector<iiSharedCanvas::DocumentCountGroup>,
                                   std::uint64_t expected_revision,std::uint64_t expected_generation);
    // Publish a fully planned guide collection as one revision-checked undo
    // transaction. The caller owns all identities and serializes access.
    bool set_document_guides(std::vector<iiSharedCanvas::DocumentGuide>,std::uint64_t expected_revision,
                             std::size_t maximum_guides);
    // Derive four guides from the selected layer's visible current-frame
    // bounds. The caller grants the pixel and guide budgets and unique prefix.
    bool new_guides_from_selected_layer(iiSharedCanvas::FrameIndex,std::string id_prefix,
                                        std::uint64_t maximum_pixels,std::size_t maximum_guides);
    // Flatten the selected compound expression to bounded editable polygon
    // paths, preserving its layer and all other references to the old asset.
    // Precision, work authority and observed revision are caller-owned.
    bool merge_shape_components(iiSharedCanvas::ShapeMergeLimits,std::uint64_t expected_revision);
    // Discard one or all authored source-video frame overrides in one
    // revision-checked edit; original footage and unrelated layers stay owned.
    bool restore_video_frames(std::optional<iiSharedCanvas::FrameIndex>,std::uint64_t expected_revision);
    // Publish detached replacement footage only while the observed document,
    // history and selected source layer remain current. Timing, frame edits,
    // layer properties and any independently shared old source are retained.
    bool publish_video_replacement(iiSharedCanvas::VideoAsset,std::string_view source_layer,
                                   std::uint64_t expected_revision,std::uint64_t expected_generation);
    // Commit a detached polygon result only if the named layer, source asset,
    // revision and selection are still current. The owner serializes access.
    bool publish_merged_shape(iiSharedCanvas::VectorAsset,std::string_view source_layer,
                              std::string_view source_asset,std::uint64_t expected_revision);
    // Publish a detached sequence plan as one undoable document transaction.
    // The caller supplies the revision observed when planning and serializes
    // all access. A stale revision, invalid project, active stroke, exhausted
    // history budget or failed durable write leaves the document unchanged.
    bool publish_sequence_project(iiSharedCanvas::TimelineProject, std::uint64_t expected_revision);
#endif
    // Remove a named group while retaining its supported direct children.
    // Hidden visibility is transferred to direct children. Unsupported group
    // appearance may be discarded only with explicit owner authorization.
    // Invalid, locked or clipping-changing edits leave the owner unchanged.
    bool ungroup_layer(std::string group_id,bool discard_group_properties=false,bool preserve_clipping=false);
    // Remove distinct groups, deepest first, in one atomic history item. A
    // failure in any member restores the complete document and selection.
    bool ungroup_layers(std::span<const std::string> group_ids,bool discard_group_properties=false,
                        bool preserve_clipping=true);
    // Move a sibling layer into a group as one undoable membership edit. The
    // caller serializes the document; masks, layer pixels and flat order stay
    // owned by the document. Invalid, locked or clipping-dependent moves fail
    // without publishing a partial change.
    bool move_layer_into_group(std::string layer_id, std::string group_id);
    // Set one group's inherited visibility as one undoable document edit.
    // Calls are serialized by the owner. Missing or locked groups fail
    // atomically; an unchanged value succeeds without altering history.
    bool set_group_visible(std::string group_id, bool visible);
    // Publish only newly planned empty object-mask groups above the still
    // selected layer. The owner supplies its observed revision, history
    // generation and group-count limit; stale or unrelated changes fail
    // atomically. A valid empty plan succeeds without adding history.
    bool apply_object_mask_groups(std::string_view expected_layer, std::uint64_t expected_revision,
        std::uint64_t expected_history_generation, iiSharedCanvas::SelectionLayerRelations relations,
        std::size_t maximum_objects);
    bool set_selected_layers_linked(bool linked);
    // Select the transitive linked components without changing the document.
    bool select_linked_layers();
    // Return a caller-owned, document-order snapshot of selected visual IDs.
    // Audio is an independent active target and is never in this set.
    [[nodiscard]] std::vector<std::string> selected_layers() const;
    // Return selected IDs and all linked visual layers in document order.
    // The returned values own their strings and do not retain document state.
    [[nodiscard]] std::vector<std::string> linked_transform_layers() const;
    // Group nodes reached while expanding the current linked transformation.
    // A caller must also preserve their document-space group attachments.
    [[nodiscard]] std::vector<std::string> linked_transform_groups() const;
    // Clear this session's active layer and mask target without changing the
    // document, pixel selection or histories. An active stroke is rejected;
    // callers serialize the operation and own selection-change observers.
    bool deselect_layers();
    std::string snapshot() const;
    // A first checkpoint initializes a fresh or history-free working session;
    // later snapshots are atomic, undoable edits. An identical snapshot is a
    // no-op. Failure preserves the current document, selection and history.
    bool receive(std::string_view);
    bool receive_edit(std::string_view);
    // Publish a completed script's detached document and selection as one
    // owner-thread history entry. The original revision and history generation
    // must still match; invalid selections, active input, exhausted history or
    // publication failure preserve the live document and its prior selection.
    bool publish_script_result(iiSharedCanvas::Document,std::vector<std::string> layers,std::string active,
        bool layer_mask,std::shared_ptr<const iiSharedCanvas::RasterMask>,
        std::shared_ptr<const iiSharedCanvas::TiledMask>,std::uint64_t expected_revision,
        std::uint64_t expected_generation);
    // The extended overload also validates and restores detached logical group
    // rows. All selection data must describe the same returned document.
    bool publish_script_result(iiSharedCanvas::Document,std::vector<std::string> layers,std::string active,
        bool layer_mask,std::shared_ptr<const iiSharedCanvas::RasterMask>,
        std::shared_ptr<const iiSharedCanvas::TiledMask>,std::uint64_t expected_revision,
        std::uint64_t expected_generation,std::vector<std::string> nodes,std::string active_node);
    const iiSharedCanvas::Document& document() const { return draft_; }
    std::uint64_t revision() const { return file_.revision(); }
    const std::string& selected() const { return selected_; }
    const std::string& error() const { return error_; }
    const std::filesystem::path& source() const { return source_; }
    // Actual source of the last successful open, including imported formats.
    // Borrowed for the Artwork lifetime; recovery paths are not recent files.
    const std::filesystem::path& opened_source() const { return opened_source_; }
    const std::filesystem::path& recovery() const { return recovery_; }
    bool stroke_active() const { return raster_.strokeActive() || chunks_.strokeActive(); }
    std::size_t history_bytes() const { return history_bytes_; }
    // The owner may use the configured memory limit to bound independently
    // retained editing data; this observation does not mutate history.
    [[nodiscard]] std::size_t history_budget() const noexcept { return history_budget_; }
    // A session-local invalidation token for pending confirmations. Published
    // document or selection changes invalidate the token even if their file
    // revision is unchanged; callers must use it only on the owning thread.
    std::uint64_t history_generation() const noexcept { return history_generation_; }
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }
    std::function<void()> changed, selection_changed;
    // Owner-thread notification after a nonempty pixel selection is applied,
    // including an identical selection. It does not imply a document, mask,
    // revision or history change; observers own their effects and lifetimes.
    std::function<void()> pixel_selection_applied;
    // Published only after a successful change; selection does not alter the document.
    std::function<void(const DocumentChange&)> document_changed;
    std::function<void(const DocumentChange&, const iiSharedCanvas::Document&,
                       const iiSharedCanvas::Document&)> document_prepared;

  private:
    // Shared insertion transaction for existing new-layer commands and the
    // explicit playhead variant. No external state is owned by this helper.
    bool add_layer_at(NewLayerType, std::string name, iiSharedCanvas::FrameIndex start);
    // Share selection, layer validation and atomic history publication for
    // ordinary filters, a caller-supplied cloud request, defringe width or
    // explicit Equalize target.
    // Optional inputs are borrowed only until this owner-thread call returns.
    bool apply_filter_transaction(ImmediateRasterFilter, iiSharedCanvas::FrameIndex,
                                  const CloudRenderRequest* clouds,
                                  std::optional<std::size_t> defringe_width = std::nullopt,
                                  std::optional<EqualizeTarget> equalize_target = std::nullopt);
    // Evaluate a filter against the selected mask channel and publish its
    // detached replacement with the original independent channel intact.
    bool apply_mask_filter_transaction(ImmediateRasterFilter, iiSharedCanvas::FrameIndex,
                                       const CloudRenderRequest*,std::optional<std::size_t>,
                                       std::optional<EqualizeTarget>,std::optional<AutoAdjustment> = std::nullopt);
    // Filter the selected group's detached grayscale coverage as one history
    // edit. The group retains its transform, inversion, density and outside
    // coverage; child layers and the current selection are never replaced.
    bool apply_group_mask_filter_transaction(ImmediateRasterFilter, iiSharedCanvas::FrameIndex,
                                             const CloudRenderRequest*,std::optional<std::size_t>,
                                             std::optional<EqualizeTarget>,std::optional<AutoAdjustment> = std::nullopt);
    // Prepare and publish a detached, all-frame-verified bitmap merge. The
    // caller supplies stack-ordered IDs; no borrowed data outlives the call.
    bool merge_bitmap_layers(std::span<const std::string> ids, bool visible_stack);
    const std::size_t history_budget_;
    struct SelectionValue final {
        std::shared_ptr<const iiSharedCanvas::RasterMask> dense;
        std::shared_ptr<const iiSharedCanvas::TiledMask> tiled;
        std::size_t bytes() const noexcept { return sizeof(SelectionValue) + (dense ? dense->alpha.size() : 0) + (tiled ? tiled->storage_bytes() : 0); }
    };
    struct SelectionTransition final
    {
        std::shared_ptr<const SelectionValue> before, after;
    };
    struct FrameSourceHistory final
    {
        bool dynamic = false;
        std::string asset;
        std::vector<iiSharedCanvas::KeyframePlacement> keyframes;
        std::size_t bytes() const noexcept {
            std::size_t n=sizeof(*this)+asset.capacity()+keyframes.capacity()*sizeof(iiSharedCanvas::KeyframePlacement);
            for(const auto& key:keyframes)n+=key.assetId.capacity();
            return n;
        }
    };
    struct ChunkFrameHistory final
    {
        std::string layer, prior, replacement;
        FrameSourceHistory before, after;
        std::size_t bytes() const noexcept {return sizeof(*this)+layer.capacity()+prior.capacity()+replacement.capacity()+before.bytes()+after.bytes();}
    };
    struct RasterInsertion final
    {
        std::string asset_id, layer_id, name;
        std::variant<::RasterLayer, iiSharedCanvas::ChunkedRasterAsset> pixels;
        iiSharedCanvas::CanvasOrigin origin;
        iiSharedCanvas::FrameIndex frame = 0;
        RasterBlendMode blend = RasterBlendMode::SourceOver;
        std::size_t asset_index = 0, layer_index = 0;
        std::optional<std::string> artboard;
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        // Immutable working-space channels are retained with the insertion so
        // redo restores the exact samples, including hidden high-depth color.
        std::shared_ptr<const iiSharedCanvas::NativeRasterColor> native_color;
#endif
        std::size_t bytes() const noexcept {
            std::size_t payload=0;
            if(const auto* raster=std::get_if<::RasterLayer>(&pixels)) payload=raster->pixels.capacity()*sizeof(std::uint32_t);
            else {const auto& chunks=std::get<iiSharedCanvas::ChunkedRasterAsset>(pixels);payload=chunks.id.capacity()+chunks.chunks.capacity()*sizeof(iiSharedCanvas::RasterChunk);for(const auto& chunk:chunks.chunks)payload+=chunk.pixels.pixels.capacity()*sizeof(std::uint32_t);}
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            if (native_color) payload+=sizeof(*native_color)+native_color->samples.capacity()+
                native_color->preview.capacity()*sizeof(std::uint32_t);
#endif
            return sizeof(*this)+asset_id.capacity()+layer_id.capacity()+name.capacity()+payload+(artboard ? artboard->capacity() : 0);
        }
    };
    struct BitmapHistoryMetadata final
    {
        iiSharedCanvas::DocumentAuthorship before, after;
        iiSharedCanvas::FormatVersion before_version, after_version;
        std::size_t authored_bytes = 0;
        std::size_t bytes() const noexcept { return sizeof(*this) + authored_bytes; }
    };
    using LayerPropertyField = iiSharedCanvas::LayerChangeField;
    using LayerPropertyValue = iiSharedCanvas::LayerChangeValue;
    struct EmptyLayerInsertion final
    {
        NewLayerType type = NewLayerType::raster;
        std::string asset_id, layer_id, name;
        std::optional<std::string> artboard;
        iiSharedCanvas::CanvasExtent extent;
        // Replay an animated layer's exposure and any timeline extension as one edit.
        std::optional<iiSharedCanvas::LayerFrameRange> frame_range;
        iiSharedCanvas::FrameIndex frame_count_before = 1;
        bool chunked = false;
        std::size_t bytes() const noexcept {
            return sizeof(*this) + asset_id.capacity() + layer_id.capacity() + name.capacity() +
                   (artboard ? artboard->capacity() : 0);
        }
    };
    struct CanvasInsertion final
    {
        iiSharedCanvas::CanvasExtent before, after;
        std::optional<iiSharedCanvas::Artboard> original;
        iiSharedCanvas::Artboard added;
        std::vector<std::string> original_layers;
        std::string asset_id, layer_id;
        bool chunked = false;
        std::size_t bytes() const noexcept {
            std::size_t n = sizeof(*this) + asset_id.capacity() + layer_id.capacity() +
                added.id.capacity() + added.name.capacity() + original_layers.capacity() * sizeof(std::string);
            if (original) n += original->id.capacity() + original->name.capacity();
            for (const auto& id : original_layers) n += id.capacity();
            return n;
        }
    };
    struct History final
    {
        std::vector<std::uint8_t> before, after;
        std::string before_selection, after_selection;
        DocumentChange change;
        std::shared_ptr<const SelectionValue> mask_before, mask_after;
        bool mask_change = false;
        std::shared_ptr<iiSharedCanvas::ChunkedBitmapEditor> tile_editor;
        std::shared_ptr<iiSharedCanvas::BitmapEditor> raster_editor;
        std::shared_ptr<const BitmapHistoryMetadata> bitmap_metadata;
        std::optional<iiSharedCanvas::CanvasRegion> canvas_before, canvas_after;
        std::shared_ptr<const ChunkFrameHistory> chunk_frame;
        std::shared_ptr<const RasterInsertion> raster_insertion;
        std::shared_ptr<const CanvasInsertion> canvas_insertion;
        std::shared_ptr<const EmptyLayerInsertion> empty_layer_insertion;
        std::shared_ptr<const iiSharedCanvas::LayerChange> layer_property;
        std::size_t bytes() const noexcept {
            return before.size()+after.size()+change.layer.size()+change.asset.size()+(tile_editor ? tile_editor->historyStatistics().retainedBytes : 0)+
                (raster_editor ? raster_editor->historyStatistics().retainedBytes : 0)+
                (bitmap_metadata ? bitmap_metadata->bytes() : 0)+
                (canvas_before ? 2*sizeof(iiSharedCanvas::CanvasRegion) : 0)+(chunk_frame ? chunk_frame->bytes() : 0)+
                (raster_insertion ? raster_insertion->bytes() : 0)+(canvas_insertion ? canvas_insertion->bytes() : 0)+
                (empty_layer_insertion ? empty_layer_insertion->bytes() : 0)+
                (layer_property ? layer_property->retainedBytes() : 0)+(mask_change ?
                (mask_before ? mask_before->bytes() : 0)+(mask_after ? mask_after->bytes() : 0) : 0);
        }
    };
    bool clone_target_ready(iiSharedCanvas::FrameIndex);
    bool shape_impl(std::string, iiSharedCanvas::Point, iiSharedCanvas::Point, std::uint32_t, double, bool,
                    PolygonOptions, iiSharedCanvas::FrameIndex, std::optional<ShapeStyle>);
    // Publish a validated orientation plan and transformed selection together.
    // The caller owns the draft and serializes access; failure retains both.
    bool apply_canvas_orientation(iiSharedCanvas::CanvasAffinePlan);
    bool edit(const std::function<bool(iiSharedCanvas::DocumentEditor&)>&,
              DocumentChange change = {DocumentChangeKind::structure}, bool scene_transaction = false);
    bool commit(std::string before_selection, std::optional<SelectionTransition> selection = std::nullopt,
                DocumentChange change = {DocumentChangeKind::structure}, bool scene_transaction = false);
    bool prepare_event(DocumentChange&, bool bitmap = false, bool scene_transaction = false);
    bool prepare_event(DocumentChange&, std::shared_ptr<const std::vector<std::uint8_t>>, bool scene_transaction = false);
    void restore_draft();
    void retain_history(std::size_t);
    void notify(const DocumentChange&);
    void notify_selection();
    [[nodiscard]] DocumentChange pixel_change(std::string layer, iiSharedCanvas::FrameIndex frame) const;
    bool apply_history(bool redo);
    [[nodiscard]] bool supports_layer_property_history() const noexcept;
    bool edit_layer_property(std::string key, LayerPropertyField, LayerPropertyValue, DocumentChange);
    bool apply_raster_insertion(const RasterInsertion&, bool forward);
    bool apply_canvas_insertion(const CanvasInsertion&, bool forward);
    bool apply_empty_layer_insertion(const EmptyLayerInsertion&, bool forward);
    bool insert_raster_result(std::variant<::RasterLayer, iiSharedCanvas::ChunkedRasterAsset>, std::string, iiSharedCanvas::CanvasOrigin,
                              iiSharedCanvas::FrameIndex, RasterBlendMode);
    bool sparse_gradient(iiSharedCanvas::GradientDefinition, iiSharedCanvas::FrameIndex, RasterBlendMode);
    bool finish_compact_chunk_stroke();
    bool finish_masked_raster_stroke();
    bool update_stream_input(::StrokePoint, bool finish, StrokeInputSample* profile);
    bool commit_raster_stroke_history(std::shared_ptr<iiSharedCanvas::BitmapEditor>, std::string);
    // Publish an already-applied bitmap journal as one reversible edit. The
    // caller owns the draft mutation and provides its exact frame and region.
    bool commit_raster_pixel_history(std::shared_ptr<iiSharedCanvas::BitmapEditor>, std::string,
                                     iiSharedCanvas::FrameIndex,
                                     std::optional<iiSharedCanvas::CanvasRegion>);
    bool commit_compact_chunk_history(std::shared_ptr<iiSharedCanvas::ChunkedBitmapEditor>, std::string,
                                      std::optional<iiSharedCanvas::CanvasRegion> before,
                                      std::optional<iiSharedCanvas::CanvasRegion> after,
                                      std::optional<ChunkFrameHistory> frame,
                                      iiSharedCanvas::FrameIndex target_frame);
    static std::optional<FrameSourceHistory> capture_frame_source(const iiSharedCanvas::Document&, const std::string&);
    bool restore_frame_source(const std::string&, const FrameSourceHistory&);
    bool change_selection(std::shared_ptr<const iiSharedCanvas::RasterMask>);
    bool change_selection_value(std::shared_ptr<const SelectionValue>);
    // Logical row selection is authoritative: its layer projection must never
    // be mistaken for permission to change a selected group's child. The
    // owner serializes access and the returned value owns no document data.
    [[nodiscard]] bool selected_nodes_include_group() const;
    // These group-mask edits borrow the selected group identity only for the
    // call and publish one owner-thread history transaction. Invalid inputs,
    // locks and allocation or publication failures preserve the document.
    bool create_group_mask(const std::string&, iiSharedCanvas::FrameIndex, LayerMaskInitialization);
    bool set_group_mask_enabled(const std::string&, bool);
    bool remove_group_mask(const std::string&);
    // The owner supplies input samples and owns a bounded detached raster
    // scratch. Only the final immutable group coverage enters document history.
    bool begin_group_mask_stroke(::StrokePoint, iiSharedCanvas::BitmapBrush, iiSharedCanvas::FrameIndex,
                                 StrokeTaper, StrokeInputSample*, bool periodic);
    bool update_group_mask_preview();
    bool end_group_mask_stroke(::StrokePoint, StrokeInputSample*);
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
    // A group vector mask owns a document-space vector reference; changes are
    // committed atomically and borrowed IDs never outlive these owner-thread calls.
    bool create_group_vector_mask(const std::string&, VectorMaskInitialization, std::string);
#if CONGREGATION_LAYER_SLICE_API
    bool create_group_vector_mask_from_work_path(const std::string&, std::string);
#endif
    bool set_group_vector_mask_enabled(const std::string&, bool);
    bool remove_group_vector_mask(const std::string&);
    bool rasterize_group_vector_mask(const std::string&);
#endif
    [[nodiscard]] std::uint8_t selection_coverage(double world_x, double world_y) const noexcept;
    [[nodiscard]] std::optional<iiSharedCanvas::CanvasRegion> selection_bounds() const noexcept;
    // Mask operations borrow the active document and return detached values;
    // the supplied background is the only color used when clearing a mask.
    [[nodiscard]] std::optional<SelectionClipboardPixels> copy_selected_mask_pixels(iiSharedCanvas::FrameIndex);
    [[nodiscard]] std::optional<SelectionPixelEdit> prepare_selected_mask_pixels(iiSharedCanvas::FrameIndex,bool,std::uint32_t);
    // Transform the selected pixels and selection boundary as one history
    // entry; the caller supplies the fixed operation and target frame.
    bool transform_fixed_selected_pixels(FixedLayerTransform,iiSharedCanvas::FrameIndex,
                                         std::optional<std::uint32_t> mask_background_argb);
    bool transform_fixed_selected_mask(FixedLayerTransform,iiSharedCanvas::FrameIndex,std::uint32_t);
    // Transform the selected whole mask after the active-target entry point has
    // checked file and stroke state. Runs on the document's owner thread.
    bool transform_fixed_mask(FixedLayerTransform,iiSharedCanvas::FrameIndex);
    // Transform only the selected group's detached raster coverage; child
    // content and every other mask remain untouched in the history entry.
    bool transform_fixed_group_mask(FixedLayerTransform,iiSharedCanvas::FrameIndex);
    [[nodiscard]] std::uint8_t stroke_chunk_coverage(double local_x, double local_y) const noexcept;
    bool combine_selection(iiSharedCanvas::RasterMask, iiSharedCanvas::MaskOperation);
    bool combine_tiled_selection(iiSharedCanvas::TiledMask, iiSharedCanvas::MaskOperation);
    bool reference_pixels(iiSharedCanvas::FrameIndex, bool current_layer, ::RasterLayer&);
    bool bounded_current_reference(iiSharedCanvas::FrameIndex, iiSharedCanvas::CanvasRegion&, ::RasterLayer&);
    bool bounded_composite_reference(iiSharedCanvas::FrameIndex, iiSharedCanvas::CanvasRegion&, ::RasterLayer&, std::uint32_t& exterior);
    bool sparse_current_wand(iiSharedCanvas::Point, iiSharedCanvas::FrameIndex, double, iiSharedCanvas::TiledMask&);
    bool tiled_wand_mask(iiSharedCanvas::Point, iiSharedCanvas::FrameIndex, double, bool, bool, bool, iiSharedCanvas::TiledMask&);
    bool sparse_fill(const iiSharedCanvas::TiledMask&, std::uint32_t, iiSharedCanvas::FrameIndex);
    bool fill_tiled_new_layer(iiSharedCanvas::Point, std::uint32_t, iiSharedCanvas::FrameIndex, FloodOptions);
    bool fill_tiled_selection(iiSharedCanvas::Point, std::uint32_t, iiSharedCanvas::FrameIndex, FloodOptions);
    bool fill_tiled_chunks(iiSharedCanvas::Point, std::uint32_t, iiSharedCanvas::FrameIndex, FloodOptions, const iiSharedCanvas::ChunkedRasterAsset&, const ::AffineTransform&);
    bool bind();
    // Copy-on-write a bitmap for exactly one timeline frame; caller owns rollback.
    bool replace_frame_bitmap(iiSharedCanvas::DocumentEditor&, iiSharedCanvas::FrameIndex,
                              ::RasterLayer, std::string& asset_id
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                              ,std::shared_ptr<const iiSharedCanvas::NativeRasterColor> prepared_color={}
#endif
                              );
#if CONGREGATION_LAYER_SLICE_API
    // Detach one source-video frame to a new document-owned raster. The
    // caller owns rollback and publishes the surrounding edit transaction.
    bool replace_video_frame_bitmap(iiSharedCanvas::DocumentEditor&,iiSharedCanvas::FrameIndex,
                                    ::RasterLayer,std::string& asset_id
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                                    ,std::shared_ptr<const iiSharedCanvas::NativeRasterColor> prepared_color={}
#endif
                                    );
#endif
    bool replace_frame_chunked(iiSharedCanvas::DocumentEditor&, iiSharedCanvas::FrameIndex,
                               iiSharedCanvas::ChunkedRasterAsset, std::string& asset_id);
    bool grow(::DocumentPoint, double);
    bool fail(std::string);
    bool reject_stroke(std::string);
    void record_stroke_damage(::DevicePixelRect) noexcept;
    void collect_stroke_damage() noexcept;
    struct TemporaryCanvas final {
        SocietyFiles files;
        std::filesystem::path path;
        std::string initial_digest;
        iiSharedCanvas::DocumentAuthorship authorship;
        iiSharedCanvas::FormatVersion format;
        std::uint64_t device = 0, inode = 0;
        std::filesystem::path saved_path;
        std::uint64_t saved_device = 0, saved_inode = 0, saved_revision = 0;
    };
    struct StartupPlaceholder final {
        std::filesystem::path path;
        std::string initial_digest;
        iiSharedCanvas::DocumentAuthorship authorship;
        iiSharedCanvas::FormatVersion format;
        std::uint64_t device = 0, inode = 0;
    };
    [[nodiscard]] bool removable_temporary() const noexcept;
    [[nodiscard]] bool removable_startup_placeholder() const noexcept;
    static void remove_temporary(const TemporaryCanvas&) noexcept;
    static void remove_startup_placeholder(const StartupPlaceholder&) noexcept;
    std::optional<TemporaryCanvas> society_temporary_;
    std::optional<StartupPlaceholder> startup_placeholder_;
    std::optional<SocietyFiles> pending_society_;
    // The imported source stays distinct from the native save association so
    // Save a Copy can protect it without changing later Save behavior.
    std::filesystem::path directory_, recovery_, source_, opened_source_;
    std::optional<CanvasDefinition> creation_;
    iiSharedCanvas::DocumentFile file_;
    iiSharedCanvas::Document draft_;
    iiSharedCanvas::BitmapEditor raster_;
    iiSharedCanvas::ChunkedBitmapEditor chunks_;
    ::AffineTransform stroke_transform_{};
    std::optional<::DevicePixelRect> stroke_period_;
    struct StrokeReferenceTile final { iiSharedCanvas::CanvasRegion region; ::RasterLayer pixels; };
    std::map<std::pair<int,int>, StrokeReferenceTile> stroke_reference_tiles_;
    iiSharedCanvas::FrameIndex stroke_reference_frame_ = 0;
    bool stroke_sample_all_layers_ = false, stroke_reference_failed_ = false;
    [[nodiscard]] std::uint32_t stroke_reference_pixel(::DevicePixelPoint);
    ::DevicePixelRect stroke_dirty_total_{}, stroke_dirty_pending_{};
    double legacy_stroke_time_ = 0;
    std::string selected_, error_, stroke_selection_;
    // Multi-selection is session state. Its anchor prevents stale IDs from
    // being reused when an edit changes the active layer. The document owns
    // all layers and the owner thread serializes selection and publication.
    std::vector<std::string> multi_selected_layers_;
    std::string multi_selection_anchor_;
    // Logical group rows are session-owned and remain valid only while their
    // recorded visual projection and active layer still match this document.
    std::vector<std::string> selected_layer_nodes_, selected_node_projection_;
    std::string selected_node_active_, selected_node_layer_anchor_;
    void reconcile_layer_selection();
    // A mask target belongs to one layer and is cleared when that layer changes.
    std::string mask_edit_layer_;
    std::string group_mask_edit_group_;
    struct GroupMaskStroke final {
        iiSharedCanvas::Document scratch;
        iiSharedCanvas::LayerGroupMask before;
        iiSharedCanvas::CanvasRegion domain;
        std::string group;
    };
    // The scratch document outlives the bitmap editor binding and never enters
    // the saved file. All access is serialized by the Artwork owner thread.
    std::unique_ptr<GroupMaskStroke> group_mask_stroke_;
    std::vector<std::uint8_t> stroke_tiles_;
    std::size_t stroke_tile_columns_ = 0;
    std::shared_ptr<const SelectionValue> selection_;
    // One immutable mask remains shared after deselection; its document-space
    // domain prevents restoring it after a crop or other geometry change.
    std::shared_ptr<const SelectionValue> last_deselected_selection_;
    std::optional<iiSharedCanvas::CanvasRegion> last_deselected_domain_;
    std::optional<::RasterLayer> stroke_original_;
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    // The durable source stays in the working file while a preview-only
    // stroke is staged in the draft. Cleared on publication or cancellation.
    std::string stroke_native_source_;
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
    // The source mask stays in the committed document while its detached
    // grayscale preview is painted and synchronized back to native samples.
    std::string stroke_native_mask_source_;
    bool stroke_native_mask_alpha_ = false;
#endif
#endif
    std::optional<iiSharedCanvas::ChunkedRasterAsset> stroke_original_chunks_;
    std::optional<iiSharedCanvas::CanvasRegion> stroke_asset_region_;
    std::optional<ChunkFrameHistory> stroke_frame_history_;
    bool stroke_frame_copy_ = false;
    bool stroke_compact_ = false;
    bool stroke_raster_history_ = false;
    std::shared_ptr<StreamingBrush> streaming_brush_;
    std::deque<History> undo_, redo_;
    std::size_t history_bytes_ = 0;
    std::uint64_t history_generation_ = 0;
    // Session-only direction; retained only when the matching redo still exists.
    bool toggle_next_redo_ = false;
};
} // namespace congregation::native
