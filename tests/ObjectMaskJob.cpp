#include <Application/ObjectMaskJob.h>
#include <iiSharedCanvas>
#include <fstream>
#include <iostream>
#include <stop_token>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value,const char* message) {if (!value) throw std::runtime_error(message);}
}
int main(int argc,char** argv) try {
    check(argc==3,"provide the pinned model directory and public-domain RGB fixture");
    std::ifstream input(argv[2],std::ios::binary);
    const std::vector<std::uint8_t> photo((std::istreambuf_iterator<char>(input)),{});
    check(photo.size()==384U*288U*3U,"the object photo fixture is incomplete");
    Document document;document.extent={384,288};
    auto pixels=makeRasterLayer(384,288,0);
    for (std::size_t i=0;i<pixels.pixels.size();++i)
        pixels.pixels[i]=0xff000000U | (std::uint32_t(photo[i*3])<<16) |
                         (std::uint32_t(photo[i*3+1])<<8) | photo[i*3+2];
    document.assets.emplace_back(RasterAsset{"photo",std::move(pixels)});
    document.layers.emplace_back(StaticBitmapLayer{{"source","Source"},StaticSource{"photo"}});
    const auto before=encodeIisc(document);
    ii::visual::vision::Limits limits;limits.tensor_bytes=std::size_t{1}<<30;
    const ObjectMaskJobRequest request{document,"source",0,{{0,0},{384,288}},
                                       std::filesystem::absolute(argv[1]),limits,{65536,64U*1024U*1024U},{}};
    const auto result=execute_object_mask_job(request);
    if (!result) std::cerr<<result.error()<<'\n';
    check(result && result->object_count>=2 && result->relations.groups.groups().size()==result->object_count,
          "one selected layer with two real objects should produce independent groups");
    const auto& groups=result->relations.groups.groups();
    check(groups[0].mask && groups[1].mask && groups[0].emptyAboveLayerId=="source" &&
          groups[1].emptyAboveLayerId=="source" &&
          !groups[0].mask->coverage->equivalent(*groups[1].mask->coverage),
          "each detected object requires distinct inferred coverage above its source");
    check(before.ok() && encodeIisc(document).bytes==before.bytes,"the worker must not edit its borrowed source");
    DocumentHistory history(document);
    check(history.setSelectionLayerRelations(result->relations).changed && history.undo().changed &&
          document.relations.groups.groups().empty() && history.redo().changed &&
          document.relations.groups.groups().size()==result->object_count,
          "all object masks must publish and undo in one transaction");
    std::stop_source cancelled;cancelled.request_stop();auto stopped=request;stopped.stop=cancelled.get_token();
    check(!execute_object_mask_job(stopped),"cancel before reading or processing model resources");
    auto missing=request;missing.model_directory=std::filesystem::absolute(argv[1])/"missing";
    check(!execute_object_mask_job(missing),"reject unavailable model files without editing a document");
    std::cout<<"OBJECT_MASK_JOB_OK "<<result->object_count<<" objects\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
