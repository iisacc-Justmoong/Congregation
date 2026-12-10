#include "Artwork.h"
#include "OpenAsCodec.h"
#include <algorithm>
#include <exception>
#include <utility>

namespace congregation::native {
bool Artwork::open_as(const std::filesystem::path& path, std::string_view format)
{
    if(stroke_active()) return fail("Finish the current stroke before opening a document");
    try {
    auto decoded=decode_open_as(path,format);
    if(!decoded) return fail(decoded.error());
    // Allocate all source associations before replacing the owned document;
    // the final path swaps cannot fail after the new content is published.
    auto next_opened=path;
    auto extension=path.extension().u8string();
    std::ranges::transform(extension,extension.begin(),[](char8_t value) {
        return value>=u8'A' && value<=u8'Z' ? char8_t(value+(u8'a'-u8'A')) : value;
    });
    // Checked saves intentionally accept only native .iisc destinations. A
    // native file opened under another suffix remains an import, so Save
    // asks for a valid destination instead of failing or replacing it.
    auto next_source=decoded->native_source && extension==u8".iisc" ? path : std::filesystem::path{};
    if(!replace(std::move(decoded->document))) return false;
    opened_source_.swap(next_opened);
    source_.swap(next_source);
    return true;
    } catch(const std::exception& error) {
        return fail(error.what());
    }
}
} // namespace congregation::native
