"""Python and MCP access to an isolated Congregation mask-editing session.

The native worker owns the document and undo history. It never controls an
already open GUI document, and it writes an output only after an explicit save
or export request.
"""

from __future__ import annotations

import argparse
import base64
import copy
import json
import math
import os
from pathlib import Path
import subprocess
import sys


def _default_executable() -> Path:
    """Locate the bundled app or the separately installed headless agent."""
    configured = os.environ.get("CONGREGATION_AGENT_EXECUTABLE")
    if configured:
        return Path(configured)
    directory = Path(__file__).resolve().parent
    candidates = [directory.parent / "MacOS" / "Congregation",
                  directory.parent / ("Congregation.exe" if os.name == "nt" else "Congregation")]
    if len(directory.parents) >= 3:
        candidates.append(directory.parents[2] / "bin" /
                          ("CongregationAgent.exe" if os.name == "nt" else "CongregationAgent"))
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    raise FileNotFoundError("Set CONGREGATION_AGENT_EXECUTABLE to the Congregation executable")


class MaskAgentError(RuntimeError):
    """A native failure, including structured partial-publication details."""

    def __init__(self, response):
        self.response = response
        super().__init__(response.get("error", "The mask operation failed"))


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
            raise MaskAgentError(response)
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

    def generate(self, *, operation, model, prompt, width, height, steps, guidance, seed, frame,
                 negative_prompt="", strength=0.65, frames=None, fps=None,
                 expected_revision=None, expected_generation=None):
        """Generate into this isolated document using a model inside selected Society Models.

        The caller owns the document session and explicitly chooses when to save it.
        Image, inpaint and video results are inserted as one undoable layer.
        """
        arguments = dict(operation=operation, model=os.fspath(model), prompt=prompt,
                         negative_prompt=negative_prompt, width=width, height=height,
                         steps=steps, guidance=guidance, seed=seed, frame=frame, strength=strength)
        for name, value in (("frames", frames), ("fps", fps), ("expected_revision", expected_revision),
                            ("expected_generation", expected_generation)):
            if value is not None: arguments[name] = value
        _validate_tool("generate", arguments)
        if operation == "video" and (frames is None or fps is None):
            raise ValueError("Video generation requires frames and fps")
        return self.call("generate", **arguments)

    def migrate_presets(self, source_directory, *, expected_brush_generation=None,
                        expected_pattern_generation=None, expected_shape_generation=None):
        """Merge earlier catalogs into this isolated session and report skipped conflicts.

        Source access is limited to the supplied absolute directory. A failed
        publication can leave earlier catalog kinds imported; inspect complete
        and the per-catalog results before treating the migration as finished.
        """
        arguments = {"source_directory": os.fspath(source_directory)}
        optional = dict(expected_brush_generation=expected_brush_generation,
                        expected_pattern_generation=expected_pattern_generation,
                        expected_shape_generation=expected_shape_generation)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("migrate_presets", arguments)
        return self.call("migrate_presets", **arguments)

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

    def physical_zoom(self, *, document_pixels_per_inch, display_pixel_height, display_height_mm, backing_scale):
        """Compute a physical-size scale from supplied measurements without accessing a window."""
        arguments = dict(document_pixels_per_inch=document_pixels_per_inch,
                         display_pixel_height=display_pixel_height,
                         display_height_mm=display_height_mm, backing_scale=backing_scale)
        _validate_tool("physical_zoom", arguments)
        return self.call("physical_zoom", **arguments)

    def scene_3d(self, operation, *, resource_directory=None, path=None, object_ids=None,
                 expected_revision=None, asset_id=None, frame=None, preset_id=None,
                 texture_channel=None, x1=None, y1=None, x2=None, y2=None,
                 size=None, argb=None, opacity=None, erase=None):
        """Inspect or edit an isolated document's selected 3D scene.

        Mesh catalog inspection, creation, rendering, grouping, grounding, packing, splitting and unifying use the
        explicit resource directory's work policy. Import reads only the
        supplied absolute path. Object IDs come from a fresh inspect result
        and are scoped to its document revision.
        """
        arguments={"operation": operation}
        optional={"resource_directory": os.fspath(resource_directory) if resource_directory is not None else None,
                  "path": os.fspath(path) if path is not None else None, "object_ids": object_ids,
                  "expected_revision": expected_revision, "asset_id": asset_id, "frame": frame, "preset_id": preset_id}
        optional.update(texture_channel=texture_channel,x1=x1,y1=y1,x2=x2,y2=y2,size=size,argb=argb,opacity=opacity,erase=erase)
        arguments.update({key:value for key,value in optional.items() if value is not None})
        _validate_tool("scene_3d", arguments)
        return self.call("scene_3d", **arguments)

    def sequence_cache(self, operation, *, sequence_id=None, resource_directory=None, start_frame=None,
                       end_frame=None, frame=None, maximum_pixels=None, maximum_samples=None, expected_revision=None,
                       caption_bitmaps=None):
        """Render, inspect, read, or clear this isolated session's sequence cache.

        ``render_effects`` renders only uncached frames requiring the software
        effects or compositing path; ``render`` covers the complete interval.
        Child caption bitmaps identify their originating ``sequence_id``.

        Frame rendering requires an absolute resource directory and a half-open
        frame range. ``render_audio`` uses the sequence's work area and renders
        its supported nested audio as well. Clearing accepts both range bounds
        or neither. The session owns its cache and never accesses a running
        application's render files.
        """
        arguments = {"operation": operation}
        optional = dict(sequence_id=sequence_id,
                        resource_directory=str(resource_directory) if resource_directory is not None else None,
                        start_frame=start_frame, end_frame=end_frame, frame=frame, maximum_pixels=maximum_pixels,
                        maximum_samples=maximum_samples, expected_revision=expected_revision,
                        caption_bitmaps=caption_bitmaps)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_cache", arguments)
        return self.call("sequence_cache", **arguments)

    def sequence_render_frame(self, frame, *, maximum_items, maximum_matches, maximum_media_bytes, maximum_input_bytes,
                              maximum_frame_pixels, maximum_total_pixels, maximum_output_pixels, maximum_video_frames,
                              maximum_video_decoded_bytes, maximum_video_packets, track_order, crop_units, skew_units,
                              sequence_id=None, expected_revision=None, caption_track_id=None, caption_clip_id=None,
                              caption_x=None, caption_y=None, caption_width=None, caption_height=None,
                              caption_pixels_argb=None, caption_bitmaps=None, optical_flow=None):
        """Render a bounded frame with explicit ARGB bitmaps for active captions.

        A child caption bitmap includes its ``sequence_id``; omitting that key
        retains the original root-sequence bitmap convention. Optical-flow
        sampling requires an explicit bounded ``optical_flow`` policy.
        """
        arguments = dict(frame=frame, maximum_items=maximum_items, maximum_matches=maximum_matches,
                         maximum_media_bytes=maximum_media_bytes, maximum_input_bytes=maximum_input_bytes,
                         maximum_frame_pixels=maximum_frame_pixels, maximum_total_pixels=maximum_total_pixels,
                         maximum_output_pixels=maximum_output_pixels, maximum_video_frames=maximum_video_frames,
                         maximum_video_decoded_bytes=maximum_video_decoded_bytes, maximum_video_packets=maximum_video_packets,
                         track_order=track_order, crop_units=crop_units, skew_units=skew_units)
        optional = dict(sequence_id=sequence_id, expected_revision=expected_revision,
                        caption_track_id=caption_track_id, caption_clip_id=caption_clip_id,
                        caption_x=caption_x, caption_y=caption_y, caption_width=caption_width,
                        caption_height=caption_height, caption_pixels_argb=caption_pixels_argb,
                        caption_bitmaps=caption_bitmaps, optical_flow=optical_flow)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_render_frame", arguments)
        return self.call("sequence_render_frame", **arguments)

    def sequence_reverse_match(self, media_source_id, stream_id, source_frame, *, maximum_frames,
                               maximum_matches, maximum_items, sequence_id=None, expected_revision=None):
        """Find bounded sequence-frame occurrences of an explicit source frame."""
        arguments = dict(media_source_id=media_source_id, stream_id=stream_id, source_frame=source_frame,
                         maximum_frames=maximum_frames, maximum_matches=maximum_matches, maximum_items=maximum_items)
        optional = dict(sequence_id=sequence_id, expected_revision=expected_revision)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_reverse_match", arguments)
        return self.call("sequence_reverse_match", **arguments)

    def sequence_frame_sources(self, frame, *, maximum_items, maximum_matches, maximum_media_bytes,
                               sequence_id=None, expected_revision=None):
        """Resolve media, child frames and active captions without decoding or file access."""
        arguments = dict(frame=frame, maximum_items=maximum_items, maximum_matches=maximum_matches,
                         maximum_media_bytes=maximum_media_bytes)
        optional = dict(sequence_id=sequence_id, expected_revision=expected_revision)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_frame_sources", arguments)
        return self.call("sequence_frame_sources", **arguments)

    def sequence_caption_neighbor(self, frame, direction, *, maximum_items, sequence_id=None, expected_revision=None):
        """Find a displayable neighboring caption frame without changing the document."""
        arguments = dict(frame=frame, direction=direction, maximum_items=maximum_items)
        optional = dict(sequence_id=sequence_id, expected_revision=expected_revision)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_caption_neighbor", arguments)
        return self.call("sequence_caption_neighbor", **arguments)

    def sequence_add_caption(self, track_id, clip_id, frame, text, *, duration_milliseconds,
                             maximum_items, sequence_id=None, expected_revision=None):
        """Insert a generated caption into an empty interval as one undoable edit."""
        arguments = dict(track_id=track_id, clip_id=clip_id, frame=frame, text=text,
                         duration_milliseconds=duration_milliseconds, maximum_items=maximum_items)
        optional = dict(sequence_id=sequence_id, expected_revision=expected_revision)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_add_caption", arguments)
        return self.call("sequence_add_caption", **arguments)

    def sequence_split_caption(self, track_id, frame, id_prefix, *, maximum_items, sequence_id=None, expected_revision=None):
        """Split the caption at the playhead while preserving text on both sides."""
        arguments = dict(track_id=track_id, frame=frame, id_prefix=id_prefix, maximum_items=maximum_items)
        optional = dict(sequence_id=sequence_id, expected_revision=expected_revision)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_split_caption", arguments)
        return self.call("sequence_split_caption", **arguments)

    def sequence_caption_visibility(self, mode, *, maximum_items, track_ids=None, sequence_id=None, expected_revision=None):
        """Set session caption-row visibility; targeted mode names one active track."""
        arguments = dict(mode=mode, maximum_items=maximum_items)
        optional = dict(track_ids=track_ids, sequence_id=sequence_id, expected_revision=expected_revision)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_caption_visibility", arguments)
        return self.call("sequence_caption_visibility", **arguments)

    def sequence_merge_captions(self, clip_ids, *, maximum_items, maximum_text_bytes, sequence_id=None, expected_revision=None):
        """Merge compatible caption segments as one revision-checked undoable edit."""
        arguments = dict(clip_ids=clip_ids, maximum_items=maximum_items, maximum_text_bytes=maximum_text_bytes)
        optional = dict(sequence_id=sequence_id, expected_revision=expected_revision)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_merge_captions", arguments)
        return self.call("sequence_merge_captions", **arguments)

    def sequence_state(self, *, maximum_items, sequence_id=None, selected_clip_ids=None,
                       show_through_edits=False, expected_revision=None):
        """Inspect sequence tracks, exact clip timing, and optional through-edit markers."""
        arguments = dict(maximum_items=maximum_items, show_through_edits=show_through_edits)
        optional = dict(sequence_id=sequence_id, selected_clip_ids=selected_clip_ids, expected_revision=expected_revision)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_state", arguments)
        return self.call("sequence_state", **arguments)

    def sequence_gap_neighbor(self, frame, *, scope, direction, maximum_items, track_ids=None,
                              sequence_id=None, expected_revision=None):
        """Find the first frame of a neighboring independent-sequence gap."""
        arguments = dict(frame=frame, scope=scope, direction=direction, maximum_items=maximum_items)
        optional = dict(track_ids=track_ids, sequence_id=sequence_id, expected_revision=expected_revision)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_gap_neighbor", arguments)
        return self.call("sequence_gap_neighbor", **arguments)

    def sequence_snap_position(self, position, *, pixels_per_frame, tolerance, maximum_items,
                               sequence_id=None, expected_revision=None):
        """Resolve a playhead position against an independent sequence's boundaries."""
        arguments = dict(position=position, pixels_per_frame=pixels_per_frame, tolerance=tolerance,
                         maximum_items=maximum_items)
        optional = dict(sequence_id=sequence_id, expected_revision=expected_revision)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_snap_position", arguments)
        return self.call("sequence_snap_position", **arguments)

    def sequence_move_clips(self, clip_ids, delta_frames, *, pixels_per_frame, tolerance, playhead_frame,
                            maximum_items, linked=False, sequence_id=None, expected_revision=None,
                            source_track_id=None, destination_track_id=None, overwrite=False):
        """Move selected clips as one revision-checked history entry.

        Provide both track identities for a compatible track move. Other
        selected stream kinds keep their tracks while sharing the time delta.
        Set overwrite to replace occupied destination intervals.
        """
        arguments = dict(clip_ids=clip_ids, delta_frames=delta_frames, pixels_per_frame=pixels_per_frame,
                         tolerance=tolerance, playhead_frame=playhead_frame, maximum_items=maximum_items,
                         linked=linked, overwrite=overwrite)
        optional = dict(sequence_id=sequence_id, expected_revision=expected_revision,
                        source_track_id=source_track_id, destination_track_id=destination_track_id)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_move_clips", arguments)
        return self.call("sequence_move_clips", **arguments)

    def sequence_selection(self, requested, *, maximum_items, additive=False, linked=False, current=None,
                           sequence_id=None, expected_revision=None):
        """Resolve a bounded sequence clip selection without editing the document."""
        arguments = dict(requested=requested, maximum_items=maximum_items, additive=additive, linked=linked)
        optional = dict(current=current, sequence_id=sequence_id, expected_revision=expected_revision)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_selection", arguments)
        return self.call("sequence_selection", **arguments)

    def sequence_edit(self, operation, *, maximum_items, sequence_id=None, clip_ids=None, track_ids=None,
                      playhead_ticks=None, range_start=None, range_duration=None, id_prefix=None,
                      new_sequence_id=None, expected_revision=None):
        """Apply one bounded, revision-checked edit to an independent sequence project."""
        arguments = dict(operation=operation, maximum_items=maximum_items)
        optional = dict(sequence_id=sequence_id, clip_ids=clip_ids, track_ids=track_ids,
                        playhead_ticks=playhead_ticks, range_start=range_start, range_duration=range_duration,
                        id_prefix=id_prefix, new_sequence_id=new_sequence_id, expected_revision=expected_revision)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_edit", arguments)
        return self.call("sequence_edit", **arguments)

    def sequence_default_transitions(self, scope, *, id_prefix, playhead_ticks, video_frames,
                                     audio_milliseconds, maximum_items, sequence_id=None, clip_ids=None,
                                     track_ids=None, expected_revision=None):
        """Apply bounded default transitions atomically with explicit duration and selection policy."""
        arguments = dict(scope=scope, id_prefix=id_prefix, playhead_ticks=playhead_ticks, video_frames=video_frames,
                         audio_milliseconds=audio_milliseconds, maximum_items=maximum_items)
        optional = dict(sequence_id=sequence_id, clip_ids=clip_ids, track_ids=track_ids,
                        expected_revision=expected_revision)
        arguments.update({key: value for key, value in optional.items() if value is not None})
        _validate_tool("sequence_default_transitions", arguments)
        return self.call("sequence_default_transitions", **arguments)

    def proof_preview(self, *, resource_directory, frame, maximum_pixels, proof_colors, gamut_warning,
                      proof_type=None, monitor_profile_path=None, expected_revision=None):
        """Return bounded proofed pixels; Monitor RGB uses a caller-supplied ICC file."""
        arguments = dict(resource_directory=str(resource_directory), frame=frame, maximum_pixels=maximum_pixels,
                         proof_colors=proof_colors, gamut_warning=gamut_warning)
        if proof_type is not None:
            arguments["proof_type"] = proof_type
        if monitor_profile_path is not None:
            arguments["monitor_profile_path"] = str(monitor_profile_path)
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        _validate_tool("proof_preview", arguments)
        return self.call("proof_preview", **arguments)

    def convert_color_mode(self, mode, depth, *, resource_directory, allow_color_loss=False, expected_revision=None):
        """Convert owned native channels and previews as one undoable edit."""
        arguments = dict(mode=mode, depth=depth, resource_directory=str(resource_directory),
                         allow_color_loss=allow_color_loss)
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        _validate_tool("convert_color_mode", arguments)
        return self.call("convert_color_mode", **arguments)

    def split_scanned_photos(self, name, *, frame, background_tolerance, minimum_rectangularity,
                             minimum_component_pixels, maximum_pixels, maximum_photos,
                             maximum_boundary_points, maximum_geometry_comparisons,
                             maximum_output_pixels, maximum_render_bytes,
                             document_id=None, expected_revision=None):
        """Create detached unsaved photographs from one explicitly bounded source frame."""
        arguments = dict(name=name, frame=frame, background_tolerance=background_tolerance,
                         minimum_rectangularity=minimum_rectangularity, minimum_component_pixels=minimum_component_pixels,
                         maximum_pixels=maximum_pixels, maximum_photos=maximum_photos,
                         maximum_boundary_points=maximum_boundary_points,
                         maximum_geometry_comparisons=maximum_geometry_comparisons,
                         maximum_output_pixels=maximum_output_pixels, maximum_render_bytes=maximum_render_bytes)
        if document_id is not None:
            arguments["document_id"] = document_id
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        _validate_tool("split_scanned_photos", arguments)
        return self.call("split_scanned_photos", **arguments)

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

    def transform_layers(self, operation, frame=0, *, mask_background_argb=None):
        """Rotate or reflect supported selected layers together as one edit."""
        args={"operation":operation,"frame":frame}
        if mask_background_argb is not None: args["mask_background_argb"]=mask_background_argb
        return self.call("transform_layers", **args)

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
        """Apply automatic tone, contrast or color to a frame or selected mask."""
        return self.call("auto_adjust", operation=operation, frame=frame)

    def sharpen(self, operation, frame=0):
        """Apply a parameter-free sharpening filter to a frame or selected mask."""
        return self.call("sharpen", operation=operation, frame=frame)

    def raster_filter(self, operation, frame=0):
        """Apply a parameter-free filter to a frame or selected raster mask."""
        return self.call("raster_filter", operation=operation, frame=frame)

    def adjust_image(self, operation, *, frame=0, expected_revision=None, expected_generation=None):
        """Invert or desaturate the selected frame or mask as one undoable edit.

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
        """Equalize the active frame or mask using the current selection as the sample.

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

    def layout_layers(self, operation, frame=0, *, group_id=None):
        """Align selected layers, or one selected group as a rigid object, in one edit."""
        arguments = {"operation": operation, "frame": frame}
        if group_id is not None:
            arguments["group_id"] = group_id
        return self.call("layout_layers", **arguments)

    def select_layer_mask(self, layer_id):
        """Select a layer or group raster mask for subsequent editing."""
        return self.call("select_layer_mask", layer_id=layer_id)

    def create_vector_mask(self, mode, asset_id):
        """Create whole-plane vector coverage using a caller-owned unique ID."""
        return self.call("create_vector_mask", mode=mode, asset_id=asset_id)

    def create_vector_mask_from_work_path(self, asset_id, *, expected_revision=None):
        """Copy the current work path into an independently owned vector mask."""
        arguments={"asset_id":asset_id}
        if expected_revision is not None:
            arguments["expected_revision"]=expected_revision
        return self.call("create_vector_mask_from_work_path",**arguments)

    def set_vector_mask_enabled(self, enabled):
        """Enable or disable a vector mask without changing its paths."""
        return self.call("set_vector_mask_enabled", enabled=enabled)

    def remove_vector_mask(self):
        """Remove a vector mask and preserve assets referenced elsewhere."""
        return self.call("remove_vector_mask")

    def create_layer_mask(self, frame=0, mode="automatic"):
        """Create and select raster coverage on the selected layer or group."""
        return self.call("create_layer_mask", frame=frame, mode=mode)

    def set_layer_mask_enabled(self, enabled):
        """Toggle the selected layer or group's mask without changing its coverage."""
        return self.call("set_layer_mask_enabled", enabled=enabled)

    def remove_layer_mask(self):
        """Remove the selected layer or group's raster mask as an undoable edit."""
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

    def delete_empty_layers(self, *, expected_revision=None):
        """Remove eligible empty layers and groups in one undoable edit."""
        arguments = {}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        return self.call("delete_empty_layers", **arguments)

    def flatten_layer_appearance(self, kind, *, expected_revision=None):
        """Bake all eligible masks or effects and return the locked-layer count."""
        arguments={"kind":kind}
        if expected_revision is not None:
            arguments["expected_revision"]=expected_revision
        _validate_tool("flatten_layer_appearance",arguments)
        return self.call("flatten_layer_appearance",**arguments)

    def rasterize_shape(self, *, expected_revision=None):
        """Rasterize selected supported vector shapes as one undoable edit."""
        arguments = {}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        return self.call("rasterize_shape", **arguments)

    def rasterize_layer_content(self, mode, frame, *, expected_revision=None):
        """Rasterize supported layer content as one reversible document edit."""
        arguments = {"mode": mode, "frame": frame}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        _validate_tool("rasterize_layer_content", arguments)
        return self.call("rasterize_layer_content", **arguments)

    def text_layer(self, action, *, text, font_family, font_size, color_argb, width, height, pixels_argb,
                   maximum_pixels, x=None, y=None, expected_revision=None):
        """Create or replace a type layer with a caller-rendered ARGB preview."""
        arguments=dict(action=action,text=text,font_family=font_family,font_size=font_size,color_argb=color_argb,
                       width=width,height=height,pixels_argb=pixels_argb,maximum_pixels=maximum_pixels)
        if x is not None: arguments["x"]=x
        if y is not None: arguments["y"]=y
        if expected_revision is not None: arguments["expected_revision"]=expected_revision
        _validate_tool("text_layer",arguments)
        return self.call("text_layer",**arguments)

    def text_layer_info(self):
        """Read the selected type layer's retained source and preview dimensions."""
        return self.call("text_layer_info")

    def create_mask_from_transparency(self):
        """Move bitmap alpha into an editable mask as one undoable edit."""
        return self.call("create_mask_from_transparency")

    def set_clipping_mask(self, enabled):
        """Set the selected layer's clipping state explicitly."""
        return self.call("set_clipping_mask", enabled=enabled)

    def copy_layer_style(self, *, group_id=None):
        """Copy the active layer or an explicitly identified group's style."""
        arguments = {} if group_id is None else {"group_id": group_id}
        _validate_tool("copy_layer_style", arguments)
        return self.call("copy_layer_style", **arguments)

    def paste_layer_style(self, *, group_id=None, expected_revision=None, expected_generation=None):
        """Apply this session's style to selected layers or the specified group."""
        arguments = {}
        if group_id is not None: arguments["group_id"] = group_id
        if expected_revision is not None: arguments["expected_revision"] = expected_revision
        if expected_generation is not None: arguments["expected_generation"] = expected_generation
        _validate_tool("paste_layer_style", arguments)
        return self.call("paste_layer_style", **arguments)

    def clear_layer_style(self, *, group_id=None, expected_revision=None, expected_generation=None):
        """Remove selected layers' or the specified group's effects."""
        arguments = {}
        if group_id is not None: arguments["group_id"] = group_id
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

    def clear_pixels(self, frame=0, *, mask_background_argb=None):
        """Clear selected pixels; a selected mask requires a background ARGB value."""
        args = {"frame": frame}
        if mask_background_argb is not None: args["mask_background_argb"] = mask_background_argb
        return self.call("clear_pixels", **args)

    def cut_pixels(self, frame=0, *, mask_background_argb=None):
        """Cut selected pixels; a selected mask requires a background ARGB value."""
        args = {"frame": frame}
        if mask_background_argb is not None: args["mask_background_argb"] = mask_background_argb
        result = self.call("cut_pixels", **args)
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

    def select_layer_nodes(self, node_ids, active):
        """Select explicit layer and group rows in this independent session."""
        if isinstance(node_ids, (str, bytes)):
            raise ValueError("node_ids must be a sequence of identities")
        return self.call("select_layer_nodes", node_ids=list(node_ids), active=active)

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

    def replace_video_footage(self, paths, *, expected_revision=None, expected_generation=None):
        """Replace the selected source with explicitly supplied video or image frames."""
        arguments = {"paths": paths}
        if expected_revision is not None: arguments["expected_revision"] = expected_revision
        if expected_generation is not None: arguments["expected_generation"] = expected_generation
        _validate_tool("replace_video_footage", arguments)
        return self.call("replace_video_footage", **arguments)

    def restore_video_frames(self, frame=None, *, expected_revision=None, expected_generation=None):
        """Restore original pixels for one frame, or every source-video frame."""
        arguments = {"all": frame is None}
        if frame is not None: arguments["frame"] = frame
        if expected_revision is not None: arguments["expected_revision"] = expected_revision
        if expected_generation is not None: arguments["expected_generation"] = expected_generation
        _validate_tool("restore_video_frames", arguments)
        return self.call("restore_video_frames", **arguments)

    def paint_video_frame(self, x1, y1, x2, y2, *, frame, size, argb,
                          expected_revision=None, expected_generation=None):
        """Paint one undoable video frame without changing its preserved original."""
        arguments = dict(x1=x1, y1=y1, x2=x2, y2=y2, frame=frame, size=size, argb=argb)
        if expected_revision is not None: arguments["expected_revision"] = expected_revision
        if expected_generation is not None: arguments["expected_generation"] = expected_generation
        _validate_tool("paint_video_frame", arguments)
        return self.call("paint_video_frame", **arguments)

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

    def merge_shape_components(self, *, curve_tolerance, maximum_segments, maximum_nodes,
                               maximum_overlay_work, maximum_subdivision_depth,
                               expected_revision=None, expected_generation=None):
        """Flatten the selected compound shape within explicit precision and work limits."""
        arguments = {"curve_tolerance": curve_tolerance, "maximum_segments": maximum_segments,
                     "maximum_nodes": maximum_nodes, "maximum_overlay_work": maximum_overlay_work,
                     "maximum_subdivision_depth": maximum_subdivision_depth}
        if expected_revision is not None: arguments["expected_revision"] = expected_revision
        if expected_generation is not None: arguments["expected_generation"] = expected_generation
        _validate_tool("merge_shape_components", arguments)
        return self.call("merge_shape_components", **arguments)

    def group_layers(self, group_id, name):
        """Group selected visual layers using an explicit identity and name."""
        return self.call("group_layers", group_id=group_id, name=name)

    def new_layer_based_slice(self, slice_id, *, maximum_frames, maximum_pixels,
                              maximum_slices, maximum_layout_work):
        """Create one slice for the selected layer using explicit work limits."""
        arguments = dict(slice_id=slice_id, maximum_frames=maximum_frames, maximum_pixels=maximum_pixels,
                         maximum_slices=maximum_slices, maximum_layout_work=maximum_layout_work)
        _validate_tool("new_layer_based_slice", arguments)
        return self.call("new_layer_based_slice", **arguments)

    def clear_layer_slices(self):
        """Remove document slice relationships in one undoable edit."""
        return self.call("clear_layer_slices")

    def set_slices_locked(self, locked):
        """Prevent slice edits in this independent agent session."""
        return self.call("set_slices_locked", locked=locked)

    def layer_slice_layout(self, *, maximum_frames, maximum_pixels, maximum_slices, maximum_layout_work):
        """Return detached layer and automatic bounds without changing the document."""
        arguments = dict(maximum_frames=maximum_frames, maximum_pixels=maximum_pixels,
                         maximum_slices=maximum_slices, maximum_layout_work=maximum_layout_work)
        _validate_tool("layer_slice_layout", arguments)
        return self.call("layer_slice_layout", **arguments)

    def ungroup_layers(self, group_id, discard_group_properties=False):
        """Ungroup in one undoable edit; explicitly authorize loss of group properties when needed."""
        return self.call("ungroup_layers", group_id=group_id, discard_group_properties=discard_group_properties)

    def ungroup_selected_groups(self, discard_group_properties=False):
        """Ungroup all selected group rows in one reversible transaction."""
        return self.call("ungroup_selected_groups", discard_group_properties=discard_group_properties)

    def set_group_visible(self, group_id, visible):
        """Set inherited visibility for one group in this session."""
        return self.call("set_group_visible", group_id=group_id, visible=visible)

    def set_layer_nodes_visible(self, visible):
        """Set selected layer and group rows in one undoable session edit."""
        return self.call("set_layer_nodes_visible", visible=visible)

    def link_layers(self, linked):
        """Link or unlink selected layers and groups in one undoable edit."""
        return self.call("link_layers", linked=linked)

    def select_linked_layers(self):
        """Select the connected components of the current visual selection."""
        return self.call("select_linked_layers")

    def set_view_flipped(self, flipped):
        """Set this independent session's view-only horizontal reflection."""
        return self.call("set_view_flipped", flipped=flipped)

    def set_pattern_preview(self, enabled):
        """Change only this independent session's pattern presentation."""
        return self.call("set_pattern_preview", enabled=enabled)

    def render_pattern_preview(self, *, width, height, origin_x, origin_y, scale_x, scale_y, frame,
                               maximum_source_pixels, expected_revision=None):
        """Return bounded repeated ARGB pixels from the independent document."""
        arguments = dict(width=width, height=height, origin_x=origin_x, origin_y=origin_y,
                         scale_x=scale_x, scale_y=scale_y, frame=frame, maximum_source_pixels=maximum_source_pixels)
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        _validate_tool("render_pattern_preview", arguments)
        return self.call("render_pattern_preview", **arguments)

    def paint_pattern_stroke(self, x1, y1, x2, y2, *, size, argb, frame=0, expected_revision=None):
        """Paint one periodic stroke as one undoable document edit."""
        arguments = dict(x1=x1, y1=y1, x2=x2, y2=y2, size=size, argb=argb, frame=frame)
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        _validate_tool("paint_pattern_stroke", arguments)
        return self.call("paint_pattern_stroke", **arguments)

    def find_timeline_gap(self, position, *, scope, direction, track_ids=None):
        """Find a gap frame without changing the independent document."""
        arguments = {"position": position, "scope": scope, "direction": direction}
        if track_ids is not None:
            arguments["track_ids"] = track_ids
        _validate_tool("find_timeline_gap", arguments)
        return self.call("find_timeline_gap", **arguments)

    def set_snap_settings(self, *, enabled, grid, document_bounds, layers=False, slices=False, guides=False):
        """Set view preferences owned by this independent agent session."""
        return self.call("set_snap_settings", enabled=enabled, grid=grid, document_bounds=document_bounds,
                         layers=layers, slices=slices, guides=guides)

    def guides(self, operation, *, maximum_guides, id=None, orientation=None, position=None,
               artboard_id=None, id_prefix=None, frame=None, maximum_pixels=None, expected_revision=None):
        """Inspect or edit document guides with caller-owned identities and budgets."""
        arguments = {"operation": operation, "maximum_guides": maximum_guides}
        for name, value in (("id", id), ("orientation", orientation), ("position", position),
                            ("artboard_id", artboard_id), ("id_prefix", id_prefix), ("frame", frame),
                            ("maximum_pixels", maximum_pixels), ("expected_revision", expected_revision)):
            if value is not None:
                arguments[name] = value
        _validate_tool("guides", arguments)
        return self.call("guides", **arguments)

    def set_timeline_snap(self, enabled):
        """Set this independent session's timeline magnet preference."""
        return self.call("set_timeline_snap", enabled=enabled)

    def snap_timeline_position(self, position, *, pixels_per_frame, tolerance):
        """Resolve a playhead position using explicit view scale and tolerance."""
        arguments = {"position": position, "pixels_per_frame": pixels_per_frame, "tolerance": tolerance}
        _validate_tool("snap_timeline_position", arguments)
        return self.call("snap_timeline_position", **arguments)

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

    def measurement_scale(self):
        """Read the active document's calibrated measurement scale."""
        return self.call("measurement_scale")

    def document_notes(self):
        """Read document-owned, non-printing note text and coordinates."""
        return self.call("document_notes")

    def count_groups(self):
        """Read detached non-printing count groups and their revision."""
        return self.call("count_groups")

    def set_count_groups(self, groups, *, expected_revision=None, expected_generation=None):
        """Replace document count groups as one revision-checked undoable edit."""
        arguments={"groups":list(groups)}
        if expected_revision is not None: arguments["expected_revision"]=expected_revision
        if expected_generation is not None: arguments["expected_generation"]=expected_generation
        return self.call("set_count_groups",**arguments)

    def import_document_notes(self, path, *, expected_revision=None, expected_generation=None,
                              maximum_input_bytes=None, maximum_notes=None):
        """Import PDF/FDF text notes as one revision-checked undoable edit."""
        arguments={"path":os.fspath(path)}
        for key,value in (("expected_revision",expected_revision),("expected_generation",expected_generation),
                          ("maximum_input_bytes",maximum_input_bytes),("maximum_notes",maximum_notes)):
            if value is not None: arguments[key]=value
        return self.call("import_document_notes",**arguments)

    def set_measurement_scale(self, pixel_length=None, logical_length=None, logical_unit=None, *, expected_revision=None):
        """Set a calibrated scale or restore the pixel default with no values."""
        if pixel_length is None and logical_length is None and logical_unit is None:
            arguments={"default": True}
        else:
            arguments={"pixel_length":pixel_length,"logical_length":logical_length,"logical_unit":logical_unit}
        if expected_revision is not None:
            arguments["expected_revision"]=expected_revision
        return self.call("set_measurement_scale",**arguments)

    def measure_pixels(self, pixels, *, area=False):
        """Convert a pixel length or area using the active document calibration."""
        return self.call("measure_pixels",pixels=pixels,area=area)

    def measurement_scale_catalog(self):
        """Read this independent session's measurement presets and generation."""
        return self.call("measurement_scale_catalog")

    def measurement_data_point_catalog(self):
        """Read saved measurement data-point sets and the active selection."""
        return self.call("measurement_data_point_catalog")

    def define_measurement_data_point_preset(self, id, name, points, *, expected_generation=None):
        """Save owned data-point identifiers in this independent session."""
        arguments={"id":id,"name":name,"points":list(points)}
        if expected_generation is not None: arguments["expected_generation"]=expected_generation
        return self.call("define_measurement_data_point_preset",**arguments)

    def delete_measurement_data_point_preset(self, id, *, expected_generation=None):
        arguments={"id":id}
        if expected_generation is not None: arguments["expected_generation"]=expected_generation
        return self.call("delete_measurement_data_point_preset",**arguments)

    def select_measurement_data_point_preset(self, id, *, expected_generation=None):
        arguments={"id":id}
        if expected_generation is not None: arguments["expected_generation"]=expected_generation
        return self.call("select_measurement_data_point_preset",**arguments)

    def select_all_measurement_data_points(self, *, expected_generation=None):
        arguments={}
        if expected_generation is not None: arguments["expected_generation"]=expected_generation
        return self.call("select_all_measurement_data_points",**arguments)

    def define_measurement_scale(self, id, name, pixel_length, logical_length, logical_unit, *, expected_generation=None):
        """Store a caller-specified preset without opening the deferred editor."""
        arguments={"id":id,"name":name,"pixel_length":pixel_length,"logical_length":logical_length,"logical_unit":logical_unit}
        if expected_generation is not None:
            arguments["expected_generation"]=expected_generation
        return self.call("define_measurement_scale",**arguments)

    def delete_measurement_scale(self, id, *, expected_generation=None):
        arguments={"id":id}
        if expected_generation is not None:
            arguments["expected_generation"]=expected_generation
        return self.call("delete_measurement_scale",**arguments)

    def apply_measurement_scale(self, id, *, expected_revision=None, expected_generation=None):
        arguments={"id":id}
        if expected_revision is not None:
            arguments["expected_revision"]=expected_revision
        if expected_generation is not None:
            arguments["expected_generation"]=expected_generation
        return self.call("apply_measurement_scale",**arguments)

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

    def set_target_path_visible(self, visible):
        """Set this independent session's target-path display preference."""
        return self.call("set_target_path_visible",visible=visible)

    def set_extra_visibility(self, name, visible):
        """Set one non-printing overlay preference in this independent session."""
        return self.call("set_extra_visibility", name=name, visible=visible)

    def set_all_extras(self, visible):
        """Show or hide all non-printing overlays in this independent session."""
        return self.call("set_all_extras", visible=visible)

    def run_script(self, source, *, resource_directory, expected_revision=None, expected_generation=None):
        """Run JavaScript against an isolated copy and atomically publish its result."""
        arguments = {"source": source, "resource_directory": os.fspath(resource_directory)}
        if expected_revision is not None:
            arguments["expected_revision"] = expected_revision
        if expected_generation is not None:
            arguments["expected_generation"] = expected_generation
        _validate_tool("run_script", arguments)
        return self.call("run_script", **arguments)

    def dynamic_video_footage(self, layer_id):
        """Read the full retained replacement footage's ordered source frames."""
        return self.call("dynamic_video_footage",layer_id=layer_id)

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
_CAPTION_BITMAPS = {"type": "array", "maxItems": 1024, "items": _schema({
    "sequence_id": _STRING, "track_id": _STRING, "clip_id": _STRING,
    "x": {"type": "integer", "minimum": 0, "maximum": 8191},
    "y": {"type": "integer", "minimum": 0, "maximum": 8191},
    "width": {"type": "integer", "minimum": 1, "maximum": 8192},
    "height": {"type": "integer", "minimum": 1, "maximum": 8192},
    "pixels_argb": {"type": "array", "minItems": 1, "maxItems": 65536,
                    "items": {"type": "integer", "minimum": 0, "maximum": 4294967295}},
}, ("track_id", "clip_id", "x", "y", "width", "height", "pixels_argb"))}
_OPTICAL_FLOW = _schema({
    "search_radius": {"type": "integer", "minimum": 0, "maximum": 64},
    "patch_radius": {"type": "integer", "minimum": 0, "maximum": 16},
    "strip_rows": {"type": "integer", "minimum": 1, "maximum": 4294967295},
    "maximum_comparisons": {"type": "integer", "minimum": 1, "maximum": 18446744073709551615},
}, ("search_radius", "patch_radius", "strip_rows", "maximum_comparisons"))
_COORDS = {name: _NUMBER for name in ("x1", "y1", "x2", "y2")}
_SLICE_LIMITS = {name: {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}
                 for name in ("maximum_frames", "maximum_pixels", "maximum_slices", "maximum_layout_work")}
