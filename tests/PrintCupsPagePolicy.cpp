#include <Print/PrintCupsPagePolicy.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace {
void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
bool close(double a,double b) { return std::abs(a-b)<1e-9; }
}
int main() try {
    const CupsMediaSnapshot media{"iso_a4_210x297mm",21000,29700,100,200,300,400};
    const CupsMediaSnapshot duplex{"iso_a4_210x297mm",21000,29700,500,600,700,800};
    CupsJobDefaults defaults;
    std::vector<CupsOption> options{{"copies","9"},{"media","iso_a4_210x297mm"},
        {"print-quality","4"},{"print-scaling","auto"}};
    const auto run=[&](const CupsJobDefaults& d,const std::vector<CupsOption>& o,const CupsMediaSnapshot* m=nullptr,int fallback=3) {
        return plan_cups_page_policy({media,m,d,o,fallback,"one-sided"});
    };
    auto result=run(defaults,options);
    check(result && result->orientation==ii::print::Orientation::portrait &&
          close(result->paper.width,210) && close(result->paper.height,297) &&
          close(result->margins.left,1) && close(result->margins.top,2) &&
          close(result->margins.right,3) && close(result->margins.bottom,4),
          "The selected portrait media was not preserved");
    check(std::ranges::any_of(result->options,[](const auto& x) { return x.name=="print-scaling" && x.value=="none"; }) &&
          options.back().value=="auto" && options[0].value=="9",
          "PDF scaling normalization changed the saved settings");
    check(std::ranges::any_of(result->options,[](const auto& x) { return x.name=="orientation-requested" && x.value=="3"; }) &&
          std::ranges::any_of(result->options,[](const auto& x) { return x.name=="sides" && x.value=="one-sided"; }) &&
          std::ranges::any_of(result->options,[](const auto& x) { return x.name=="number-up" && x.value=="1"; }),
          "Resolved defaults were not frozen into the submitted job");
    auto without_media=options;without_media.erase(without_media.begin()+1);
    const auto frozen_media=run(defaults,without_media);
    check(frozen_media && std::ranges::any_of(frozen_media->options,[](const auto& x) {
          return x.name=="media" && x.value=="iso_a4_210x297mm"; }),
          "The selected default media was not frozen into the job");
    defaults.orientation_requested=4;defaults.number_up=1;defaults.sides="two-sided-long-edge";
    defaults.print_scaling="auto";defaults.job_sheets={"none","none"};
    result=run(defaults,options,&duplex);
    check(result && result->orientation==ii::print::Orientation::landscape &&
          close(result->paper.width,297) && close(result->paper.height,210) &&
          close(result->margins.left,8) && close(result->margins.top,5) &&
          close(result->margins.right,6) && close(result->margins.bottom,7),
          "Landscape duplex geometry lost its oriented margins");
    check(!run(defaults,options),"Duplex settings silently used one-sided margins");
    auto overridden=options;overridden.push_back({"orientation-requested","3"});overridden.push_back({"sides","one-sided"});
    result=run(defaults,overridden);
    check(result && result->orientation==ii::print::Orientation::portrait && close(result->margins.left,1),
          "User settings did not override device defaults");
    auto conflict=overridden;conflict.push_back({"landscape","true"});
    check(!run(defaults,conflict),"Conflicting orientation settings were accepted");
    auto bad=options;bad.push_back({"number-up","2"});
    check(!run(defaults,bad,&duplex),"An unsupported page imposition was accepted");
    bad=options;bad.back().value="fill";
    check(!run(defaults,bad,&duplex),"An unsupported print scaling mode was accepted");
    bad=options;bad.push_back({"Copies","2"});
    check(!run(defaults,bad,&duplex),"Case-variant duplicate settings were accepted");
    auto banners=defaults;banners.job_sheets={"standard"};
    check(!run(banners,options,&duplex),"An extra banner sheet was silently printed");
    auto mismatched=duplex;mismatched.width=21590;
    check(!run(defaults,options,&mismatched),"Duplex geometry for another paper was accepted");
    check(!run(CupsJobDefaults{},options,nullptr,9),"An invalid fallback orientation was accepted");
    std::cout << "PRINT_CUPS_PAGE_POLICY_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
