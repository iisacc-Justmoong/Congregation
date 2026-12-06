#include "PrintResources.h"
#include <iiFileProvider>
#include <exception>
#include <utility>

namespace congregation::native {
std::expected<PrintResources,std::string> load_print_resources(const std::filesystem::path& directory) {
    if (!directory.is_absolute()) return std::unexpected("The print resource directory must be absolute");
    try {
        const auto bytes=iiFileProvider::native::File::read(directory/"print-one-copy.json",64U*1024U);
        auto defaults=parse_print_defaults(bytes);
        if (!defaults) return std::unexpected(std::string(defaults.error()));
        // The parser permits only a basename, so this lookup cannot escape the
        // caller-supplied color directory through the configuration value.
        const auto profile=iiFileProvider::native::File::read(directory/"color"/defaults->profile_name,4U*1024U*1024U);
        if (profile.empty()) return std::unexpected("The print profile resource is empty");
        return PrintResources{std::move(*defaults),
            std::vector<std::uint8_t>(profile.begin(),profile.end())};
    } catch (const std::exception&) {
        return std::unexpected("Cannot read the print configuration or profile resource");
    }
}
} // namespace congregation::native
