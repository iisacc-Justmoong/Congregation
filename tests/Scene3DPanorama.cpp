#include <Scene/Scene3DJob.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

using namespace congregation::native;
namespace {
void require(bool value,const char* message) {if (!value) throw std::runtime_error(message);}
std::string read(const char* path) {
    std::ifstream file(path,std::ios::binary);require(bool(file),"Cannot read the product resource");
    return {std::istreambuf_iterator<char>{file},{}};
}
double dot(const ii::visual::geometry::Vec3& a,const ii::visual::geometry::Vec3& b) {
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}
}
int main(int argc,char** argv) try {
    require(argc==3,"The policy and catalog resources are required");
    const auto policy=parse_scene_3d_policy(read(argv[1]));
    auto catalog_bytes=read(argv[2]);const auto catalog=parse_scene_3d_mesh_presets(catalog_bytes);
    require(bool(policy) && bool(catalog),"Invalid product policy or preset catalog");
    const auto panorama=std::ranges::find(*catalog,"spherical-panorama",&Scene3DMeshPreset::id);
    const auto sphere=std::ranges::find(*catalog,"sphere",&Scene3DMeshPreset::id);
    require(panorama!=catalog->end() && sphere!=catalog->end() && panorama->kind==Scene3DMeshKind::panorama,
            "The panorama preset is absent from the product catalog");
    auto mesh=generate_scene_3d_mesh(*panorama,policy->limits.geometry);
    auto ordinary=generate_scene_3d_mesh(*sphere,policy->limits.geometry);
    require(bool(mesh) && bool(ordinary) && !mesh->indices.empty(),"Cannot generate panorama or sphere geometry");
    require(dot(mesh->positions.front(),mesh->normals.front())<0 &&
            dot(ordinary->positions.front(),ordinary->normals.front())>0,
            "Panorama normals are not inward or the ordinary sphere changed");
    const auto& a=mesh->positions[mesh->indices[0]];const auto& b=mesh->positions[mesh->indices[1]];
    const auto& c=mesh->positions[mesh->indices[2]];
    const ii::visual::geometry::Vec3 u{b[0]-a[0],b[1]-a[1],b[2]-a[2]},v{c[0]-a[0],c[1]-a[1],c[2]-a[2]};
    const ii::visual::geometry::Vec3 normal{u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};
    require(dot(a,normal)<0,"The panorama triangle winding is not inward");
    const auto at=catalog_bytes.find("[-1,0,0]");require(at!=std::string::npos,"The panorama direction resource is absent");
    catalog_bytes.replace(at,8,"[0,0,0]");
    require(!parse_scene_3d_mesh_presets(catalog_bytes),"A zero panorama direction was accepted");

    RasterLayer source{64,32,{}};source.pixels.resize(64*32);
    for (int y=0;y<32;++y) for (int x=0;x<64;++x)
        source.pixels[y*64+x]=x<32 ? 0xff00ff00U : 0xffff0000U;
    auto prepared=prepare_scene_3d_preset(source,*panorama,*policy);
    if (!prepared) throw std::runtime_error(prepared.error());
    require(prepared->preview.width==64 && prepared->preview.height==32,"Panorama preview dimensions changed");
    const auto left=prepared->preview.pixels[16*64+8],right=prepared->preview.pixels[16*64+55];
    require((left>>24)==255 && ((left>>8)&255)>200 && ((left>>16)&255)<20 &&
            (right>>24)==255 && ((right>>16)&255)>200 && ((right>>8)&255)<20,
            "The panorama preview is dark, reversed or missing the source texture");
    const auto archive=decode_scene_archive(prepared->archive,policy->limits,policy->maximum_archive_bytes,policy->maximum_lights);
    require(bool(archive) && archive->state.source && archive->state.source->textures.size()==1 &&
            archive->view.camera.position.x==0 && archive->view.camera.position.y==0 && archive->view.camera.position.z==0 &&
            archive->view.camera.target.x<0 && archive->view.camera.near_plane>0 &&
            archive->view.camera.far_plane>panorama->radius && archive->view.ambient==1 && archive->view.lights.empty(),
            "The saved panorama lost its camera, lighting or owned texture");
    auto invalid=*panorama;invalid.panorama_direction={0,0,0};
    require(!prepare_scene_3d_preset(source,invalid,*policy),"A zero camera direction was accepted by the job");
    require(source.pixels.front()==0xff00ff00U,"Preparing a panorama mutated the source");
    return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
