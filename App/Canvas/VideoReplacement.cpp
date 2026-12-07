#include "VideoReplacement.h"
#if CONGREGATION_VIDEO_IMPORT
#include "VideoDecoder.h"
#endif
#include <iiFileProvider>
#include <algorithm>
#include <limits>
#include <new>

namespace congregation::native {
using namespace iiSharedCanvas;
std::expected<VideoReplacementResult,std::string> prepare_video_replacement(VideoReplacementRequest request)
{
    try {
        auto selection=plan_video_import_selection(std::move(request.paths));
        if (!selection) return std::unexpected(selection.error());
        for (const auto& path:selection->paths)
            if (!path.is_absolute()) return std::unexpected("Choose absolute source paths");
        VideoReplacementResult result;
        if (selection->kind==VideoImportSelectionKind::video) {
#if CONGREGATION_VIDEO_IMPORT
            const auto bytes=iiFileProvider::native::File::read(selection->paths.front(),request.video.limits.maxInputBytes);
            VideoDecoder decoder;
            auto decoded=decodeVideoAsset({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()},
                                          decoder,"replacement-video",request.video);
            if (!decoded.ok()) return std::unexpected(decoded.result.message);
            result.asset=std::move(decoded.asset);result.warnings=std::move(decoded.result.warnings);
#else
            return std::unexpected("Video import is unavailable in this build");
#endif
        } else {
            if (!request.image_frame_rate.numerator || !request.image_frame_rate.denominator ||
                selection->paths.size()>request.video.limits.maxFrames)
                return std::unexpected("Invalid image sequence timing or frame budget");
            result.asset.id="replacement-video";result.asset.frameRate=request.image_frame_rate;
            result.asset.frames.reserve(selection->paths.size());
            std::uint64_t input=0,decoded=0;
            int width=0,height=0;
            for (const auto& path:selection->paths) {
                if (request.video.cancelled && request.video.cancelled()) return std::unexpected("Video replacement canceled");
                if (input>=request.images.limits.maxInputBytes || decoded>=request.images.limits.maxDecodedBytes)
                    return std::unexpected("Image sequence exceeds its work budget");
                const auto remainingInput=request.images.limits.maxInputBytes-input;
                const auto bytes=iiFileProvider::native::File::read(path,remainingInput);input+=bytes.size();
                auto options=request.images;options.limits.maxInputBytes=remainingInput;
                options.limits.maxDecodedBytes-=decoded;
                auto extension=image_sequence_path_text(path.extension());
                options.format=extension.empty() ? std::string{} : extension.substr(1);
                auto image=decodeBitmap({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()},options);
                if (!image.ok()) return std::unexpected(image.result.message);
                auto& pixels=image.asset.pixels;
                if (pixels.width<=0 || pixels.height<=0 ||
                    std::uint64_t(pixels.width)*pixels.height!=pixels.pixels.size())
                    return std::unexpected("Image sequence contains an invalid frame");
                if (result.asset.frames.empty()) {width=pixels.width;height=pixels.height;}
                else if (width!=pixels.width || height!=pixels.height)
                    return std::unexpected("Image sequence frames must have matching dimensions");
                const auto used=std::uint64_t(pixels.pixels.size())*sizeof(std::uint32_t);
                if (used>request.images.limits.maxDecodedBytes-decoded)
                    return std::unexpected("Image sequence exceeds its decoded byte budget");
                decoded+=used;
                for (auto& warning:image.result.warnings)
                    if (std::ranges::find(result.warnings,warning)==result.warnings.end()) result.warnings.push_back(std::move(warning));
                result.asset.frames.push_back(std::move(pixels));
            }
        }
        return result;
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to replace the video source");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}
} // namespace congregation::native
