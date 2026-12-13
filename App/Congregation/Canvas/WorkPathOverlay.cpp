#include "WorkPathOverlay.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <type_traits>
#include <variant>

namespace congregation::native {
std::expected<std::vector<std::uint8_t>,std::string> work_path_overlay(const WorkPathOverlayRequest& request) {
    using namespace iiSharedCanvas;
    if (request.output_width<=0 || request.output_height<=0 || !request.maximum_steps ||
        !std::isfinite(request.view_width) || !std::isfinite(request.view_height) ||
        request.view_width<=0 || request.view_height<=0 || !std::isfinite(request.view_x) ||
        !std::isfinite(request.view_y) || !std::isfinite(request.scale_x) || !std::isfinite(request.scale_y) ||
        request.scale_x<=0 || request.scale_y<=0 ||
        std::uint64_t(request.output_width)*std::uint64_t(request.output_height)>std::numeric_limits<std::size_t>::max()/4)
        return std::unexpected("Invalid work path viewport");
    try {
        const auto w=request.output_width,h=request.output_height;
        std::vector<std::uint8_t> rgba(std::size_t(w)*std::size_t(h)*4,0);
        std::size_t steps=0;
        const auto line=[&](Point a,Point b)->bool {
            const auto& t=request.transform;
            const auto x=request.view_x+(t.m11*a.x+t.m21*a.y+t.translationX+request.origin.x)*request.scale_x;
            const auto y=request.view_y+(t.m12*a.x+t.m22*a.y+t.translationY+request.origin.y)*request.scale_y;
            const auto dx=(t.m11*(b.x-a.x)+t.m21*(b.y-a.y))*request.scale_x;
            const auto dy=(t.m12*(b.x-a.x)+t.m22*(b.y-a.y))*request.scale_y;
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(dx) || !std::isfinite(dy)) return false;
            double lo=0,hi=1;
            const auto clip=[&](double p,double q) {
                if (p==0) return q>=0;
                const auto t=q/p;if (p<0) lo=std::max(lo,t);else hi=std::min(hi,t);return lo<=hi;
            };
            if (!clip(-dx,x) || !clip(dx,request.view_width-x) ||
                !clip(-dy,y) || !clip(dy,request.view_height-y)) return true;
            const auto px=[&](double v) {return std::clamp(int(std::floor(std::clamp(v,0.,request.view_width)/request.view_width*w)),0,w-1);};
            const auto py=[&](double v) {return std::clamp(int(std::floor(std::clamp(v,0.,request.view_height)/request.view_height*h)),0,h-1);};
            int x0=px(x+lo*dx),y0=py(y+lo*dy),x1=px(x+hi*dx),y1=py(y+hi*dy);
            const int ddx=std::abs(x1-x0),ddy=-std::abs(y1-y0),sx=x0<x1 ? 1 : -1,sy=y0<y1 ? 1 : -1;
            const auto cost=std::size_t(std::max(ddx,-ddy))+1;
            if (cost>request.maximum_steps-steps) return false;
            steps+=cost;int error=ddx+ddy;
            for (;;) {
                const auto offset=(std::size_t(y0)*std::size_t(w)+std::size_t(x0))*4;
                std::copy(request.color.begin(),request.color.end(),rgba.begin()+std::ptrdiff_t(offset));
                if (x0==x1 && y0==y1) break;
                const int twice=2*error;if (twice>=ddy) {error+=ddy;x0+=sx;}if (twice<=ddx) {error+=ddx;y0+=sy;}
            }
            return true;
        };
        // Evaluate the control polygon after the complete path and view
        // transforms. Large shear or non-uniform scaling must not make an
        // apparently short source curve visibly polygonal in the output.
        const auto projected_length=[&](Point a,Point b) {
            const auto dx=b.x-a.x,dy=b.y-a.y;const auto& t=request.transform;
            return std::hypot((t.m11*dx+t.m21*dy)*request.scale_x*w/request.view_width,
                              (t.m12*dx+t.m22*dy)*request.scale_y*h/request.view_height);
        };
        const auto subdivisions=[&](double length) {
            const auto projected=length/4.;
            return !std::isfinite(projected) ? 256 : int(std::clamp(std::ceil(projected),1.,256.));
        };
        for (const auto& path:request.path.paths) {
            Point current{},start{};bool open=false;
            for (const auto& command:path.commands) {
                bool okay=true;
                std::visit([&](const auto& item) {
                    using T=std::decay_t<decltype(item)>;
                    if constexpr (std::is_same_v<T,MoveTo>) {current=start=item.point;open=true;}
                    else if constexpr (std::is_same_v<T,LineTo>) {
                        if (open) okay=line(current,item.point);current=item.point;
                    } else if constexpr (std::is_same_v<T,QuadraticTo>) {
                        if (open) {
                            const auto from=current;const auto n=subdivisions(projected_length(from,item.control)+
                                projected_length(item.control,item.end));
                            for (int i=1;i<=n && okay;++i) {
                                const auto t=double(i)/n,u=1-t;
                                Point next{u*u*from.x+2*u*t*item.control.x+t*t*item.end.x,
                                           u*u*from.y+2*u*t*item.control.y+t*t*item.end.y};
                                okay=line(current,next);current=next;
                            }
                        } current=item.end;
                    } else if constexpr (std::is_same_v<T,CubicTo>) {
                        if (open) {
                            const auto from=current;const auto n=subdivisions(projected_length(from,item.control1)+
                                projected_length(item.control1,item.control2)+projected_length(item.control2,item.end));
                            for (int i=1;i<=n && okay;++i) {
                                const auto t=double(i)/n,u=1-t;
                                Point next{u*u*u*from.x+3*u*u*t*item.control1.x+3*u*t*t*item.control2.x+t*t*t*item.end.x,
                                           u*u*u*from.y+3*u*u*t*item.control1.y+3*u*t*t*item.control2.y+t*t*t*item.end.y};
                                okay=line(current,next);current=next;
                            }
                        } current=item.end;
                    } else if constexpr (std::is_same_v<T,ClosePath>) {
                        if (open) okay=line(current,start);current=start;open=false;
                    }
                },command);
                if (!okay) return std::unexpected("Work path overlay exceeds the viewport work budget");
            }
        }
        return rgba;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to display the work path");}
}
} // namespace congregation::native
