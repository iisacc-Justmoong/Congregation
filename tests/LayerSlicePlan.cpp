#include <Canvas/LayerSlicePlan.h>
#include <iiSharedCanvas>

#include <cstdint>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

// This owned document exercises actual alpha, a held bitmap keyframe and
// interpolated motion; planners may borrow it but cannot publish edits.
Document fixture() {
    Document document; document.extent={32,32}; document.timeline.frameCount=3;
    auto first=makeRasterLayer(4,2,0), second=makeRasterLayer(4,2,0);
    for (int y=0;y<2;++y) {
        first.pixels[std::size_t(y)*4+1]=0xff123456;
        first.pixels[std::size_t(y)*4+2]=0xff123456;
        second.pixels[std::size_t(y)*4+3]=0xffabcdef;
    }
    document.assets.emplace_back(RasterAsset{"first",std::move(first)});
    document.assets.emplace_back(RasterAsset{"second",std::move(second)});
    DynamicBitmapContent frames; frames.frameIndices={1,2};
    document.layers.emplace_back(DynamicBitmapLayer{{"animated","Animated"},std::move(frames)});
    document.frames={{1,{{"animated","first"}}},{2,{{"animated","second"}}}};
    LayerProperties properties{"motion","Motion"};
    properties.transform.translationX=10; properties.transform.translationY=20;
    MotionValue start,end; end.position={4,2};
    properties.motion={{0,start},{2,end}};
    document.layers.emplace_back(StaticBitmapLayer{std::move(properties),StaticSource{"first"}});
    return document;
}
bool contains(const CanvasRegion& region,int x,int y) {
    return x>=region.origin.x && y>=region.origin.y &&
        std::int64_t(x)<std::int64_t(region.origin.x)+region.extent.width &&
        std::int64_t(y)<std::int64_t(region.origin.y)+region.extent.height;
}
}

int main() try {
    auto document=fixture();
    const LayerSliceBudgets budget{6,128,16,10000};
    const auto added=plan_new_layer_slice(document,"motion","slice-motion",budget);
    require(added && added->slices.size()==1 && added->slices[0].layerId=="motion" &&
            document.relations.slices.empty(),"planning must borrow rather than mutate the source");
    document.relations=*added;
    auto animated=plan_new_layer_slice(document,"animated","slice-animation",budget);
    require(animated && animated->slices.size()==2,"a dynamic layer could not be sliced");
    require(!plan_new_layer_slice(document,"motion","duplicate-layer",budget) &&
            !plan_new_layer_slice(document,"animated","slice-motion",budget) &&
            !plan_new_layer_slice(document,"missing","slice-missing",budget),
            "duplicate identities, duplicate targets or missing layers were accepted");
    document.relations=*animated;
    const auto geometry=derive_layer_slices(document,budget);
    require(geometry && geometry->layers.size()==2 &&
            geometry->layers[0].bounds==CanvasRegion{{11,20},{6,4}} &&
            geometry->layers[1].bounds==CanvasRegion{{1,0},{3,2}},
            "the complete animation and transformed opaque bounds were not preserved");
    for (int y=0;y<32;++y) for (int x=0;x<32;++x) {
        const bool covered=contains(geometry->layers[0].bounds,x,y) || contains(geometry->layers[1].bounds,x,y);
        int automatic=0; for (const auto& region:geometry->automatic) automatic+=contains(region,x,y);
        require(automatic==(covered ? 0 : 1),"automatic slices do not partition the unoccupied canvas");
    }
    auto changed=document;
    layerProperties(changed.layers[1]).transform.translationX=-4;
    const auto moved=derive_layer_slices(changed,budget);
    require(moved && moved->layers[0].bounds.origin.x==-3,
            "editing a source transform did not update derived slice bounds");
    require(!derive_layer_slices(document,LayerSliceBudgets{5,128,16,10000}) &&
            !derive_layer_slices(document,LayerSliceBudgets{6,7,16,10000}) &&
            !derive_layer_slices(document,LayerSliceBudgets{6,128,1,10000}) &&
            !derive_layer_slices(document,LayerSliceBudgets{6,128,16,1}),
            "an exhausted frame, pixel, slice or partition budget was ignored");
    auto masked=document; layerProperties(masked.layers[1]).appearance.blendIf=BlendIf{};
    require(!derive_layer_slices(masked,budget),"an unsupported appearance produced invented bounds");
    const auto cleared=plan_clear_layer_slices(document);
    require(cleared && cleared->slices.empty() && document.relations.slices.size()==2,
            "clearing slices changed the source or left references behind");
    document.relations=*cleared;
    const auto empty=derive_layer_slices(document,budget);
    require(empty && empty->layers.empty() && empty->automatic==std::vector<CanvasRegion>{{{0,0},{32,32}}},
            "an empty explicit set must leave one automatic canvas slice");
    std::cout << "LAYER_SLICE_PLAN_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}
