"""Python and MCP access to an isolated Congregation mask-editing session.

The native worker owns the document and undo history. It never controls an
already open GUI document, and it writes an output only after an explicit save
or export request.
"""

from __future__ import annotations

import argparse
import base64
import json
import math
import os
from pathlib import Path
import subprocess
import sys


def _default_executable() -> Path:
    """Locate the app executable beside this module in an installed bundle."""
    configured = os.environ.get("CONGREGATION_AGENT_EXECUTABLE")
    if configured:
        return Path(configured)
    directory = Path(__file__).resolve().parent
    candidates = (directory.parent / "MacOS" / "Congregation",
                  directory.parent / ("Congregation.exe" if os.name == "nt" else "Congregation"))
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    raise FileNotFoundError("Set CONGREGATION_AGENT_EXECUTABLE to the Congregation executable")


class MaskSession:
    """A single-owner native document session with explicit save and undo.

    ``command`` is an injectable worker command for tests or custom hosts.
    Otherwise the installed application is started in headless agent mode.
    """

    def __init__(self, executable=None, *, command=None, temporary_root=None):
        """Start an isolated native worker, optionally using an injected command."""
        if command is None:
            command = [os.fspath(executable or _default_executable()), "--mask-agent"]
            if temporary_root is not None:
                command += ["--mask-agent-root", os.fspath(temporary_root)]
        self._process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                         text=True, encoding="utf-8", bufsize=1)

    def call(self, method, **params):
        """Call one native method and return its current session state."""
        if self._process is None or self._process.poll() is not None:
            raise RuntimeError("The mask agent is closed")
        request = json.dumps({"method": method, "params": params}, ensure_ascii=False, allow_nan=False)
        self._process.stdin.write(request + "\n")
        self._process.stdin.flush()
        line = self._process.stdout.readline()
        if not line:
            raise RuntimeError("The mask agent stopped without a response")
        response = json.loads(line)
        if response.get("ok") is not True:
            raise RuntimeError(response.get("error", "The mask operation failed"))
        return response["result"]

    def open(self, path):
        """Open or activate a document without discarding other open documents."""
        return self.call("open", path=os.fspath(path))

    def open_as(self, path, format):
        """Open a document with an explicit decoder, independent of its name."""
        return self.call("open_as", path=os.fspath(path), format=format)

    def document_state(self):
        """Return open documents, recents and any pending close effect."""
        return self.call("document_state")

    def create_document(self, width, height):
        """Create an unsaved document in this independent workspace."""
        return self.call("create_document", width=width, height=height)

    def print_one_copy(self, *, printer, resource_directory, allow_print, allow_system_defaults,
                       frame=0, expected_revision=None):
        """Submit one copy to an explicit printer and return its spool status.

        An uncertain result retains the job ID; it is never retried here and
        does not claim that physical output completed.
        """
        arguments = {"printer": printer, "resource_directory": os.fspath(resource_directory),
                     "allow_print": allow_print, "allow_system_defaults": allow_system_defaults,
                     "frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        _validate_tool("print_one_copy", arguments)
        return self.call("print_one_copy", **arguments)

    def duplicate_document(self, name, *, document_id=None, merge_visible=False, expected_revision=None):
        """Duplicate one document into an independent unsaved document."""
        arguments = {"name": name, "merge_visible": merge_visible}
        if document_id is not None:
            arguments["document_id"] = document_id
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        return self.call("duplicate_document", **arguments)

    def activate_document(self, document_id):
        """Make an open document active while preserving the others' history."""
        return self.call("activate_document", document_id=document_id)

    def close_document(self, document_id):
        """Close a clean document or return its pending save decision."""
        return self.call("close_document", document_id=document_id)

    def close_all_documents(self):
        """Close open documents in order, returning each necessary decision."""
        return self.call("close_all_documents")

    def close_other_documents(self):
        """Close all documents except the active one."""
        return self.call("close_other_documents")

    def decide_document_close(self, token, decision):
        """Submit save, discard or cancel for the exact pending token."""
        return self.call("decide_document_close", token=token, decision=decision)

    def restore_recent_documents(self, paths):
        """Restore caller-owned recent paths without opening those files."""
        return self.call("restore_recent_documents", paths=[os.fspath(path) for path in paths])

    def save_document(self, path=None, *, document_id=None, token=None, expected_revision=None,
                      allow_replace=False, replacement_digest=None):
        """Save a document or complete an authorized close-save effect."""
        arguments = {}
        if path is not None:
            arguments["path"] = os.fspath(path)
        if document_id is not None:
            arguments["document_id"] = document_id
        if token is not None:
            arguments["token"] = token
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        if allow_replace:
            arguments["allow_replace"] = True
            if replacement_digest is not None:
                arguments["replacement_digest"] = replacement_digest
        return self.call("save", **arguments)

    def revert(self):
        """Restore the saved source as one undoable session edit."""
        return self.call("revert")

    def select_layer(self, layer_id):
        """Select layer content by its document identity."""
        return self.call("select_layer", layer_id=layer_id)

    def select_all_layers(self):
        """Select this session's visual layers without editing the document."""
        return self.call("select_all_layers")

    def translate_layers(self, dx, dy):
        """Move this session's selected visual layers in one undoable edit."""
        return self.call("translate_layers", dx=dx, dy=dy)

    def transform_layers(self, operation, frame=0):
        """Rotate or reflect supported selected layers together as one edit."""
        return self.call("transform_layers", operation=operation, frame=frame)

    def deselect_layers(self):
        """Clear this session's active layer without changing pixel selection."""
        return self.call("deselect_layers")

    def rename_layer(self, layer_id, name):
        """Rename one identified layer as an undoable document edit."""
        return self.call("rename_layer", layer_id=layer_id, name=name)

    def flatten_image(self):
        """Flatten all frames over white as one undoable document edit."""
        return self.call("flatten_image")

    def merge_down(self):
        """Merge the selected bitmap into its lower visible bitmap, with undo."""
        return self.call("merge_down")

    def merge_layers(self):
        """Merge the session's selected bitmap layers as one edit."""
        return self.call("merge_layers")

    def merge_visible(self):
        """Merge visible bitmap layers while retaining hidden layers, with undo."""
        return self.call("merge_visible")

    def auto_adjust(self, operation, frame=0):
        """Apply an automatic tone, contrast or color correction to one frame."""
        return self.call("auto_adjust", operation=operation, frame=frame)

    def sharpen(self, operation, frame=0):
        """Apply a parameter-free sharpening filter to one raster frame."""
        return self.call("sharpen", operation=operation, frame=frame)

    def raster_filter(self, operation, frame=0):
        """Apply a parameter-free blur, noise, pixel, stylize, or video filter."""
        return self.call("raster_filter", operation=operation, frame=frame)

    def adjust_image(self, operation, *, frame=0, expected_revision=None, expected_generation=None):
        """Invert or desaturate one selected raster frame as one undoable edit.

        Optional revision and history guards reject stale requests in the
        independent session; the method never accesses an open GUI document.
        """
        arguments = {"operation": operation, "frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        _validate_tool("adjust_image", arguments)
        return self.call("adjust_image", **arguments)

    def equalize_image(self, target, *, frame=0, expected_revision=None, expected_generation=None):
        """Equalize a raster frame using the current selection as the sample.

        The caller chooses selected_area or entire_layer and may supply
        revision and history guards. This session owns its document.
        """
        arguments = {"target": target, "frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        _validate_tool("equalize_image", arguments)
        return self.call("equalize_image", **arguments)

    def render_clouds(self, operation, foreground, background, seed, *, frame=0):
        """Render clouds using explicit ARGB colors, a seed, and a frame."""
        return self.call("render_clouds", operation=operation, foreground=foreground,
                         background=background, seed=seed, frame=frame)

    def remove_matte(self, matte, *, frame=0, expected_revision=None):
        """Remove black or white matte from this session's selected raster frame."""
        arguments = {"matte": matte, "frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        return self.call("remove_matte", **arguments)

    def defringe_layer(self, width, *, frame=0, expected_revision=None, expected_generation=None):
        """Replace edge colors in this session's selected raster frame.

        Optional revision and history guards reject stale requests before the
        independent session edits its working document.
        """
        arguments = {"width": width, "frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        _validate_tool("defringe_layer", arguments)
        return self.call("defringe_layer", **arguments)

    def layer_css(self, frame=0):
        """Return selected-layer CSS and its explicit representation losses."""
        return self.call("layer_css", frame=frame)

    def layer_svg(self, frame=0):
        """Return standalone SVG and any rasterization warnings."""
        return self.call("layer_svg", frame=frame)

    def quick_export_jpg(self, directory, *, frame=0, quality=-1, matte_argb=0xffffffff, group_id=None):
        """Export selected layers, or an explicit group, into a chosen directory."""
        arguments = {"directory": os.fspath(directory), "frame": frame,
                     "quality": quality, "matte_argb": matte_argb}
        if group_id is not None:
            arguments["group_id"] = group_id
        return self.call("quick_export_jpg", **arguments)

    def crop_to_selection(self):
        """Crop the canvas to the exact bounds of its pixel selection."""
        return self.call("crop_to_selection")

    def reveal_all(self):
        """Expand the canvas to supported off-canvas content with undo."""
        return self.call("reveal_all")

    def rotate_canvas(self, degrees):
        """Rotate the canvas by signed clockwise degrees in this session."""
        return self.call("rotate_canvas", degrees=degrees)

    def orient_canvas(self, operation):
        """Rotate or mirror the full canvas and its selection atomically."""
        return self.call("orient_canvas", operation=operation)

    def arrange_layer(self, direction):
        """Arrange the selected layer in its group as one reversible edit."""
        return self.call("arrange_layer", direction=direction)

    def layout_layers(self, operation, frame=0):
        """Align or distribute selected layers in one undoable document edit."""
        return self.call("layout_layers", operation=operation, frame=frame)

    def select_layer_mask(self, layer_id):
        """Select an existing raster mask for subsequent painting."""
        return self.call("select_layer_mask", layer_id=layer_id)

    def create_vector_mask(self, mode, asset_id):
        """Create whole-plane vector coverage using a caller-owned unique ID."""
        return self.call("create_vector_mask", mode=mode, asset_id=asset_id)

    def set_vector_mask_enabled(self, enabled):
        """Enable or disable a vector mask without changing its paths."""
        return self.call("set_vector_mask_enabled", enabled=enabled)

    def remove_vector_mask(self):
        """Remove a vector mask and preserve assets referenced elsewhere."""
        return self.call("remove_vector_mask")

    def create_layer_mask(self, frame=0, mode="automatic"):
        """Create a mask with explicit coverage or select an existing one."""
        return self.call("create_layer_mask", frame=frame, mode=mode)

    def set_layer_mask_enabled(self, enabled):
        """Toggle an existing mask without changing its pixel content."""
        return self.call("set_layer_mask_enabled", enabled=enabled)

    def remove_layer_mask(self):
        """Remove the selected layer's raster mask as an undoable edit."""
        return self.call("remove_layer_mask")

    def apply_layer_mask(self):
        """Bake a supported layer mask into private pixels as one undoable edit."""
        return self.call("apply_layer_mask")

    def rasterize_vector_mask(self, *, expected_revision=None):
        """Convert selected vector masks to pixel masks as one undoable edit."""
        arguments = {}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        return self.call("rasterize_vector_mask", **arguments)

    def rasterize_video(self, frame, *, expected_revision=None):
        """Freeze selected video layers at a timeline frame as one undoable edit."""
        arguments = {"frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        return self.call("rasterize_video", **arguments)

    def rasterize_shape(self, *, expected_revision=None):
        """Rasterize selected supported vector shapes as one undoable edit."""
        arguments = {}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        return self.call("rasterize_shape", **arguments)

    def create_mask_from_transparency(self):
        """Move bitmap alpha into an editable mask as one undoable edit."""
        return self.call("create_mask_from_transparency")

    def set_clipping_mask(self, enabled):
        """Set the selected layer's clipping state explicitly."""
        return self.call("set_clipping_mask", enabled=enabled)

    def copy_layer_style(self):
        """Copy the active layer's style into this independent session."""
        return self.call("copy_layer_style")

    def paste_layer_style(self, *, expected_revision=None, expected_generation=None):
        """Apply this session's copied style to selected layers atomically."""
        arguments = {}
        if expected_revision is not None: arguments["expected_revision"] = expected_revision
        if expected_generation is not None: arguments["expected_generation"] = expected_generation
        _validate_tool("paste_layer_style", arguments)
        return self.call("paste_layer_style", **arguments)

    def clear_layer_style(self, *, expected_revision=None, expected_generation=None):
        """Remove selected layers' effects while preserving their content."""
        arguments = {}
        if expected_revision is not None: arguments["expected_revision"] = expected_revision
        if expected_generation is not None: arguments["expected_generation"] = expected_generation
        _validate_tool("clear_layer_style", arguments)
        return self.call("clear_layer_style", **arguments)

    def select_rectangle(self, x1, y1, x2, y2):
        """Replace the current pixel selection with a document-space rectangle."""
        return self.call("select_rectangle", x1=x1, y1=y1, x2=x2, y2=y2)

    def feather_selection(self, radius):
        """Feather this session's current pixel selection by a pixel radius."""
        return self.call("feather_selection", radius=radius)

    def resize_selection(self, operation, radius):
        """Expand or contract this session's pixel selection by whole pixels."""
        return self.call("resize_selection", operation=operation, radius=radius)

    def border_selection(self, width):
        """Replace the current selection with a centered border in whole pixels."""
        return self.call("border_selection", width=width)

    def smooth_selection(self, radius):
        """Smooth the current selection by a whole-pixel median radius."""
        return self.call("smooth_selection", radius=radius)

    def grow_selection(self, frame=0, tolerance=0.0, current_layer=False, antialias=False):
        """Add connected colors matching the current selection in one history step."""
        return self.call("grow_selection", frame=frame, tolerance=tolerance,
                         current_layer=current_layer, antialias=antialias)

    def similar_selection(self, frame=0, tolerance=0.0, current_layer=False, antialias=False):
        """Add matching colors throughout the image in one history step."""
        return self.call("similar_selection", frame=frame, tolerance=tolerance,
                         current_layer=current_layer, antialias=antialias)

    def clear_pixels(self, frame=0):
        """Clear selected pixels in the isolated session as one undoable edit."""
        return self.call("clear_pixels", frame=frame)

    def cut_pixels(self, frame=0):
        """Cut selected pixels and return PNG bytes and their document origin."""
        result = self.call("cut_pixels", frame=frame)
        result["clipboard_png"] = bytes(result["clipboard_png"])
        return result

    def paste_special_png(self, png, *, mode, x, y, expected_revision=None, expected_generation=None):
        """Paste caller-owned PNG bytes at a document position as one edit.

        Selection modes use an editable, unlinked copy of the current selection.
        The session never reads or modifies the operating-system clipboard.
        """
        if not isinstance(png, (bytes, bytearray, memoryview)) or len(png) > 131072:
            raise ValueError("Expected at most 128 KiB of PNG bytes")
        arguments = {"png": list(bytes(png)), "mode": mode, "x": x, "y": y}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        _validate_tool("paste_special_png", arguments)
        return self.call("paste_special_png", **arguments)

    def paint_layer_mask(self, x1, y1, x2, y2, *, size, argb):
        """Paint one undoable mask stroke in document coordinates."""
        return self.call("paint_layer_mask", x1=x1, y1=y1, x2=x2, y2=y2, size=size, argb=argb)

    def set_layer_isolation(self, enabled):
        """Filter this agent session's layer list without changing the document."""
        return self.call("set_layer_isolation", enabled=enabled)

    def select_layers(self, layer_ids, active):
        """Select explicitly identified visual layers in this session."""
        if isinstance(layer_ids, (str, bytes)):
            raise ValueError("layer_ids must be a sequence of layer identities")
        return self.call("select_layers", layer_ids=list(layer_ids), active=active)

    def import_video(self, path, *, frame, x, y, expected_revision=None, expected_generation=None):
        """Import an explicit local video and return any omitted-stream warnings."""
        arguments = {"path": os.fspath(path), "frame": frame, "x": x, "y": y}
        if expected_revision is not None: arguments["expected_revision"] = expected_revision
        if expected_generation is not None: arguments["expected_generation"] = expected_generation
        _validate_tool("import_video", arguments)
        return self.call("import_video", **arguments)

    def import_image_sequence(self, paths, *, frame, x, y, expected_revision=None, expected_generation=None):
        """Import explicitly selected images as an ordered, undoable video layer."""
        arguments = {"paths": [os.fspath(path) for path in paths], "frame": frame, "x": x, "y": y}
        if expected_revision is not None: arguments["expected_revision"] = expected_revision
        if expected_generation is not None: arguments["expected_generation"] = expected_generation
        _validate_tool("import_image_sequence", arguments)
        return self.call("import_image_sequence", **arguments)

    def edit_video_frame(self, operation, frame, *, expected_revision=None, expected_generation=None):
        """Insert, duplicate or remove a frame on the selected dynamic bitmap."""
        arguments = {"operation": operation, "frame": frame}
        if expected_revision is not None: arguments["expected_revision"] = expected_revision
        if expected_generation is not None: arguments["expected_generation"] = expected_generation
        _validate_tool("edit_video_frame", arguments)
        return self.call("edit_video_frame", **arguments)

    def new_blank_video_layer(self, frame, *, expected_revision=None, expected_generation=None):
        """Create a transparent dynamic layer at the explicitly supplied frame."""
        arguments = {"frame": frame}
        if expected_revision is not None: arguments["expected_revision"] = expected_revision
        if expected_generation is not None: arguments["expected_generation"] = expected_generation
        _validate_tool("new_blank_video_layer", arguments)
        return self.call("new_blank_video_layer", **arguments)

    def combine_shapes(self, operation, *, expected_revision=None, expected_generation=None):
        """Combine selected vector layers with an explicit Boolean operation."""
        arguments = {"operation": operation}
        if expected_revision is not None: arguments["expected_revision"] = expected_revision
        if expected_generation is not None: arguments["expected_generation"] = expected_generation
        _validate_tool("combine_shapes", arguments)
        return self.call("combine_shapes", **arguments)

    def group_layers(self, group_id, name):
        """Group selected visual layers using an explicit identity and name."""
        return self.call("group_layers", group_id=group_id, name=name)

    def ungroup_layers(self, group_id):
        """Ungroup the identified supported group in one undoable edit."""
        return self.call("ungroup_layers", group_id=group_id)

    def set_group_visible(self, group_id, visible):
        """Set inherited visibility for one group in this session."""
        return self.call("set_group_visible", group_id=group_id, visible=visible)

    def link_layers(self, linked):
        """Link or unlink selected layers in one undoable document edit."""
        return self.call("link_layers", linked=linked)

    def select_linked_layers(self):
        """Select the connected components of the current visual selection."""
        return self.call("select_linked_layers")

    def set_view_flipped(self, flipped):
        """Set this independent session's view-only horizontal reflection."""
        return self.call("set_view_flipped", flipped=flipped)

    def set_snap_settings(self, *, enabled, grid, document_bounds, layers=False):
        """Set view preferences owned by this independent agent session."""
        return self.call("set_snap_settings", enabled=enabled, grid=grid, document_bounds=document_bounds, layers=layers)

    def snap_to_all(self, *, grid_visible):
        """Enable every available snap target in this independent session."""
        arguments = {"grid_visible": grid_visible}
        _validate_tool("snap_to_all", arguments)
        return self.call("snap_to_all", **arguments)

    def snap_position(self, x, y, *, scale_x, scale_y, grid_visible, tolerance,
                      grid_interval_x=None, grid_interval_y=None, frame=None, excluded_layer_ids=None):
        """Resolve a point using explicit view geometry and optional layer exclusions."""
        params = dict(x=x, y=y, scale_x=scale_x, scale_y=scale_y,
                      grid_visible=grid_visible, tolerance=tolerance)
        if grid_interval_x is not None:
            params["grid_interval_x"] = grid_interval_x
        if grid_interval_y is not None:
            params["grid_interval_y"] = grid_interval_y
        if frame is not None:
            params["frame"] = frame
        if excluded_layer_ids is not None:
            params["excluded_layer_ids"] = excluded_layer_ids
        return self.call("snap_position", **params)

    def set_pixel_aspect_correction(self, enabled):
        """Set this independent session's view preference without editing the document."""
        return self.call("set_pixel_aspect_correction", enabled=enabled)

    def set_pixel_aspect_ratio(self, numerator, denominator):
        """Set exact positive document metadata in one undoable history step."""
        return self.call("set_pixel_aspect_ratio", numerator=numerator, denominator=denominator)

    def brush_preset_catalog(self):
        """Inspect this isolated session's sampled brushes and generation."""
        return self.call("brush_preset_catalog")

    def define_brush_preset(self, id, name, *, frame, expected_revision=None, expected_generation=None):
        """Capture selected composite pixels into this session's brush catalog."""
        arguments = {"id": id, "name": name, "frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        _validate_tool("define_brush_preset", arguments)
        return self.call("define_brush_preset", **arguments)

    def select_brush_preset(self, id, *, expected_generation=None):
        """Select a sampled tip for subsequent mask strokes in this session."""
        arguments = {"id": id}
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        _validate_tool("select_brush_preset", arguments)
        return self.call("select_brush_preset", **arguments)

    def pattern_preset_catalog(self):
        """Inspect pattern metadata owned by this independent session."""
        return self.call("pattern_preset_catalog")

    def shape_preset_catalog(self):
        """Inspect vector shape metadata owned by this independent session."""
        return self.call("shape_preset_catalog")

    def define_shape_preset(self, id, name, *, frame, expected_revision=None, expected_generation=None):
        """Capture the selected vector path without changing the document."""
        arguments = {"id": id, "name": name, "frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        _validate_tool("define_shape_preset", arguments)
        return self.call("define_shape_preset", **arguments)

    def apply_shape_preset(self, id, *, x, y, color, frame, expected_revision=None, expected_generation=None):
        """Insert a saved vector shape as one undoable layer in this session."""
        arguments = {"id": id, "x": x, "y": y, "color": color, "frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        _validate_tool("apply_shape_preset", arguments)
        return self.call("apply_shape_preset", **arguments)

    def select_subject(self, model_directory, *, frame, expected_revision=None):
        """Select a locally inferred subject in this independent session."""
        arguments = {"model_directory": os.fspath(model_directory), "frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        _validate_tool("select_subject", arguments)
        return self.call("select_subject", **arguments)

    def select_sky(self, model_directory, *, frame, expected_revision=None):
        """Select locally inferred sky in this independent session."""
        arguments = {"model_directory": os.fspath(model_directory), "frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        _validate_tool("select_sky", arguments)
        return self.call("select_sky", **arguments)

    def mask_all_objects(self, model_directory, *, frame, expected_revision=None, expected_generation=None):
        """Detect objects on this session's selected layer as one undoable edit.

        The caller supplies a trusted local model directory. Optional revision
        and history-generation guards reject a stale request before inference.
        """
        arguments = {"model_directory": os.fspath(model_directory), "frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        _validate_tool("mask_all_objects", arguments)
        return self.call("mask_all_objects", **arguments)

    def define_pattern_preset(self, id, name, *, frame, expected_revision=None, expected_generation=None):
        """Capture a rectangular selection or finite canvas as a named tile."""
        arguments = {"id": id, "name": name, "frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        _validate_tool("define_pattern_preset", arguments)
        return self.call("define_pattern_preset", **arguments)

    def apply_pattern_preset(self, id, *, frame, expected_revision=None, expected_generation=None):
        """Apply a saved tile as one undoable layer in this session."""
        arguments = {"id": id, "frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        _validate_tool("apply_pattern_preset", arguments)
        return self.call("apply_pattern_preset", **arguments)

    def pixel_ratio_catalog(self):
        """Inspect this independent session's presets and their generation."""
        return self.call("pixel_ratio_catalog")

    def define_pixel_ratio(self, id, name, factor, *, expected_generation=None):
        """Define an exact decimal factor under an explicit unique identity."""
        arguments = {"id": id, "name": name, "factor": factor}
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        return self.call("define_pixel_ratio", **arguments)

    def delete_pixel_ratio(self, id, *, expected_generation=None):
        """Delete one session preset without changing open documents."""
        arguments = {"id": id}
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        return self.call("delete_pixel_ratio", **arguments)

    def reset_pixel_ratios(self, mode, *, expected_generation=None):
        """Append defaults or replace the session catalog with defaults."""
        arguments = {"mode": mode}
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        return self.call("reset_pixel_ratios", **arguments)

    def apply_pixel_ratio(self, id, *, expected_generation=None):
        """Apply one session preset to the active document as an undoable edit."""
        arguments = {"id": id}
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        return self.call("apply_pixel_ratio", **arguments)

    def set_selection_edges_visible(self, visible):
        """Set this independent session's selection-edge display preference."""
        return self.call("set_selection_edges_visible", visible=visible)

    def find_layers(self, query):
        """Filter this agent session's layer list by a Unicode name query."""
        return self.call("find_layers", query=query)

    def clear_layer_filter(self):
        """Restore this agent session's complete layer list."""
        return self.call("clear_layer_filter")

    def purge_clipboard(self):
        """Release this session's owned clipboard image, if any."""
        return self.call("purge_clipboard")

    def purge_video_cache(self):
        """Release this headless session's video preview cache, if any."""
        return self.call("purge_video_cache")

    def purge_all(self):
        """Release this session's document histories without accessing window caches."""
        return self.call("purge_all")

    def purge_histories(self):
        """Release histories for all open session documents without changing them."""
        return self.call("purge_histories")

    def purge_undo(self):
        """Release this session's shared Undo/Redo history for every open document."""
        return self.call("purge_undo")

    def undo(self):
        """Undo the most recent session edit."""
        return self.call("undo")

    def redo(self):
        """Redo the next session edit."""
        return self.call("redo")

    def state(self):
        """Inspect the selected layer, mask, clipping and history availability."""
        return self.call("state")

    def save(self, path):
        """Explicitly save the session, rejecting changes to its original file."""
        return self.call("save", path=os.fspath(path))

    def save_copy(self, path, format="native"):
        """Write an explicit-format copy and return any projection warnings."""
        return self.call("save_copy", path=os.fspath(path), format=format)

    def close(self):
        """Close the worker and release its temporary document."""
        process, self._process = self._process, None
        if process is None:
            return
        if process.stdin:
            process.stdin.close()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.terminate()
            process.wait(timeout=5)
        if process.stdout:
            process.stdout.close()

    def __enter__(self):
        """Keep the worker alive for the enclosing context."""
        return self

    def __exit__(self, *_):
        """Release the isolated worker after the context exits."""
        self.close()


def _schema(properties=None, required=()):
    """Describe an MCP tool's exact input object."""
    return {"type": "object", "properties": properties or {}, "required": list(required),
            "additionalProperties": False}


_NUMBER = {"type": "number"}
_STRING = {"type": "string", "minLength": 1}
_COORDS = {name: _NUMBER for name in ("x1", "y1", "x2", "y2")}
_TOOLS = {
    "open": ("Open or activate a document without discarding other open documents.", _schema({"path": _STRING}, ("path",))),
    "open_as": ("Open a document with an explicit format, independent of its filename.",
                _schema({"path": _STRING, "format": _STRING}, ("path", "format"))),
    "document_state": ("List open documents, recent paths and pending close effects.", _schema()),
    "create_document": ("Create a new unsaved document in the isolated workspace.",
                        _schema({"width": {"type": "integer", "minimum": 1},
                                 "height": {"type": "integer", "minimum": 1}}, ("width", "height"))),
    "print_one_copy": ("Submit one copy to a named printer; acceptance is not physical completion.",
                       _schema({"printer": _STRING, "resource_directory": _STRING,
                                "allow_print": {"type": "boolean", "enum": [True]},
                                "allow_system_defaults": {"type": "boolean", "enum": [True]},
                                "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                                "expected_revision": {"type": "integer", "minimum": 0,
                                                      "maximum": 18446744073709551615}},
                               ("printer", "resource_directory", "allow_print", "allow_system_defaults", "frame"))),
    "duplicate_document": ("Duplicate a document without changing its source or history.",
                           _schema({"name": _STRING, "document_id": _STRING, "merge_visible": {"type": "boolean"},
                                    "expected_revision": {"type": "integer", "minimum": 0,
                                                          "maximum": 18446744073709551615}}, ("name",))),
    "activate_document": ("Activate a document by its session identity.", _schema({"document_id": _STRING}, ("document_id",))),
    "close_document": ("Close one document or request its save decision.", _schema({"document_id": _STRING}, ("document_id",))),
    "close_all_documents": ("Close all documents in sequence, preserving pending decisions.", _schema()),
    "close_other_documents": ("Close every document except the active one.", _schema()),
    "decide_document_close": ("Submit a decision for the exact pending close token.",
                              _schema({"token": {"type": "integer", "minimum": 1, "maximum": 18446744073709551615},
                                       "decision": {"type": "string", "enum": ["save", "discard", "cancel"]}},
                                      ("token", "decision"))),
    "restore_recent_documents": ("Restore an ordered list of recent paths without opening them.",
                                 _schema({"paths": {"type": "array", "minItems": 0, "maxItems": 20,
                                                    "uniqueItems": True, "items": {"type": "string", "minLength": 1}}}, ("paths",))),
    "revert": ("Restore the saved document as an undoable edit.", _schema()),
    "select_layer": ("Select layer content.", _schema({"layer_id": _STRING}, ("layer_id",))),
    "select_all_layers": ("Select every visual layer in the session.", _schema()),
    "translate_layers": ("Move the selected visual layers together.",
                         _schema({"dx": _NUMBER, "dy": _NUMBER}, ("dx", "dy"))),
    "transform_layers": ("Rotate or reflect selected supported layers as one edit.", _schema({
        "operation": {"type": "string", "enum": ["rotate_180", "rotate_clockwise", "rotate_counterclockwise",
                                                   "flip_horizontal", "flip_vertical"]},
        "frame": {"type": "integer", "minimum": 0}}, ("operation",))),
    "deselect_layers": ("Clear the session's active layer, preserving pixel selection.", _schema()),
    "rename_layer": ("Rename an identified layer.", _schema({"layer_id": _STRING, "name": _STRING}, ("layer_id", "name"))),
    "flatten_image": ("Flatten the image over white as an undoable edit.", _schema()),
    "merge_down": ("Merge the selected bitmap with the visible bitmap below it.", _schema()),
    "merge_layers": ("Merge the selected bitmap layers as one edit.", _schema()),
    "merge_visible": ("Merge visible bitmap layers and retain hidden layers.", _schema()),
    "auto_adjust": ("Apply an automatic tone, contrast or color correction to a raster frame.",
                    _schema({"operation": {"type": "string", "enum": ["tone", "contrast", "color"]},
                             "frame": {"type": "integer", "minimum": 0}}, ("operation",))),
    "adjust_image": ("Invert or desaturate one selected raster frame as one undoable edit.",
                    _schema({"operation": {"type": "string", "enum": ["invert", "desaturate"]},
                             "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                             "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                             "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                            ("operation",))),
    "equalize_image": ("Equalize a raster frame using its current selection as the sample.",
                    _schema({"target": {"type": "string", "enum": ["selected_area", "entire_layer"]},
                             "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                             "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                             "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                            ("target",))),
    "sharpen": ("Apply an immediate sharpening filter to a raster frame.",
                _schema({"operation": {"type": "string", "enum": ["sharpen", "more", "edges"]},
                         "frame": {"type": "integer", "minimum": 0}}, ("operation",))),
    "raster_filter": ("Apply a parameter-free raster filter to a frame.",
                      _schema({"operation": {"type": "string", "enum": ["average", "blur", "blur_more", "despeckle", "facet",
                                                                          "fragment", "find_edges", "solarize", "ntsc_colors"]},
                               "frame": {"type": "integer", "minimum": 0}}, ("operation",))),
    "remove_matte": ("Remove black or white matte from one selected raster frame as an undoable edit.",
                     _schema({"matte": {"type": "string", "enum": ["black", "white"]},
                              "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                              "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("matte",))),
    "defringe_layer": ("Replace a selected raster frame's edge colors as one undoable edit.",
                       _schema({"width": {"type": "integer", "minimum": 1, "maximum": 255},
                                "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                                "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                                "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("width",))),
    "render_clouds": ("Render clouds or Difference Clouds using explicit ARGB colors and a seed.",
                      _schema({"operation": {"type": "string", "enum": ["clouds", "difference_clouds"]},
                               "foreground": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                               "background": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                               "seed": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                               "frame": {"type": "integer", "minimum": 0}},
                              ("operation", "foreground", "background", "seed"))),
    "layer_css": ("Return selected-layer CSS and representation losses.",
                  _schema({"frame": {"type": "integer", "minimum": 0}})),
    "layer_svg": ("Return selected-layer SVG and rasterization warnings.",
                  _schema({"frame": {"type": "integer", "minimum": 0}})),
    "quick_export_jpg": ("Export selected layers or an explicit group as non-overwriting JPG files.",
                        _schema({"directory": _STRING, "frame": {"type": "integer", "minimum": 0},
                                 "quality": {"type": "integer", "minimum": -1, "maximum": 100},
                                 "matte_argb": {"type": "integer", "minimum": 4278190080, "maximum": 4294967295},
                                 "group_id": _STRING}, ("directory",))),
    "select_layer_mask": ("Select a raster mask for painting.", _schema({"layer_id": _STRING}, ("layer_id",))),
    "create_vector_mask": ("Create a reveal-all or hide-all vector mask using a unique asset ID.", _schema({
        "mode": {"type": "string", "enum": ["reveal_all", "hide_all"]}, "asset_id": _STRING}, ("mode", "asset_id"))),
    "set_vector_mask_enabled": ("Enable or disable the selected layer's vector mask.",
                                _schema({"enabled": {"type": "boolean"}}, ("enabled",))),
    "remove_vector_mask": ("Remove the selected layer's vector mask.", _schema()),
    "crop_to_selection": ("Crop the canvas to the current pixel selection.", _schema()),
    "reveal_all": ("Expand the canvas to reveal supported off-canvas content.", _schema()),
    "rotate_canvas": ("Rotate the canvas by signed clockwise degrees.",
                      _schema({"degrees": {"type": "number"}}, ("degrees",))),
    "orient_canvas": ("Rotate or mirror the canvas and its selection.", _schema({
        "operation": {"type": "string", "enum": ["rotate_180", "rotate_clockwise", "rotate_counterclockwise",
                                                   "flip_horizontal", "flip_vertical"]}}, ("operation",))),
    "arrange_layer": ("Move the selected layer within its group.",
                      _schema({"direction": {"type": "string", "enum": ["front", "forward", "backward", "back"]}}, ("direction",))),
    "layout_layers": ("Align or distribute the selected layers as one document edit.",
                      _schema({"operation": {"type": "string", "enum": [
                          "align_top", "align_vertical_centers", "align_bottom",
                          "align_left", "align_horizontal_centers", "align_right",
                          "distribute_top", "distribute_vertical_centers", "distribute_bottom",
                          "distribute_left", "distribute_horizontal_centers", "distribute_right",
                          "distribute_horizontal_gaps", "distribute_vertical_gaps"]},
                               "frame": {"type": "integer", "minimum": 0}}, ("operation",))),
    "create_layer_mask": ("Create or select a raster mask.", _schema({
        "frame": {"type": "integer", "minimum": 0},
        "mode": {"type": "string", "enum": ["automatic", "reveal_all", "hide_all", "reveal_selection", "hide_selection"]}})),
    "set_layer_mask_enabled": ("Enable or disable the selected raster mask.",
                               _schema({"enabled": {"type": "boolean"}}, ("enabled",))),
    "remove_layer_mask": ("Remove the selected layer's raster mask.", _schema()),
    "apply_layer_mask": ("Apply the selected layer's raster mask to its pixels.", _schema()),
    "rasterize_vector_mask": ("Convert selected vector masks to pixel masks as one undoable edit.",
        _schema({"expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}})),
    "rasterize_video": ("Freeze selected video layers at a timeline frame as one undoable edit.",
        _schema({"frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("frame",))),
    "rasterize_shape": ("Rasterize selected supported vector shapes as one undoable edit.",
        _schema({"expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}})),
    "create_mask_from_transparency": ("Move the selected bitmap's alpha into an editable mask.", _schema()),
    "set_clipping_mask": ("Set clipping against the lower base.", _schema({"enabled": {"type": "boolean"}}, ("enabled",))),
    "copy_layer_style": ("Copy the active visual layer style into this session.", _schema()),
    "paste_layer_style": ("Apply the session's style to selected layers as one edit.", _schema({
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}})),
    "clear_layer_style": ("Remove selected layers' effects as one edit.", _schema({
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}})),
    "import_video": ("Import one explicitly supplied local video at a document frame and position.", _schema({
        "path": {"type": "string", "minLength": 1},
        "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
        "x": {"type": "number"}, "y": {"type": "number"},
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("path", "frame", "x", "y"))),
    "import_image_sequence": ("Import explicitly selected images as an ordered video layer.", _schema({
        "paths": {"type": "array", "minItems": 1, "maxItems": 256, "uniqueItems": True,
                  "items": {"type": "string", "minLength": 1}},
        "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
        "x": {"type": "number"}, "y": {"type": "number"},
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("paths", "frame", "x", "y"))),
    "edit_video_frame": ("Insert, duplicate or delete one selected video frame.", _schema({
        "operation": {"type": "string", "enum": ["insert", "duplicate", "delete"]},
        "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("operation", "frame"))),
    "new_blank_video_layer": ("Create a transparent dynamic layer at an explicit timeline frame.", _schema({
        "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("frame",))),
    "combine_shapes": ("Combine selected vector layers as one editable Boolean shape.", _schema({
        "operation": {"type": "string", "enum": ["union", "subtract", "intersect", "xor"]},
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("operation",))),
    "select_rectangle": ("Replace the pixel selection with a rectangle.", _schema(_COORDS, _COORDS)),
    "feather_selection": ("Soften the current selection by a pixel radius.",
                          _schema({"radius": {"type": "number", "minimum": 0, "maximum": 256}}, ("radius",))),
    "resize_selection": ("Expand or contract the current pixel selection.", _schema({
        "operation": {"type": "string", "enum": ["expand", "contract"]},
        "radius": {"type": "integer", "minimum": 1, "maximum": 100}}, ("operation", "radius"))),
    "border_selection": ("Select a centered border around the current selection.",
                         _schema({"width": {"type": "integer", "minimum": 1, "maximum": 200}}, ("width",))),
    "smooth_selection": ("Smooth the current selection using a median neighborhood.",
                         _schema({"radius": {"type": "integer", "minimum": 1, "maximum": 100}}, ("radius",))),
    "grow_selection": ("Add adjacent colors matching the existing selection.", _schema({
        "frame": {"type": "integer", "minimum": 0}, "tolerance": {"type": "number", "minimum": 0, "maximum": 1},
        "current_layer": {"type": "boolean"}, "antialias": {"type": "boolean"}})),
    "similar_selection": ("Add matching colors throughout the image.", _schema({
        "frame": {"type": "integer", "minimum": 0}, "tolerance": {"type": "number", "minimum": 0, "maximum": 1},
        "current_layer": {"type": "boolean"}, "antialias": {"type": "boolean"}})),
    "clear_pixels": ("Clear selected pixels in the isolated document.", _schema({"frame": {"type": "integer", "minimum": 0}})),
    "cut_pixels": ("Cut selected pixels and return a PNG with its document origin.", _schema({"frame": {"type": "integer", "minimum": 0}})),
    "paste_special_png": ("Paste explicit PNG bytes at document coordinates, optionally through the current selection.",
        _schema({"png": {"type": "array", "minItems": 1, "maxItems": 131072,
                         "items": {"type": "integer", "minimum": 0, "maximum": 255}},
                 "mode": {"type": "string", "enum": ["in_place", "into_selection", "outside_selection"]},
                 "x": _NUMBER, "y": _NUMBER,
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                 "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("png", "mode", "x", "y"))),
    "paint_layer_mask": ("Paint one mask stroke.", _schema({**_COORDS, "size": {"type": "number", "exclusiveMinimum": 0},
                                                               "argb": {"type": "integer", "minimum": 0, "maximum": 0xFFFFFFFF}},
                                                              (*_COORDS, "size", "argb"))),
    "set_layer_isolation": ("Filter the session's layer list without changing the document.",
                            _schema({"enabled": {"type": "boolean"}}, ("enabled",))),
    "select_layers": ("Select explicit visual layers in the isolated session.",
                      _schema({"layer_ids": {"type": "array", "minItems": 1, "maxItems": 10000,
                                              "uniqueItems": True, "items": {"type": "string", "minLength": 1}},
                               "active": _STRING}, ("layer_ids", "active"))),
    "group_layers": ("Group the selected visual layers using an explicit identity.",
                     _schema({"group_id": _STRING, "name": _STRING}, ("group_id", "name"))),
    "ungroup_layers": ("Ungroup an identified group.", _schema({"group_id": _STRING}, ("group_id",))),
    "set_group_visible": ("Set an identified group's inherited visibility.",
                          _schema({"group_id": _STRING, "visible": {"type": "boolean"}}, ("group_id", "visible"))),
    "link_layers": ("Link or unlink selected layers in one undoable edit.",
                    _schema({"linked": {"type": "boolean"}}, ("linked",))),
    "select_linked_layers": ("Select layers linked to the current selection.", _schema()),
    "set_view_flipped": ("Set the independent session's horizontal view reflection.",
                         _schema({"flipped": {"type": "boolean"}}, ("flipped",))),
    "set_snap_settings": ("Set this independent session's snapping preferences.",
                          _schema({"enabled": {"type": "boolean"}, "grid": {"type": "boolean"},
                                   "document_bounds": {"type": "boolean"}, "layers": {"type": "boolean"}},
                                  ("enabled", "grid", "document_bounds"))),
    "snap_to_all": ("Enable every available snapping target; hidden grids are excluded.",
                    _schema({"grid_visible": {"type": "boolean"}}, ("grid_visible",))),
    "snap_position": ("Calculate a snapped document point with explicit view geometry.",
                      _schema({"x": {"type": "number"}, "y": {"type": "number"},
                               "scale_x": {"type": "number", "exclusiveMinimum": 0},
                               "scale_y": {"type": "number", "exclusiveMinimum": 0},
                               "grid_visible": {"type": "boolean"}, "tolerance": {"type": "number", "minimum": 0},
                               "grid_interval_x": {"type": "number", "exclusiveMinimum": 0},
                               "grid_interval_y": {"type": "number", "exclusiveMinimum": 0},
                               "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                               "excluded_layer_ids": {"type": "array", "maxItems": 4096, "uniqueItems": True,
                                                      "items": {"type": "string", "minLength": 1}}},
                              ("x", "y", "scale_x", "scale_y", "grid_visible", "tolerance"))),
    "set_pixel_aspect_correction": ("Set this session's view-only pixel aspect correction.",
                                    _schema({"enabled": {"type": "boolean"}}, ("enabled",))),
    "set_pixel_aspect_ratio": ("Set exact positive document pixel aspect metadata.",
                               _schema({"numerator": {"type": "integer", "minimum": 1, "maximum": 4294967295},
                                        "denominator": {"type": "integer", "minimum": 1, "maximum": 4294967295}},
                                       ("numerator", "denominator"))),
    "brush_preset_catalog": ("Inspect this independent session's sampled brush presets.", _schema()),
    "define_brush_preset": ("Capture selected visible pixels as a sampled brush in this independent session.",
        _schema({"id": _STRING, "name": _STRING, "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                 "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("id", "name", "frame"))),
    "select_brush_preset": ("Select a sampled tip for subsequent mask strokes in this independent session.",
        _schema({"id": _STRING, "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("id",))),
    "pattern_preset_catalog": ("Inspect this independent session's saved patterns.", _schema()),
    "shape_preset_catalog": ("Inspect this independent session's saved vector shapes.", _schema()),
    "define_shape_preset": ("Capture the selected vector path as a reusable shape without changing the document.",
        _schema({"id": _STRING, "name": _STRING, "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                 "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("id", "name", "frame"))),
    "apply_shape_preset": ("Insert a saved shape as one undoable vector layer in this independent session.",
        _schema({"id": _STRING, "x": _NUMBER, "y": _NUMBER,
                 "color": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                 "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("id", "x", "y", "color", "frame"))),
    "select_subject": ("Select a subject using explicitly provided local model resources.",
        _schema({"model_directory": _STRING, "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("model_directory", "frame"))),
    "select_sky": ("Select sky using explicitly provided local model resources.",
        _schema({"model_directory": _STRING, "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("model_directory", "frame"))),
    "mask_all_objects": ("Create separate object-mask groups on the selected layer using a local model.",
        _schema({"model_directory": _STRING, "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                 "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("model_directory", "frame"))),
    "define_pattern_preset": ("Capture a selected rectangle or finite canvas as a reusable pattern tile.",
        _schema({"id": _STRING, "name": _STRING, "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                 "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("id", "name", "frame"))),
    "apply_pattern_preset": ("Apply a saved pattern as one undoable layer in this independent session.",
        _schema({"id": _STRING, "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                 "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("id", "frame"))),
    "pixel_ratio_catalog": ("Inspect this independent session's pixel ratio presets.", _schema()),
    "define_pixel_ratio": ("Define an exact decimal pixel ratio in this session.",
                           _schema({"id": _STRING, "name": _STRING, "factor": _STRING,
                                    "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                                   ("id", "name", "factor"))),
    "delete_pixel_ratio": ("Remove a session preset without changing open documents.",
                           _schema({"id": _STRING, "expected_generation": {"type": "integer", "minimum": 0,
                                                                            "maximum": 18446744073709551615}}, ("id",))),
    "reset_pixel_ratios": ("Restore default ratios, keeping or replacing custom entries.",
                           _schema({"mode": {"type": "string", "enum": ["append", "replace"]},
                                    "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                                   ("mode",))),
    "apply_pixel_ratio": ("Apply a session preset as an undoable document edit.",
                          _schema({"id": _STRING, "expected_generation": {"type": "integer", "minimum": 0,
                                                                           "maximum": 18446744073709551615}}, ("id",))),
    "set_selection_edges_visible": ("Set the independent session's selection-edge display preference.",
                                    _schema({"visible": {"type": "boolean"}}, ("visible",))),
    "find_layers": ("Filter the session's layers by name without editing the document.",
                    _schema({"query": {"type": "string"}}, ("query",))),
    "clear_layer_filter": ("Restore the session's complete layer list.", _schema()),
    "purge_clipboard": ("Release this independent session's owned clipboard image, if any.", _schema()),
    "purge_video_cache": ("Release this independent session's video preview cache without editing documents; a headless session owns no preview tiles.", _schema()),
    "purge_all": ("Irreversibly release all open session document histories; this headless owner has no window clipboard or video cache.", _schema()),
    "purge_histories": ("Irreversibly release undo and redo history for all open session documents without changing them.", _schema()),
    "purge_undo": ("Irreversibly release the shared undo and redo history for all open session documents without changing them.", _schema()),
    "undo": ("Undo one session edit.", _schema()),
    "redo": ("Redo one session edit.", _schema()),
    "save": ("Save a document or complete a pending close-save with conflict protection.",
             _schema({"path": _STRING, "document_id": _STRING,
                      "token": {"type": "integer", "minimum": 1, "maximum": 18446744073709551615},
                      "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                      "allow_replace": {"type": "boolean"}, "replacement_digest": _STRING})),
    "save_copy": ("Write a copy without changing the session source or history; return projection warnings.",
                  _schema({"path": _STRING, "format": {"type": "string", "enum": ["native", "iisc", "png", "jpeg", "jpg", "bmp", "tga", "webp", "tiff", "tif", "psd"]}}, ("path",))),
    "state": ("Inspect the current mask and clipping state.", _schema()),
}


def _valid_array_item(value, rule):
    """Validate supported scalar array members without coercing booleans."""
    if rule.get("type") == "string":
        return isinstance(value, str) and len(value) >= rule.get("minLength", 0)
    if rule.get("type") == "integer":
        return (isinstance(value, int) and not isinstance(value, bool) and
                rule.get("minimum", value) <= value <= rule.get("maximum", value))
    return False


def _validate_tool(name, arguments):
    """Validate the small published schema before forwarding a tool call."""
    if name not in _TOOLS or not isinstance(arguments, dict):
        raise ValueError("Unknown tool or invalid arguments")
    schema = _TOOLS[name][1]
    properties = schema["properties"]
    if set(arguments) - set(properties) or set(schema["required"]) - set(arguments):
        raise ValueError("Tool arguments do not match the declared schema")
    if name == "save" and arguments.get("allow_replace") and not arguments.get("replacement_digest"):
        raise ValueError("Replacing a file requires its previously observed digest")
    for key, value in arguments.items():
        rule = properties[key]
        kind = rule["type"]
        valid = ((kind == "string" and isinstance(value, str) and len(value) >= rule.get("minLength", 0)) or
                 (kind == "boolean" and isinstance(value, bool)) or
                 (kind == "integer" and isinstance(value, int) and not isinstance(value, bool)) or
                 (kind == "number" and isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)) or
                 (kind == "array" and isinstance(value, list) and
                  rule.get("minItems", 0) <= len(value) <= rule.get("maxItems", len(value)) and
                  all(_valid_array_item(item, rule.get("items", {})) for item in value) and
                  (not rule.get("uniqueItems") or len(set(value)) == len(value))))
        if not valid:
            raise ValueError("Invalid argument: " + key)
        if "enum" in rule and value not in rule["enum"]:
            raise ValueError("Argument is not one of the allowed values: " + key)
        if "minimum" in rule and value < rule["minimum"]:
            raise ValueError("Argument is below its minimum: " + key)
        if "maximum" in rule and value > rule["maximum"]:
            raise ValueError("Argument exceeds its maximum: " + key)
        if "exclusiveMinimum" in rule and value <= rule["exclusiveMinimum"]:
            raise ValueError("Argument must exceed its minimum: " + key)


def serve_mcp(session, input_stream, output_stream):
    """Serve the MCP handshake and mask tools over newline-delimited JSON-RPC."""
    initialized = False
    for line in input_stream:
        try:
            if len(line.encode("utf-8")) > 1024 * 1024:
                raise ValueError("Request exceeds the input limit")
            request = json.loads(line)
            if not isinstance(request, dict) or request.get("jsonrpc") != "2.0":
                raise ValueError("Invalid JSON-RPC request")
            method, request_id = request.get("method"), request.get("id")
            if "id" not in request:
                continue
            if not isinstance(request_id, (str, int, type(None))) or isinstance(request_id, bool):
                raise ValueError("Invalid request id")
            params = request.get("params", {})
            if not isinstance(params, dict):
                raise ValueError("Invalid request parameters")
            if method == "initialize":
                if initialized:
                    raise ValueError("Session is already initialized")
                offered = params.get("protocolVersion")
                version = offered if offered in ("2025-11-25", "2025-06-18", "2025-03-26") else "2025-11-25"
                result = {"protocolVersion": version, "capabilities": {"tools": {}},
                          "serverInfo": {"name": "Congregation mask session", "version": "1.0"}}
                initialized = True
            elif not initialized:
                response = {"jsonrpc": "2.0", "id": request_id,
                            "error": {"code": -32002, "message": "Server is not initialized"}}
                output_stream.write(json.dumps(response, ensure_ascii=False) + "\n")
                output_stream.flush()
                continue
            elif method == "ping":
                result = {}
            elif method == "tools/list":
                result = {"tools": [{"name": name, "description": description, "inputSchema": schema}
                                    for name, (description, schema) in _TOOLS.items()]}
            elif method == "tools/call":
                name, arguments = params.get("name"), params.get("arguments", {})
                try:
                    _validate_tool(name, arguments)
                    value = session.call(name, **arguments)
                    content = []
                    if name == "cut_pixels":
                        png = bytes(value.pop("clipboard_png"))
                        if png:
                            content.append({"type": "image", "mimeType": "image/png",
                                            "data": base64.b64encode(png).decode("ascii")})
                    content.append({"type": "text", "text": json.dumps(value, ensure_ascii=False)})
                    result = {"content": content, "isError": False}
                except (RuntimeError, ValueError, TypeError, OverflowError) as error:
                    result = {"content": [{"type": "text", "text": str(error)}], "isError": True}
            else:
                response = {"jsonrpc": "2.0", "id": request_id,
                            "error": {"code": -32601, "message": "Method not found"}}
                output_stream.write(json.dumps(response, ensure_ascii=False) + "\n")
                output_stream.flush()
                continue
            response = {"jsonrpc": "2.0", "id": request_id, "result": result}
        except (ValueError, TypeError, OverflowError) as error:
            response = {"jsonrpc": "2.0", "id": None, "error": {"code": -32600, "message": str(error)}}
        output_stream.write(json.dumps(response, ensure_ascii=False) + "\n")
        output_stream.flush()


def main():
    """Start the MCP adapter using the bundled or explicitly selected executable."""
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mcp", action="store_true", required=True)
    parser.add_argument("--executable", type=Path)
    parser.add_argument("--temporary-root", type=Path)
    args = parser.parse_args()
    with MaskSession(args.executable, temporary_root=args.temporary_root) as session:
        serve_mcp(session, sys.stdin, sys.stdout)


if __name__ == "__main__":
    main()
