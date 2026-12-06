#include <Canvas/Artwork.h>
#include <concepts>
#include <cstdint>

// The caller chooses the operation and pixel radius explicitly.  A rejected
// edit reports failure instead of publishing a partially modified selection.
template<class T> concept SelectionResize = requires(T& art, std::uint32_t radius) {
    { art.resize_selection(congregation::native::SelectionResize::Expand, radius) } -> std::same_as<bool>;
    { art.resize_selection(congregation::native::SelectionResize::Contract, radius) } -> std::same_as<bool>;
};
static_assert(SelectionResize<congregation::native::Artwork>);
int main() {}
