#include "OpenAsCodec.h"

#include <iiFileProvider>
#include <algorithm>
#include <cctype>
#include <exception>
#include <ranges>
#include <span>
#include <utility>

namespace congregation::native {
namespace {
std::string utf8_path(const std::filesystem::path& path) {
    const auto value=path.generic_u8string();
    return {reinterpret_cast<const char*>(value.data()),value.size()};
}
std::string normalized(std::string_view format) {
    std::string value(format);
    std::ranges::transform(value,value.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    if(value=="jpg") value="jpeg";
    if(value=="tif") value="tiff";
    return value;
}
}

std::expected<DecodedOpenAs,std::string> decode_open_as(const std::filesystem::path& path,std::string_view requested)
{
    using namespace iiSharedCanvas;
    try {
        if(path.empty() || !path.is_absolute()) return std::unexpected("Choose an absolute source path");
        const auto format=normalized(requested);
        if(format.empty()) return std::unexpected("Choose an explicit document format");
        // Access through the file provider before asking the native document
        // reader to open the supplied path; no extension-based dispatch occurs.
        const auto readable=iiFileProvider::native::File::openRead(path);
        if(!readable) return std::unexpected("The source file cannot be opened");
        if(format=="iisc") {
            Document document;
            const auto decoded=DocumentFile::readSnapshot(utf8_path(path),document);
            if(!decoded.ok()) return std::unexpected(decoded.message.empty()?"The source is not a native canvas":decoded.message);
            if(document.canvasMode==CanvasMode::Infinite) return std::unexpected("Infinite canvas documents are not supported");
            return DecodedOpenAs{std::move(document),true};
        }
        const MediaLimits limits;
        const auto input=iiFileProvider::native::File::read(path,limits.maxInputBytes);
        const auto data=std::span(reinterpret_cast<const std::uint8_t*>(input.data()),input.size());
        const auto layered=layeredDocumentFormats();
        if(std::ranges::any_of(layered,[&](const auto& capability){return capability.canRead && normalized(capability.name)==format;})) {
            auto decoded=decodeLayeredDocument(data);
            if(!decoded.ok()) return std::unexpected(decoded.result.message.empty()?"Cannot decode the layered source":decoded.result.message);
            if(normalized(decoded.format)!=format) return std::unexpected("The source does not match the chosen layered format");
            if(decoded.document.canvasMode==CanvasMode::Infinite) return std::unexpected("Infinite canvas documents are not supported");
            return DecodedOpenAs{std::move(decoded.document),false};
        }
        const auto capabilities=bitmapFormats();
        if(std::ranges::none_of(capabilities,[&](const auto& capability){return capability.canRead && normalized(capability.name)==format;}))
            return std::unexpected("The chosen bitmap format is not supported");
        BitmapImportOptions options;options.format=format;
        auto decoded=decodeBitmap(data,options);
        if(!decoded.ok()) return std::unexpected(decoded.result.message.empty()?"Cannot decode the chosen bitmap format":decoded.result.message);
        Document document;
        document.extent={decoded.asset.pixels.width,decoded.asset.pixels.height};
#if CONGREGATION_LAYER_SLICE_API
        document.pixelsPerInch=decoded.pixelsPerInch;
#endif
        document.layers.emplace_back(StaticBitmapLayer{{"image-layer",utf8_path(path.filename())},StaticSource{decoded.asset.id}});
        document.assets.emplace_back(std::move(decoded.asset));
        return DecodedOpenAs{std::move(document),false};
    } catch(const std::exception& error) {
        return std::unexpected(error.what());
    }
}
} // namespace congregation::native
