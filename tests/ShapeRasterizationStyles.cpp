#include <Canvas/Artwork.h>
#include <Canvas/ShapeRasterization.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// The hidden second layer shares the vector asset so its lifetime is tested
// independently of the styled layer being converted.
Document fixture() {
    Document document; document.extent = {24, 24};
    VectorPath path;
    path.commands = {MoveTo{{1, 1}}, iiSharedCanvas::LineTo{{6, 1}}, iiSharedCanvas::LineTo{{6, 6}},
                     iiSharedCanvas::LineTo{{1, 6}}, ClosePath{}};
    path.fill = SolidPaint{0xff3060a0U};
    document.assets.emplace_back(VectorAsset{"shape", {8, 8}, {std::move(path)}});
    auto pixels = makeRasterLayer(8, 8, 0xffffffffU);
    pixels.pixels[3 * 8 + 3] = 0x80ffffffU;
    document.assets.emplace_back(RasterAsset{"mask", std::move(pixels)});
    StaticVectorLayer first{{"first", "Styled"}, StaticSource{"shape"}};
    first.properties.transform.m11 = 2; first.properties.transform.m22 = 2;
    first.properties.transform.translationX = 3; first.properties.transform.translationY = 4;
    LayerMask mask; mask.assetId = "mask"; mask.channel = MaskChannel::Alpha;
    mask.linkedToLayer = true; mask.outsideCoverage = 0;
    first.properties.appearance.rasterMask = mask;
    LayerStyle shadow; shadow.kind = LayerStyleKind::Shadow; shadow.radius = 1;
    shadow.offsetX = 2; shadow.offsetY = 1; shadow.opacity = .7;
    LayerStyle overlay; overlay.kind = LayerStyleKind::Overlay; overlay.color = 0xffd04020U;
    overlay.opacity = .25;
    first.properties.appearance.styles.effects = {shadow, overlay};
    document.layers.emplace_back(std::move(first));
    StaticVectorLayer second{{"second", "Shared"}, StaticSource{"shape"}};
    second.properties.visible = false;
    document.layers.emplace_back(std::move(second));
    return document;
}

// A before/after pair is also used to inspect the file written by the agent;
// all paths and documents remain owned by the calling test process.
void inspect(const Document& before, const Document& after) {
    const auto* original = findLayer(before, "first");
    const auto* changed = findLayer(after, "first");
    require(original && changed && std::holds_alternative<StaticVectorLayer>(*original) &&
            std::holds_alternative<StaticBitmapLayer>(*changed), "The styled shape was not rasterized");
    require(layerProperties(*original).appearance.styles == layerProperties(*changed).appearance.styles,
            "Rasterization changed the editable layer styles");
    require(findVectorAsset(after, "shape") && findLayer(after, "second") &&
            layerProperties(*changed).appearance.rasterMask.has_value(),
            "Rasterization lost shared geometry or the linked mask");
    const auto first = renderFrame(before, 0);
    const auto second = renderFrame(after, 0);
    require(first.ok() && second.ok() && first.pixels.pixels == second.pixels.pixels,
            "Rasterization changed the styled appearance at document resolution");
}

Document read(const std::filesystem::path& path) {
    const auto bytes = iiFileProvider::native::File::read(path);
    auto decoded = decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
    require(decoded.ok(), "Cannot decode the agent document");
    return std::move(decoded.document);
}
} // namespace

int main(int argc, char** argv) try {
    if (argc == 4 && std::string_view(argv[1]) == "--fixture") {
        Artwork art(argv[2]);
        require(art.replace(fixture()) && art.select("first") && art.save(argv[3]), "Cannot save the agent fixture");
        return 0;
    }
    if (argc == 4 && std::string_view(argv[1]) == "--compare") {
        inspect(read(argv[2]), read(argv[3]));
        return 0;
    }
    require(argc == 2, "A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(argv[1]);
    require(temporary.isValid(), "Cannot allocate test resources");
    Artwork art(temporary.path());
    require(art.replace(fixture()) && art.select("first"), "Cannot prepare the styled shape");
    const auto original = art.document();
    const auto before = art.snapshot();
    require(art.rasterize_selected_shapes(), "Cannot rasterize a shape with editable styles");
    inspect(original, art.document());
    const auto after = art.snapshot();
    require(art.undo() && art.snapshot() == before && art.redo() && art.snapshot() == after,
            "Styled shape rasterization was not one reversible edit");

    auto filtered = fixture();
    layerProperties(filtered.layers.front()).appearance.filters.emplace_back();
    const std::vector<std::string> ids{"first"};
    require(!prepare_shape_rasterization({filtered, ids, 1024, 1000000}),
            "An asset-resolution filter was accepted without preserving its sampling grid");
    std::cout << "SHAPE_RASTERIZATION_STYLES_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
