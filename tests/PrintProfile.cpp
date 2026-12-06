#include <Print/PrintProfile.h>
#include <iiFileProvider>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

using namespace congregation::native;
namespace {
void check(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
std::vector<std::uint8_t> read(const char* path) {
    std::ifstream file(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(file),{}};
}
}
int main(int argc,char** argv) try {
    check(argc==3,"Two explicit sRGB fixtures are required");
    auto bytes=read(argv[1]);auto newer=read(argv[2]);
    check(!bytes.empty() && !newer.empty(),"Cannot read sRGB fixtures");
    constexpr auto digest="224ca87021706fbf04a06c748f8e050c6966a0bb62f04d8bd27efc1912392c2d";
    constexpr auto new_digest="b2123b746cba32fc5e3acdcc518f416c3189cf7a6d63e902732b2d8dcd69061d";
    PrintProfileRequest request{bytes,"trusted-srgb",digest,bytes.size()};
    const auto verified=verify_print_profile(request);
    check(verified && verified->sha256()==digest && std::ranges::equal(verified->bytes(),bytes) &&
          verified->version()>=2 && verified->version()<3,
          "The trusted v2 sRGB profile was not parsed and retained");
    const auto old_byte=verified->bytes()[0];bytes[0]^=1;
    check(verified->bytes()[0]==old_byte,"The verified profile did not own its bytes");
    check(!verify_print_profile({bytes,"trusted-srgb",digest,bytes.size()}),"A changed profile passed its trusted identity");
    const auto malformed_hash=iiFileProvider::native::sha256({reinterpret_cast<const char*>(bytes.data()),bytes.size()});
    check(!verify_print_profile({bytes,"trusted-srgb",malformed_hash,bytes.size()}),
          "A malformed profile passed the color parser despite a matching digest");
    check(!verify_print_profile({newer,"trusted-srgb",new_digest,newer.size()-1}),"The byte budget was ignored");
    const auto v4=verify_print_profile({newer,"trusted-srgb-v4",new_digest,newer.size()});
    check(v4 && v4->version()>=4 && v4->version()<5,"The trusted v4 sRGB profile was not accepted");
    check(!verify_print_profile({newer,"",new_digest,newer.size()}),"An empty profile identity was accepted");
    std::cout << "PRINT_PROFILE_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
