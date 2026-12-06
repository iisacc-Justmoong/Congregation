#include <Canvas/Artwork.h>
#include <concepts>
#include <cstdint>

// The public application entry point must expose both bounded refinements.
template<class T> concept SelectionRefinementApi = requires(T& artwork, std::uint32_t amount) {
    { artwork.refine_selection(congregation::native::SelectionRefinement::Border, amount) } -> std::same_as<bool>;
    { artwork.refine_selection(congregation::native::SelectionRefinement::Smooth, amount) } -> std::same_as<bool>;
};
static_assert(SelectionRefinementApi<congregation::native::Artwork>);
int main() { return 0; }