_SCANNED_PHOTO_LIMITS = {name: {"type": "integer", "minimum": 1, "maximum": 18446744073709551615}
                         for name in ("minimum_component_pixels", "maximum_pixels", "maximum_photos",
                                      "maximum_boundary_points", "maximum_geometry_comparisons",
                                      "maximum_output_pixels", "maximum_render_bytes")}
_EDIT_GUARDS = {
    "document_id": _STRING,
    "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
    "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
}
_EDIT_FRAME = {"type": "integer", "minimum": 0, "maximum": 4294967295}
_EDIT_BRUSH = _schema({
    "size": {"type": "number", "exclusiveMinimum": 0, "maximum": 2500},
    "argb": {"type": "integer", "minimum": 0, "maximum": 4294967295},
    "opacity": {"type": "number", "minimum": 0, "maximum": 1},
    "flow": {"type": "number", "minimum": 0, "maximum": 1},
    "hardness": {"type": "number", "minimum": 0, "maximum": 1},
    "spacing_ratio": {"type": "number", "exclusiveMinimum": 0},
    "eraser": {"type": "boolean"},
}, ("size", "argb"))
_EDIT_SAMPLE = _schema({
    "x": _NUMBER, "y": _NUMBER, "time": _NUMBER,
    "pressure": {"type": "number", "minimum": 0, "maximum": 1},
    "tilt_x": _NUMBER, "tilt_y": _NUMBER, "rotation": _NUMBER,
    "tangential_pressure": _NUMBER,
}, ("x", "y", "time", "pressure"))

