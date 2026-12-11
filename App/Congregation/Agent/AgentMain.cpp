#include "MaskAgent.h"
#include "Canvas/Artwork.h"
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {
// A headless process owns exactly one isolated agent session. The caller
// supplies its existing temporary root. Diagnostics never share stdout with
// the JSON-line protocol, and no window or GUI event loop is created.
int run_agent(const std::vector<std::string>& arguments) {
    if (arguments.size() == 2 && arguments[1] == "--help") {
        std::cout << "Usage: CongregationAgent --mask-agent --mask-agent-root DIRECTORY\n";
        return 0;
    }
    if (arguments.size() != 4 || arguments[1] != "--mask-agent" || arguments[2] != "--mask-agent-root") {
        std::cerr << "Usage: CongregationAgent --mask-agent --mask-agent-root DIRECTORY\n";
        return 2;
    }
    try {
        const auto root=congregation::native::native_path(arguments[3]);
        if (!std::filesystem::is_directory(root)) {
            std::cerr << "The agent temporary root must be an existing directory\n";
            return 2;
        }
        return congregation::native::serve_mask_agent(std::cin,std::cout,root) ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "CongregationAgent: " << error.what() << '\n';
        return 1;
    }
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> arguments;
    for (int i=0;i<argc;++i) {
        const auto value=std::filesystem::path(argv[i]).u8string();
        arguments.emplace_back(value.begin(),value.end());
    }
    return run_agent(arguments);
}
#else
int main(int argc, char** argv) {
    return run_agent(std::vector<std::string>(argv,argv+argc));
}
#endif
