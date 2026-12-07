#include <Application/ScannedPhotoPolicy.h>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

using namespace congregation::native;
namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
std::string changed(std::string source,std::string_view old,std::string_view value) {
    const auto at=source.find(old);require(at!=std::string::npos,"policy fixture text is missing");
    source.replace(at,old.size(),value);return source;
}
}
int main(int argc,char** argv) try {
    require(argc==2,"explicit policy resource required");
    std::ifstream file(argv[1],std::ios::binary);std::string bytes{std::istreambuf_iterator<char>(file),{}};
    const auto policy=parse_scanned_photo_policy(bytes);
    require(policy && policy->background_tolerance==.08 && policy->minimum_rectangularity==.7 &&
            policy->minimum_component_pixels==8 && policy->maximum_pixels==16777216 &&
            policy->maximum_photos==64 && policy->maximum_render_bytes==67108864,
            "the replaceable scan policy was not parsed correctly");
    require(!parse_scanned_photo_policy(changed(bytes,"\"version\": 1","\"version\": 2")),"unknown version accepted");
    require(!parse_scanned_photo_policy(changed(bytes,"\"minimum_rectangularity\": 0.7","\"minimum_rectangularity\": 1.1")),
            "invalid rectangularity accepted");
    require(!parse_scanned_photo_policy(changed(bytes,"\"maximum_render_bytes\": 67108864","\"maximum_render_bytes\": 1")),
            "inconsistent render budget accepted");
    require(!parse_scanned_photo_policy(changed(bytes,"\"maximum_photos\": 64","\"maximum_photos\": 0")),
            "unbounded or empty photo allowance accepted");
    require(!parse_scanned_photo_policy(changed(bytes,"\"background_tolerance\": 0.08","\"background_tolerance\": -0.1")),
            "negative tolerance accepted");
    require(!parse_scanned_photo_policy("{broken"),"malformed policy accepted");
    std::cout << "SCANNED_PHOTO_POLICY_OK\n";return 0;
} catch(const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }
