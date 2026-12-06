#include <Canvas/Artwork.h>
#include <Canvas/ObjectMaskPlan.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value,const char* message) {if (!value) throw std::runtime_error(message);}
Document fixture() {
    Document doc;doc.extent={2,2};doc.assets.emplace_back(RasterAsset{"pixels",makeRasterLayer(2,2,0xffff0000U)});
    doc.layers.emplace_back(StaticBitmapLayer{{"other","Other"},StaticSource{"pixels"}});
    doc.layers.emplace_back(StaticBitmapLayer{{"source","Source"},StaticSource{"pixels"}});
    return doc;
}
}
int main(int argc,char** argv) try {
    check(argc==2,"provide a test resource directory");
    iiFileProvider::native::TemporaryDirectory temp(argv[1]);check(temp.isValid(),"cannot reserve a test directory");
    Artwork art(temp.path());check(art.replace(fixture()) && art.select_layers({"source"},"source"),"prepare the document");
    const std::vector<ObjectMaskGroup> objects{{"one","One",{{2,2},{255,0,0,0}}},
                                                {"two","Two",{{2,2},{0,0,0,255}}}};
    const auto plan=plan_object_mask_groups({art.document(),"source",{{0,0},{2,2}},objects,4,64,{8,16384}});
    check(bool(plan),"prepare independent mask groups");
    const auto before=art.snapshot();const auto revision=art.revision(),generation=art.history_generation();
    check(!art.apply_object_mask_groups("source",revision+1,generation,*plan,4) && art.snapshot()==before,
          "reject a stale revision without changing the document");
    auto modified=*plan;check(modified.groups.assign("other","one"),"prepare an unrelated relationship change");
    check(!art.apply_object_mask_groups("source",revision,generation,std::move(modified),4) && art.snapshot()==before,
          "do not accept unrelated relationship changes from a worker");
    check(art.apply_object_mask_groups("source",revision,generation,*plan,4) &&
          art.document().relations.groups.groups().size()==2,"publish all object masks");
    const auto after=art.snapshot();
    check(art.undo() && art.snapshot()==before && art.redo() && art.snapshot()==after,
          "object groups must share one undo and redo transaction");
    const auto unchanged=art.snapshot();
    check(!art.apply_object_mask_groups("source",revision,generation,*plan,4) && art.snapshot()==unchanged,
          "a completed worker must not be applied a second time");
    std::cout<<"OBJECT_MASK_ARTWORK_OK\n";return 0;
} catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
