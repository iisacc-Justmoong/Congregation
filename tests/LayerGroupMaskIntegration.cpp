#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// Each case owns a temporary document. No desktop window or application is
// created; observations use the same document renderer and history as menus.
void require(bool value,const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

Document fixture() {
    Document doc;doc.extent={8,8};
    doc.assets.emplace_back(RasterAsset{"color",makeRasterLayer(8,8,0xffff0000U)});
    doc.assets.emplace_back(RasterAsset{"clear",makeRasterLayer(8,8,0)});
    doc.assets.emplace_back(RasterAsset{"child-mask",makeRasterLayer(8,8,0xffffffffU)});
    LayerProperties properties{"a","Group Child"};
    LayerMask childMask;childMask.assetId="child-mask";
    properties.appearance.rasterMask=childMask;
    doc.layers.emplace_back(StaticBitmapLayer{std::move(properties),StaticSource{"color"}});
    doc.layers.emplace_back(StaticBitmapLayer{{"b","Other"},StaticSource{"clear"}});
    require(doc.relations.groups.insert({"group","Group","",LayerGroupMode::PassThrough,true}) &&
            doc.relations.groups.assign("a","group") &&
            doc.relations.groups.insert({"empty","Empty","",LayerGroupMode::PassThrough,true}) &&
            doc.relations.groups.setEmptyGroupAnchor("empty","b"),"cannot prepare group fixture");
    return doc;
}

const LayerGroupMask& group_mask(const Artwork& art,const char* id="group") {
    const auto* group=art.document().relations.groups.find(id);
    require(group && group->mask && group->mask->coverage,"group mask is missing");
    return *group->mask;
}

unsigned coverage(const LayerGroupMask& mask,int x,int y) {
    const auto value=unsigned(mask.coverage->coverage(x,y));
    return mask.inverted ? 255U-value : value;
}

void cases(const std::filesystem::path& root) {
    struct Case {LayerMaskInitialization mode;unsigned outside,soft,inside;};
    constexpr Case modes[]{
        {LayerMaskInitialization::reveal_all,255,255,255},
        {LayerMaskInitialization::hide_all,0,0,0},
        {LayerMaskInitialization::reveal_selection,0,128,255},
        {LayerMaskInitialization::hide_selection,255,127,0},
    };
    for (const auto& mode:modes) {
        Artwork art(root);require(art.replace(fixture()) && art.select_layer_nodes({"group"},"group"),
                                  "cannot select group: "+art.error());
        RasterMask selection{{8,8},std::vector<std::uint8_t>(64,0)};
        selection.alpha[2*8+2]=128;selection.alpha[2*8+3]=255;
        require(art.apply_selection_mask(std::move(selection)),"cannot prepare soft selection");
        const auto before=art.snapshot();const auto selected=art.selection_mask_handle();
        require(art.create_layer_mask(0,mode.mode),"cannot create group mask: "+art.error());
        const auto& mask=group_mask(art);
        require(coverage(mask,-1,-1)==mode.outside && coverage(mask,2,2)==mode.soft &&
                coverage(mask,3,2)==mode.inside && art.selection_mask_handle()==selected &&
                layerProperties(*findLayer(art.document(),"a")).appearance.rasterMask->assetId=="child-mask" &&
                art.selected_layer_nodes()==std::vector<std::string>{"group"},
                "group mask coverage, selection, or child ownership changed");
        const auto after=art.snapshot();const auto rev=art.revision();
        require(!art.create_layer_mask(0,mode.mode) && art.snapshot()==after && art.revision()==rev,
                "duplicate group mask changed the document");
        require(art.undo() && art.snapshot()==before && art.redo() && art.snapshot()==after,
                "group mask creation was not one reversible edit");
        require(art.select_layer_nodes({"group"},"group") && art.set_layer_mask_enabled(false),
                "cannot disable group mask: "+art.error());
        const auto disabled=art.snapshot();const auto disabledRev=art.revision();
        require(!group_mask(art).enabled && art.set_layer_mask_enabled(false) &&
                art.snapshot()==disabled && art.revision()==disabledRev,
                "group mask disabling was not idempotent");
        require(art.undo() && art.snapshot()==after && art.redo() && art.snapshot()==disabled,
                "group mask disabling was not reversible");
        require(art.select_layer_nodes({"group"},"group") && art.set_layer_mask_enabled(true) &&
                art.remove_layer_mask() && !art.document().relations.groups.find("group")->mask &&
                layerProperties(*findLayer(art.document(),"a")).appearance.rasterMask->assetId=="child-mask",
                "group mask deletion changed a child mask");
        require(art.undo() && group_mask(art).enabled,"group mask deletion was not reversible");
    }
}

void safeguards(const std::filesystem::path& root) {
    Artwork art(root);require(art.replace(fixture()) && art.select_layer_nodes({"group"},"group"),"cannot select group");
    const auto before=art.snapshot();const auto revision=art.revision();
    BitmapBrush brush;brush.argb=0xff000000U;brush.size=2;brush.hardness=1;
    require(!art.create_layer_mask(0,LayerMaskInitialization::reveal_selection) &&
            !art.create_layer_mask(2,LayerMaskInitialization::reveal_all) &&
            !art.apply_layer_mask() && !art.create_mask_from_transparency() &&
            !art.remove_vector_mask() && !art.set_vector_mask_enabled(false) &&
            !art.begin({2,2},1,brush) && art.snapshot()==before && art.revision()==revision,
            "an unsupported group operation changed its projected child");
    require(art.select_layer_nodes({"group","b"},"group"),"cannot select mixed rows");
    require(!art.create_layer_mask(0,LayerMaskInitialization::reveal_all) &&
            !art.remove_layer_mask() && !art.set_layer_mask_enabled(false) && art.snapshot()==before,
            "mixed rows changed a projected child");
    require(art.select_layer_nodes({"empty"},"empty") && art.create_layer_mask(0,LayerMaskInitialization::hide_all) &&
            coverage(group_mask(art,"empty"),0,0)==0 && art.remove_layer_mask(),
            "an empty group could not own a mask");

    auto locked=fixture();locked.relations.locks.setGroup("group",LayerLock::Pixels);
    Artwork protectedArt(root);require(protectedArt.replace(std::move(locked)) &&
        protectedArt.select_layer_nodes({"group"},"group"),"cannot prepare locked group");
    const auto lockedBefore=protectedArt.snapshot();
    require(!protectedArt.create_layer_mask() && protectedArt.snapshot()==lockedBefore,
            "a locked group accepted a mask");
}

void rendered_and_saved(const std::filesystem::path& root) {
    Artwork art(root);require(art.replace(fixture()) && art.select_layer_nodes({"group"},"group"),"cannot select group");
    const auto original=renderFrame(art.document(),0);
    require(original.ok() && original.pixels.pixels[4*8+4]==0xffff0000U,"fixture composite is wrong");
    require(art.create_layer_mask(0,LayerMaskInitialization::hide_all),"cannot hide group");
    const auto hidden=renderFrame(art.document(),0);
    require(hidden.ok() && (hidden.pixels.pixels[4*8+4]>>24)==0,"group mask did not affect the composite");
    require(art.set_layer_mask_enabled(false),"cannot disable group mask");
    const auto visible=renderFrame(art.document(),0);
    require(visible.ok() && visible.pixels.pixels==original.pixels.pixels,"disabled group mask changed the composite");
    const auto path=root/"group-mask.iisc";
    require(art.save(path),"cannot save group mask");
    Artwork reopened(root);require(reopened.open(path) && !group_mask(reopened).enabled &&
        layerProperties(*findLayer(reopened.document(),"a")).appearance.rasterMask,
        "group or child mask did not survive save and reopen");
}
}

int main(int argc,char** argv) try {
    require(argc==2,"test resources directory required");
    iiFileProvider::native::TemporaryDirectory directory(argv[1]);
    require(directory.isValid(),"cannot create fixture directory");
    cases(directory.path());safeguards(directory.path());rendered_and_saved(directory.path());
    std::cout<<"LAYER_GROUP_MASK_INTEGRATION_OK\n";return 0;
} catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
