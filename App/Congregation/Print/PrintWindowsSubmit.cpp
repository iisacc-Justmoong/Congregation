#include "PrintWindowsSubmit.h"
#include <cstdint>
#include <limits>

namespace congregation::native {
bool valid_windows_submission(const WindowsSubmitRequest& request) noexcept {
    const auto& r=request.raster;
    const auto& m=request.metrics;
    if (!request.device || !request.one_copy_confirmed || request.title.empty() || request.title.size()>255 ||
        request.title.find(L'\0')!=std::wstring::npos || !r.top_down ||
        r.extent.width<=0 || r.extent.height<=0 || m.physical_width<=0 || m.physical_height<=0 ||
        m.printable_width<=0 || m.printable_height<=0 || m.offset_x<0 || m.offset_y<0 ||
        std::int64_t(m.offset_x)+m.printable_width>m.physical_width ||
        std::int64_t(m.offset_y)+m.printable_height>m.physical_height ||
        r.destination.right<=r.destination.left || r.destination.bottom<=r.destination.top ||
        std::int64_t(r.destination.right)-r.destination.left>std::numeric_limits<int>::max() ||
        std::int64_t(r.destination.bottom)-r.destination.top>std::numeric_limits<int>::max() ||
        r.clip.left<0 || r.clip.top<0 || r.clip.right>m.printable_width || r.clip.bottom>m.printable_height ||
        r.clip.right<=r.clip.left || r.clip.bottom<=r.clip.top || r.destination.right<=r.clip.left ||
        r.destination.left>=r.clip.right || r.destination.bottom<=r.clip.top || r.destination.top>=r.clip.bottom)
        return false;
    const auto pixels=std::uint64_t(r.extent.width)*std::uint64_t(r.extent.height);
    return pixels<=std::numeric_limits<std::uint32_t>::max()/4 && r.bgrx.size()==pixels*4;
}
} // namespace congregation::native
