#include <Canvas/Artwork.h>
#include <Canvas/ColorModeConversion.h>
#include <iiColorManager/ColorManagement.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value,const char* message) {if (!value) throw std::runtime_error(message);}

Document fixture(const iiColorManager::ProfileData& profile)
{
    Document document;document.extent={2,1};
    DocumentColorEncoding encoding;encoding.model=DocumentColorModel::Rgb;encoding.depth=DocumentSampleDepth::U16;
    encoding.working={profile.id,profile.bytes};encoding.preview=encoding.working;document.colorEncoding=encoding;
    RasterAsset base{"base-pixels",makeRasterLayer(2,1,0)};
    base.pixels.pixels={0xff124589U,0xff112233U};
    base.nativeColor=std::make_shared<const NativeRasterColor>(NativeRasterColor{
        false,{0x34,0x12,0x67,0x45,0xab,0x89,0x11,0x11,0x22,0x22,0x33,0x33},base.pixels.pixels});
    RasterAsset upper{"upper-pixels",makeRasterLayer(1,1,0xff1324acU)};
    upper.nativeColor=std::make_shared<const NativeRasterColor>(NativeRasterColor{
        false,{0x57,0x13,0x68,0x24,0xe0,0xac},upper.pixels.pixels});
    RasterAsset mask{"mask",makeRasterLayer(2,1,0)};mask.pixels.pixels={0xff000000U,0xffffffffU};
    document.assets.emplace_back(std::move(base));document.assets.emplace_back(std::move(upper));
    document.assets.emplace_back(std::move(mask));
    document.layers.emplace_back(StaticBitmapLayer{{"base","Base"},StaticSource{"base-pixels"}});
    LayerProperties properties{"upper","Upper"};properties.transform.m11=2;
    LayerMask layerMask;layerMask.assetId="mask";layerMask.linkedToLayer=false;layerMask.outsideCoverage=0;
    properties.appearance.rasterMask=layerMask;
    document.layers.emplace_back(StaticBitmapLayer{properties,StaticSource{"upper-pixels"}});
    LayerProperties hidden{"hidden","Hidden"};hidden.visible=false;
    document.layers.emplace_back(StaticBitmapLayer{hidden,StaticSource{"base-pixels"}});
    document.relations.guides.push_back({"guide",GuideOrientation::Vertical,1,{}});
    return document;
}

const RasterAsset* selected_raster(const Document& document,const std::string& id)
{
    const auto* layer=findLayer(document,id);const auto* source=layer ? staticLayerSource(*layer) : nullptr;
    return source ? findRasterAsset(document,source->assetId) : nullptr;
}
}

int main(int argc,char** argv) try {
    check(argc==2,"the test resource directory is required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    check(directory.isValid(),"cannot create native color test directory");
    auto rgb=iiColorManager::BuiltinColorProfileFactory{}.execute({iiColorManager::BuiltinProfileKind::Srgb,"sRGB",2.2,1024*1024});
    auto lab=iiColorManager::BuiltinColorProfileFactory{}.execute({iiColorManager::BuiltinProfileKind::LabD50,"Lab",2.2,1024*1024});
    check(rgb && lab,"cannot create explicit test profiles");
    auto document=fixture(*rgb);
    Artwork art(directory.path());check(art.replace(document) && art.select("upper"),"cannot create native document");
    const auto before=art.snapshot();
    check(art.merge_visible(),"native visible merge failed");
    const auto* merged=selected_raster(art.document(),art.selected());
    const std::vector<std::uint8_t> expected{
        0x34,0x12,0x67,0x45,0xab,0x89,0xff,0xff,
        0x57,0x13,0x68,0x24,0xe0,0xac,0xff,0xff};
    check(merged && merged->nativeColor && merged->nativeColor->alpha && merged->nativeColor->samples==expected &&
          art.document().layers.size()==2 && layerProperties(art.document().layers[0]).name=="Base" &&
          layerProperties(art.document().layers[1]).id=="hidden" && art.document().relations.guides.size()==1,
          "native merge lost precision, transformed mask coverage, hidden content or guides");
    const auto mergedSnapshot=art.snapshot();
    check(art.undo() && art.snapshot()==before && art.redo() && art.snapshot()==mergedSnapshot && art.undo(),
          "native merge was not one reversible transaction");
    check(art.flatten_image(),"native flatten failed");
    const auto* flattened=selected_raster(art.document(),art.selected());
    const std::vector<std::uint8_t> opaque{
        0x34,0x12,0x67,0x45,0xab,0x89,0x57,0x13,0x68,0x24,0xe0,0xac};
    check(flattened && flattened->nativeColor && !flattened->nativeColor->alpha && flattened->nativeColor->samples==opaque &&
          art.document().layers.size()==1 && art.document().relations.guides.size()==1,
          "native flatten changed 16-bit channels or discarded canvas guides");
    check(art.undo() && art.snapshot()==before,"native flatten was not reversible");
    const DocumentColorProfile rgbProfile{rgb->id,rgb->bytes},labProfile{lab->id,lab->bytes};
    auto multi=prepare_multichannel_conversion(document,rgbProfile,labProfile,
        {4,32,16U*1024U*1024U,1000000},"multichannel","separated");
    check(multi && multi->flattened && multi->flattened->colorEncoding &&
          multi->flattened->colorEncoding->model==DocumentColorModel::Multichannel &&
          multi->flattened->colorEncoding->channels.size()==3,"cannot prepare multichannel document");
    const auto* separated=selected_raster(*multi->flattened,"multichannel");
    check(separated && separated->nativeColor && separated->nativeColor->samples==std::vector<std::uint8_t>({
        0xcb,0xed,0x98,0xba,0x54,0x76,0xa8,0xec,0x97,0xdb,0x1f,0x53}),
        "multichannel separation did not preserve complementary 16-bit process values");
    std::cout << "NATIVE_COLOR_MERGE_OK\n";return 0;
} catch (const std::exception& error) {std::cerr << error.what() << '\n';return 1;}
