#include <Canvas/Artwork.h>
#include <Canvas/GroupVectorMaskRasterization.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool value,const std::string& message) {if (!value) throw std::runtime_error(message);}

// Each fixture owns its masks and pixels. A shared work path exercises the
// case where the original vector asset must remain after rasterization.
Document fixture(bool raster=true,bool feather=true,bool shared=true,int width=16) {
    Document document;document.extent={width,12};
    document.assets.emplace_back(RasterAsset{"child-pixels",makeRasterLayer(width,12,0xffc04020U)});
    document.layers.emplace_back(StaticBitmapLayer{{"child","Child"},StaticSource{"child-pixels"}});
    VectorPath path;path.fill=SolidPaint{0x33123456U};
    path.commands={MoveTo{{2,1}},iiSharedCanvas::LineTo{{double(width-3),1}},
                   iiSharedCanvas::LineTo{{double(width-3),9}},iiSharedCanvas::LineTo{{2,9}},ClosePath{}};
    document.assets.emplace_back(VectorAsset{"vector-mask",{width,12},{path}});
    if (shared) document.workPathAssetId="vector-mask";
    LayerGroup group{"group","Group","",LayerGroupMode::PassThrough,true};
    LayerMask vector;vector.assetId="vector-mask";vector.channel=MaskChannel::Alpha;
    vector.linkedToLayer=false;vector.outsideCoverage=0;vector.featherRadius=feather?.75:0;
    vector.transform.translationX=1;vector.transform.translationY=1;vector.transform.m21=.125;
    group.vectorMask=vector;
    if (raster) {
        RasterMask pixels{{width+4,16},std::vector<std::uint8_t>(std::size_t(width+4)*16)};
        for (int y=0;y<16;++y) for (int x=0;x<width+4;++x)
            pixels.alpha[std::size_t(y)*(width+4)+x]=std::uint8_t(48+(x*17+y*11)%208);
        auto coverage=TiledMask::fromRaster({{-2,-2},{width+4,16}},{-2,-2},pixels);
        require(coverage.ok(),"prepare existing group mask");
        LayerGroupMask mask;mask.coverage=std::make_shared<const TiledMask>(std::move(coverage.mask));
        mask.transform.translationX=1;mask.transform.translationY=-1;
        group.mask=std::move(mask);
    }
    require(document.relations.groups.insert(std::move(group)) &&
            document.relations.groups.assign("child","group") && validate(document).ok(),"prepare valid masked group");
    return document;
}

void same_render(const Document& before,const Document& after) {
    const auto a=renderFrame(before,0),b=renderFrame(after,0);
    require(a.ok() && b.ok() && a.pixels.width==b.pixels.width && a.pixels.height==b.pixels.height,
            "render masked group");
    for (std::size_t i=0;i<a.pixels.pixels.size();++i) {
        const auto x=a.pixels.pixels[i],y=b.pixels.pixels[i];
        require(std::abs(int(x>>24)-int(y>>24))<=1,"rasterization changed group coverage");
        if ((x>>24) && (y>>24)) require((x&0xffffffU)==(y&0xffffffU),"rasterization changed child colors");
    }
}

void inspect(const Document& before,const Document& after,bool shared) {
    const auto* group=after.relations.groups.find("group");
    require(group && group->mask && !group->vectorMask &&
            bool(findVectorAsset(after,"vector-mask"))==shared &&
            findRasterAsset(after,"child-pixels") &&
            findRasterAsset(after,"child-pixels")->pixels.pixels==
                findRasterAsset(before,"child-pixels")->pixels.pixels,
            "rasterization lost a mask, shared path or child pixels");
    same_render(before,after);
}

void combined(const std::filesystem::path& root,int width) {
    auto original=fixture(true,true,true,width);
    Artwork art(root);require(art.replace(original) && art.select_layer_nodes({"group"},"group"),"select grouped masks");
    const auto before=art.snapshot();
    require(art.rasterize_selected_vector_masks(),"combine group masks: "+art.error());
    inspect(original,art.document(),true);
    require(art.group_mask_selected(),"the resulting pixel mask was not selected");
    const auto after=art.snapshot();
    require(art.undo() && art.snapshot()==before && art.redo() && art.snapshot()==after,
            "group mask rasterization is not one reversible edit");
    const auto path=root/("combined-"+std::to_string(width)+".iisc");
    require(art.save_copy(path,SaveCopyFormat::native),"save rasterized group mask");
    const auto bytes=iiFileProvider::native::File::read(path);
    const auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
    require(decoded.ok(),"reopen rasterized group mask");inspect(original,decoded.document,true);
}

void feather_without_existing(const std::filesystem::path& root) {
    auto original=fixture(false,true,false);
    auto* group=original.relations.groups.find("group");auto vector=*group->vectorMask;
    vector.outsideCoverage=1;vector.density=.6;vector.inverted=false;
    require(original.relations.groups.setVectorMask("group",vector),"prepare white outside coverage");
    Artwork art(root);require(art.replace(original) && art.select_layer_nodes({"group"},"group"),"select feathered vector");
    require(art.rasterize_selected_vector_masks(),"rasterize feathered vector: "+art.error());
    inspect(original,art.document(),false);
    const auto* result=art.document().relations.groups.find("group");
    require(result->mask->inverted && result->mask->density==.6,"rasterization lost vector mask controls");
}

