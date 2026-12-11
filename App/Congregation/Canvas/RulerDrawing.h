#pragma once

#include "RulerGeometry.h"
#include "Shared/EditorLayout.h"
#include "Shared/Style.h"
#include <iiGUI>
#include <algorithm>
#include <cmath>
#include <string>

namespace congregation::native {
// Values are copied from the active canvas and viewport. Scales must be finite
// and positive; this request borrows no document or window state.
struct CanvasRulerDrawingRequest final {
    CanvasRulerGeometry geometry;
    double viewport_width, viewport_height;
    double scale_x, scale_y;
    double canvas_width, canvas_height;
};

// Produce only tick marks and labels for the visible parts of the canvas edges.
// No background is painted, so the surrounding workspace remains visible.
// The returned drawing is independently owned and contains no external effects.
[[nodiscard]] inline ii::gui::WidgetDrawing canvas_ruler_drawing(const CanvasRulerDrawingRequest& request) {
    ii::gui::WidgetDrawing drawing;
    const auto& g=request.geometry;
    const auto line=editor::linear(Color::materialSurfaceDenseEdge);
    const auto text=editor::linear(Color::textBody);
    const double h=Metric::size18, w=Metric::size28;
    if (g.top>0 && g.top-h<request.viewport_height && g.left<request.viewport_width && g.left+g.width>0) {
        const double start=std::max(0.0,std::ceil((-g.left/request.scale_x)/g.step));
        const double end=std::min(request.canvas_width/g.step,
                                  (request.viewport_width-g.left)/request.scale_x/g.step);
        for (double i=start;i<=end;++i) {
            const float x=float(g.left+i*g.step*request.scale_x);
            drawing.panels.push_back({{x,float(g.top-Metric::space4),Metric::stroke1,Metric::space4},line,line});
            drawing.texts.push_back({{x+Metric::space2,float(g.top-h),Metric::size55,Metric::textCaptionLineHeight},
                std::to_string(static_cast<long long>(std::llround(i*g.step))),text,Metric::textCaption});
        }
    }
    if (g.left>0 && g.left-w<request.viewport_width && g.top<request.viewport_height && g.top+g.height>0) {
        const double start=std::max(0.0,std::ceil((-g.top/request.scale_y)/g.step_y));
        const double end=std::min(request.canvas_height/g.step_y,
                                  (request.viewport_height-g.top)/request.scale_y/g.step_y);
        for (double i=start;i<=end;++i) {
            const float y=float(g.top+i*g.step_y*request.scale_y);
            drawing.panels.push_back({{float(g.left-Metric::space4),y,Metric::space4,Metric::stroke1},line,line});
            drawing.texts.push_back({{float(g.left-w),y+Metric::space2,float(w-Metric::space4),Metric::textCaptionLineHeight},
                std::to_string(static_cast<long long>(std::llround(i*g.step_y))),text,Metric::textCaption});
        }
    }
    return drawing;
}
}
