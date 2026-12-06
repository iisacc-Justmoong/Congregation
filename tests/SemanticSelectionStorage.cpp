#include <Canvas/SelectionStoragePolicy.h>
#include <iiSharedCanvas>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

int main() {
    if (selection_uses_tiled_storage(CanvasMode::Finite, {16, 16}) ||
        selection_uses_tiled_storage(CanvasMode::Finite, {8192, 8192}) ||
        !selection_uses_tiled_storage(CanvasMode::Finite, {8193, 8192}) ||
        !selection_uses_tiled_storage(CanvasMode::Infinite, {16, 16}))
        throw std::runtime_error("Selection storage does not match the artwork mask contract");
}
