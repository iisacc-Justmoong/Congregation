#include <Print/PrintResources.h>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace { void check(bool value,const char* error) { if (!value) throw std::runtime_error(error); } }
int main(int argc,char** argv) try {
    check(argc==2,"Expected the explicit resource directory");
    const auto resources=load_print_resources(argv[1]);
    check(resources && resources->defaults.profile_name=="print-srgb.icc" &&
          resources->defaults.maximum_pixels>0 && resources->profile_bytes.size()>128,
          "Cannot load the detached print resources");
    check(!load_print_resources({}),"An empty directory was accepted");
    check(!load_print_resources("relative"),"An implicit current-directory resource was accepted");
    check(!load_print_resources(std::filesystem::path(argv[1])/"missing"),"Missing resources were accepted");
    std::cout << "PRINT_RESOURCES_OK\n";return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
