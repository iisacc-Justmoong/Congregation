#include <Print/PrintDefaults.h>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

using namespace congregation::native;
namespace {
void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
std::string changed(std::string input,std::string_view from,std::string_view to) {
    const auto at=input.find(from);check(at!=std::string::npos,"The test fixture changed unexpectedly");
    input.replace(at,from.size(),to);return input;
}
}
int main(int argc,char** argv) try {
    check(argc==2,"The defaults resource must be supplied explicitly");
    std::ifstream file(argv[1],std::ios::binary);const std::string bytes{std::istreambuf_iterator<char>(file),{}};
    const auto defaults=parse_print_defaults(bytes);
    check(defaults && defaults->scaling==ii::print::Scaling::fit && defaults->percent==100 &&
          defaults->opaque_matte_argb==0xffffffffU && defaults->maximum_pixels==16777216 &&
          defaults->maximum_raster_bytes==67108864 && defaults->timeout_ms==10000 &&
          defaults->profile_name=="print-srgb.icc" && defaults->profile_sha256.size()==64,
          "The explicit default resource was not interpreted correctly");
    check(!parse_print_defaults(changed(bytes,"print-srgb.icc","../other.icc")),"A profile path escaped the resource directory");
    check(!parse_print_defaults(changed(bytes,"\"timeout_ms\": 10000","\"timeout_ms\": 0")),"An unbounded device timeout was accepted");
    check(!parse_print_defaults(changed(bytes,"\"maximum_raster_bytes\": 67108864","\"maximum_raster_bytes\": 1")),
          "An inconsistent raster budget was accepted");
    check(!parse_print_defaults(changed(bytes,"\"matte_argb\": 4294967295","\"matte_argb\": 0")),"A transparent print matte was accepted");
    check(!parse_print_defaults(changed(bytes,"224ca870","x24ca870")),"An invalid profile identity was accepted");
    check(!parse_print_defaults(changed(bytes,"\"version\": 1","\"version\": 2")),"An unknown settings version was accepted");
    check(!parse_print_defaults("{broken"),"Malformed JSON was accepted");
    std::cout << "PRINT_DEFAULTS_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
