#include <Canvas/Artwork.h>
#include <concepts>

using congregation::native::Artwork;
// The owner supplies a signed clockwise angle. The product API must expose
// this operation before the menu and agent can share its edit contract.
static_assert(requires(Artwork& artwork) {
    { artwork.rotate_canvas(37.5) } -> std::same_as<bool>;
});
int main() { return 0; }
