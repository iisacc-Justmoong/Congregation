#include "EditFeatures.h"

namespace congregation::native {
bool edit_video_import_available() noexcept {
#if CONGREGATION_VIDEO_IMPORT
    return true;
#else
    return false;
#endif
}
}
