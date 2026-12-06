#include <Canvas/Artwork.h>
#include <concepts>
#include <string>

using congregation::native::Artwork;
// The owner gives every new group an explicit identity and name. Grouping and
// ungrouping must share the document's atomic history and lifecycle contract.
static_assert(requires(Artwork& artwork) {
    { artwork.group_selected_layers(std::string{"group"},std::string{"Group"}) } -> std::same_as<bool>;
    { artwork.ungroup_layer(std::string{"group"}) } -> std::same_as<bool>;
});
int main() { return 0; }
