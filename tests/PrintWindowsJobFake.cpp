#include <Print/PrintWindowsJob.h>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
// The explicit fake device is owned by this test. The link-time replacement
// only records a request; no real Win32 device context or service is opened.
struct Device { int submissions=0;bool valid=false,pixels=false;WindowsSubmissionStatus outcome=WindowsSubmissionStatus::accepted; };
namespace congregation::native {
WindowsSubmissionResult submit_windows_raster(const WindowsSubmitRequest& request) noexcept {
    auto& device=*static_cast<Device*>(request.device);++device.submissions;
    device.valid=valid_windows_submission(request);
    const auto& p=request.raster.bgrx;
    device.pixels=p.size()==32 && p[0]==127 && p[1]==127 && p[2]==255 && p[3]==0;
    return {device.outcome,51,device.outcome==WindowsSubmissionStatus::uncertain,"fake device"};
}
}
namespace { void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); } }
int main() try {
    Document document;document.extent={4,2};
    auto pixels=makeRasterLayer(4,2,0xff0044aaU);pixels.pixels[0]=0x80ff0000U;
    document.assets.emplace_back(RasterAsset{"image",std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"layer","Print"},StaticSource{"image"}});
    const auto original=encodeIisc(document);check(original.ok(),"Cannot encode fixture");
    const PrintPagePlanRequest page{{4,2},{1,1},{210,297},{10,10,10,10},
        ii::print::Orientation::portrait,ii::print::Scaling::fit,100,std::nullopt};
    Device device;WindowsPrintMetrics metrics{2100,2970,1900,2770,100,100};
    WindowsOneCopyRequest request{document,0,{{0,0},{4,2}},page,0xffffffffU,8,32,
        &device,metrics,L"Document",true,true,true};
    auto result=execute_windows_one_copy(request);
    check(result.status==WindowsSubmissionStatus::accepted && result.job_id==51 && !result.device_needs_cleanup &&
          device.submissions==1 && device.valid && device.pixels,"One opaque, single-copy image was not submitted");
    check(encodeIisc(document).bytes==original.bytes,"Printing modified the document");
    Device unauthorized;
    { auto invalid=request;invalid.device=&unauthorized;invalid.authorize_submission=false;
      check(execute_windows_one_copy(invalid).status==WindowsSubmissionStatus::invalid && !unauthorized.submissions,
            "An unauthorized job reached the device"); }
    { auto invalid=request;invalid.device=&unauthorized;invalid.one_copy_confirmed=false;
      check(execute_windows_one_copy(invalid).status==WindowsSubmissionStatus::invalid && !unauthorized.submissions,
            "Unconfirmed copy settings reached the device"); }
    { auto invalid=request;invalid.device=&unauthorized;invalid.device_layout_verified=false;
      check(execute_windows_one_copy(invalid).status==WindowsSubmissionStatus::invalid && !unauthorized.submissions,
            "An unverified page layout reached the device"); }
    { auto invalid=request;invalid.device=&unauthorized;invalid.page.pixel_aspect.numerator=2;
      check(execute_windows_one_copy(invalid).status==WindowsSubmissionStatus::invalid && !unauthorized.submissions,
            "A different document aspect ratio reached the device"); }
    { auto invalid=request;invalid.device=&unauthorized;invalid.maximum_raster_bytes=31;
      check(execute_windows_one_copy(invalid).status==WindowsSubmissionStatus::invalid && !unauthorized.submissions,
            "An oversized raster reached the device"); }
    Device uncertain;uncertain.outcome=WindowsSubmissionStatus::uncertain;auto other=request;other.device=&uncertain;
    result=execute_windows_one_copy(other);
    check(result.status==WindowsSubmissionStatus::uncertain && result.job_id==51 && result.device_needs_cleanup &&
          uncertain.submissions==1,"An uncertain job was retried or lost its identity");
    std::cout << "PRINT_WINDOWS_JOB_FAKE_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
