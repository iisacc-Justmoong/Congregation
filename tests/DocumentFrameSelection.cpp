#include <Timeline/DocumentFrame.h>
#include <cstdint>
#include <limits>
#include <stdexcept>

using congregation::native::displayed_document_frame;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
}
// Editing must target the same half-open frame range as the visible canvas.
// The caller owns timing and document data; no clock or mutable state is read.
int main() {
    check(displayed_document_frame(0, 1) == 0 && displayed_document_frame(1, 1) == 0,
          "A single-frame document exposed an out-of-range edit frame");
    check(displayed_document_frame(47, 48) == 47 && displayed_document_frame(48, 48) == 47,
          "The playhead endpoint did not select the displayed last frame");
    check(displayed_document_frame(-3, 48) == 0 && displayed_document_frame(5, 0) == 0,
          "Invalid or empty frame ranges were not handled safely");
    check(displayed_document_frame(std::numeric_limits<int>::max(), std::numeric_limits<std::uint32_t>::max()) ==
              std::uint32_t(std::numeric_limits<int>::max()), "A large frame range overflowed");
}
