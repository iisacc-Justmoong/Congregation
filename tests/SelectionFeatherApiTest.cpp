#include <Canvas/Artwork.h>
#include <concepts>

// The app API accepts an explicit radius and reports success or failure.
template<class T> concept FeatherSelection = requires(T& artwork, double radius) {
    { artwork.feather_selection(radius) } -> std::same_as<bool>;
};
static_assert(FeatherSelection<congregation::native::Artwork>);
int main() {}