// Nonzero outside coverage exercises the representation's density and
// inversion branches, including pixels beyond both transformed masks.
void combined_outside(const std::filesystem::path& root,bool inverted) {
    auto original=fixture();const auto* group=original.relations.groups.find("group");
    auto raster=*group->mask;auto vector=*group->vectorMask;
    vector.channel=MaskChannel::Luminance;
    if (inverted) {raster.inverted=true;vector.inverted=true;}
    else {raster.density=.4;vector.density=.5;}
    require(original.relations.groups.setMask("group",raster) &&
            original.relations.groups.setVectorMask("group",vector),"prepare outside coverage");
    Artwork art(root);require(art.replace(original) && art.select_layer_nodes({"group"},"group"),"select outside coverage");
    require(art.rasterize_selected_vector_masks(),"combine outside coverage: "+art.error());
    inspect(original,art.document(),true);
    const auto* converted=art.document().relations.groups.find("group");
    require(converted->mask->inverted==inverted,"outside coverage used the wrong representation");
}

void rejected(const std::filesystem::path& root,Document document,const char* message) {
    Artwork art(root);require(art.replace(std::move(document)) && art.select_layer_nodes({"group"},"group"),"prepare rejected group");
    const auto before=art.snapshot();const auto revision=art.revision();
    require(!art.rasterize_selected_vector_masks() && art.snapshot()==before && art.revision()==revision,message);
}

// The detached planner must enforce every caller-supplied limit before
// publication and must not mutate the source values on any failed request.
void budgets() {
    const auto document=fixture();const auto* group=document.relations.groups.find("group");
    const auto* asset=findVectorAsset(document,"vector-mask");
    require(group && group->mask && group->vectorMask && asset,"prepare planner budget fixture");
    const auto before=encodeIisc(document);require(before.ok(),"encode planner source");
    constexpr std::uint64_t work=2'000'000'000ULL;
    constexpr std::size_t bytes=64ULL*1024*1024,pixels=64ULL*1024*1024;
    require(!prepare_group_vector_mask_rasterization({*group->vectorMask,*asset,&*group->mask,1,work,bytes}) &&
            !prepare_group_vector_mask_rasterization({*group->vectorMask,*asset,&*group->mask,pixels,1,bytes}) &&
            !prepare_group_vector_mask_rasterization({*group->vectorMask,*asset,&*group->mask,pixels,work,1}),
            "group mask planner ignored a caller budget");
    const auto after=encodeIisc(document);
    require(after.ok() && after.bytes==before.bytes,"failed planner changed its source document");
}

Document read(const std::filesystem::path& path) {
    const auto bytes=iiFileProvider::native::File::read(path);
    auto decoded=decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()});
    require(decoded.ok(),"decode agent document");return std::move(decoded.document);
}
}

// These cases exercise caller-owned documents and a synthetic worker fixture;
// they do not start the application, open a GUI or access an external service.
int main(int argc,char** argv) try {
    if (argc==4 && std::string_view(argv[1])=="--fixture") {
        Artwork art(argv[2]);require(art.replace(fixture()) && art.save(argv[3]),"save group agent fixture");return 0;
    }
    if (argc==4 && std::string_view(argv[1])=="--compare") {
        inspect(read(argv[2]),read(argv[3]),true);return 0;
    }
    require(argc==2,"resource directory is required");
    iiFileProvider::native::TemporaryDirectory root(argv[1]);require(root.isValid(),"create test resources");
    budgets();
    combined(root.path(),16);combined(root.path(),260);feather_without_existing(root.path());
    combined_outside(root.path(),false);combined_outside(root.path(),true);
    auto disabled=fixture();auto mask=*disabled.relations.groups.find("group")->mask;mask.enabled=false;
    require(disabled.relations.groups.setMask("group",mask),"disable existing mask");
    rejected(root.path(),std::move(disabled),"disabled existing mask was discarded");
    auto unsupported=fixture();auto* group=unsupported.relations.groups.find("group");
    mask=*group->mask;mask.inverted=true;mask.density=.5;
    auto vector=*group->vectorMask;vector.outsideCoverage=.5;vector.density=1;
    require(unsupported.relations.groups.setMask("group",mask) &&
            unsupported.relations.groups.setVectorMask("group",vector),"prepare unrepresentable outside coverage");
    rejected(root.path(),std::move(unsupported),"unrepresentable outside coverage was changed");
    auto locked=fixture();require(locked.relations.locks.setGroup("group",LayerLock::Pixels),"lock group");
    rejected(root.path(),std::move(locked),"locked group was changed");
    std::cout<<"GROUP_VECTOR_MASK_RASTERIZATION_OK\n";return 0;
} catch (const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
