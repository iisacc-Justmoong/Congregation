#include <Workspace/InspectorSegments.h>
#include <Workspace/InspectorPanelCatalog.h>
#include <Workspace/InspectorPanelBackend.h>
#include <Workspace/BrushStudyCatalog.h>
#include <Workspace/GradientInspectorState.h>
#include <Workspace/HistogramInspectorState.h>
#include <Workspace/NavigatorInspectorState.h>
#include <LVUI>
#include <iiGUI>
#include <algorithm>
#include <array>
#include <stdexcept>
#include <string_view>

int main() {
    using congregation::native::inspector_segments;
    if (congregation::native::brush_studies.size() != 30 ||
        congregation::native::brush_studies.front().name != "Hard Round" ||
        congregation::native::brush_studies.back().name != "Marker")
        throw std::runtime_error("Brush study catalogue does not match the Figma design");
    for (const auto& study : congregation::native::brush_studies)
        if (study.group.empty() || study.name.empty() || study.preview >= 6)
            throw std::runtime_error("Brush study catalogue has an invalid group, name, or preview");
    const auto histogram = congregation::ui::HistogramInspectorBackend::make_sample({1, 1, 1, 0.8});
    if (!histogram || histogram->width() != 336 || histogram->height() != 96)
        throw std::runtime_error("Histogram design sample has incorrect dimensions");
    const auto sample_rgba = histogram->rgba();
    const auto alpha_at = [&](std::size_t x, std::size_t y) { return sample_rgba[(y * 336 + x) * 4 + 3]; };
    if (alpha_at(0, 83) != 0 || alpha_at(0, 84) != 204 || alpha_at(10, 95) != 0 || alpha_at(204, 12) != 204)
        throw std::runtime_error("Histogram design bins differ from Figma");
    const auto overview = congregation::ui::NavigatorInspectorBackend::make_sample({0, 0, 0, 1}, {1, 1, 1, .8}, {1, 0, 0, 1});
    if (!overview || overview->width() != 336 || overview->height() != 160)
        throw std::runtime_error("Navigator design example has incorrect dimensions");
    const auto overview_rgba = overview->rgba();
    const auto component = [&](std::size_t x, std::size_t y, std::size_t channel) { return overview_rgba[(y * 336 + x) * 4 + channel]; };
    if (component(47, 22, 0) != 0 || component(48, 22, 0) != 204 || component(105, 45, 0) != 255 || component(105, 45, 1) != 0 || component(107, 47, 1) != 204)
        throw std::runtime_error("Navigator design example does not match the Figma geometry");
    auto gradient = std::make_shared<congregation::native::GradientSettings>();
    auto gradient_state = std::make_shared<congregation::ui::GradientInspectorState>(gradient, 32);
    if (!gradient_state->preview.get() || gradient_state->preview.get()->width() != 32 || gradient_state->stops.get().size() != 2)
        throw std::runtime_error("Gradient inspector did not project the actual gradient");
    iiSharedCanvas::GradientDefinition expected_gradient;
    expected_gradient.start = {0, 0}; expected_gradient.end = {32, 0}; expected_gradient.stops = gradient->stops();
    const auto expected_ramp = iiSharedCanvas::gradientRaster({32, 1}, expected_gradient);
    if (!expected_ramp.ok()) throw std::runtime_error("Gradient reference render failed");
    const auto actual_rgba = gradient_state->preview.get()->rgba();
    for (std::size_t i = 0; i < expected_ramp.pixels.pixels.size(); ++i) {
        const auto pixel = expected_ramp.pixels.pixels[i];
        if (actual_rgba[i * 4] != std::uint8_t(pixel >> 16) || actual_rgba[i * 4 + 1] != std::uint8_t(pixel >> 8) ||
            actual_rgba[i * 4 + 2] != std::uint8_t(pixel) || actual_rgba[i * 4 + 3] != std::uint8_t(pixel >> 24))
            throw std::runtime_error("Gradient preview differs from the engine ramp");
    }
    const auto original_preview = gradient_state->preview.get();
    const auto original_rows_revision = gradient_state->stops.revision();
    const auto untouched_row_revision = gradient_state->stops.get()[1]->detail.revision();
    gradient->set_radial(true);
    if (gradient_state->type_index.get() != 1 || gradient_state->preview.get() != original_preview)
        throw std::runtime_error("Gradient kind refreshed the unrelated color preview");
    gradient->set_default_start(0xff336699U);
    if (gradient_state->preview.get() == original_preview || gradient_state->stops.revision() != original_rows_revision ||
        gradient_state->stops.get()[1]->detail.revision() != untouched_row_revision)
        throw std::runtime_error("Gradient color update refreshed unrelated rows");
    gradient_state->add_stop();
    if (gradient->stops().size() != 3 || gradient_state->stops.get().size() != 3)
        throw std::runtime_error("Gradient inspector did not add a real stop");
    for (const auto& [panel, expected] : std::array<std::pair<int, std::string_view>, 6>{{
            {6, "Search comments"}, {11, "Search history"}, {13, "Search materials"},
            {16, "Search paths"}, {17, "Search patterns"}, {19, "Search shapes"}}}) {
        congregation::ui::InspectorPanelBackend backend(panel);
        const auto& rows = backend.rows.get();
        const auto search = std::ranges::find_if(rows, [](const auto& row) { return row->label == "Search"; });
        if (search == rows.end() || (*search)->placeholder != expected)
            throw std::runtime_error("Inspector search does not use its Figma placeholder");
    }
    congregation::ui::InspectorPanelBackend paths(16);
    for (const auto& [label, width] : std::array<std::pair<std::string_view, double>, 3>{{
            {"Create path", 86}, {"Duplicate path", 102}, {"Load selection", 103}}}) {
        const auto& rows = paths.rows.get();
        const auto row = std::ranges::find_if(rows, [&](const auto& item) { return item->label == label; });
        if (row == rows.end() || (*row)->control_width != width)
            throw std::runtime_error("Path action dimensions differ from Figma");
    }
    auto shared_panel_state = std::make_shared<congregation::ui::InspectorPanelState>();
    shared_panel_state->selected_content = std::make_shared<congregation::native::SelectedContentContext>();
    congregation::ui::InspectorPanelBackend generation_consumer(1, shared_panel_state);
    congregation::ui::InspectorPanelBackend info_consumer(12, shared_panel_state);
    congregation::ui::GradientInspectorBackend gradient_consumer(gradient_state, shared_panel_state->selected_content);
    congregation::ui::HistogramInspectorBackend histogram_consumer({1, 1, 1, 1}, shared_panel_state->selected_content);
    if (gradient_consumer.selection_context() != shared_panel_state->selected_content ||
        histogram_consumer.selection_context() != shared_panel_state->selected_content)
        throw std::runtime_error("Specialized panels did not receive the shared selection context");
    if (generation_consumer.selection_context() != shared_panel_state->selected_content ||
        info_consumer.selection_context() != shared_panel_state->selected_content)
        throw std::runtime_error("Inspector panels did not receive the shared selection context");
    if (generation_consumer.consume_selection([](const auto&) {}) ||
        info_consumer.consume_selection([](const auto&) {}))
        throw std::runtime_error("Unbound selection context accepted a consumer");
    int selection_visits = 0;
    shared_panel_state->selected_content->set_resolver([&](const auto&, const auto& visitor) {
        visitor(congregation::native::SelectedContentView{});
        return true;
    });
    if (!generation_consumer.consume_selection([&](const auto&) { ++selection_visits; }) ||
        !info_consumer.consume_selection([&](const auto&) { ++selection_visits; }) || selection_visits != 2)
        throw std::runtime_error("Two inspector panels could not consume their shared selection");

    congregation::ui::InspectorPanelBackend generation_layout(1);
    const auto& generation_rows = generation_layout.rows.get();
    const auto has_generation = [&](std::string_view label, std::string_view kind, std::string_view action) {
        return std::ranges::any_of(generation_rows, [&](const auto& row) {
            return row->label == label && row->kind == kind && row->action_label == action;
        });
    };
    if (!has_generation("Mask preview", "button", "Show overlay") ||
        !has_generation("Generate image", "button", "Generate") ||
        !has_generation("Sampler", "choice", ""))
        throw std::runtime_error("Generation controls differ from their Figma types");
    if (!generation_layout.design_example || !std::ranges::any_of(generation_rows, [](const auto& row) {
            return row->section == "Selection & mask" && row->label == "Width" && row->example == "512 px";
        })) throw std::runtime_error("Image generation design examples are missing");
    if (!std::ranges::any_of(generation_rows, [](const auto& row) {
            return row->label == "Operation" && row->control_width == 125;
        })) throw std::runtime_error("Image generation selector lost its Figma width");
    if (!std::ranges::any_of(generation_rows, [](const auto& row) {
            return row->label == "Preserve outside" && row->example == "On";
        }) || !std::ranges::any_of(generation_rows, [](const auto& row) {
            return row->label == "Preserve metadata" && row->example == "On";
        })) throw std::runtime_error("Image generation switch examples differ from Figma");
    if (!std::ranges::any_of(generation_rows, [](const auto& row) {
            return row->label == "Refiner switch" && !row->control_enabled;
        })) throw std::runtime_error("Image refiner switch must retain its disabled Figma state");
    generation_layout.select_video();
    if (!std::ranges::any_of(generation_rows, [](const auto& row) {
            return row->label == "Random seed" && row->example == "On";
        })) throw std::runtime_error("Video generation random seed example differs from Figma");
    for (const auto label : {std::string_view{"Seed"}, std::string_view{"Interpolation factor"}})
        if (!std::ranges::any_of(generation_rows, [&](const auto& row) {
                return row->label == label && !row->control_enabled;
            })) throw std::runtime_error("Video input lost its disabled Figma state");
    if (!has_generation("First frame image", "button", "Choose…") ||
        !has_generation("Generate video", "button", "Generate"))
        throw std::runtime_error("Video action rows differ from Figma");
    if (!std::ranges::any_of(generation_rows, [](const auto& row) {
            return row->label == "Frame rate" && row->control_width == 70;
        })) throw std::runtime_error("Video generation selector lost its Figma width");
    if (!std::ranges::any_of(generation_rows, [](const auto& row) {
            return row->section == "Essentials" && row->label == "Duration" && row->example == "5 s";
        })) throw std::runtime_error("Video generation design examples are missing");
    congregation::ui::InspectorPanelBackend comments(6);
    const auto& comment_rows = comments.rows.get();
    const auto review = std::ranges::find_if(comment_rows, [](const auto& row) { return row->label == "Canvas review"; });
    if (!comments.design_example || review == comment_rows.end() || (*review)->example != "2 replies")
        throw std::runtime_error("Comment design example is missing or not marked as a sample");
    congregation::ui::InspectorPanelBackend version_history(20);
    if (!version_history.design_example)
        throw std::runtime_error("Version History samples must be clearly identified");
    congregation::ui::InspectorPanelBackend info(12);
    for (const auto& row : info.rows.get()) {
        if (row->section == "Cursor" && row->label == "X" && row->value != "— px")
            throw std::runtime_error("Info cursor unit is missing");
        if (row->section == "Selection" && row->label == "Area" && row->value != "— px²")
            throw std::runtime_error("Info selection area unit is missing");
    }
    congregation::ui::InspectorPanelBackend brush_library(3);
    if (std::ranges::count_if(brush_library.rows.get(), [](const auto& row) { return row->kind == "brush_study"; }) != 30)
        throw std::runtime_error("Brush Library did not show all designed studies");
    constexpr std::array<std::string_view, 21> names{
        "Tool", "Generation", "Asset Library", "Brush Library", "Channels", "Character", "Comments",
        "Contents Certificate", "Glyph", "Gradient", "Histogram", "History", "Info", "Materials",
        "Navigator", "Paragraph", "Path", "Pattern", "Document Properties", "Shapes", "Version History"};
    if (inspector_segments.size() != names.size()) throw std::runtime_error("Missing designed inspector states");
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (inspector_segments[i].name != names[i]) throw std::runtime_error("Incorrect segment order");
        const auto image = lvui::native::design_icon_image_for_logical_size<ii::gui::CachedSvgDecoder>(inspector_segments[i].icon);
        if (!image || !*image) throw std::runtime_error("Missing LVUI segment icon");
        if (i != 0 && i != 2) {
            bool has_fields = false;
            for (const auto& field : congregation::native::inspector_fields)
                has_fields |= field.state == static_cast<int>(i);
            if (!has_fields) throw std::runtime_error("A designed inspector state has no fields");
        }
    }
    auto state = std::make_shared<congregation::ui::InspectorPanelState>();
    {
        congregation::ui::InspectorPanelBackend generation(1, state);
        generation.set_prompt("A castle on a hill");
        generation.set_negative_prompt("noise");
        generation.select_video();
        const auto& rows = generation.rows.get();
        if (!generation.video.get() || std::ranges::none_of(rows, [](const auto& row) { return row->label == "Camera motion 1"; }))
            throw std::runtime_error("Video generation fields were not selected");
    }
    congregation::ui::InspectorPanelBackend reopened(1, state);
    if (reopened.prompt.get() != "A castle on a hill" || reopened.negative_prompt.get() != "noise" || !reopened.video.get())
        throw std::runtime_error("Generation prompt state was lost when its view was recreated");
    reopened.select_image();
    if (reopened.video.get() || std::ranges::none_of(reopened.rows.get(), [](const auto& row) { return row->label == "Inpaint details"; }))
        throw std::runtime_error("Image generation fields were not restored");
    {
        congregation::ui::InspectorPanelBackend document(18, state);
        document.select_document_contents();
        if (document.document_section.get() != 1 || std::ranges::none_of(document.rows.get(), [](const auto& row) { return row->label == "Pixel dimensions"; }))
            throw std::runtime_error("Document contents fields were not selected");
        document.select_document_storage();
        if (document.document_section.get() != 2 || std::ranges::none_of(document.rows.get(), [](const auto& row) { return row->label == "Document file path"; }))
            throw std::runtime_error("Document storage fields were not selected");
    }
    congregation::ui::InspectorPanelBackend document_reopened(18, state);
    if (document_reopened.pixel_dimensions("2048 × 1024 · RGB / 8-bit · sRGB") != "2048 × 1024" ||
        document_reopened.pixel_dimensions("") != "—" || document_reopened.pixel_dimensions("Unknown") != "—")
        throw std::runtime_error("Document dimensions projection failed");
    if (document_reopened.document_section.get() != 2 || std::ranges::none_of(document_reopened.rows.get(), [](const auto& row) { return row->label == "Document file path"; }))
        throw std::runtime_error("Document properties mode did not survive view recreation");
    document_reopened.select_document_information();
    if (document_reopened.document_section.get() != 0 || std::ranges::none_of(document_reopened.rows.get(), [](const auto& row) { return row->label == "File"; }))
        throw std::runtime_error("Document information fields were not restored");
}
