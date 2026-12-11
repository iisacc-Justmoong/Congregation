#include <Shared/EditorLayout.h>
#include <Shared/EditorPalette.h>
#include <Canvas/RulerDrawing.h>
#include <Canvas/RulerGeometry.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace congregation::native;
void check(bool b, const char* m)
{
    if (!b)
        throw std::runtime_error(m);
}
int main()
{
    try
    {
        const auto ruler = canvas_ruler_geometry(120, 80, 0.5, 40, 20, 200, 100);
        check(ruler.left == 140 && ruler.top == 90 && ruler.width == 100 && ruler.height == 50,
              "Ruler must follow the active canvas origin and zoom");
        const auto moved = canvas_ruler_geometry(150, 60, 1, 40, 20, 200, 100);
        check(moved.left == 190 && moved.top == 80 && moved.width == 200 && moved.height == 100,
              "Ruler did not follow viewport pan and scale");
        const auto drawing=canvas_ruler_drawing({ruler,400,300,0.5,0.5,200,100});
        bool horizontal_tick=false, vertical_tick=false;
        for (const auto& panel:drawing.panels) {
            const auto& bounds=panel.bounds;
            horizontal_tick |= bounds.height==Metric::stroke1 && bounds.width==Metric::space4;
            vertical_tick |= bounds.width==Metric::stroke1 && bounds.height==Metric::space4;
            check(bounds.width<=Metric::stroke1 || bounds.height<=Metric::stroke1,
                  "Canvas ruler must not draw an opaque background strip");
        }
        check(horizontal_tick && vertical_tick,"Canvas ruler lost an axis of tick marks");
        bool top_zero=false,left_zero=false;
        for (const auto& run:drawing.texts) if (run.text=="0") {
            top_zero |= std::abs(run.bounds.x-(ruler.left+Metric::space2))<0.01 &&
                        std::abs(run.bounds.y-(ruler.top-Metric::size18))<0.01;
            left_zero |= std::abs(run.bounds.x-(ruler.left-Metric::size28))<0.01 &&
                         std::abs(run.bounds.y-(ruler.top+Metric::space2))<0.01;
        }
        check(top_zero && left_zero,"Ruler labels no longer follow the active canvas origin");
        const auto clipped=canvas_ruler_geometry(-25,80,1,0,0,200,100);
        const auto visible=canvas_ruler_drawing({clipped,180,160,1,1,200,100});
        check(!visible.panels.empty() && std::ranges::all_of(visible.panels,[](const auto& panel) {
                  return panel.bounds.x>=0 && panel.bounds.x<=180 && panel.bounds.width<=Metric::stroke1;
              }),"Offscreen canvas edge produced a background or offscreen ruler ticks");
        auto f = editor::fit(1341, 692, 1536, 1024);
        check(std::abs(f.scale - 562. / 1024) < 1e-12 && std::abs(f.x - 235) < 1e-9 &&
                  std::abs(f.y - 66) < 1e-9,
              "Figma reference paper framing changed");
        f = editor::fit(1142, 820, 128, 96);
        check(f.scale > 1 && f.scale <= 32 && f.x > 0 && f.y > 0 &&
                  f.x + 128 * f.scale <= 1142 && f.y + 96 * f.scale <= 820,
              "Fit must enlarge a small document within the available viewport");
        f = editor::fit(1142, 820, 1, 1);
        check(f.scale == 32, "Fit must respect the maximum interactive zoom");
        f = editor::fit(640, 480, 640, 480);
        check(f.scale > 0 && f.scale < 1 && f.y >= 24, "Fit lost its canvas margins");
        f = editor::fit(1, 1, 100000, 100000);
        check(std::isfinite(f.scale) && f.scale > 0, "Tiny viewport generated invalid scale");
        f = editor::fit(0, 0, 0, 0);
        check(f.scale == 1, "Invalid viewport must have deterministic fallback");
        check(editor::pressure_value(6, 92) == 1 && editor::pressure_value(46, 92) == .5 &&
                  editor::pressure_value(86, 92) == 0,
              "Pressure graph axis changed");
        check(editor::pressure_value(-100, 92) == 1 && editor::pressure_value(1000, 92) == 0,
              "Pressure graph did not clamp input");
        check(editor::pressure_value(26, 92) == .75 && editor::pressure_value(66, 92) == .25,
              "Pressure graph grid intervals and input mapping diverged");
        check(editor::pressure_value(6, 172) == 1 && editor::pressure_value(86, 172) == .5 &&
                  editor::pressure_value(166, 172) == 0 && editor::pressure_value(0, 12) == 0,
              "Pressure mapping did not follow the allocated view height");
        check(editor::pressure_point(6, 316) == 0 && editor::pressure_point(158, 316) == 1 &&
                  editor::pressure_point(310, 316) == 2,
              "Pressure graph handles are not independently addressable");
        const auto c = editor::linear(editor::workspace);
        check(std::abs(c.red - .005092162612308555) < 1e-9,
              "Workspace must use the shared LVRS canvas color in linear light");
        const auto edge = editor::panel_edge_color();
        check(edge == Color::canvas, "Panel borders must use the LVRS canvas token");
        const auto linear_edge = editor::linear(edge);
        check(std::abs(linear_edge.red - .005092162612308555) < 1e-9 &&
                  std::abs(linear_edge.blue - .005287150125039124) < 1e-9,
              "Panel borders must be converted from shared sRGB to linear light");
        const auto window=Color::window;
        check(editor::window_background() == window, "Main window must use the shared window token without accent tint");
        const auto detail = editor::detail_line_color();
        const auto dense = Color::materialSurfaceDenseEdge;
        check(std::abs(detail.red - (dense.red * dense.alpha + window.red * (1-dense.alpha))) < 1e-12 &&
                  std::abs(detail.green - (dense.green * dense.alpha + window.green * (1-dense.alpha))) < 1e-12 &&
                  std::abs(detail.blue - (dense.blue * dense.alpha + window.blue * (1-dense.alpha))) < 1e-12,
              "Timeline details must use the shared dense edge and window");
        check(editor::over_window({1, 1, 1, 0}) == window,
              "A transparent overlay changed the window color");
        check(editor::over_window({1, 0, 0, 1}) == ii::gui::WidgetColor{1, 0, 0, 1},
              "An opaque overlay retained the background tint");
        std::cout << "EDITOR_LAYOUT_OK fit=true bounded_upscale=true srgb=true\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
