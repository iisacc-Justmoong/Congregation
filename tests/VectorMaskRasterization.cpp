#include <Canvas/VectorMaskRasterization.h>
#include <iiSharedCanvas>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// Both layers borrow the same vector mask, while the second layer already
// owns a pixel mask and an ordered stack. No test reaches a system resource.
Document fixture() {
    Document document; document.extent = {8, 8};
    document.assets.emplace_back(RasterAsset{"content", makeRasterLayer(8, 8, 0xffaa4422U)});
    document.assets.emplace_back(RasterAsset{"existing", makeRasterLayer(4, 4, 0x80ffffffU)});
    VectorPath path;
    path.commands = {MoveTo{{1, 1}}, iiSharedCanvas::LineTo{{3, 1}},
                     iiSharedCanvas::LineTo{{3, 3}}, iiSharedCanvas::LineTo{{1, 3}}, ClosePath{}};
    // Vector masks use geometry coverage, regardless of original paint color.
    path.fill = SolidPaint{0x11901020U};
    document.assets.emplace_back(VectorAsset{"vector-mask", {4, 4}, {std::move(path)}});
    StaticBitmapLayer first{{"first", "First"}, StaticSource{"content"}};
    LayerMask vector; vector.assetId = "vector-mask"; vector.channel = MaskChannel::Alpha;
    vector.density = .75; vector.featherRadius = .25; vector.inverted = true;
    vector.outsideCoverage = .2; vector.transform.translationX = 1;
    first.properties.appearance.vectorMask = vector;
    StaticBitmapLayer second = first; second.properties.id = "second"; second.properties.name = "Second";
    LayerMask existing; existing.assetId = "existing"; existing.channel = MaskChannel::Alpha;
    second.properties.appearance.rasterMask = existing;
    second.properties.appearance.maskStack.push_back({"prior", "Prior", existing, MaskCombineMode::Subtract});
    document.layers.emplace_back(std::move(first)); document.layers.emplace_back(std::move(second));
    return document;
}
}

int main() try {
    auto document = fixture();
    const auto encoded_before = encodeIisc(document);
    require(encoded_before.ok(), "Cannot encode the source fixture");
    const std::vector<std::string> both{"first", "second"};
    auto result = prepare_vector_mask_rasterization({document, both, 32, 100000, 65536});
    require(result && result->size() == 2, "Valid vector masks could not be prepared");
    for (const auto& item : *result) {
        require(item.source_asset == "vector-mask" && item.pixels.width == 4 && item.pixels.height == 4 &&
                item.pixels.pixels[0] == 0 && item.pixels.pixels[5] == 0xffffffffU,
                "Mask geometry, native grid or opaque coverage was lost");
        require(item.mask.assetId == "vector-mask" && item.mask.channel == MaskChannel::Alpha &&
                item.mask.density == .75 && item.mask.featherRadius == .25 && item.mask.inverted &&
                item.mask.outsideCoverage == .2 && item.mask.transform.translationX == 1,
                "Preparing a mask lost its coverage properties");
    }
    require(!result->at(0).append_to_stack && result->at(1).append_to_stack,
            "The replacement slot did not preserve the existing pixel mask");
    auto empty = fixture();
    std::get<VectorAsset>(empty.assets[2]).paths.clear();
    const std::vector<std::string> first{"first"};
    auto empty_mask = prepare_vector_mask_rasterization({empty, first, 16, 100000, 65536});
    require(empty_mask && empty_mask->front().pixels.width == 4 && empty_mask->front().pixels.height == 4 &&
            empty_mask->front().pixels.pixels == std::vector<std::uint32_t>(16, 0),
            "An empty vector mask should remain rasterizable");
    require(!prepare_vector_mask_rasterization({document, both, 31, 100000, 65536}) &&
            !prepare_vector_mask_rasterization({document, both, 32, 1, 65536}),
            "Mask preparation ignored the whole-request resource limits");
    require(!prepare_vector_mask_rasterization({document, both, 32, 100000, 1}),
            "Mask preparation ignored the source history limit");
    const std::vector<std::string> duplicate{"first", "first"}, missing{"first", "missing"};
    require(!prepare_vector_mask_rasterization({document, duplicate, 32, 100000, 65536}) &&
            !prepare_vector_mask_rasterization({document, missing, 32, 100000, 65536}),
            "Duplicate or missing identities were accepted");
    auto locked = fixture();
    require(locked.relations.locks.setLayer("second", LayerLock::All), "Cannot lock the fixture");
    require(!prepare_vector_mask_rasterization({locked, both, 32, 100000, 65536}),
            "A locked member allowed partial preparation");
    auto disabled_stack = fixture();
    layerProperties(disabled_stack.layers[1]).appearance.maskStackEnabled = false;
    require(!prepare_vector_mask_rasterization({disabled_stack, both, 32, 100000, 65536}),
            "A disabled existing mask stack would be changed");
    auto invalid = fixture();
    layerProperties(invalid.layers[0]).appearance.vectorMask->density = std::numeric_limits<double>::quiet_NaN();
    require(!prepare_vector_mask_rasterization({invalid, both, 32, 100000, 65536}),
            "Nonfinite mask parameters were accepted");
    const auto encoded_after = encodeIisc(document);
    require(encoded_after.ok() && encoded_before.bytes == encoded_after.bytes,
            "Mask preparation changed the source document");
    std::cout << "VECTOR_MASK_RASTERIZATION_POLICY_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}
