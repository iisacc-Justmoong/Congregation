#include <Application/ObjectMaskTicket.h>
#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
// Fail at the first externally observable contract violation. The caller owns
// the temporary resource directory and destroys it after all tests finish.
void require(bool value,const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

Document fixture(bool gradient=false,bool locked=false) {
    Document document;document.extent={8,8};
    document.assets.emplace_back(RasterAsset{"paint",makeRasterLayer(8,8,0xffff0000U)});
    document.layers.emplace_back(StaticBitmapLayer{{"child","Child"},StaticSource{"paint"}});
    LayerGroup group{"group","Group","",LayerGroupMode::PassThrough,true};
    if (gradient) {
        RasterMask pixels{{8,8},std::vector<std::uint8_t>(64)};
        for (int y=0;y<8;++y) for (int x=0;x<8;++x) pixels.alpha[y*8+x]=x<4 ? 64 : 192;
        auto coverage=TiledMask::fromRaster({{0,0},{8,8}},{0,0},pixels);
        require(bool(coverage),"prepare group mask coverage");
        LayerGroupMask mask;mask.coverage=std::make_shared<const TiledMask>(std::move(coverage.mask));
        group.mask=std::move(mask);
    }
    require(document.relations.groups.insert(std::move(group)) &&
            document.relations.groups.assign("child","group"),"prepare group");
    if (locked) require(document.relations.locks.setGroup("group",LayerLock::Pixels),"lock group");
    return document;
}

unsigned coverage(const Artwork& artwork,int x,int y) {
    const auto* group=artwork.document().relations.groups.find("group");
    require(group && group->mask && group->mask->coverage,"missing group mask");
    const auto raw=unsigned(group->mask->coverage->coverage(x,y));
    return group->mask->inverted ? 255U-raw : raw;
}

void invert_and_history(const std::filesystem::path& root) {
    Artwork artwork(root);
    require(artwork.replace(fixture()) && artwork.select_layer_nodes({"group"},"group") &&
            artwork.create_layer_mask(0,LayerMaskInitialization::reveal_all),"prepare selected group mask");
    const auto before=artwork.snapshot();
    const auto child=findRasterAsset(artwork.document(),"paint")->pixels.pixels;
    require(artwork.apply_immediate_filter(ImmediateRasterFilter::invert,0),"invert: "+artwork.error());
    const auto after=artwork.snapshot();
    require(coverage(artwork,3,3)==0 && artwork.group_mask_selected() &&
            findRasterAsset(artwork.document(),"paint")->pixels.pixels==child,
            "group mask inversion modified a child or selected the wrong target");
    require(artwork.undo() && artwork.snapshot()==before && artwork.redo() && artwork.snapshot()==after,
            "group mask filtering was not one reversible edit");
    const auto stable=artwork.snapshot();
    require(!artwork.apply_immediate_filter(static_cast<ImmediateRasterFilter>(999),0) &&
            !artwork.apply_immediate_filter(ImmediateRasterFilter::invert,1) && artwork.snapshot()==stable,
            "invalid group mask filter changed the document");
}

void transformed_selection(const std::filesystem::path& root) {
    Artwork artwork(root);
    require(artwork.replace(fixture()) && artwork.select_layer_nodes({"group"},"group") &&
            artwork.create_layer_mask(0,LayerMaskInitialization::hide_all) &&
            artwork.select_layer_nodes({"group"},"group") && artwork.translate_selected_layers(2,0) &&
            artwork.select_layer_mask("group"),"prepare transformed group mask");
    RasterMask selection{{8,8},std::vector<std::uint8_t>(64)};selection.alpha[3*8+5]=128;
    require(artwork.apply_selection_mask(std::move(selection)),"prepare partial selection");
    require(artwork.apply_immediate_filter(ImmediateRasterFilter::invert,0),"selected inversion: "+artwork.error());
    require(coverage(artwork,3,3)==128 && coverage(artwork,4,3)==0,
            "group mask filter ignored transformed partial selection");
}

void automatic_and_guards(const std::filesystem::path& root) {
    Artwork artwork(root);
    require(artwork.replace(fixture(true)) && artwork.select_layer_nodes({"group"},"group") &&
            artwork.select_layer_mask("group"),"prepare grayscale group mask");
    const auto child=findRasterAsset(artwork.document(),"paint")->pixels.pixels;
    require(artwork.auto_adjust(AutoAdjustment::contrast,0),"auto contrast: "+artwork.error());
    require(coverage(artwork,1,1)<64 && coverage(artwork,6,1)>192 &&
            findRasterAsset(artwork.document(),"paint")->pixels.pixels==child,
            "automatic adjustment did not affect only group coverage");
    Artwork locked(root);
    require(locked.replace(fixture(true,true)) && locked.select_layer_nodes({"group"},"group") &&
            locked.select_layer_mask("group"),"prepare locked mask");
    const auto before=locked.snapshot();
    require(!locked.apply_immediate_filter(ImmediateRasterFilter::invert,0) && locked.snapshot()==before,
            "locked group mask changed");
    Artwork row(root);
    require(row.replace(fixture()) && row.select_layer_nodes({"group"},"group"),"prepare group row");
    const auto unchanged=row.snapshot();
    require(!row.apply_immediate_filter(ImmediateRasterFilter::invert,0) && row.snapshot()==unchanged,
            "group row silently modified its projected child");
}

// The shared filter evaluator must retain the existing independent layer-mask
// behavior, including the child bitmap and one reversible history entry.
void layer_mask_compatibility(const std::filesystem::path& root) {
    Artwork artwork(root);
    require(artwork.replace(fixture()) && artwork.select("child") &&
            artwork.create_layer_mask(0,LayerMaskInitialization::reveal_all),"prepare layer mask");
    const auto before=artwork.snapshot();
    const auto child=findRasterAsset(artwork.document(),"paint")->pixels.pixels;
    require(artwork.apply_immediate_filter(ImmediateRasterFilter::invert,0),"invert layer mask: "+artwork.error());
    const auto frame=renderFrame(artwork.document(),0);
    require(frame.ok() && (frame.pixels.pixels[3*8+3]>>24)==0 &&
            findRasterAsset(artwork.document(),"paint")->pixels.pixels==child,
            "shared evaluator changed the original layer pixels or mask output");
    require(artwork.undo() && artwork.snapshot()==before,"layer mask inversion was not reversible");
}

void decision_target() {
    ObjectMaskTicket current{{"doc",7,9,0,{},{{0,0},{8,8}}},"group","group",false,true};
    require(object_mask_ticket_is_current(current,current,false),"current mask decision was rejected");
    auto changed=current;changed.group_mask=false;
    require(!object_mask_ticket_is_current(current,changed,false),"decision survived a changed mask target");
    changed=current;changed.layer_node_id="other";
    require(!object_mask_ticket_is_current(current,changed,false),"decision survived a changed group");
    changed=current;changed.layer_mask=true;
    require(!object_mask_ticket_is_current(current,changed,false),"decision survived a changed layer mask");
}
}

int main(int argc,char** argv) try {
    require(argc==2,"resource directory is required");
    iiFileProvider::native::TemporaryDirectory root(argv[1]);require(root.isValid(),"cannot create test directory");
    invert_and_history(root.path());transformed_selection(root.path());automatic_and_guards(root.path());
    layer_mask_compatibility(root.path());decision_target();
    std::cout<<"GROUP_MASK_FILTERS_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
