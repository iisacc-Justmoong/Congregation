#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
const LayerProperties& properties(const Document& document, const char* id) {
    const auto* layer = findLayer(document, id);
    if (!layer) throw std::runtime_error("Missing style fixture layer");
    return layerProperties(*layer);
}
Document fixture(bool lock_last = false) {
    Document document; document.extent = {4, 4};
    document.assets.emplace_back(RasterAsset{"pixels", makeRasterLayer(4,4,0xff123456U)});
    document.assets.emplace_back(RasterAsset{"mask", makeRasterLayer(4,4,0xffabcdefU)});
    for (const char* id : {"source", "first", "second"})
        document.layers.emplace_back(StaticBitmapLayer{{id, id}, StaticSource{"pixels"}});
    auto& source = layerProperties(*findLayer(document,"source"));
    source.opacity = .6; source.blendMode = RasterBlendMode::Screen;
    source.appearance.fillOpacity = .3; source.appearance.blendClippedAsGroup = false;
    source.appearance.blendIf = BlendIf{};
    LayerStyle shadow; shadow.kind = LayerStyleKind::Shadow; shadow.radius = 2; shadow.offsetX = 1;
    LayerStyle overlay; overlay.kind = LayerStyleKind::Overlay; overlay.enabled = false; overlay.color = 0xffc02040U;
    source.appearance.styles.effects = {shadow,overlay};
    auto& first = layerProperties(*findLayer(document,"first"));
    first.transform.translationX = 2; first.transform.m11 = .5;
    first.appearance.rasterMask = LayerMask{.assetId="mask"};
    first.appearance.styles.effects = {overlay};
    auto& second = layerProperties(*findLayer(document,"second"));
    second.appearance.styles.effects = {shadow};
    if (lock_last) document.relations.locks.setLayer("second",LayerLock::Pixels);
    return document;
}
}

// The test owns every document and temporary directory. Copy is detached data;
// edits publish one bounded history event with no system clipboard access.
int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork fixture_art(argv[2]);
        check(fixture_art.replace(fixture()) && fixture_art.select("source") && fixture_art.save(argv[3]),
              "Cannot create style agent fixture");
        return 0;
    }
    if (argc==4 && std::string_view(argv[1])=="--inspect") {
        const auto bytes=iiFileProvider::native::File::read(argv[2]);
        const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
        check(decoded.ok(),"Cannot decode style agent result");
        const bool cleared=std::string_view(argv[3])=="cleared";
        for (const auto* id : {"first","second"}) {
            const auto& p=properties(decoded.document,id); const auto& source=properties(decoded.document,"source");
            check(p.opacity==source.opacity && p.blendMode==source.blendMode && p.appearance.fillOpacity==source.appearance.fillOpacity &&
                  (cleared ? p.appearance.styles.effects.empty() : p.appearance.styles==source.appearance.styles),
                  "Agent saved the wrong style or blending values");
        }
        check(properties(decoded.document,"first").appearance.rasterMask.has_value(),"Agent lost the destination mask");
        return 0;
    }
    check(argc==2,"A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(argv[1]);
    check(temporary.isValid(),"Cannot create style test resources");
    Artwork art(temporary.path());
    check(art.replace(fixture()) && art.select("source"),"Cannot prepare source");
    const auto original=art.snapshot(); const auto copy=art.copy_layer_style();
    check(copy.has_value(),"Cannot copy selected layer style");
    check(art.snapshot()==original,"Copy mutated its source");
    check(art.select_layers({"first","second"},"first"),"Cannot select destinations");
    const auto initial=art.snapshot();
    auto invalid=*copy; invalid.opacity=std::numeric_limits<double>::quiet_NaN();
    check(!art.paste_layer_style(invalid) && art.snapshot()==initial,"An invalid style caused a partial edit");
    check(art.paste_layer_style(*copy),"Cannot paste style to multiple layers");
    const auto expected = fixture();
    for (const auto* id : {"first","second"}) {
        const auto& p=properties(art.document(),id); const auto& s=properties(expected,"source");
        check(p.opacity==s.opacity && p.blendMode==s.blendMode && p.appearance.fillOpacity==s.appearance.fillOpacity &&
              p.appearance.blendIf==s.appearance.blendIf && p.appearance.blendClippedAsGroup==s.appearance.blendClippedAsGroup &&
              p.appearance.styles==s.appearance.styles,"Pasted effect or blending value differs");
        check(p.id==id && p.name==id && p.transform.m11==properties(expected,id).transform.m11 &&
              p.transform.m12==properties(expected,id).transform.m12 && p.transform.m21==properties(expected,id).transform.m21 &&
              p.transform.m22==properties(expected,id).transform.m22 && p.transform.translationX==properties(expected,id).transform.translationX &&
              p.transform.translationY==properties(expected,id).transform.translationY,
              "Paste changed destination identity or transform");
    }
    check(properties(art.document(),"first").appearance.rasterMask.has_value(),"Paste lost the destination mask");
    const auto pasted=art.snapshot();
    check(art.undo() && art.snapshot()==initial && art.redo() && art.snapshot()==pasted,"Paste is not one reversible transaction");
    const auto unchanged_revision=art.revision();
    check(art.paste_layer_style(*copy) && art.revision()==unchanged_revision,"An identical paste changed history");
    check(art.clear_layer_style(),"Cannot clear selected styles");
    for (const auto* id : {"first","second"}) {
        const auto& p=properties(art.document(),id);
        check(p.appearance.styles.effects.empty() && p.opacity==.6 && p.appearance.fillOpacity==.3,
              "Clear changed blending or left effects behind");
    }
    check(art.undo() && art.snapshot()==pasted,"Clear is not one reversible transaction");
    Artwork locked(temporary.path());
    check(locked.replace(fixture(true)) && locked.select("source"),"Cannot prepare locked fixture");
    const auto locked_copy=locked.copy_layer_style();
    check(locked_copy && locked.select_layers({"first","second"},"first"),"Cannot select locked targets");
    const auto before=locked.snapshot(); const auto revision=locked.revision();
    check(!locked.paste_layer_style(*locked_copy) && locked.snapshot()==before && locked.revision()==revision,
          "A locked target caused a partial paste");
    check(!locked.clear_layer_style() && locked.snapshot()==before && locked.revision()==revision,
          "A locked target caused a partial clear");
    check(locked.deselect_layers() && !locked.copy_layer_style() && !locked.clear_layer_style(),"Empty selection was accepted");
    std::cout << "LAYER_STYLE_ARTWORK_OK\n"; return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
