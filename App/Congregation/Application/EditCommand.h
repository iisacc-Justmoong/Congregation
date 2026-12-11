#pragma once

#include "Canvas/Artwork.h"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {

// A detached application request. The owner supplies the document, selection,
// clock and file destination; the request does not retain a window or obtain
// system resources. One owner thread must serialize access to the Artwork.
enum class EditOperation {
    add_layer, duplicate_layer, delete_layer, rename_layer,
    auto_adjust, sharpen, raster_filter, save_copy, undo, redo,
    stroke_begin, stroke_extend, stroke_end, stroke_cancel
};

struct EditCommand final {
    EditOperation operation = EditOperation::add_layer;
    // An empty target denotes the owner's current selection. External callers
    // should supply an identity to prevent silently editing another layer.
    std::string layer_id;
    std::string name;
    NewLayerType layer_type = NewLayerType::raster;
    std::optional<std::uint64_t> expected_revision, expected_generation;
    iiSharedCanvas::FrameIndex frame = 0;
    AutoAdjustment adjustment = AutoAdjustment::tone;
    SharpenFilter sharpening = SharpenFilter::sharpen;
    ImmediateRasterFilter filter = ImmediateRasterFilter::blur;
    std::filesystem::path destination;
    SaveCopyFormat format = SaveCopyFormat::native;
    StrokePoint point;
    iiSharedCanvas::BitmapBrush brush;
    StrokeTaper taper;
    // This is caller-owned diagnostic data, used only during the synchronous
    // call. It is never retained by the command or the document owner.
    StrokeInputSample* profile = nullptr;
    bool sample_all_layers = false;
    bool periodic = false;
};

// The result is an owned snapshot. `committed` identifies a completed stroke;
// `changed` records the document revision change made by this one call. A
// failed call may have changed transient stroke state, so the caller must
// cancel an unfinished gesture before abandoning it.
struct EditCommandResult final {
    bool ok = false, changed = false, committed = false;
    std::uint64_t revision = 0, history_generation = 0;
    std::string layer_id, error;
    std::vector<std::string> warnings;
};

// External orchestration executes one request on the borrowed owner. The
// owner outlives the call and serializes all document access. No GUI object or
// event is consulted; the underlying Artwork remains responsible for atomic
// publication, history, resource limits and error reporting.
[[nodiscard]] EditCommandResult execute_edit_command(Artwork&, const EditCommand&);

} // namespace congregation::native
