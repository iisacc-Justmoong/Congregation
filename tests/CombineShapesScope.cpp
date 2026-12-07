#include <Canvas/Artwork.h>
#include <Canvas/ArtworkCombineShapes.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value,const char* message) {if (!value) throw std::runtime_error(message);}

VectorAsset rectangle(const char* id,double left,double right) {
    VectorPath path;path.fill=SolidPaint{0xff336699U};
    path.commands={MoveTo{{left,0}},LineTo{{right,0}},LineTo{{right,2}},LineTo{{left,2}},ClosePath{}};
    return {id,{8,2},{path}};
}

// The caller owns all fixture data. The second board and its grouped observer
// must remain unrelated to the editable shapes, including their shared asset.
Document fixture(bool grouped,bool onBoard) {
    Document d;d.extent={24,8};
    Artboard board{"board","Board",{{3,1},{16,4}},0};
    ArtboardGeometry geometry;geometry.extent={8,2};
    geometry.transform={2,0,0,2,3,1};board.geometry=geometry;
    d.artboards={board,{"other-board","Other",{{20,0},{4,4}},0}};
    d.assets.emplace_back(rectangle("left-asset",0,4));
    d.assets.emplace_back(rectangle("right-asset",2,6));
    LayerProperties observer{"observer","Observer"};observer.visible=false;observer.artboardId="other-board";
    d.layers.emplace_back(StaticVectorLayer{observer,StaticSource{"left-asset"}});
    LayerProperties left{"left","Left"},right{"right","Right"};
    if (onBoard) left.artboardId=right.artboardId="board";
    right.transform.translationX=1;
    d.layers.emplace_back(StaticVectorLayer{left,StaticSource{"left-asset"}});
    d.layers.emplace_back(StaticVectorLayer{right,StaticSource{"right-asset"}});
    check(d.relations.groups.insert({"other","Other","",LayerGroupMode::PassThrough,true}) &&
          d.relations.groups.assign("observer","other"),"prepare unrelated group");
    if (grouped) {
        check(d.relations.groups.insert({"outer","Outer","",LayerGroupMode::PassThrough,true}) &&
              d.relations.groups.insert({"inner","Inner","outer",LayerGroupMode::PassThrough,true}) &&
              d.relations.groups.assign("left","inner") && d.relations.groups.assign("right","inner"),
              "prepare nested groups");
        RasterMask raster{{24,8},std::vector<std::uint8_t>(24*8,255)};
        auto mask=TiledMask::fromRaster({{0,0},{24,8}},{0,0},raster);
        check(mask.ok() && d.relations.groups.setMask("inner",LayerGroupMask{std::make_shared<TiledMask>(mask.mask)}),
              "prepare group mask");
    }
    check(d.relations.groups.insert({"empty","Empty",grouped?"inner":"",LayerGroupMode::PassThrough,true}) &&
          d.relations.groups.setEmptyGroupAnchor("empty","right"),"prepare empty group anchor");
    d.relations.slices.push_back({"slice","right"});
    d.relations.guides.push_back({"guide",GuideOrientation::Vertical,2,"board"});
    check(validate(d).ok(),"scope fixture is invalid");
    return d;
}

void inspect(const Document& d,bool grouped,bool onBoard) {
    check(d.layers.size()==2 && d.artboards.size()==2 && d.relations.guides.size()==1 &&
          d.relations.groups.find("other") && d.relations.groups.groupOf("observer")=="other" &&
          findVectorAsset(d,"left-asset") && !findVectorAsset(d,"right-asset"),"unrelated document data was lost");
    const auto& p=layerProperties(d.layers.back());
    check(p.artboardId==(onBoard?std::optional<std::string>{"board"}:std::nullopt) &&
          d.relations.groups.groupOf(p.id)==(grouped?"inner":"") &&
          d.relations.groups.find("empty")->emptyAboveLayerId==p.id &&
          d.relations.slices.size()==1 && d.relations.slices.front().layerId==p.id,
          "result lost its parent, board, empty-group anchor or slice");
    if (grouped) check(d.relations.groups.find("inner")->mask.has_value(),"group mask was lost");
}

