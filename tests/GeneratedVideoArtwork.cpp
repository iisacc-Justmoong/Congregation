#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace { void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); } }

int main(int argc, char** argv) {
    require(argc == 2, "A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory fixture(argv[1]);
    require(fixture.isValid(), "Cannot create a generated-video fixture");
    Artwork artwork(fixture.path());
    require(artwork.create(16,8) && artwork.timing(24,6), "Cannot create canvas");
    const auto before = artwork.snapshot();
    std::vector<RasterLayer> frames;
    frames.push_back(makeRasterLayer(16,8,0xffff0000));
    frames.push_back(makeRasterLayer(16,8,0xff00ff00));
    frames.push_back(makeRasterLayer(16,8,0xff0000ff));
    require(artwork.import_generated_video(frames,24,0,0,2), "Cannot insert generated video");
    const auto* layer = std::get_if<VideoLayer>(&artwork.document().layers.back());
    const auto* asset = layer ? resolveAssetAt(artwork.document(),artwork.document().layers.back(),2) : nullptr;
    const auto* video = asset ? std::get_if<VideoAsset>(asset) : nullptr;
    require(video && video->frames.size()==3 && video->frames[1].pixels[0]==0xff00ff00 &&
            layer->properties.frameRange==LayerFrameRange{2,4}, "Generated video lost frames or timing");
    const auto after = artwork.snapshot();
    require(artwork.undo() && artwork.snapshot()==before && artwork.redo() && artwork.snapshot()==after,
            "Generated video was not one reversible edit");
    require(artwork.undo(), "Cannot prepare failure test");
    frames.back().pixels.pop_back();
    require(!artwork.import_generated_video(std::move(frames),24,0,0,2) && artwork.snapshot()==before && artwork.can_redo(),
            "An incomplete video changed the document");
    return 0;
}
