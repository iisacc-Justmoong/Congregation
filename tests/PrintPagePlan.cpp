#include <Print/PrintPagePlan.h>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace congregation::native;
namespace {
void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
bool close(double first,double second) { return std::abs(first-second)<1e-8; }
}
int main() try {
    const PrintPagePlanRequest initial{{400,300},{2,1},{210,297},{10,20,10,20},
        ii::print::Orientation::portrait,ii::print::Scaling::fit,100,std::nullopt};
    auto ticket=plan_print_page(initial);
    check(ticket && ticket->copies==1 && ticket->pages.size()==1 && ticket->rows==1 && ticket->columns==1,
          "Fit planning did not produce one page and one copy");
    auto layout=ii::print::layout(*ticket);
    check(layout.error==ii::print::Error::none && layout.sheets.size()==1 &&
          close(layout.sheets[0].placements[0].width,190) &&
          close(layout.sheets[0].placements[0].height,71.25),
          "Fit planning ignored the image's physical pixel aspect ratio");
    auto absolute=initial;
    absolute.paper={297,210};absolute.margins={3,4,5,6};
    absolute.orientation=ii::print::Orientation::landscape;
    absolute.scaling=ii::print::Scaling::percent;absolute.percent=50;
    absolute.physical_image_mm=ii::print::Size{160,60};
    ticket=plan_print_page(absolute);
    check(ticket && ticket->copies==1,"An explicit physical page was rejected");
    layout=ii::print::layout(*ticket);
    check(layout.error==ii::print::Error::none && close(layout.paper.width,297) &&
          close(layout.paper.height,210) && close(layout.sheets[0].placements[0].width,80) &&
          close(layout.sheets[0].placements[0].height,30),
          "Explicit physical size or device orientation changed");
    auto invalid=absolute;invalid.physical_image_mm.reset();
    check(!plan_print_page(invalid),"Percent sizing invented a missing physical size");
    invalid=absolute;invalid.scaling=ii::print::Scaling::actual;invalid.physical_image_mm.reset();
    check(!plan_print_page(invalid),"Actual sizing invented a missing resolution");
    invalid=absolute;invalid.physical_image_mm=ii::print::Size{80,80};
    check(!plan_print_page(invalid),"Physical dimensions distorted the document aspect ratio");
    invalid=initial;invalid.pixel_aspect.denominator=0;
    check(!plan_print_page(invalid),"An invalid pixel aspect ratio was accepted");
    invalid=initial;invalid.extent.width=0;
    check(!plan_print_page(invalid),"An empty image was accepted");
    invalid=initial;invalid.paper={297,210};
    check(!plan_print_page(invalid),"Mismatched paper orientation was silently rotated");
    invalid=initial;invalid.margins.left=std::numeric_limits<double>::infinity();
    check(!plan_print_page(invalid),"A nonfinite margin was accepted");
    invalid=absolute;invalid.percent=0;
    check(!plan_print_page(invalid),"A nonpositive percentage was accepted");
    check(initial.extent.width==400 && initial.pixel_aspect.numerator==2,
          "Planning changed caller-owned input");
    std::cout << "PRINT_PAGE_PLAN_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
