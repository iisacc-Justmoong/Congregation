#include <Canvas/Artwork.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool v,const char* m){if(!v)throw std::runtime_error(m);}
VectorAsset rectangle(const char* id,double left,double right,std::uint32_t color=0xff336699U){
    VectorPath path;path.fill=SolidPaint{color};
    path.commands={MoveTo{{left,0}},LineTo{{right,0}},LineTo{{right,2}},LineTo{{left,2}},ClosePath{}};
    return {id,{8,2},{path}};
}
Document fixture(bool locked=false,bool mismatch=false){
    Document d;d.extent={8,2};
    d.assets.emplace_back(rectangle("left-asset",0,4));
    d.assets.emplace_back(rectangle("right-asset",2,6,mismatch?0xff112233U:0xff336699U));
    LayerProperties observer{"observer","Observer"};observer.visible=false;
    d.layers.emplace_back(StaticVectorLayer{observer,StaticSource{"left-asset"}});
    d.layers.emplace_back(StaticVectorLayer{{"left","Left"},StaticSource{"left-asset"}});
    LayerProperties right{"right","Right"};right.transform.translationX=1;
    d.layers.emplace_back(StaticVectorLayer{right,StaticSource{"right-asset"}});
    if(locked)d.relations.locks.setLayer("right",LayerLock::Structure);
    return d;
}
void pixels(const Document& d,const std::vector<int>& expected){
    auto image=renderFrame(d,0);check(image.ok(),"Cannot render compound shape");
    for(std::size_t x=0;x<expected.size();++x)
        check(bool(image.pixels.pixels[x]>>24)==bool(expected[x]),"Boolean coverage differs");
}
}
// Every fixture is caller-owned. No application window, GUI or system service
// is launched; selection, geometry and history are exercised in-process.
int main(int argc,char** argv) try {
    if(argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork art(argv[2]);check(art.replace(fixture()) && art.select("right") && art.save(argv[3]),"Cannot create Boolean agent fixture");return 0;
    }
    if(argc==4 && std::string_view(argv[1])=="--inspect") {
        const auto bytes=iiFileProvider::native::File::read(argv[2]);
        const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
        check(decoded.ok(),"Cannot decode Boolean agent result");const auto operation=std::string_view(argv[3]);
        if(operation=="union")pixels(decoded.document,{1,1,1,1,1,1,1,0});
        else if(operation=="subtract")pixels(decoded.document,{1,1,1,0,0,0,0,0});
        else if(operation=="intersect")pixels(decoded.document,{0,0,0,1,0,0,0,0});
        else if(operation=="xor")pixels(decoded.document,{1,1,1,0,1,1,1,0});
        else throw std::runtime_error("Unknown Boolean inspection");
        check(decoded.document.layers.size()==2 && findVectorAsset(decoded.document,"left-asset"),"Agent lost shared geometry");return 0;
    }
    check(argc==2,"A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory tmp(argv[1]);check(tmp.isValid(),"Cannot create test resources");
    for(const auto& [operation,expected]:std::vector<std::pair<ShapeBooleanOperation,std::vector<int>>>{
        {ShapeBooleanOperation::Union,{1,1,1,1,1,1,1,0}},
        {ShapeBooleanOperation::Subtract,{1,1,1,0,0,0,0,0}},
        {ShapeBooleanOperation::Intersect,{0,0,0,1,0,0,0,0}},
        {ShapeBooleanOperation::ExclusiveOr,{1,1,1,0,1,1,1,0}}}) {
        Artwork art(tmp.path());check(art.replace(fixture()) && art.select_layers({"left","right"},"right"),"Cannot prepare shapes");
        const auto before=art.snapshot();
        check(art.combine_selected_shapes(operation),"Cannot combine selected shapes");
        check(art.document().layers.size()==2 && art.selected_layers().size()==1,"Combination did not select one result");
        const auto* selected=findLayer(art.document(),art.selected());
        const auto* vector=selected ? std::get_if<StaticVectorLayer>(selected) : nullptr;
        const auto* asset=vector ? findVectorAsset(art.document(),vector->content.assetId) : nullptr;
        check(asset && asset->shape && asset->paths.size()==2,"The editable Boolean expression was lost");
        check(findVectorAsset(art.document(),"left-asset") && !findVectorAsset(art.document(),"right-asset"),
              "Shared or unreferenced source assets were mishandled");
        pixels(art.document(),expected);
        const auto after=art.snapshot();check(art.undo() && art.snapshot()==before && art.redo() && art.snapshot()==after,
                                             "Combination is not one reversible transaction");
        const auto path=tmp.path()/(std::to_string(static_cast<int>(operation))+".iisc");check(art.save_copy(path,SaveCopyFormat::native),"Cannot save compound shape");
        const auto bytes=iiFileProvider::native::File::read(path);
        const auto reopened=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
        check(reopened.ok(),"Cannot reopen compound shape");pixels(reopened.document,expected);
    }
    {
        auto curve=fixture();auto* source=findVectorAsset(curve,"left-asset");
        source->paths[0].commands[1]=CubicTo{{1,.25},{3,1.75},{4,0}};
        Artwork art(tmp.path());check(art.replace(std::move(curve)) && art.select_layers({"left","right"},"right"),"Cannot prepare curved shapes");
        check(art.combine_selected_shapes(ShapeBooleanOperation::Union),"Cannot combine a curved shape");
        const auto* layer=findLayer(art.document(),art.selected());
        const auto* vector=layer?std::get_if<StaticVectorLayer>(layer):nullptr;
        const auto* asset=vector?findVectorAsset(art.document(),vector->content.assetId):nullptr;
        check(asset && asset->shape && std::holds_alternative<CubicTo>(asset->paths[0].commands[1]),"A cubic curve was flattened");
        const auto cubic=std::get<CubicTo>(asset->paths[0].commands[1]);
        check(cubic.control1.x==1 && cubic.control1.y==.25 && cubic.control2.x==3 && cubic.control2.y==1.75,
              "A curve control point changed");
        bool translated=false;
        for(const auto& node:asset->shape->nodes) if(node.kind==ShapeExpressionKind::Transform && node.transform.translationX==1) translated=true;
        check(translated,"An operand transform was not retained");
    }
    for(const auto& [locked,mismatch]:std::vector<std::pair<bool,bool>>{{true,false},{false,true}}){
        Artwork art(tmp.path());check(art.replace(fixture(locked,mismatch)) && art.select_layers({"left","right"},"right"),"Cannot prepare rejected shapes");
        const auto before=art.snapshot();const auto selected=art.selected_layers();const auto revision=art.revision();
        check(!art.combine_selected_shapes(ShapeBooleanOperation::Union) && art.snapshot()==before &&
              art.selected_layers()==selected && art.revision()==revision,"An invalid combination changed its inputs");
    }
    std::cout<<"COMBINE_SHAPES_ARTWORK_OK\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
