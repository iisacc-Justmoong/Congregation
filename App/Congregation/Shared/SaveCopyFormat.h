#pragma once
#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace congregation::native {
// The format is explicit so the legacy one-argument save-copy API remains
// native-only. Raster formats are first-frame projections; PSD uses the SDK's
// layer projection. No value owns storage or accesses the filesystem.
enum class SaveCopyFormat { native, png, jpeg, bmp, tga, webp, tiff, psd };

// Resolve a caller-supplied ASCII format name. JPEG and TIFF aliases are
// accepted; unknown values produce no choice and cause no external effect.
[[nodiscard]] inline std::optional<SaveCopyFormat> save_copy_format_from_name(std::string_view name)
{
    if (name=="native" || name=="iisc") return SaveCopyFormat::native;
    if (name=="png") return SaveCopyFormat::png;
    if (name=="jpeg" || name=="jpg") return SaveCopyFormat::jpeg;
    if (name=="bmp") return SaveCopyFormat::bmp;
    if (name=="tga") return SaveCopyFormat::tga;
    if (name=="webp") return SaveCopyFormat::webp;
    if (name=="tiff" || name=="tif") return SaveCopyFormat::tiff;
    if (name=="psd") return SaveCopyFormat::psd;
    return std::nullopt;
}

// Derive a choice from the filename selected by the user, without opening it.
// An extensionless destination denotes the existing native-copy behavior.
[[nodiscard]] inline std::optional<SaveCopyFormat> save_copy_format_for_path(const std::filesystem::path& path)
{
    auto extension=path.extension().string();
    if (extension.empty()) return SaveCopyFormat::native;
    if (extension.front()!='.') return std::nullopt;
    extension.erase(0,1);
    std::ranges::transform(extension,extension.begin(),[](unsigned char c) {
        return static_cast<char>(c>='A' && c<='Z' ? c+('a'-'A') : c);
    });
    if (extension=="native") return std::nullopt;
    return save_copy_format_from_name(extension);
}

// Return the SDK bitmap encoder's stable format name, or no name for native
// documents and PSD, which have dedicated encoders.
[[nodiscard]] constexpr std::string_view save_copy_bitmap_format(SaveCopyFormat format) noexcept
{
    switch (format) {
    case SaveCopyFormat::png:return "png";
    case SaveCopyFormat::jpeg:return "jpeg";
    case SaveCopyFormat::bmp:return "bmp";
    case SaveCopyFormat::tga:return "tga";
    case SaveCopyFormat::webp:return "webp";
    case SaveCopyFormat::tiff:return "tiff";
    default:return {};
    }
}
} // namespace congregation::native
