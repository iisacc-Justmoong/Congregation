#include "Artwork.h"

#include <iiFileProvider>
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <system_error>
#include <utility>
#include <vector>

namespace congregation::native {
namespace fs = std::filesystem;

bool Artwork::save_copy(const fs::path& destination, SaveCopyFormat format, std::vector<std::string>* warnings)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before saving a copy");
    if (destination.empty() || !destination.is_absolute())
        return fail("Choose an absolute destination for the copy");
    try {
        const auto requested = save_copy_format_for_path(destination);
        if (!requested || *requested != format) return fail("The copy format does not match its filename");

        std::error_code error;
        const auto status = fs::symlink_status(destination, error);
        if (error && error != std::errc::no_such_file_or_directory)
            return fail("Cannot inspect the copy destination");
        if (!error && fs::exists(status) && !fs::is_regular_file(status))
            return fail("The copy destination must be a regular file path");
        const bool destination_exists = !error && fs::exists(status);
        error.clear();
        const auto normalized = fs::weakly_canonical(destination, error);
        if (error) return fail("Cannot resolve the copy destination");
        for (const auto& protected_path : {source_, recovery_, opened_source_}) {
            if (protected_path.empty()) continue;
            error.clear();
            const auto protected_normalized = fs::weakly_canonical(protected_path, error);
            if (error) return fail("Cannot verify the source or working file");
            if (normalized == protected_normalized)
                return fail("Choose a different path from the source and working file");
            if (!destination_exists) continue;
            error.clear();
            const bool protected_exists = fs::exists(protected_path, error);
            if (error && error != std::errc::no_such_file_or_directory)
                return fail("Cannot inspect the source or working file");
            if (!protected_exists) continue;
            error.clear();
            if (fs::equivalent(destination, protected_path, error) && !error)
                return fail("The copy destination aliases the source or working file");
            if (error && error != std::errc::no_such_file_or_directory)
                return fail("Cannot verify whether the copy aliases a protected file: " + error.message());
        }
        std::vector<std::uint8_t> bytes;
        std::vector<std::string> encoder_warnings;
        if (format == SaveCopyFormat::native) {
            auto encoded=iiSharedCanvas::encodeIisc(draft_);
            if (!encoded.ok()) return fail("Cannot encode the canonical document");
            bytes=std::move(encoded.bytes);
        } else {
            iiSharedCanvas::MediaBytesResult encoded;
            if (format == SaveCopyFormat::psd) {
                encoded=iiSharedCanvas::encodePsd(draft_);
            } else {
                const auto codec=save_copy_bitmap_format(format);
                if (codec.empty()) return fail("The copy format is not supported");
                iiSharedCanvas::BitmapExportOptions options;
                options.format=std::string(codec);
                const auto budget=std::size_t(std::min({options.limits.maxPixelsPerFrame,
                    options.limits.maxDecodedBytes/4,std::uint64_t(std::numeric_limits<std::size_t>::max())}));
                if (!iiSharedCanvas::displayPixelExtent(iiSharedCanvas::documentViewRegion(draft_).extent,
                                                         draft_.pixelAspectRatio,budget))
                    return fail("The display extent exceeds the copy format budget");
                auto rendered=draft_.pixelAspectRatio.numerator==draft_.pixelAspectRatio.denominator
                    ? iiSharedCanvas::renderFrame(draft_,0)
                    : iiSharedCanvas::renderDisplayFrame(draft_,0,iiSharedCanvas::RasterSampling::Smooth,budget);
                if (!rendered.ok()) return fail(rendered.message);
                encoded=iiSharedCanvas::encodeBitmap(rendered.pixels,options);
            }
            if (!encoded.ok()) return fail(encoded.result.message.empty() ? "Cannot encode the copy" : encoded.result.message);
            bytes=std::move(encoded.bytes);
            encoder_warnings=std::move(encoded.result.warnings);
        }
        // Encoding is complete before the destination lock and atomic write.
        // The caller receives SDK projection warnings only after publication.
        iiFileProvider::native::writeCompatible(destination,
            {reinterpret_cast<const char*>(bytes.data()), bytes.size()});
        if (warnings) *warnings=std::move(encoder_warnings);
        error_.clear();
        return true;
    } catch (const std::exception& exception) {
        return fail(exception.what());
    }
}
} // namespace congregation::native
