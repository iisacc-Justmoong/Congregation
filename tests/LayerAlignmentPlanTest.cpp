#include <Canvas/LayerAlignment.h>
#include <Bitmap/TiledMask.h>
#include <iiSharedCanvas>

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
bool near(double a, double b) { return std::abs(a - b) < 1e-9; }
Document fixture() {
    Document doc; doc.extent = {32, 24};
    auto padded = makeRasterLayer(4, 2, 0);
    for (int y = 0; y < 2; ++y)
        for (int x = 1; x < 3; ++x) padded.pixels[std::size_t(y) * 4 + x] = 0xffffffffU;
    doc.assets.emplace_back(RasterAsset{"padded", std::move(padded)});
    doc.assets.emplace_back(RasterAsset{"two", makeRasterLayer(2, 2, 0xffffffffU)});
    doc.assets.emplace_back(RasterAsset{"three", makeRasterLayer(3, 2, 0xffffffffU)});
    doc.layers.emplace_back(StaticBitmapLayer{{"a", "A"}, StaticSource{"padded"}});
    doc.layers.emplace_back(StaticBitmapLayer{{"b", "B"}, StaticSource{"two"}});
    doc.layers.emplace_back(StaticBitmapLayer{{"c", "C"}, StaticSource{"three"}});
    layerProperties(doc.layers[0]).transform.translationX = 1;
    layerProperties(doc.layers[1]).transform.translationX = 10;
    layerProperties(doc.layers[2]).transform.translationX = 20;
    return doc;
}
}
int main() try {
    const auto doc = fixture();
    const std::vector<std::string> ids{"a", "b", "c"};
    const auto left = plan_layer_layout(doc, ids, 0, std::nullopt,
                                        LayerLayoutCommand::align_left, 100);
    require(left && left->size() == 3 && near((*left)[0].x, 0) &&
            near((*left)[1].x, -8) && near((*left)[2].x, -18),
            "alignment did not use occupied alpha bounds");
    const auto right = plan_layer_layout(doc, ids, 0, CanvasRegion{{4,3},{9,9}},
                                         LayerLayoutCommand::align_right, 100);
    require(right && near((*right)[0].x, 9) && near((*right)[1].x, 1) &&
            near((*right)[2].x, -10), "selection bounds were not the reference");
    const auto edges = plan_layer_layout(doc, ids, 0, std::nullopt,
                                         LayerLayoutCommand::distribute_right, 100);
    require(edges && near((*edges)[0].x, 0) && near((*edges)[1].x, 1.5) &&
            near((*edges)[2].x, 0), "edge distribution was not evenly spaced");
    const auto centers = plan_layer_layout(doc, ids, 0, std::nullopt,
                                           LayerLayoutCommand::distribute_horizontal_centers, 100);
    require(centers && near((*centers)[1].x, 1.25), "centers were not evenly spaced");
    const auto gaps = plan_layer_layout(doc, ids, 0, std::nullopt,
                                        LayerLayoutCommand::distribute_horizontal_gaps, 100);
    require(gaps && near((*gaps)[1].x, 1), "empty gaps were not evenly spaced");
    auto vertical = fixture();
    layerProperties(vertical.layers[0]).transform.translationY = 1;
    layerProperties(vertical.layers[1]).transform.translationY = 5;
    layerProperties(vertical.layers[2]).transform.translationY = 14;
    for (const auto operation : {LayerLayoutCommand::distribute_top, LayerLayoutCommand::distribute_bottom,
                                  LayerLayoutCommand::distribute_vertical_centers,
                                  LayerLayoutCommand::distribute_vertical_gaps}) {
        const auto plan = plan_layer_layout(vertical, ids, 0, std::nullopt, operation, 100);
        require(plan && near((*plan)[0].y, 0) && near((*plan)[1].y, 2.5) && near((*plan)[2].y, 0),
                "vertical distribution did not use the y axis and preserve outer layers");
    }
    const std::vector<std::string> single{"b"};
    const auto single_aligned = plan_layer_layout(doc, single, 0, CanvasRegion{{4,3},{9,9}},
                                                   LayerLayoutCommand::align_right, 100);
    require(single_aligned && near(single_aligned->front().x, 1),
            "a selected layer could not align to an explicit selection boundary");
    require(!plan_layer_layout(doc, single, 0, std::nullopt, LayerLayoutCommand::align_right, 100),
            "a lone layer aligned without another target or a selection boundary");
    require(!plan_layer_layout(doc, ids, 0, std::nullopt, LayerLayoutCommand::align_left, 1),
            "layout ignored its scan budget");
    const std::vector<std::string> duplicate{"a", "a"};
    require(!plan_layer_layout(doc, duplicate, 0, std::nullopt, LayerLayoutCommand::align_left, 100),
            "layout accepted duplicate identities");
    const std::vector<std::string> missing{"a", "missing"};
    require(!plan_layer_layout(doc, missing, 0, std::nullopt, LayerLayoutCommand::align_left, 100),
            "layout accepted a missing identity");

    auto grouped = fixture();
    require(grouped.relations.groups.insert({"group", "Group", "", LayerGroupMode::PassThrough, true}) &&
            grouped.relations.groups.insert({"nested", "Nested", "group", LayerGroupMode::PassThrough, true}) &&
            grouped.relations.groups.assign("a", "group") && grouped.relations.groups.assign("b", "nested") &&
            grouped.relations.groups.assign("c", "nested"), "cannot build the group fixture");
    layerProperties(grouped.layers[2]).visible = false;
    const CanvasRegion selection{{4,3},{9,9}};
    const auto group = plan_group_alignment(grouped, ids, "group", 0, selection,
                                             LayerLayoutCommand::align_right, 100);
    require(group && group->size() == 3 && near((*group)[0].x, 1) &&
            near((*group)[1].x, 1) && near((*group)[2].x, 1),
            "group alignment changed child spacing or used hidden content for its bounds");
    require(!plan_group_alignment(grouped, ids, "group", 0, selection,
                                   LayerLayoutCommand::distribute_right, 100),
            "a single group was distributed as separate layers");
    const std::vector<std::string> incomplete{"a", "b"};
    require(!plan_group_alignment(grouped, incomplete, "group", 0, selection,
                                   LayerLayoutCommand::align_right, 100),
            "a stale group selection produced a partial plan");
    const auto coverage = TiledMask::fromRaster({{0,0},{8,8}}, {0,0}, RasterMask{{2,2},{255,0,0,255}});
    require(coverage.ok() && grouped.relations.groups.setMask(
                "nested", LayerGroupMask{std::make_shared<TiledMask>(coverage.mask)}),
            "cannot construct the group mask fixture");
    require(!plan_group_alignment(grouped, ids, "group", 0, selection,
                                   LayerLayoutCommand::align_right, 100),
            "group alignment detached a document-space group mask");
    std::cout << "LAYER_ALIGNMENT_PLAN_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
