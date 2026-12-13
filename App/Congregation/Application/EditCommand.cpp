#include "EditCommand.h"

namespace congregation::native {

EditCommandResult execute_edit_command(Artwork& artwork, const EditCommand& request) {
    EditCommandResult result;
    const auto before = artwork.revision();
    const auto finish = [&] {
        result.revision = artwork.revision();
        result.history_generation = artwork.history_generation();
        result.layer_id = artwork.selected();
        result.changed = result.revision != before;
        result.committed = result.ok && request.operation == EditOperation::stroke_end && result.changed;
        if (!result.ok && result.error.empty())
            result.error = artwork.error().empty() ? "The edit could not be completed" : artwork.error();
        return result;
    };
    if (request.expected_revision && *request.expected_revision != before) {
        result.error = "The document revision changed";
        return finish();
    }
    if (request.expected_generation && *request.expected_generation != artwork.history_generation()) {
        result.error = "The document history changed";
        return finish();
    }
    const bool selected_target = request.operation == EditOperation::duplicate_layer ||
        request.operation == EditOperation::delete_layer || request.operation == EditOperation::auto_adjust ||
        request.operation == EditOperation::sharpen || request.operation == EditOperation::raster_filter ||
        request.operation == EditOperation::stroke_begin || request.operation == EditOperation::stroke_extend ||
        request.operation == EditOperation::stroke_end || request.operation == EditOperation::stroke_cancel;
    if (selected_target && !request.layer_id.empty() && request.layer_id != artwork.selected()) {
        result.error = "The selected layer changed";
        return finish();
    }
    switch (request.operation) {
    case EditOperation::add_layer:
        result.ok = artwork.add_layer(request.layer_type, request.name); break;
    case EditOperation::duplicate_layer:
        result.ok = artwork.duplicate_layer(); break;
    case EditOperation::delete_layer:
        result.ok = artwork.remove_layer(); break;
    case EditOperation::rename_layer:
        result.ok = artwork.rename(request.layer_id, request.name); break;
    case EditOperation::auto_adjust:
        result.ok = artwork.auto_adjust(request.adjustment, request.frame); break;
    case EditOperation::sharpen:
        result.ok = artwork.sharpen(request.sharpening, request.frame); break;
    case EditOperation::raster_filter:
        result.ok = artwork.apply_immediate_filter(request.filter, request.frame); break;
    case EditOperation::save_copy:
        result.ok = artwork.save_copy(request.destination, request.format, &result.warnings); break;
    case EditOperation::undo:
        result.ok = artwork.undo(); break;
    case EditOperation::redo:
        result.ok = artwork.redo(); break;
    case EditOperation::stroke_begin:
        result.ok = artwork.begin_input(request.point, request.brush, request.frame, request.taper,
                                        request.profile, request.sample_all_layers, request.periodic); break;
    case EditOperation::stroke_extend:
        result.ok = artwork.extend_input(request.point, request.profile); break;
    case EditOperation::stroke_end:
        result.ok = artwork.end_input(request.point, request.profile); break;
    case EditOperation::stroke_cancel:
        artwork.cancel(); result.ok = true; break;
    }
    return finish();
}

} // namespace congregation::native
