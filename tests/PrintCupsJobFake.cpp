#include <Print/PrintCupsJob.h>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <type_traits>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
static_assert(!std::is_default_constructible_v<VerifiedPrintProfile>,"A verified profile must come from validation");
// The caller-owned fake is only data. This link-time replacement records the
// request without invoking CUPS, a service, a printer or the filesystem.
struct Device { int submissions=0;bool copies=false,pdf=false;CupsSubmissionStatus outcome=CupsSubmissionStatus::accepted; };
namespace congregation::native {
CupsSubmissionResult submit_cups_pdf(const CupsSubmitRequest& request) noexcept {
    auto& device=*static_cast<Device*>(request.connection);++device.submissions;
    const auto prepared=prepare_cups_submission(request);
    device.copies=prepared && std::ranges::any_of(*prepared,[](const auto& x) { return x.name=="copies" && x.value=="1"; });
    device.pdf=request.pdf.size()>8 && std::equal(request.pdf.begin(),request.pdf.begin()+5,"%PDF-");
    return {device.outcome,77,"fake device"};
}
}
namespace { void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); } }
int main(int argc,char** argv) try {
    check(argc==2,"Missing explicit sRGB fixture");
    std::ifstream stream(argv[1],std::ios::binary);
    const std::vector<std::uint8_t> profile{std::istreambuf_iterator<char>(stream),{}};
    check(!profile.empty(),"Cannot read explicit sRGB fixture");
    constexpr auto digest="224ca87021706fbf04a06c748f8e050c6966a0bb62f04d8bd27efc1912392c2d";
    const auto verified=verify_print_profile({profile,"trusted-srgb",digest,profile.size()});
    check(bool(verified),"Cannot verify the explicit sRGB fixture");
    Document document;document.extent={4,2};
    auto pixels=makeRasterLayer(4,2,0xff0044aaU);pixels.pixels[0]=0x80ff0000U;
    document.assets.emplace_back(RasterAsset{"image",std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"layer","Print"},StaticSource{"image"}});
    const auto original=encodeIisc(document);check(original.ok(),"Cannot encode fixture");
    const PrintPagePlanRequest page{{4,2},{1,1},{210,297},{10,10,10,10},
        ii::print::Orientation::portrait,ii::print::Scaling::fit,100,std::nullopt};
    Device device;int destination=1,information=2;
    const std::vector<CupsOption> options{{"media","iso_a4_210x297mm"},{"copies","9"}};
    CupsOneCopyRequest request{document,0,{{0,0},{4,2}},page,0xffffffffU,8,1U<<20,&*verified,
        &device,&destination,&information,options,"Document",true,true};
    auto result=execute_cups_one_copy(request);
    check(result.status==CupsSubmissionStatus::accepted && result.job_id==77 && device.submissions==1 &&
          device.copies && device.pdf,"A prepared one-copy document was not submitted exactly once");
    check(encodeIisc(document).bytes==original.bytes && options[1].value=="9",
          "Printing modified the document or saved device settings");
    Device unauthorized;
    { auto invalid=request;invalid.connection=&unauthorized;invalid.authorize_submission=false;
      check(execute_cups_one_copy(invalid).status==CupsSubmissionStatus::invalid && unauthorized.submissions==0,
            "An unauthorized job reached the device"); }
    { auto invalid=request;invalid.connection=&unauthorized;invalid.device_layout_verified=false;
      check(execute_cups_one_copy(invalid).status==CupsSubmissionStatus::invalid && unauthorized.submissions==0,
            "An unverified page layout reached the device"); }
    { auto invalid=request;invalid.connection=&unauthorized;invalid.page.pixel_aspect.numerator=2;
      check(execute_cups_one_copy(invalid).status==CupsSubmissionStatus::invalid && unauthorized.submissions==0,
            "A different document aspect ratio reached the device"); }
    { auto invalid=request;invalid.connection=&unauthorized;invalid.maximum_pixels=7;
      check(execute_cups_one_copy(invalid).status==CupsSubmissionStatus::invalid && unauthorized.submissions==0,
            "An oversized render reached the device"); }
    { auto invalid=request;invalid.connection=&unauthorized;invalid.verified_srgb_profile=nullptr;
      check(execute_cups_one_copy(invalid).status==CupsSubmissionStatus::invalid && unauthorized.submissions==0,
            "A missing profile reached the device"); }
    { auto altered=profile;altered.back()^=1;
      check(!verify_print_profile({altered,"trusted-srgb",digest,altered.size()}) && unauthorized.submissions==0,
            "A profile without the trusted identity reached the device"); }
    { const std::vector<CupsOption> duplicates{{"copies","1"},{"Copies","2"}};
      auto invalid=request;invalid.connection=&unauthorized;invalid.options=duplicates;
      check(execute_cups_one_copy(invalid).status==CupsSubmissionStatus::invalid && unauthorized.submissions==0,
            "Conflicting device options reached the device"); }
    Device uncertain;uncertain.outcome=CupsSubmissionStatus::uncertain;auto other=request;other.connection=&uncertain;
    result=execute_cups_one_copy(other);
    check(result.status==CupsSubmissionStatus::uncertain && result.job_id==77 && uncertain.submissions==1,
          "An uncertain device result was retried or lost its identity");
    std::cout << "PRINT_CUPS_JOB_FAKE_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
