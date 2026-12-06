#include <Print/PrintWindowsSubmit.h>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace { void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); } }
int main() try {
    int handle=1;
    WindowsPrintRaster raster{{2,1},{0,0,255,0,255,0,0,0},{0,0,300,400},{0,0,750,1500},true};
    WindowsSubmitRequest request{&handle,L"One copy",raster,{1000,2000,800,1600,100,200},true};
    check(valid_windows_submission(request),"A valid one-copy device snapshot was rejected");
    auto invalid=request;invalid.one_copy_confirmed=false;
    check(!valid_windows_submission(invalid),"Unverified copy settings were accepted");
    auto bad_clip=request;bad_clip.metrics.printable_width=100;
    check(!valid_windows_submission(bad_clip),"A clip outside the printer was accepted");
    auto no_device=request;no_device.device=nullptr;
    check(!valid_windows_submission(no_device),"An implicit printer was accepted");
    auto no_title=request;no_title.title=L"";
    check(!valid_windows_submission(no_title),"A missing print job title was accepted");
    std::cout << "PRINT_WINDOWS_PREFLIGHT_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
