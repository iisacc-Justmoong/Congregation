#include <Application/MainWindow.h>
#include <Shared/Style.h>
#include <Workspace/InspectorSegments.h>
#include <iiSDKCore>
#include <iostream>
#include <stdexcept>
#include <array>
#include <cmath>
using namespace congregation::native;
namespace
{
template <class T> T take(ii::core::Result<T> r)
{
    if (!r)
    {
        if (r.error().cause)
            std::rethrow_exception(r.error().cause);
        throw std::runtime_error(r.error().message);
    }
    return std::move(*r);
}
void good(ii::core::Result<void> r)
{
    if (!r)
    {
        if (r.error().cause)
            std::rethrow_exception(r.error().cause);
        throw std::runtime_error(r.error().message);
    }
}
void require(bool b, const char* m)
{
    if (!b)
        throw std::runtime_error(m);
}
} // namespace
int main(int argc, char** argv)
{
    try
    {
        require(argc == 2 || (argc == 3 && std::string_view(argv[2]) == "vulkan"),
                "Expected asset directory and optional vulkan renderer");
        ii::runtime::Application app({"window-contract"});
        auto options = MainWindow::options();
        if (argc == 3)
            options.renderer = ii::gui::Renderer::vulkan;
        options.event_loop = &app.event_loop();
        options.frame_loop = &app.frame_loop();
        ii::gui::Host host(options);
        MainWindow view;
        view.set_assets(argv[1]);
        congregation::ui::EditorBackend* vm = nullptr;
        good(host.run(
            {.opened = [&]
             {
                 good(host.set_content_size({1999, 1080}));
                 good(view.attach(host,
                                  [&](MainWindow::Scope& scope)
                                  {
                                      vm = &scope.backend_0;
                                      vm->licensed.set(true);
                                      vm->needs_license.set(false);
                                  }));
                 auto mount = view.widgets();
                 const auto root = take(take(mount.find("root")).snapshot());
                 const auto window = take(host.snapshot());
                 // macOS can clamp the requested height to the active display's
                 // visible area. The mounted root must still fill the accepted
                 // content, which must be large enough for all sampled views.
                 if (root.bounds.width != window.size.width || root.bounds.width != 1999 ||
                     root.bounds.height < 900 || root.bounds.height > 1080 ||
                     root.bounds.height > window.size.height || window.size.height - root.bounds.height > 32)
                 {
                     throw std::runtime_error("ApplicationWindow size changed: " +
                         std::to_string(root.bounds.width) + " x " + std::to_string(root.bounds.height) +
                         "; content=" + std::to_string(window.size.width) + " x " + std::to_string(window.size.height) +
                         "; root origin=" + std::to_string(root.bounds.x) + "," + std::to_string(root.bounds.y));
                 }
                 const auto checkWorkspace = [&]
                 {
                     require(!mount.find("sidebar") && !mount.find("asset-results"),
                             "The removed asset sidebar is still mounted");
                     const auto rail = take(take(mount.find("tool-rail")).snapshot()).bounds;
                     const auto center =
                         take(take(mount.find("canvas-and-timeline")).snapshot()).bounds;
                     const auto inspectorRail =
                         take(take(mount.find("inspector-rail-host")).snapshot()).bounds;
                     const auto inspector = take(take(mount.find("inspector")).snapshot()).bounds;
                     const auto timeline = take(take(mount.find("timeline")).snapshot()).bounds;
                     const auto window = take(take(mount.find("root")).snapshot()).bounds;
                     require(rail.x == 0 && rail.width == 54,
                             "The vertical toolbar must sit at the left window edge");
                     require(inspector.width == 352 &&
                                 inspector.x + inspector.width == window.width,
                             "The right inspector must retain its width and position");
                     require(center.x == rail.width && center.x + center.width == inspectorRail.x &&
                                 inspectorRail.width == 22 && inspectorRail.x + inspectorRail.width == inspector.x &&
                                 timeline.x == center.x && timeline.width == center.width,
                             "Canvas, timeline, and inspector rail did not fill the workspace");
                 };
                 checkWorkspace();
                 // The timeline lives in an embedded LVUI host. Pointer
                 // coordinates must be translated into that host's local
                 // ruler, even when the workspace has a nonzero origin.
                 vm->timeline->set_rate(24);
                 vm->timeline->set_duration(2);
                 vm->timeline->scrub(0);
                 const auto rulerBounds = take(take(mount.find("timeline-ruler")).snapshot()).bounds;
                 const auto tick = rulerBounds.x + Metric::timelineColumnsWidth +
                     (rulerBounds.width - Metric::timelineColumnsWidth) * (30. / 48.);
                 good(mount.dispatch_input({.kind = ii::gui::WidgetInputKind::pointer_down,
                                            .x = tick, .y = rulerBounds.y + 30, .buttons = 1}));
                 good(mount.dispatch_input({.kind = ii::gui::WidgetInputKind::pointer_up,
                                            .x = tick, .y = rulerBounds.y + 30}));
                 require(vm->timeline->frame() == 30,
                         "Embedded timeline input did not land on the requested frame");
                 // InputField paints its text into an image, so inspect the
                 // registered text provider instead of the scene text list.
                 const auto timeLabel = take(take(mount.find("timeline-time"))
                                                 .text_content({0, 9})).text;
                 require(timeLabel == "00:01.250",
                         "Embedded timeline did not display the requested time");
                 vm->timeline->scrub(1);
                 good(take(mount.find("eraser")).activate());
                 require(vm->selected_tool.get() == "eraser",
                         "The retained vertical toolbar no longer selects tools");
                 good(take(mount.find("brush")).activate());
                 require(vm->selected_tool.get() == "brush",
                         "The retained toolbar cannot return to the brush");
                 const auto pixels = take(host.capture_canvas());
                 require(pixels.width > 0 && pixels.height > 0 &&
                             pixels.rgba.size() >= std::size_t(pixels.width) * pixels.height * 4,
                         "ApplicationWindow capture has invalid pixel storage");
                 const auto pixelScale = pixels.width / 1999.;
                 const auto colorAt = [&](double x, double y)
                 {
                     const auto px = std::size_t((x + .5) * pixelScale);
                     const auto py = std::size_t((y + .5) * pixelScale);
                     require(px < pixels.width && py < pixels.height,
                             "ApplicationWindow capture is smaller than the sampled view");
                     const auto index = (py * pixels.width + px) * 4;
                     return std::array<int, 3>{pixels.rgba[index], pixels.rgba[index + 1],
                                               pixels.rgba[index + 2]};
                 };
                 const auto checkColor = [&](double x, double y, std::array<int, 3> expected)
                 {
                     const auto actual = colorAt(x, y);
                     for (int channel = 0; channel < 3; ++channel)
                         if (std::abs(actual[channel] - expected[channel]) > 2)
                             throw std::runtime_error(
                                 "LVUI color mismatch at " + std::to_string(x) + "," +
                                 std::to_string(y) + ": actual=" + std::to_string(actual[0]) + "," +
                                 std::to_string(actual[1]) + "," + std::to_string(actual[2]));
                 };
                 const auto rgb = [](ii::gui::WidgetColor color) {
                     return std::array<int, 3>{int(std::lround(color.red * 255)),
                         int(std::lround(color.green * 255)), int(std::lround(color.blue * 255))};
                 };
                 const auto timeline = take(take(mount.find("timeline")).snapshot()).bounds;
                 const auto inspector = take(take(mount.find("inspector")).snapshot()).bounds;
                 const auto inspectorRail = take(take(mount.find("inspector-rail-host")).snapshot()).bounds;
                 const auto colorPanel = take(take(mount.find("color-picker-panel")).snapshot()).bounds;
                 checkColor(400, 80, rgb(Color::window));
                 checkColor(1000, 27, rgb(Color::canvas));
                 checkColor(53, 700, rgb(Color::canvas));
                 checkColor(1400, timeline.y, rgb(Color::canvas));
                 checkColor(1800, colorPanel.y + colorPanel.height - 1, rgb(Color::canvas));
                 checkColor(inspectorRail.x - 1, 700, rgb(Color::canvas));
                 checkColor(inspector.x, 700, rgb(Color::window));
                 const auto divider = take(take(mount.find("color-divider")).snapshot()).bounds;
                 checkColor(divider.x + 100, divider.y, rgb(Color::surfacePanel));
                 const auto ruler = take(take(mount.find("timeline-ruler")).snapshot()).bounds;
                 // The current timeline is driven by the selected document's
                 // frame and zoom, so sample the retained playhead's actual
                 // bounds instead of assuming the old fixed midpoint.
                 const auto playheadBounds = take(take(mount.find("timeline/body-playhead")).snapshot()).bounds;
                 const auto playhead = playheadBounds.x + playheadBounds.width / 2;
                 checkColor(playhead, ruler.y + 24, rgb(Color::blue));
                 const auto layers = take(take(mount.find("layers")).snapshot()).bounds;
                 // Pixel centers at this fractional widget origin place the
                 // opaque line just left of its geometric midpoint.
                 checkColor(playhead - 1, layers.y + 50, rgb(Color::blue));
                 const auto findWidget = [&](const char *id) {
                     auto found = mount.find(id);
                     if (!found) throw std::runtime_error(std::string("Missing expected widget: ") + id);
                     return std::move(*found);
                 };
                 const auto findSegment = [&](int index) {
                     for (const auto &node : take(mount.snapshot()))
                         if (node.id.ends_with("/inspector-segment") &&
                             node.accessibility_name == inspector_segments[std::size_t(index)].name)
                             return take(mount.find(node.id));
                     throw std::runtime_error("The expected LVUI inspector segment is missing");
                 };
                 const auto size = take(findWidget("brush-size").snapshot()).bounds;
                 require(size.height == 22, "Brush slider hit height changed");
                 const auto previousSize = vm->parameters->value(ToolParameter::size);
                 good(mount.dispatch_input({.kind = ii::gui::WidgetInputKind::pointer_down,
                                            .x = size.x + size.width * .8f,
                                            .y = size.y + size.height / 2,
                                            .buttons = 1}));
                 good(mount.dispatch_input({.kind = ii::gui::WidgetInputKind::pointer_up,
                                            .x = size.x + size.width * .8f,
                                            .y = size.y + size.height / 2}));
                 require(vm->parameters->value(ToolParameter::size) != previousSize,
                         "The declarative brush slider does not edit shared Tool state");
                 auto stale = findWidget("brush-size");
                 auto settings = vm->parameters;
                 good(findSegment(inspector_document).activate());
                 require(take(findWidget("document-detail").snapshot()).visible,
                         "Document segment did not switch panels");
                 good(findSegment(inspector_tool).activate());
                 auto scroll = findWidget("tool-scroll");
                 good(scroll.set_scroll_offset(5000));
                 require(take(scroll.snapshot()).scroll_offset > 0,
                         "Tool parameters are not scrollable");
                 auto rail = take(findWidget("color-transparency").snapshot()).bounds;
                 good(mount.dispatch_input({.kind = ii::gui::WidgetInputKind::pointer_down,
                                            .x = rail.x + 11,
                                            .y = rail.y + rail.height / 2,
                                            .buttons = 1}));
                 good(mount.dispatch_input({.kind = ii::gui::WidgetInputKind::pointer_up,
                                            .x = rail.x + 11,
                                            .y = rail.y + rail.height / 2}));
                 if (std::abs(vm->color->current().alpha - .5) > .01)
                     throw std::runtime_error("The transparency rail did not select half opacity: " +
                                              std::to_string(vm->color->current().alpha));
                 good(vm->color->set_alpha(1));
                 good(host.set_content_size({1200, 720}));
                 const auto small = take(take(mount.find("canvas")).snapshot());
                 require(small.bounds.width > 0 && small.bounds.height > 0,
                         "The minimum window size lost its canvas");
                 checkWorkspace();
                 good(host.set_content_size({1999, 1080}));
                 good(view.detach(host));
                 require(!stale.snapshot(), "Retired window handles remained usable");
                 settings->set(ToolParameter::size, 66);
                 good(host.request_close());
             }}));
        std::cout << "NATIVE_WINDOW_CONTRACT_OK sidebar=false tool_rail=true parameters="
                  << ToolSettings::specs().size() << " geometry=true input=true scroll=true "
                     "generation=true figma_colors=true qt=false\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
