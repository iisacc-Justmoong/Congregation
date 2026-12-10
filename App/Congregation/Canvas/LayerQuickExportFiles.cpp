#include "LayerQuickExportFiles.h"
#include <iiFileProvider>
#include <algorithm>
#include <cstdint>
#include <system_error>
#include <unordered_set>

namespace congregation::native {
namespace {
namespace fs = std::filesystem;

// ASCII folding is deliberately independent of the process locale so the
// same sequence of labels receives the same portable names on every desktop.
[[nodiscard]] std::string folded(std::string value)
{
    for (char& c : value) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return value;
}

// Preserve UTF-8 bytes while removing path separators and Windows-reserved
// characters. The bound leaves space for a suffix and extension on common
// filesystems; truncation never ends within a UTF-8 continuation sequence.
[[nodiscard]] std::string safe_stem(std::string value)
{
    for (char& c : value) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 32 || c == '/' || c == '\\' || c == '<' || c == '>' ||
            c == ':' || c == '"' || c == '|' || c == '?' || c == '*') c = '_';
    }
    while (!value.empty() && (value.back() == ' ' || value.back() == '.')) value.pop_back();
    while (!value.empty() && value.front() == ' ') value.erase(value.begin());
    constexpr std::size_t maximum = 120;
    if (value.size() > maximum) {
        auto end = maximum;
        while (end && (static_cast<unsigned char>(value[end]) & 0xc0U) == 0x80U) --end;
        value.resize(end);
        while (!value.empty() && (value.back() == ' ' || value.back() == '.')) value.pop_back();
    }
    if (value.empty()) value = "Layer";
    auto prefix = folded(value.substr(0, value.find('.')));
    const bool numbered = prefix.size() == 4 && (prefix.starts_with("com") || prefix.starts_with("lpt")) &&
                          prefix[3] >= '1' && prefix[3] <= '9';
    if (prefix == "con" || prefix == "prn" || prefix == "aux" || prefix == "nul" || numbered)
        value.insert(value.begin(), '_');
    return value;
}
} // namespace

QuickExportPublication publish_quick_export(
    const std::filesystem::path& directory, std::span<const QuickExportImage> images)
{
    QuickExportPublication result;
    if (directory.empty() || !directory.is_absolute() || images.empty()) {
        result.error = "Choose an absolute export directory and at least one image";
        return result;
    }
    try {
        std::error_code error;
        const auto status = fs::symlink_status(directory, error);
        if (error || fs::is_symlink(status) || !fs::is_directory(status)) {
            result.error = "The export destination is not an accessible directory";
            return result;
        }
        std::vector<fs::path> destinations;
        destinations.reserve(images.size());
        std::unordered_set<std::string> names;
        for (const auto& image : images) {
            if (image.bytes.empty()) {
                result.error = "An encoded export is empty";
                return result;
            }
            const auto stem = safe_stem(image.label);
            std::string name = stem + ".jpg";
            for (std::size_t suffix = 2; !names.insert(folded(name)).second; ++suffix)
                name = stem + "-" + std::to_string(suffix) + ".jpg";
            auto path = directory / fs::u8path(name);
            error.clear();
            const auto existing = fs::symlink_status(path, error);
            if ((error && error != std::errc::no_such_file_or_directory) ||
                (!error && (fs::exists(existing) || fs::is_symlink(existing)))) {
                result.error = "An export destination already exists or cannot be inspected: " + name;
                return result;
            }
            destinations.push_back(std::move(path));
        }
        result.written.reserve(images.size());
        for (std::size_t i = 0; i < images.size(); ++i) {
            const auto& bytes = images[i].bytes;
            iiFileProvider::native::File::create(destinations[i],
                {reinterpret_cast<const char*>(bytes.data()), bytes.size()});
            result.written.push_back(destinations[i]);
        }
    } catch (const std::exception& exception) {
        result.error = exception.what();
    }
    return result;
}

} // namespace congregation::native
