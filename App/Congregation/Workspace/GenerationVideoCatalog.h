#pragma once

#include "Workspace/InspectorPanelCatalog.h"

namespace congregation::native {

// Ordered controls from the Figma Generation / Video panel. Example values are
// presentation-only and are never supplied to a generation provider.
inline constexpr auto generation_video_fields = std::to_array<InspectorField>({
    {1, InspectorFieldKind::section, "Prompt"},
    {1, InspectorFieldKind::section, "Negative prompt"},
    {1, InspectorFieldKind::section, "Model & destination"},
    {1, InspectorFieldKind::choice, "Target", "—", "", "New video layer"},
    {1, InspectorFieldKind::choice, "Model", "—", "", "Select a model"},
    {1, InspectorFieldKind::choice, "Preset", "—", "", "Default preset"},
    {1, InspectorFieldKind::section, "Essentials"},
    {1, InspectorFieldKind::input, "Width", "—", "", "1024 px"},
    {1, InspectorFieldKind::input, "Height", "—", "", "576 px"},
    {1, InspectorFieldKind::input, "Duration", "—", "", "5 s"},
    {1, InspectorFieldKind::choice, "Frame rate", "—", "", "24 FPS"},
    {1, InspectorFieldKind::choice, "Aspect ratio", "—", "", "16:9"},
    {1, InspectorFieldKind::choice, "Output count", "—", "", "1 video"},
    {1, InspectorFieldKind::section, "Camera"},
    {1, InspectorFieldKind::choice, "Camera motion 1", "—", "", "None"},
    {1, InspectorFieldKind::choice, "Camera motion 2", "—", "", "None"},
    {1, InspectorFieldKind::choice, "Camera motion 3", "—", "", "None"},
    {1, InspectorFieldKind::section, "Image conditions"},
    {1, InspectorFieldKind::button, "First frame image", "—", "", "", "Choose…"},
    {1, InspectorFieldKind::button, "Last frame image", "—", "", "", "Choose…"},
    {1, InspectorFieldKind::button, "Additional keyframe", "—", "", "", "Add"},
    {1, InspectorFieldKind::section, "Sampling"},
    {1, InspectorFieldKind::input, "Steps", "—", "", "30"},
    {1, InspectorFieldKind::input, "CFG scale", "—", "", "3.0"},
    {1, InspectorFieldKind::check, "Random seed", "—", "", "On"},
    {1, InspectorFieldKind::input, "Seed", "—", "", "42"},
    {1, InspectorFieldKind::check, "Frame interpolation"},
    {1, InspectorFieldKind::input, "Interpolation factor", "—", "", "2"},
    {1, InspectorFieldKind::section, "Temporal decoding"},
    {1, InspectorFieldKind::input, "Decode timestep", "—", "", "0.05"},
    {1, InspectorFieldKind::input, "Decode noise scale", "—", "", "0.025"},
    {1, InspectorFieldKind::input, "Image condition noise", "—", "", "0.0"},
    {1, InspectorFieldKind::section, "Execution"},
    {1, InspectorFieldKind::choice, "Device", "—", "", "Auto"},
    {1, InspectorFieldKind::choice, "Precision", "—", "", "Auto"},
    {1, InspectorFieldKind::choice, "Offload", "—", "", "Sequential"},
    {1, InspectorFieldKind::check, "CPU text encoding"},
    {1, InspectorFieldKind::check, "VAE tiling"},
    {1, InspectorFieldKind::section, "Video output"},
    {1, InspectorFieldKind::choice, "Format", "—", "", "MP4 · H.264"},
    {1, InspectorFieldKind::input, "Encoding quality · CRF", "—", "", "18"},
    {1, InspectorFieldKind::choice, "Encoding preset", "—", "", "Medium"},
    {1, InspectorFieldKind::section, "Generation"},
    {1, InspectorFieldKind::button, "Save to preset", "—", "", "", "Save"},
    {1, InspectorFieldKind::button, "Reset parameters", "—", "", "", "Reset"},
    {1, InspectorFieldKind::button, "Generate video", "—", "", "", "Generate"},
    {1, InspectorFieldKind::section, "Results"},
    {1, InspectorFieldKind::choice, "Status", "—", "", "Idle"},
    {1, InspectorFieldKind::choice, "Output", "—", "", "New video layer"},
    {1, InspectorFieldKind::button, "Review results", "—", "", "", "Open"},
});

} // namespace congregation::native