void successful(const std::filesystem::path& root,bool grouped,bool onBoard) {
    Artwork art(root);check(art.replace(fixture(grouped,onBoard)) &&
        art.select_layers({"left","right"},"right") && can_combine_shape_layers(art.document(),art.selected_layers()),"cannot select shapes in scope");
    const auto before=art.snapshot();const auto original=renderFrame(art.document(),0);
    check(original.ok() && art.combine_selected_shapes(ShapeBooleanOperation::Union),"cannot combine shapes in scope");
    inspect(art.document(),grouped,onBoard);
    const auto combined=renderFrame(art.document(),0);
    check(combined.ok() && combined.pixels.pixels==original.pixels.pixels,"union changed world-space rendering");
    const auto after=art.snapshot();
    check(art.undo() && art.snapshot()==before && art.redo() && art.snapshot()==after,"scope combination history changed");
    const auto path=root/(grouped?"grouped.iisc":"root.iisc");
    check(art.save_copy(path,SaveCopyFormat::native),"cannot save scope result");
    const auto bytes=iiFileProvider::native::File::read(path);
    const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
    check(decoded.ok(),"cannot reopen scope result");inspect(decoded.document,grouped,onBoard);
    check(renderFrame(decoded.document,0).pixels.pixels==combined.pixels.pixels,"reopened result rendered differently");
}

void rejected(const std::filesystem::path& root,Document d,const char* reason) {
    Artwork art(root);check(art.replace(std::move(d)) && art.select_layers({"left","right"},"right"),"prepare rejected scope");
    const auto before=art.snapshot();const auto revision=art.revision();
    check(!can_combine_shape_layers(art.document(),art.selected_layers()) && !art.combine_selected_shapes(ShapeBooleanOperation::Union) &&
          art.snapshot()==before && art.revision()==revision,reason);
}
}

// Only in-process document operations and synthetic worker fixtures are used;
// no application window or external service is started.
int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork art(argv[2]);check(art.replace(fixture(true,true)) && art.save(argv[3]),"cannot save agent fixture");return 0;
    }
    if (argc==3 && std::string_view(argv[1])=="--inspect") {
        const auto bytes=iiFileProvider::native::File::read(argv[2]);
        const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
        check(decoded.ok(),"cannot decode agent result");inspect(decoded.document,true,true);return 0;
    }
    check(argc==2,"a resource directory is required");
    iiFileProvider::native::TemporaryDirectory tmp(argv[1]);check(tmp.isValid(),"cannot create test resources");
    successful(tmp.path(),true,true);
    successful(tmp.path(),false,false);
    auto mixed=fixture(true,true);check(mixed.relations.groups.assign("right","outer"),"prepare mixed parents");
    rejected(tmp.path(),std::move(mixed),"mixed groups were accepted");
    auto boards=fixture(false,false);layerProperties(*findLayer(boards,"right")).artboardId="board";
    rejected(tmp.path(),std::move(boards),"mixed boards were accepted");
    auto locked=fixture(true,true);check(locked.relations.locks.setGroup("outer",LayerLock::Structure),"prepare inherited lock");
    rejected(tmp.path(),std::move(locked),"locked parent was accepted");
    auto sliced=fixture(true,true);sliced.relations.slices.push_back({"second-slice","left"});
    rejected(tmp.path(),std::move(sliced),"conflicting slices were discarded");
    auto clipped=fixture(true,true);LayerProperties top{"clipped","Clipped"};
    top.artboardId="board";top.appearance.clippedToBelow=true;
    clipped.layers.emplace_back(StaticVectorLayer{top,StaticSource{"left-asset"}});
    check(clipped.relations.groups.assign("clipped","inner"),"prepare clipping dependency");
    rejected(tmp.path(),std::move(clipped),"dependent clipping was silently changed");
    Artwork group(tmp.path());check(group.replace(fixture(true,true)) && group.select_layer_nodes({"inner"},"inner"),"select group row");
    const auto before=group.snapshot();
    check(!group.combine_selected_shapes(ShapeBooleanOperation::Union) &&
          group.snapshot()==before,"group row was mistaken for selected child shapes");
    std::cout<<"COMBINE_SHAPES_SCOPE_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
