#include <iiSDKCore/Scene/Scene.h>
#include <Scene/Scene3DJob.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <type_traits>

using namespace congregation::native;

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}

// A real product policy, codec, scene archive and renderer are exercised as
// detached values. The fixture never opens the product GUI or a device.
int main(int argc, char** argv) {
    static_assert(!std::is_same_v<ii::scene::Scene, ii::scene3d::Scene>);
    require(argc==2,"A scene policy resource is required");
    std::ifstream file(argv[1],std::ios::binary);
    require(bool(file),"The scene policy could not be read");
    const std::string bytes{std::istreambuf_iterator<char>{file},{}};
    const auto policy=parse_scene_3d_policy(bytes);
    require(bool(policy),"The product scene policy is invalid");

    const RasterLayer source{2,2,{0xffff0000U,0xff00ff00U,0xff0000ffU,0xffffffffU}};
    const auto postcard=prepare_scene_3d_postcard(source,"Postcard",*policy);
    require(bool(postcard),"Creating a 3D postcard failed");
    require(postcard->preview.pixels==source.pixels,"The source preview changed");
    const auto decoded=decode_scene_archive(postcard->archive,policy->limits,
                                             policy->maximum_archive_bytes,policy->maximum_lights);
    require(bool(decoded) && decoded->state.source && decoded->state.graph.objects.size()==1,
            "The postcard archive did not preserve its graph");
    const auto id=decoded->state.graph.objects.front().id;
    require(decoded->state.labels.at(id)=="Postcard" && decoded->state.source->textures.size()==1,
            "The postcard did not retain its label and texture");

    const auto tiled=prepare_scene_3d_tiled_painting(source,"Tiles",*policy);
    require(bool(tiled),"Creating a tiled painting failed");
    const auto tiled_archive=decode_scene_archive(tiled->archive,policy->limits,
                                                   policy->maximum_archive_bytes,policy->maximum_lights);
    require(bool(tiled_archive) && tiled_archive->state.source &&
            std::ranges::any_of(tiled_archive->state.source->meshes.front().texcoords,
                                [](const auto& uv) {return uv[0]>1 || uv[1]>1;}),
            "Tiled texture coordinates were not retained in the archive");
    require(!prepare_scene_3d_postcard(RasterLayer{},"Empty",*policy),
            "An empty image was accepted as a 3D postcard");
    require(source.pixels.front()==0xffff0000U,"A detached job mutated its source");
    return 0;
}