_TOOLS = {
    "generate": ("Generate an image, selected-region inpaint, or video layer using a Society model.",
                 _schema({"operation": {"type": "string", "enum": ["image", "inpaint", "video"]},
                          "model": _STRING, "prompt": {"type": "string", "minLength": 1, "maxLength": 32000},
                          "negative_prompt": {"type": "string", "maxLength": 32000},
                          "width": {"type": "integer", "minimum": 64, "maximum": 4096},
                          "height": {"type": "integer", "minimum": 64, "maximum": 4096},
                          "steps": {"type": "integer", "minimum": 1, "maximum": 1000},
                          "guidance": {"type": "number", "minimum": 0, "maximum": 100},
                          "seed": {"type": "integer", "minimum": -1, "maximum": 4294967295},
                          "frame": _EDIT_FRAME, "strength": {"type": "number", "exclusiveMinimum": 0, "maximum": 1},
                          "frames": {"type": "integer", "minimum": 2, "maximum": 4096},
                          "fps": {"type": "integer", "minimum": 1, "maximum": 120}, **_EDIT_GUARDS},
                         ("operation", "model", "prompt", "width", "height", "steps", "guidance", "seed", "frame", "strength"))),
    "add_layer": ("Create an empty layer in the active document.", _schema({
        "name": _STRING, "type": {"type": "string", "enum": ["raster", "vector", "animated-raster", "animated-vector", "audio"]},
        **_EDIT_GUARDS})),
    "duplicate_layer": ("Duplicate the explicitly identified selected layer.",
        _schema({"layer_id": _STRING, **_EDIT_GUARDS}, ("layer_id",))),
    "delete_layer": ("Delete the explicitly identified selected layer.",
        _schema({"layer_id": _STRING, **_EDIT_GUARDS}, ("layer_id",))),
    "paint_stroke": ("Paint ordered document-space pressure samples as one undoable stroke.", _schema({
        "layer_id": _STRING, "frame": _EDIT_FRAME, "brush": _EDIT_BRUSH,
        "use_selected_preset": {"type": "boolean"},
        "samples": {"type": "array", "minItems": 2, "maxItems": 4096, "items": _EDIT_SAMPLE},
        **_EDIT_GUARDS}, ("layer_id", "brush", "samples"))),
    "scene_3d": ("Import, inspect, edit, rasterize or render the selected 3D layer in an isolated session.",
                 _schema({"operation": {"type": "string", "enum": ["import", "postcard", "tiled_painting", "list_mesh_presets", "mesh_preset", "merge", "inspect", "group", "group_all",
                                                                       "ground", "pack", "split", "unify", "render", "rasterize", "work_path", "select_paintable", "paint",
                                                                       "extrude_layer", "extrude_path", "extrude_selection"]},
                          "resource_directory": _STRING, "path": _STRING,
                          "asset_id": _STRING, "preset_id": _STRING, "frame": {"type":"integer","minimum":0,"maximum":4294967295},
                          "texture_channel": {"type":"string","enum":["diffuse","bump","specular_color","opacity","shininess","self_illumination","reflectivity","roughness","depth"]},
                          "x1": _NUMBER, "y1": _NUMBER, "x2": _NUMBER, "y2": _NUMBER, "size": {"type":"number","exclusiveMinimum":0},
                          "argb": {"type":"integer","minimum":0,"maximum":4294967295}, "opacity":{"type":"number","minimum":0,"maximum":1}, "erase":{"type":"boolean"},
                          "object_ids": {"type": "array", "minItems": 1, "maxItems": 2048, "uniqueItems": True,
                                         "items": {"type": "integer", "minimum": 1, "maximum": 18446744073709551615}},
                          "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                         ("operation",))),
    "physical_zoom": ("Calculate logical zoom from explicit document and display measurements.",
                      _schema({"document_pixels_per_inch": _NUMBER, "display_pixel_height": _NUMBER,
                               "display_height_mm": _NUMBER, "backing_scale": _NUMBER},
                              ("document_pixels_per_inch", "display_pixel_height", "display_height_mm", "backing_scale"))),
    "sequence_cache": ("Render, inspect, read, or clear the isolated session's sequence frame and audio cache.",
                       _schema({"operation": {"type": "string", "enum": ["render", "render_effects", "render_audio", "state", "frame", "audio", "clear"]},
                                "sequence_id": _STRING, "resource_directory": _STRING,
                                "start_frame": {"type": "integer", "minimum": 0, "maximum": 2147483647},
                                "end_frame": {"type": "integer", "minimum": 1, "maximum": 2147483647},
                                "frame": {"type": "integer", "minimum": 0, "maximum": 2147483647},
                                "maximum_pixels": {"type": "integer", "minimum": 1, "maximum": 99968},
                                "maximum_samples": {"type": "integer", "minimum": 1, "maximum": 99968},
                                "caption_bitmaps": _CAPTION_BITMAPS,
                                "expected_revision": {"type": "integer", "minimum": 0,
                                                      "maximum": 18446744073709551615}},
                               ("operation",))),
    "sequence_render_frame": ("Render a supported bounded sequence frame as detached ARGB pixels.",
                              _schema({"frame": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                                       "maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                                       "maximum_matches": {"type": "integer", "minimum": 1, "maximum": 1048576},
                                       "maximum_media_bytes": {"type": "integer", "minimum": 1, "maximum": 1073741824},
                                       "maximum_input_bytes": {"type": "integer", "minimum": 1, "maximum": 1073741824},
                                       "maximum_frame_pixels": {"type": "integer", "minimum": 1, "maximum": 268435456},
                                       "maximum_total_pixels": {"type": "integer", "minimum": 1, "maximum": 268435456},
                                       "maximum_output_pixels": {"type": "integer", "minimum": 1, "maximum": 99968},
                                       "maximum_video_frames": {"type": "integer", "minimum": 0, "maximum": 262144},
                                       "maximum_video_decoded_bytes": {"type": "integer", "minimum": 0, "maximum": 1073741824},
                                       "maximum_video_packets": {"type": "integer", "minimum": 0, "maximum": 1000000},
                                       "track_order": {"type": "string", "enum": ["first_is_bottom", "first_is_top"]},
                                       "crop_units": {"type": "string", "enum": ["pixels", "percent"]},
                                       "skew_units": {"type": "string", "enum": ["factor", "degrees"]},
                                       "caption_track_id": _STRING, "caption_clip_id": _STRING,
                                       "caption_x": {"type": "integer", "minimum": 0, "maximum": 8191},
                                       "caption_y": {"type": "integer", "minimum": 0, "maximum": 8191},
                                       "caption_width": {"type": "integer", "minimum": 1, "maximum": 8192},
                                       "caption_height": {"type": "integer", "minimum": 1, "maximum": 8192},
                                       "caption_pixels_argb": {"type": "array", "minItems": 1, "maxItems": 65536,
                                           "items": {"type": "integer", "minimum": 0, "maximum": 4294967295}},
                                       "caption_bitmaps": _CAPTION_BITMAPS, "optical_flow": _OPTICAL_FLOW,
                                       "sequence_id": _STRING,
                                       "expected_revision": {"type": "integer", "minimum": 0,
                                                             "maximum": 18446744073709551615}},
                                      ("frame", "maximum_items", "maximum_matches", "maximum_media_bytes", "maximum_input_bytes",
                                       "maximum_frame_pixels", "maximum_total_pixels", "maximum_output_pixels", "maximum_video_frames",
                                       "maximum_video_decoded_bytes", "maximum_video_packets", "track_order", "crop_units", "skew_units"))),
    "sequence_reverse_match": ("Find sequence frames that use an explicitly identified source frame.",
                               _schema({"media_source_id": _STRING, "stream_id": _STRING,
                                        "source_frame": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                                        "maximum_frames": {"type": "integer", "minimum": 1, "maximum": 262144},
                                        "maximum_matches": {"type": "integer", "minimum": 1, "maximum": 1048576},
                                        "maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                                        "sequence_id": _STRING,
                                        "expected_revision": {"type": "integer", "minimum": 0,
                                                              "maximum": 18446744073709551615}},
                                       ("media_source_id", "stream_id", "source_frame", "maximum_frames", "maximum_matches", "maximum_items"))),
    "sequence_frame_sources": ("Resolve exact source frames and clip paths from document-owned media.",
                              _schema({"frame": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                                       "maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                                       "maximum_matches": {"type": "integer", "minimum": 1, "maximum": 1048576},
                                       "maximum_media_bytes": {"type": "integer", "minimum": 1, "maximum": 1073741824},
                                       "sequence_id": _STRING,
                                       "expected_revision": {"type": "integer", "minimum": 0,
                                                             "maximum": 18446744073709551615}},
                                      ("frame", "maximum_items", "maximum_matches", "maximum_media_bytes"))),
    "sequence_state": ("Inspect detached sequence tracks, clip timing and through-edit markers.",
                       _schema({"maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                                "show_through_edits": {"type": "boolean"}, "sequence_id": _STRING,
                                "selected_clip_ids": {"type": "array", "minItems": 0, "maxItems": 10000,
                                                      "uniqueItems": True, "items": _STRING},
                                "expected_revision": {"type": "integer", "minimum": 0,
                                                      "maximum": 18446744073709551615}},
                               ("maximum_items", "show_through_edits"))),
    "sequence_gap_neighbor": ("Find a neighboring gap in an independent sequence or its target tracks.",
        _schema({"frame": {"type": "integer", "minimum": 0, "maximum": 2147483647},
                 "scope": {"type": "string", "enum": ["sequence", "tracks"]},
                 "direction": {"type": "string", "enum": ["previous", "next"]},
                 "track_ids": {"type": "array", "minItems": 1, "maxItems": 10000, "uniqueItems": True, "items": _STRING},
                 "maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                 "sequence_id": _STRING,
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("frame", "scope", "direction", "maximum_items"))),
    "sequence_snap_position": ("Resolve a playhead against an independent sequence's clip and marker boundaries.",
        _schema({"position": _NUMBER, "pixels_per_frame": {"type": "number", "exclusiveMinimum": 0},
                 "tolerance": {"type": "number", "minimum": 0},
                 "maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                 "sequence_id": _STRING,
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("position", "pixels_per_frame", "tolerance", "maximum_items"))),
    "sequence_move_clips": ("Move selected sequence clips with optional session-local snapping in one history entry.",
        _schema({"clip_ids": {"type": "array", "minItems": 1, "maxItems": 10000, "uniqueItems": True, "items": _STRING},
                 "delta_frames": _NUMBER, "pixels_per_frame": {"type": "number", "exclusiveMinimum": 0},
                 "tolerance": {"type": "number", "minimum": 0},
                 "playhead_frame": {"type": "integer", "minimum": 0, "maximum": 2147483647},
                 "maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                 "linked": {"type": "boolean"}, "overwrite": {"type": "boolean"}, "sequence_id": _STRING,
                 "source_track_id": _STRING, "destination_track_id": _STRING,
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("clip_ids", "delta_frames", "pixels_per_frame", "tolerance", "playhead_frame", "maximum_items", "linked"))),
    "migrate_presets": ("Merge catalogs from an explicitly granted earlier application-data directory into this isolated session.",
        _schema({"source_directory": _STRING,
                 "expected_brush_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                 "expected_pattern_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                 "expected_shape_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("source_directory",))),
    "sequence_caption_neighbor": ("Find the neighboring enabled caption segment without editing the document.",
        _schema({"frame": {"type": "integer", "minimum": 0, "maximum": 2147483647},
                 "direction": {"type": "string", "enum": ["next", "previous"]},
                 "maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                 "sequence_id": _STRING,
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("frame", "direction", "maximum_items"))),
    "sequence_add_caption": ("Insert a generated caption at a frame without overwriting existing captions.",
        _schema({"track_id": _STRING, "clip_id": _STRING, "text": _STRING,
                 "frame": {"type": "integer", "minimum": 0, "maximum": 2147483647},
                 "duration_milliseconds": {"type": "integer", "minimum": 1, "maximum": 4294967295},
                 "maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                 "sequence_id": _STRING,
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("track_id", "clip_id", "frame", "text", "duration_milliseconds", "maximum_items"))),
    "sequence_split_caption": ("Split one active-track caption at the playhead, preserving its text and style.",
        _schema({"track_id": _STRING, "id_prefix": _STRING,
                 "frame": {"type": "integer", "minimum": 0, "maximum": 2147483647},
                 "maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                 "sequence_id": _STRING,
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("track_id", "id_prefix", "frame", "maximum_items"))),
    "sequence_caption_visibility": ("Set the independent session's caption track row visibility.",
        _schema({"mode": {"type": "string", "enum": ["all", "hidden", "targeted"]},
                 "track_ids": {"type": "array", "minItems": 1, "maxItems": 1, "uniqueItems": True, "items": _STRING},
                 "maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                 "sequence_id": _STRING,
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("mode", "maximum_items"))),
    "sequence_merge_captions": ("Merge compatible caption segments into one undoable sequence edit.",
        _schema({"clip_ids": {"type": "array", "minItems": 2, "maxItems": 10000, "uniqueItems": True, "items": _STRING},
                 "maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                 "maximum_text_bytes": {"type": "integer", "minimum": 1, "maximum": 18446744073709551615},
                 "sequence_id": _STRING,
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("clip_ids", "maximum_items", "maximum_text_bytes"))),
    "sequence_selection": ("Resolve clip and linked-clip selection without changing document state.",
                           _schema({"requested": {"type": "array", "minItems": 0, "maxItems": 10000,
                                                  "uniqueItems": True, "items": _STRING},
                                    "current": {"type": "array", "minItems": 0, "maxItems": 10000,
                                                "uniqueItems": True, "items": _STRING},
                                    "maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                                    "additive": {"type": "boolean"}, "linked": {"type": "boolean"},
                                    "sequence_id": _STRING,
                                    "expected_revision": {"type": "integer", "minimum": 0,
                                                          "maximum": 18446744073709551615}},
                                   ("requested", "maximum_items", "additive", "linked"))),
    "sequence_default_transitions": ("Apply explicit default video and audio transitions in one atomic sequence edit.",
        _schema({"scope": {"type": "string", "enum": ["video", "audio", "selection"]},
                 "id_prefix": _STRING,
                 "playhead_ticks": {"type": "integer", "minimum": -9223372036854775808, "maximum": 9223372036854775807},
                 "video_frames": {"type": "integer", "minimum": 1, "maximum": 4294967295},
                 "audio_milliseconds": {"type": "integer", "minimum": 1, "maximum": 4294967295},
                 "maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                 "sequence_id": _STRING,
                 "clip_ids": {"type": "array", "minItems": 1, "maxItems": 10000, "uniqueItems": True, "items": _STRING},
                 "track_ids": {"type": "array", "minItems": 1, "maxItems": 10000, "uniqueItems": True, "items": _STRING},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("scope", "id_prefix", "playhead_ticks", "video_frames", "audio_milliseconds", "maximum_items"))),
    "sequence_edit": ("Publish one atomic edit to the active document's independent sequence project.",
                      _schema({"operation": {"type": "string", "enum": ["split", "extend_start", "extend_end",
                                                                          "close_gap", "lift", "extract", "make_subsequence"]},
                               "maximum_items": {"type": "integer", "minimum": 1, "maximum": 1048576},
                               "sequence_id": _STRING,
                               "clip_ids": {"type": "array", "minItems": 1, "maxItems": 10000,
                                            "uniqueItems": True, "items": _STRING},
                               "track_ids": {"type": "array", "minItems": 1, "maxItems": 10000,
                                             "uniqueItems": True, "items": _STRING},
                               "playhead_ticks": {"type": "integer", "minimum": -9223372036854775808,
                                                  "maximum": 9223372036854775807},
                               "range_start": {"type": "integer", "minimum": -9223372036854775808,
                                               "maximum": 9223372036854775807},
                               "range_duration": {"type": "integer", "minimum": 1, "maximum": 9223372036854775807},
                               "id_prefix": _STRING, "new_sequence_id": _STRING,
                               "expected_revision": {"type": "integer", "minimum": 0,
                                                     "maximum": 18446744073709551615}}, ("operation", "maximum_items"))),
    "proof_preview": ("Render detached screen-proof ARGB pixels using explicit bounded resources.",
                      _schema({"resource_directory": _STRING,
                               "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                               "maximum_pixels": {"type": "integer", "minimum": 1, "maximum": 16777216},
                               "proof_colors": {"type": "boolean"}, "gamut_warning": {"type": "boolean"},
                               "proof_type": {"type": "string", "enum": ["working_cmyk", "protanopia", "deuteranopia",
                                   "cyan_plate", "magenta_plate", "yellow_plate", "black_plate", "cmy_plates",
                                   "legacy_mac_rgb", "internet_srgb", "monitor_rgb"]},
                               "monitor_profile_path": _STRING,
                               "expected_revision": {"type": "integer", "minimum": 0,
                                                     "maximum": 18446744073709551615}},
                              ("resource_directory", "frame", "maximum_pixels", "proof_colors", "gamut_warning"))),
    "convert_color_mode": ("Convert document native color channels and their previews as one undoable edit.",
        _schema({"mode":{"type":"string","enum":["rgb","grayscale","cmyk","lab","multichannel"]},
                 "depth":{"type":"integer","enum":[8,16,32]},"resource_directory":_STRING,
                 "allow_color_loss":{"type":"boolean"},
                 "expected_revision":{"type":"integer","minimum":0,"maximum":18446744073709551615}},
                ("mode","depth","resource_directory"))),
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
    "split_scanned_photos": ("Create separate unsaved photographs from a bounded source frame.",
                             _schema({"name": _STRING, "document_id": _STRING,
                                      "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                                      "expected_revision": {"type": "integer", "minimum": 0,
                                                            "maximum": 18446744073709551615},
                                      "background_tolerance": {"type": "number", "minimum": 0, "maximum": 1},
                                      "minimum_rectangularity": {"type": "number", "exclusiveMinimum": 0, "maximum": 1},
                                      **_SCANNED_PHOTO_LIMITS},
                                     ("name", "frame", "background_tolerance", "minimum_rectangularity", *_SCANNED_PHOTO_LIMITS))),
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
        "frame": {"type": "integer", "minimum": 0},
        "mask_background_argb": {"type": "integer", "minimum": 0, "maximum": 4294967295}}, ("operation",))),
    "deselect_layers": ("Clear the session's active layer, preserving pixel selection.", _schema()),
    "rename_layer": ("Rename an identified layer.", _schema({"layer_id": _STRING, "name": _STRING, **_EDIT_GUARDS}, ("layer_id", "name"))),
    "flatten_image": ("Flatten the image over white as an undoable edit.", _schema()),
    "merge_down": ("Merge the selected bitmap with the visible bitmap below it.", _schema()),
    "merge_layers": ("Merge selected artwork when the full composite is preserved.", _schema()),
    "merge_visible": ("Merge visible artwork and group effects while retaining hidden layers.", _schema()),
    "auto_adjust": ("Apply automatic tone, contrast or color to a raster frame or selected mask.",
                    _schema({"operation": {"type": "string", "enum": ["tone", "contrast", "color"]},
                             "frame": _EDIT_FRAME, "layer_id": _STRING, **_EDIT_GUARDS}, ("operation",))),
    "adjust_image": ("Invert or desaturate the active frame or selected mask as one undoable edit.",
                    _schema({"operation": {"type": "string", "enum": ["invert", "desaturate"]},
                             "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                             "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                             "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                            ("operation",))),
    "equalize_image": ("Equalize the active frame or selected mask using the current selection as the sample.",
                    _schema({"target": {"type": "string", "enum": ["selected_area", "entire_layer"]},
                             "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                             "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                             "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                            ("target",))),
    "sharpen": ("Apply immediate sharpening to a raster frame or selected mask.",
                _schema({"operation": {"type": "string", "enum": ["sharpen", "more", "edges"]},
                         "frame": _EDIT_FRAME, "layer_id": _STRING, **_EDIT_GUARDS}, ("operation",))),
    "raster_filter": ("Apply a parameter-free filter to a frame or selected mask.",
                      _schema({"operation": {"type": "string", "enum": ["average", "blur", "blur_more", "despeckle", "facet",
                                                                          "fragment", "find_edges", "solarize", "ntsc_colors"]},
                               "frame": _EDIT_FRAME, "layer_id": _STRING, **_EDIT_GUARDS}, ("operation",))),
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
    "select_layer_mask": ("Select a layer or group raster mask for editing.", _schema({"layer_id": _STRING}, ("layer_id",))),
    "create_vector_mask": ("Create a reveal-all or hide-all vector mask using a unique asset ID.", _schema({
        "mode": {"type": "string", "enum": ["reveal_all", "hide_all"]}, "asset_id": _STRING}, ("mode", "asset_id"))),
    "create_vector_mask_from_work_path": ("Create an independent vector mask from the current work path.",
        _schema({"asset_id":_STRING,"expected_revision":{"type":"integer","minimum":0,"maximum":18446744073709551615}},
                ("asset_id",))),
    "set_vector_mask_enabled": ("Enable or disable the selected layer or group's vector mask.",
                                _schema({"enabled": {"type": "boolean"}}, ("enabled",))),
    "remove_vector_mask": ("Remove the selected layer or group's vector mask.", _schema()),
    "crop_to_selection": ("Crop the canvas to the current pixel selection.", _schema()),
    "reveal_all": ("Expand the canvas to reveal supported off-canvas content.", _schema()),
    "rotate_canvas": ("Rotate the canvas by signed clockwise degrees.",
                      _schema({"degrees": {"type": "number"}}, ("degrees",))),
    "orient_canvas": ("Rotate or mirror the canvas and its selection.", _schema({
        "operation": {"type": "string", "enum": ["rotate_180", "rotate_clockwise", "rotate_counterclockwise",
                                                   "flip_horizontal", "flip_vertical"]}}, ("operation",))),
    "arrange_layer": ("Move or reverse selected layer and group rows within their parent scopes.",
                      _schema({"direction": {"type": "string", "enum": ["front", "forward", "backward", "back", "reverse"]}}, ("direction",))),
    "layout_layers": ("Align or distribute the selected layers as one document edit.",
                      _schema({"operation": {"type": "string", "enum": [
                          "align_top", "align_vertical_centers", "align_bottom",
                          "align_left", "align_horizontal_centers", "align_right",
                          "distribute_top", "distribute_vertical_centers", "distribute_bottom",
                          "distribute_left", "distribute_horizontal_centers", "distribute_right",
                          "distribute_horizontal_gaps", "distribute_vertical_gaps"]},
                               "frame": {"type": "integer", "minimum": 0},
                               "group_id": {"type": "string", "minLength": 1}}, ("operation",))),
    "create_layer_mask": ("Create and select a raster mask on the selected layer or group.", _schema({
        "frame": {"type": "integer", "minimum": 0},
        "mode": {"type": "string", "enum": ["automatic", "reveal_all", "hide_all", "reveal_selection", "hide_selection"]}})),
    "set_layer_mask_enabled": ("Enable or disable the selected layer or group's raster mask.",
                               _schema({"enabled": {"type": "boolean"}}, ("enabled",))),
    "remove_layer_mask": ("Remove the selected layer or group's raster mask.", _schema()),
    "apply_layer_mask": ("Apply the selected layer's raster mask to its pixels.", _schema()),
    "rasterize_vector_mask": ("Convert selected vector masks to pixel masks as one undoable edit.",
        _schema({"expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}})),
    "rasterize_video": ("Freeze selected video layers at a timeline frame as one undoable edit.",
        _schema({"frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("frame",))),
    "delete_empty_layers": ("Remove eligible empty layers and groups as one undoable edit.",
        _schema({"expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}})),
    "flatten_layer_appearance": ("Flatten all eligible layer masks or effects in one undoable edit.",
        _schema({"kind":{"type":"string","enum":["masks","effects"]},
                 "expected_revision":{"type":"integer","minimum":0,"maximum":18446744073709551615}},("kind",))),
    "rasterize_shape": ("Rasterize selected supported vector shapes as one undoable edit.",
        _schema({"expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}})),
    "text_layer_info": ("Read the selected type layer's retained source and revision.",_schema()),
    "text_layer": ("Create or replace a type layer with a caller-rendered bounded preview.",
        _schema({"action":{"type":"string","enum":["create","replace"]},"text":_STRING,"font_family":_STRING,
                 "font_size":{"type":"number","exclusiveMinimum":0},
                 "color_argb":{"type":"integer","minimum":0,"maximum":4294967295},
                 "width":{"type":"integer","minimum":1,"maximum":2147483647},
                 "height":{"type":"integer","minimum":1,"maximum":2147483647},
                 "pixels_argb":{"type":"array","minItems":1,"maxItems":99968,
                                "items":{"type":"integer","minimum":0,"maximum":4294967295}},
                 "maximum_pixels":{"type":"integer","minimum":1,"maximum":67108864},
                 "x":_NUMBER,"y":_NUMBER,"expected_revision":{"type":"integer","minimum":0,"maximum":18446744073709551615}},
                ("action","text","font_family","font_size","color_argb","width","height","pixels_argb","maximum_pixels"))),
    "rasterize_layer_content": ("Rasterize selected, all, fill, type or embedded layer content as one undoable edit.",
        _schema({"mode": {"type": "string", "enum": ["selected", "all", "fill_content", "smart_object", "type"]},
                 "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("mode", "frame"))),
    "create_mask_from_transparency": ("Move the selected bitmap's alpha into an editable mask.", _schema()),
    "set_clipping_mask": ("Set clipping against the lower base.", _schema({"enabled": {"type": "boolean"}}, ("enabled",))),
    "copy_layer_style": ("Copy a layer or group style into this session.", _schema({
        "group_id": {"type": "string", "minLength": 1}})),
    "paste_layer_style": ("Apply the session's style to selected layers or a group as one edit.", _schema({
        "group_id": {"type": "string", "minLength": 1},
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}})),
    "clear_layer_style": ("Remove selected layers' or a group's effects as one edit.", _schema({
        "group_id": {"type": "string", "minLength": 1},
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
    "replace_video_footage": ("Replace a selected video's source while preserving layer edits.", _schema({
        "paths": {"type": "array", "minItems": 1, "maxItems": 256, "uniqueItems": True,
                  "items": {"type": "string", "minLength": 1}},
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("paths",))),
    "edit_video_frame": ("Insert, duplicate or delete one selected video frame.", _schema({
        "operation": {"type": "string", "enum": ["insert", "duplicate", "delete"]},
        "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("operation", "frame"))),
    "restore_video_frames": ("Discard edited pixels for one or all source-video frames.", _schema({
        "all": {"type": "boolean"}, "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("all",))),
    "paint_video_frame": ("Paint one video frame as a non-destructive edit.", _schema({
        **_COORDS, "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
        "size": {"type": "number", "exclusiveMinimum": 0},
        "argb": {"type": "integer", "minimum": 0, "maximum": 4294967295},
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
        ("x1", "y1", "x2", "y2", "frame", "size", "argb"))),
    "new_blank_video_layer": ("Create a transparent dynamic layer at an explicit timeline frame.", _schema({
        "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("frame",))),
    "combine_shapes": ("Combine selected vector layers as one editable Boolean shape.", _schema({
        "operation": {"type": "string", "enum": ["union", "subtract", "intersect", "xor"]},
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}}, ("operation",))),
    "merge_shape_components": ("Flatten a compound vector shape into editable polygon paths.", _schema({
        "curve_tolerance": {"type": "number", "exclusiveMinimum": 0, "maximum": 1},
        "maximum_segments": {"type": "integer", "minimum": 1, "maximum": 18446744073709551615},
        "maximum_nodes": {"type": "integer", "minimum": 1, "maximum": 4096},
        "maximum_overlay_work": {"type": "integer", "minimum": 1, "maximum": 18446744073709551615},
        "maximum_subdivision_depth": {"type": "integer", "minimum": 1, "maximum": 32},
        "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
        "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
        ("curve_tolerance", "maximum_segments", "maximum_nodes", "maximum_overlay_work", "maximum_subdivision_depth"))),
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
    "clear_pixels": ("Clear selected pixels; supply mask_background_argb for a selected mask.", _schema({
        "frame": {"type": "integer", "minimum": 0}, "mask_background_argb": {"type": "integer", "minimum": 0, "maximum": 4294967295}})),
    "cut_pixels": ("Cut selected pixels and return PNG bytes; supply mask_background_argb for a selected mask.", _schema({
        "frame": {"type": "integer", "minimum": 0}, "mask_background_argb": {"type": "integer", "minimum": 0, "maximum": 4294967295}})),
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
    "select_layer_nodes": ("Select layer and group rows in the isolated session.",
                           _schema({"node_ids": {"type": "array", "minItems": 1, "maxItems": 10000,
                                                 "uniqueItems": True, "items": {"type": "string", "minLength": 1}},
                                    "active": _STRING}, ("node_ids", "active"))),
    "new_layer_based_slice": ("Create a slice for one selected layer in a reversible edit.",
        _schema({"slice_id": _STRING, **_SLICE_LIMITS}, ("slice_id", *_SLICE_LIMITS))),
    "clear_layer_slices": ("Clear layer slices without removing layer content.", _schema()),
    "set_slices_locked": ("Set the independent session's slice edit lock.",
                          _schema({"locked": {"type": "boolean"}}, ("locked",))),
    "layer_slice_layout": ("Calculate detached layer and automatic slice bounds.",
        _schema(_SLICE_LIMITS, tuple(_SLICE_LIMITS))),
    "guides": ("Inspect, create, move or clear document and artboard guides as undoable edits.",
        _schema({"operation": {"type": "string", "enum": ["inspect", "add", "move", "remove", "clear_all",
                                                               "clear_canvas", "clear_artboard", "from_shape"]},
                 "maximum_guides": {"type": "integer", "minimum": 1, "maximum": 65536},
                 "id": _STRING, "orientation": {"type": "string", "enum": ["vertical", "horizontal"]},
                 "position": _NUMBER, "artboard_id": _STRING, "id_prefix": _STRING,
                 "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "maximum_pixels": {"type": "integer", "minimum": 1, "maximum": 67108864},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("operation", "maximum_guides"))),
    "group_layers": ("Group selected sibling layer and group rows using an explicit identity.",
                     _schema({"group_id": _STRING, "name": _STRING}, ("group_id", "name"))),
    "ungroup_layers": ("Ungroup an identified group; discarding group properties requires explicit authorization.",
                       _schema({"group_id": _STRING, "discard_group_properties": {"type": "boolean"}}, ("group_id",))),
    "ungroup_selected_groups": ("Ungroup selected group rows as one undoable edit.",
                       _schema({"discard_group_properties": {"type": "boolean"}})),
    "set_group_visible": ("Set an identified group's inherited visibility.",
                          _schema({"group_id": _STRING, "visible": {"type": "boolean"}}, ("group_id", "visible"))),
    "set_layer_nodes_visible": ("Set visibility on selected layer and group rows.",
                               _schema({"visible": {"type": "boolean"}}, ("visible",))),
    "link_layers": ("Link or unlink selected layers and groups in one undoable edit.",
                    _schema({"linked": {"type": "boolean"}}, ("linked",))),
    "select_linked_layers": ("Select layers linked to the current selection.", _schema()),
    "set_view_flipped": ("Set the independent session's horizontal view reflection.",
                         _schema({"flipped": {"type": "boolean"}}, ("flipped",))),
    "set_pattern_preview": ("Set this independent session's repeating canvas presentation.",
                            _schema({"enabled": {"type": "boolean"}}, ("enabled",))),
    "render_pattern_preview": ("Return bounded repeating ARGB pixels from the independent document.",
        _schema({"width": {"type": "integer", "minimum": 1, "maximum": 99968},
                 "height": {"type": "integer", "minimum": 1, "maximum": 99968},
                 "origin_x": _NUMBER, "origin_y": _NUMBER, "scale_x": _NUMBER, "scale_y": _NUMBER,
                 "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "maximum_source_pixels": {"type": "integer", "minimum": 1, "maximum": 16777216},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("width", "height", "origin_x", "origin_y", "scale_x", "scale_y", "frame", "maximum_source_pixels"))),
    "paint_pattern_stroke": ("Paint a periodic raster stroke as one undoable edit.",
        _schema({**_COORDS, "size": {"type": "number", "exclusiveMinimum": 0},
                 "argb": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("x1", "y1", "x2", "y2", "size", "argb", "frame"))),
    "find_timeline_gap": ("Find a sequence or selected-track gap without changing the document.",
        _schema({"position": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "scope": {"type": "string", "enum": ["sequence", "tracks"]},
                 "direction": {"type": "string", "enum": ["previous", "next"]},
                 "track_ids": {"type": "array", "minItems": 1, "maxItems": 10000, "uniqueItems": True,
                               "items": {"type": "string", "minLength": 1}}},
                ("position", "scope", "direction"))),
    "set_snap_settings": ("Set this independent session's snapping preferences.",
                          _schema({"enabled": {"type": "boolean"}, "grid": {"type": "boolean"},
                                   "document_bounds": {"type": "boolean"}, "layers": {"type": "boolean"},
                                   "slices": {"type": "boolean"}, "guides": {"type": "boolean"}},
                                  ("enabled", "grid", "document_bounds"))),
    "set_timeline_snap": ("Set this independent session's timeline snap preference.",
                          _schema({"enabled": {"type": "boolean"}}, ("enabled",))),
    "snap_timeline_position": ("Resolve a timeline position against this document's timing boundaries.",
        _schema({"position": {"type": "number"},
                 "pixels_per_frame": {"type": "number", "exclusiveMinimum": 0},
                 "tolerance": {"type": "number", "minimum": 0}},
                ("position", "pixels_per_frame", "tolerance"))),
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
    "measurement_scale": ("Read the active document's measurement calibration.",_schema()),
    "document_notes": ("Read non-printing document note text and coordinates.",_schema()),
    "count_groups": ("Read non-printing count groups, markers and document revision.",_schema()),
    "set_count_groups": ("Replace count groups as one revision-checked undoable edit.",
        _schema({"groups":{"type":"array","maxItems":4096,"items":{"type":"object",
            "properties":{"id":_STRING,"name":_STRING,"color_argb":{"type":"integer","minimum":4278190080,"maximum":4294967295},
                "marker_size":{"type":"integer","minimum":1,"maximum":10},"label_size":{"type":"integer","minimum":8,"maximum":72},
                "visible":{"type":"boolean"},"markers":{"type":"array","maxItems":65536,"items":{"type":"object",
                    "properties":{"id":_STRING,"x":{"type":"number"},"y":{"type":"number"}},"required":["id","x","y"]}}},
            "required":["id","name","color_argb","marker_size","label_size","visible","markers"]}},
            "expected_revision":{"type":"integer","minimum":0},"expected_generation":{"type":"integer","minimum":0}},("groups",))),
    "import_document_notes": ("Import PDF/FDF text notes from an explicit absolute path as one undoable edit.",
        _schema({"path":_STRING,"expected_revision":{"type":"integer","minimum":0},
                 "expected_generation":{"type":"integer","minimum":0},
                 "maximum_input_bytes":{"type":"integer","minimum":1},
                 "maximum_notes":{"type":"integer","minimum":1}},("path",))),
    "set_measurement_scale": ("Set a document measurement scale or restore the default pixel scale.",
        _schema({"default":{"type":"boolean"},"pixel_length":{"type":"number","exclusiveMinimum":0},
                 "logical_length":{"type":"number","exclusiveMinimum":0},"logical_unit":_STRING,
                 "expected_revision":{"type":"integer","minimum":0,"maximum":18446744073709551615}})),
    "measure_pixels": ("Convert a pixel length or area using the active document calibration.",
        _schema({"pixels":{"type":"number","minimum":0},"area":{"type":"boolean"}},("pixels",))),
    "measurement_scale_catalog": ("Read this independent session's measurement scale presets.",_schema()),
    "measurement_data_point_catalog": ("Read saved data-point presets and the active selection.",_schema()),
    "define_measurement_data_point_preset": ("Save a data-point preset in this independent session.",
        _schema({"id":_STRING,"name":_STRING,"points":{"type":"array","maxItems":128,"items":_STRING},
                 "expected_generation":{"type":"integer","minimum":0,"maximum":18446744073709551615}},
                ("id","name","points"))),
    "delete_measurement_data_point_preset": ("Delete a data-point preset without discarding its active points.",
        _schema({"id":_STRING,"expected_generation":{"type":"integer","minimum":0,"maximum":18446744073709551615}},("id",))),
    "select_measurement_data_point_preset": ("Select a saved measurement data-point preset.",
        _schema({"id":_STRING,"expected_generation":{"type":"integer","minimum":0,"maximum":18446744073709551615}},("id",))),
    "select_all_measurement_data_points": ("Restore the default selection of all data points.",
        _schema({"expected_generation":{"type":"integer","minimum":0,"maximum":18446744073709551615}})),
    "define_measurement_scale": ("Save a measurement scale preset in this independent session.",
        _schema({"id":_STRING,"name":_STRING,"pixel_length":{"type":"number","exclusiveMinimum":0},
                 "logical_length":{"type":"number","exclusiveMinimum":0},"logical_unit":_STRING,
                 "expected_generation":{"type":"integer","minimum":0,"maximum":18446744073709551615}},
                ("id","name","pixel_length","logical_length","logical_unit"))),
    "delete_measurement_scale": ("Delete a measurement scale preset from this independent session.",
        _schema({"id":_STRING,"expected_generation":{"type":"integer","minimum":0,"maximum":18446744073709551615}},("id",))),
    "apply_measurement_scale": ("Apply a saved measurement scale as an undoable document edit.",
        _schema({"id":_STRING,"expected_revision":{"type":"integer","minimum":0,"maximum":18446744073709551615},
                 "expected_generation":{"type":"integer","minimum":0,"maximum":18446744073709551615}},("id",))),
    "brush_preset_catalog": ("Inspect this independent session's sampled brush presets.", _schema()),
    "define_brush_preset": ("Capture selected visible pixels as a sampled brush in this independent session.",
        _schema({"id": _STRING, "name": _STRING, "frame": {"type": "integer", "minimum": 0, "maximum": 4294967295},
                 "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                 "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                ("id", "name", "frame"))),
    "select_brush_preset": ("Select a sampled tip for subsequent mask or explicitly requested raster strokes in this independent session.",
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
    "set_target_path_visible": ("Set the independent session's target-path display preference.",
                                _schema({"visible":{"type":"boolean"}},("visible",))),
    "set_extra_visibility": ("Set one independent session overlay preference.",
                             _schema({"name": {"type": "string", "enum": ["extras", "layer_edges", "selection_edges", "target_path", "notes", "artboard_names", "smart_guides", "count", "grid", "pixel_grid", "guides", "canvas_guides", "artboard_guides", "slices"]},
                                      "visible": {"type": "boolean"}}, ("name", "visible"))),
    "set_all_extras": ("Show or hide all independent session overlay preferences.",
                       _schema({"visible": {"type": "boolean"}}, ("visible",))),
    "run_script": ("Run bounded JavaScript against an isolated document copy and publish one undoable result.",
                   _schema({"source": _STRING, "resource_directory": _STRING,
                            "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                            "expected_generation": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615}},
                           ("source", "resource_directory"))),
    "dynamic_video_footage": ("Read retained dynamic replacement footage frame identities and rate.",
                             _schema({"layer_id":_STRING},("layer_id",))),
    "find_layers": ("Filter the session's layers by name without editing the document.",
                    _schema({"query": {"type": "string"}}, ("query",))),
    "clear_layer_filter": ("Restore the session's complete layer list.", _schema()),
    "purge_clipboard": ("Release this independent session's owned clipboard image, if any.", _schema()),
    "purge_video_cache": ("Release this independent session's video preview cache without editing documents; a headless session owns no preview tiles.", _schema()),
    "purge_all": ("Irreversibly release all open session document histories; this headless owner has no window clipboard or video cache.", _schema()),
    "purge_histories": ("Irreversibly release undo and redo history for all open session documents without changing them.", _schema()),
    "purge_undo": ("Irreversibly release the shared undo and redo history for all open session documents without changing them.", _schema()),
    "undo": ("Undo one session edit.", _schema(_EDIT_GUARDS)),
    "redo": ("Redo one session edit.", _schema(_EDIT_GUARDS)),
    "save": ("Save a document or complete a pending close-save with conflict protection.",
             _schema({"path": _STRING, "document_id": _STRING,
                      "token": {"type": "integer", "minimum": 1, "maximum": 18446744073709551615},
                      "expected_revision": {"type": "integer", "minimum": 0, "maximum": 18446744073709551615},
                      "allow_replace": {"type": "boolean"}, "replacement_digest": _STRING})),
    "save_copy": ("Write a copy without changing the session source or history; return projection warnings.",
                  _schema({"path": _STRING, "format": {"type": "string", "enum": ["native", "iisc", "png", "jpeg", "jpg", "bmp", "tga", "webp", "tiff", "tif", "psd"]}, **_EDIT_GUARDS}, ("path",))),
    "state": ("Inspect the current mask and clipping state.", _schema()),
}


# These groups mirror native compile-time gates. The running worker supplies
# the gate values, so the CLI and MCP expose one common available catalogue.
_FEATURED_TOOLS = {
    "generation": frozenset({"generate"}),
    "video_import": frozenset({"import_video"}),
    'desktop': frozenset(['activate_document', 'apply_measurement_scale', 'apply_pattern_preset', 'apply_pixel_ratio', 'apply_shape_preset', 'brush_preset_catalog', 'close_all_documents', 'close_document', 'close_other_documents', 'convert_color_mode', 'count_groups', 'create_document', 'decide_document_close', 'define_brush_preset', 'define_measurement_data_point_preset', 'define_measurement_scale', 'define_pattern_preset', 'define_pixel_ratio', 'define_shape_preset', 'delete_measurement_data_point_preset', 'delete_measurement_scale', 'delete_pixel_ratio', 'document_notes', 'document_state', 'duplicate_document', 'find_timeline_gap', 'import_document_notes', 'measurement_data_point_catalog', 'measurement_scale_catalog', 'migrate_presets', 'open_as', 'pattern_preset_catalog', 'pixel_ratio_catalog', 'proof_preview', 'purge_all', 'reset_pixel_ratios', 'restore_recent_documents', 'scene_3d', 'select_all_measurement_data_points', 'select_brush_preset', 'select_measurement_data_point_preset', 'sequence_add_caption', 'sequence_cache', 'sequence_caption_neighbor', 'sequence_caption_visibility', 'sequence_default_transitions', 'sequence_edit', 'sequence_frame_sources', 'sequence_gap_neighbor', 'sequence_merge_captions', 'sequence_move_clips', 'sequence_render_frame', 'sequence_reverse_match', 'sequence_selection', 'sequence_snap_position', 'sequence_split_caption', 'sequence_state', 'set_count_groups', 'shape_preset_catalog', 'split_scanned_photos']),
    'print': frozenset(['print_one_copy']),
    'semantic': frozenset(['mask_all_objects', 'select_sky', 'select_subject']),
    'slices': frozenset(['clear_layer_slices', 'create_vector_mask_from_work_path', 'delete_empty_layers', 'dynamic_video_footage', 'flatten_layer_appearance', 'guides', 'layer_slice_layout', 'measure_pixels', 'measurement_scale', 'merge_shape_components', 'new_layer_based_slice', 'paint_video_frame', 'restore_video_frames', 'set_measurement_scale', 'set_slices_locked']),
    'text': frozenset(['text_layer', 'text_layer_info']),
    'layer_search': frozenset(['clear_layer_filter', 'find_layers']),
    'script': frozenset(['run_script']),
}
_EDIT_TOOLS = frozenset({"add_layer", "duplicate_layer", "delete_layer", "rename_layer",
                         "paint_stroke", "auto_adjust", "sharpen", "raster_filter", "save_copy", "undo", "redo"})
_OUTPUT_SCHEMAS = {name: {
    "type": "object", "properties": {
        "revision": {"type": "integer", "minimum": 0},
        "history_generation": {"type": "integer", "minimum": 0},
        "changed": {"type": "boolean"}, "committed": {"type": "boolean"},
        "layer_id": {"type": "string"}, "error": {"type": "string"},
        "warnings": {"type": "array", "items": {"type": "string"}},
        "written": {"type": "array", "items": {"type": "string"}},
    }, "anyOf": [{"required": ["revision", "history_generation", "changed", "committed"]},
                 {"required": ["error"]}], "additionalProperties": True,
} for name in _EDIT_TOOLS}
_OUTPUT_SCHEMAS["quick_export_jpg"] = {
    "type": "object", "properties": {"revision": {"type": "integer", "minimum": 0},
        "paths": {"type": "array", "items": {"type": "string"}},
        "warnings": {"type": "array", "items": {"type": "string"}},
        "written": {"type": "array", "items": {"type": "string"}}, "error": {"type": "string"}},
    "anyOf": [{"required": ["revision", "paths", "warnings"]}, {"required": ["error"]}],
    "additionalProperties": True,
}


def _tool_catalog(session):
    """Return schemas filtered by the selected worker's immutable features."""
    catalog = copy.deepcopy(_TOOLS)
    if isinstance(session, MaskSession):
        features = session.call("capabilities")
    else:
        capabilities = getattr(session, "capabilities", None)
        if not callable(capabilities):
            return catalog  # Injected test/host backends define their own support.
        features = capabilities()
    for feature, names in _FEATURED_TOOLS.items():
        if features.get(feature) is not True:
            for name in names:
                catalog.pop(name, None)
    if "paint_stroke" in catalog:
        properties = catalog["paint_stroke"][1]["properties"]
        properties["brush"]["properties"]["size"]["maximum"] = features["brush_size_max"]
        if features.get("desktop") is not True:
            properties.pop("use_selected_preset", None)
    return catalog


def _tool_descriptors(catalog):
    """Render one transport-neutral set of command and schema descriptions."""
    tools = []
    for name, (description, schema) in catalog.items():
        tool = {"name": name, "description": description, "inputSchema": schema}
        if name in _OUTPUT_SCHEMAS:
            tool["outputSchema"] = _OUTPUT_SCHEMAS[name]
        tools.append(tool)
    return tools


def _json_identity(value):
    """Make JSON values hashable using JSON Schema numeric equality."""
    if isinstance(value, bool):
        return ("boolean", value)
    if isinstance(value, (int, float)):
        return ("number", value)
    if isinstance(value, str) or value is None:
        return (type(value).__name__, value)
    if isinstance(value, list):
        return ("array", tuple(_json_identity(item) for item in value))
    if isinstance(value, dict):
        return ("object", tuple(sorted((key, _json_identity(item)) for key, item in value.items())))
    return ("invalid", repr(value))


def _valid_array_item(value, rule):
    """Validate the JSON Schema subset used by all published tool inputs."""
    kind = rule.get("type")
    if kind == "string":
        valid = (isinstance(value, str) and len(value) >= rule.get("minLength", 0)
                 and len(value) <= rule.get("maxLength", len(value)))
    elif kind == "boolean":
        valid = isinstance(value, bool)
    elif kind == "integer":
        valid = isinstance(value, int) and not isinstance(value, bool)
    elif kind == "number":
        valid = isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(value)
    elif kind == "array":
        valid = (isinstance(value, list) and rule.get("minItems", 0) <= len(value) <= rule.get("maxItems", len(value))
                 and all(_valid_array_item(item, rule.get("items", {})) for item in value))
        if valid and rule.get("uniqueItems"):
            valid = len({_json_identity(item) for item in value}) == len(value)
    elif kind == "object":
        if not isinstance(value, dict):
            return False
        properties = rule.get("properties", {})
        extra = set(value) - set(properties)
        valid = (not (set(rule.get("required", ())) - set(value)) and
                 (rule.get("additionalProperties", True) is not False or not extra) and
                 all(_valid_array_item(item, properties[key]) for key, item in value.items() if key in properties))
    else:
        return False
    if not valid or ("enum" in rule and value not in rule["enum"]):
        return False
    if kind in ("integer", "number"):
        if "minimum" in rule and value < rule["minimum"]:
            return False
        if "maximum" in rule and value > rule["maximum"]:
            return False
        if "exclusiveMinimum" in rule and value <= rule["exclusiveMinimum"]:
            return False
    return True


def _validate_tool(name, arguments, catalog=None):
    """Validate the exact published input schema before forwarding a call."""
    catalog = _TOOLS if catalog is None else catalog
    if name not in catalog or not isinstance(arguments, dict):
        raise ValueError("Unknown tool or invalid arguments")
    schema = catalog[name][1]
    if not _valid_array_item(arguments, schema):
        raise ValueError("Tool arguments do not match the declared schema")
    caption_fields = {"caption_track_id", "caption_clip_id", "caption_x", "caption_y", "caption_width", "caption_height", "caption_pixels_argb"}
    if name == "sequence_render_frame" and set(arguments).intersection(caption_fields) not in (set(), caption_fields):
        raise ValueError("Supply every caption bitmap field together")
    if name == "sequence_render_frame" and "caption_bitmaps" in arguments and set(arguments).intersection(caption_fields):
        raise ValueError("Choose one caption bitmap format")
    if name == "sequence_cache" and "caption_bitmaps" in arguments and arguments.get("operation") not in ("render", "render_effects"):
        raise ValueError("Caption bitmaps are accepted only for frame-cache rendering")
    if name == "save" and arguments.get("allow_replace") and not arguments.get("replacement_digest"):
        raise ValueError("Replacing a file requires its previously observed digest")
    if name == "restore_video_frames" and (arguments.get("all") is False) != ("frame" in arguments):
        raise ValueError("Supply a frame exactly when restoring one frame")
    if name == "generate" and arguments.get("operation") == "video" and not {"frames", "fps"}.issubset(arguments):
        raise ValueError("Video generation requires frames and fps")

def serve_mcp(session, input_stream, output_stream):
    """Serve the MCP handshake and mask tools over newline-delimited JSON-RPC."""
    initialized = False
    catalog = _tool_catalog(session)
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
                result = {"tools": _tool_descriptors(catalog)}
            elif method == "tools/call":
                name, arguments = params.get("name"), params.get("arguments", {})
                try:
                    _validate_tool(name, arguments, catalog)
                    value = session.call(name, **arguments)
                    content = []
                    if name == "cut_pixels":
                        png = bytes(value.pop("clipboard_png"))
                        if png:
                            content.append({"type": "image", "mimeType": "image/png",
                                            "data": base64.b64encode(png).decode("ascii")})
                    content.append({"type": "text", "text": json.dumps(value, ensure_ascii=False)})
                    result = {"content": content, "isError": False}
                    if name in _OUTPUT_SCHEMAS and isinstance(value, dict):
                        result["structuredContent"] = value
                except (RuntimeError, ValueError, TypeError, OverflowError) as error:
                    result = {"content": [{"type": "text", "text": str(error)}], "isError": True}
                    if name in _OUTPUT_SCHEMAS:
                        result["structuredContent"] = getattr(error, "response", {"error": str(error)})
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


def serve_json(session, input_stream, output_stream):
    """Serve validated command requests using the same catalogue as MCP."""
    catalog = _tool_catalog(session)
    for line in input_stream:
        try:
            if len(line.encode("utf-8")) > 1024 * 1024:
                raise ValueError("Request exceeds the input limit")
            request = json.loads(line)
            if not isinstance(request, dict) or set(request) - {"method", "params"}:
                raise ValueError("Invalid command request")
            name, arguments = request.get("method"), request.get("params", {})
            _validate_tool(name, arguments, catalog)
            response = {"ok": True, "result": session.call(name, **arguments)}
        except (RuntimeError, ValueError, TypeError, OverflowError) as error:
            response = getattr(error, "response", {"ok": False, "error": str(error)})
        output_stream.write(json.dumps(response, ensure_ascii=False, allow_nan=False) + "\n")
        output_stream.flush()


def main():
    """Start an isolated MCP server or schema-validated JSON command stream."""
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--mcp", action="store_true")
    mode.add_argument("--json-stdin", action="store_true")
    mode.add_argument("--list-tools", action="store_true")
    parser.add_argument("--executable", type=Path)
    parser.add_argument("--temporary-root", type=Path)
    args = parser.parse_args()
    with MaskSession(args.executable, temporary_root=args.temporary_root) as session:
        if args.mcp:
            serve_mcp(session, sys.stdin, sys.stdout)
        elif args.json_stdin:
            serve_json(session, sys.stdin, sys.stdout)
        else:
            print(json.dumps({"tools": _tool_descriptors(_tool_catalog(session))}, ensure_ascii=False))


if __name__ == "__main__":
    main()
