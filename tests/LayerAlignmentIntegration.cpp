#include <Canvas/Artwork.h>
#include <Canvas/LayerAlignment.h>
#include <iiFileProvider>
#include <iiSharedCanvas>

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
// All data and the temporary file are owned by this headless test.
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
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
double x(const Document& doc, const char* id) {
    const auto* item = findLayer(doc, id);
    if (!item) throw std::runtime_error("missing fixture layer");
    return layerProperties(*item).transform.translationX;
}
bool near(double a, double b) { return std::abs(a - b) < 1e-9; }
}
int main(int argc, char** argv) try {
    require(argc == 2, "an isolated resources directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(argv[1]);
    require(temporary.isValid(), "cannot create alignment fixture");
    Artwork art(temporary.path());
    require(art.replace(fixture()) && art.select_layers({"a", "b", "c"}, "b"),
            "cannot select alignment fixture");
    const auto before = art.snapshot();
    require(art.layout_selected_layers(LayerLayoutCommand::align_left, 0),
            "left alignment failed");
    require(near(x(art.document(), "a"), 1) && near(x(art.document(), "b"), 2) &&
            near(x(art.document(), "c"), 2),
            "left alignment used the bitmap canvas instead of occupied alpha bounds");
    const auto aligned = art.snapshot();
    const auto revision = art.revision();
    require(art.layout_selected_layers(LayerLayoutCommand::align_left, 0) &&
            art.snapshot() == aligned && art.revision() == revision,
            "an unchanged alignment created another document edit");
    require(art.undo() && art.snapshot() == before && art.redo() && art.snapshot() == aligned &&
            art.undo() && art.snapshot() == before,
            "alignment was not a single reversible edit");

    require(art.layout_selected_layers(LayerLayoutCommand::distribute_left, 0) &&
            near(x(art.document(), "a"), 1) && near(x(art.document(), "b"), 11) &&
            near(x(art.document(), "c"), 20),
            "left-edge distribution did not preserve outer targets");
    require(art.undo() && art.snapshot() == before, "edge distribution was not reversible");
    require(art.layout_selected_layers(LayerLayoutCommand::distribute_right, 0) &&
            near(x(art.document(), "b"), 11.5),
            "right-edge distribution ignored differing content widths");
    require(art.undo() && art.snapshot() == before, "right-edge distribution was not reversible");
    require(art.layout_selected_layers(LayerLayoutCommand::distribute_horizontal_centers, 0) &&
            near(x(art.document(), "b"), 11.25),
            "center distribution did not use the centers of occupied content");
    require(art.undo() && art.snapshot() == before, "center distribution was not reversible");
    require(art.layout_selected_layers(LayerLayoutCommand::distribute_horizontal_gaps, 0) &&
            near(x(art.document(), "b"), 11),
            "gap distribution did not account for different content widths");
    require(art.undo() && art.snapshot() == before, "gap distribution was not reversible");

    require(art.set_selection(SelectionGeometry::Rectangle, {4, 3}, {13, 12}) &&
            art.layout_selected_layers(LayerLayoutCommand::align_right, 0),
            "selection-bounds alignment failed");
    require(near(x(art.document(), "a"), 10) && near(x(art.document(), "b"), 11) &&
            near(x(art.document(), "c"), 10),
            "alignment did not use the pixel selection as its reference");
    require(art.undo() && art.snapshot() == before && art.has_selection(),
            "selection-bounds alignment lost its selection or history");

    auto locked_doc = fixture(); locked_doc.relations.locks.setLayer("b", LayerLock::Transform);
    Artwork locked(temporary.path());
    require(locked.replace(std::move(locked_doc)) && locked.select_layers({"a", "b", "c"}, "b"),
            "cannot create locked alignment fixture");
    const auto locked_before = locked.snapshot(); const auto locked_revision = locked.revision();
    require(!locked.layout_selected_layers(LayerLayoutCommand::align_left, 0) &&
            locked.snapshot() == locked_before && locked.revision() == locked_revision,
            "a locked layer permitted a partial alignment");

    auto group_doc = fixture();
    require(group_doc.relations.groups.insert({"group", "Group", "", LayerGroupMode::PassThrough, true}) &&
            group_doc.relations.groups.insert({"nested", "Nested", "group", LayerGroupMode::PassThrough, true}) &&
            group_doc.relations.groups.assign("a", "group") && group_doc.relations.groups.assign("b", "nested") &&
            group_doc.relations.groups.assign("c", "nested"), "cannot construct group alignment fixture");
    layerProperties(group_doc.layers[2]).visible = false;
    Artwork group_art(temporary.path());
    require(group_art.replace(std::move(group_doc)) && group_art.select_layers({"a", "b", "c"}, "b"),
            "cannot select the group alignment fixture");
    const auto group_before = group_art.snapshot();
    require(!group_art.layout_selected_layers(LayerLayoutCommand::align_right, 0, "group") &&
            group_art.snapshot() == group_before, "a group moved without a reference selection");
    require(group_art.set_selection(SelectionGeometry::Rectangle, {4,3}, {13,12}) &&
            group_art.layout_selected_layers(LayerLayoutCommand::align_right, 0, "group") &&
            near(x(group_art.document(), "a"), 2) && near(x(group_art.document(), "b"), 11) &&
            near(x(group_art.document(), "c"), 21), "group alignment changed the spacing of its descendants");
    const auto group_after = group_art.snapshot();
    require(group_art.undo() && group_art.snapshot() == group_before &&
            group_art.redo() && group_art.snapshot() == group_after,
            "group alignment was not one reversible transaction");

    auto group_locked_doc = fixture();
    require(group_locked_doc.relations.groups.insert({"group", "Group", "", LayerGroupMode::PassThrough, true}) &&
            group_locked_doc.relations.groups.assign("a", "group") &&
            group_locked_doc.relations.groups.assign("b", "group"), "cannot construct locked group fixture");
    group_locked_doc.relations.locks.setLayer("b", LayerLock::Transform);
    Artwork group_locked(temporary.path());
    require(group_locked.replace(std::move(group_locked_doc)) && group_locked.select_layers({"a", "b"}, "a") &&
            group_locked.set_selection(SelectionGeometry::Rectangle, {4,3}, {13,12}),
            "cannot select locked group fixture");
    const auto group_locked_before = group_locked.snapshot();
    require(!group_locked.layout_selected_layers(LayerLayoutCommand::align_right, 0, "group") &&
            group_locked.snapshot() == group_locked_before,
            "a locked group member allowed a partial rigid alignment");

    {
        auto mixed=fixture();
        require(mixed.relations.groups.insert({"g","Group","",LayerGroupMode::PassThrough,true}) &&
                mixed.relations.groups.assign("a","g") && mixed.relations.groups.assign("b","g"),
                "cannot create mixed group alignment fixture");
        const auto coverage=TiledMask::fromRaster({{0,0},{4,2}},{0,0},RasterMask{{4,2},{255,0,0,255,255,0,0,255}});
        require(coverage.ok() && mixed.relations.groups.setMask("g",LayerGroupMask{std::make_shared<TiledMask>(coverage.mask)}),
                "cannot create group alignment coverage");
        Artwork rows(temporary.path());
        require(rows.replace(std::move(mixed)) && rows.select_layer_nodes({"g","c"},"g"),
                "cannot select a group and layer for alignment");
        const auto start=rows.snapshot();
        require(rows.layout_selected_layers(LayerLayoutCommand::align_right,0) &&
                near(x(rows.document(),"a"),12) && near(x(rows.document(),"b"),21) &&
                near(x(rows.document(),"c"),20) &&
                near(rows.document().relations.groups.find("g")->mask->transform.translationX,11),
                "mixed alignment did not move a group and its mask as one object");
        require(rows.undo() && rows.snapshot()==start,"mixed group alignment did not undo atomically");
        require(rows.set_selected_layers_linked(true),"cannot link mixed alignment targets");
        const auto linked=rows.snapshot();
        require(!rows.layout_selected_layers(LayerLayoutCommand::align_right,0) && rows.snapshot()==linked,
                "conflicting linked target movements were published partially");
        require(rows.select_layer_nodes({"g"},"g") &&
                rows.set_selection(SelectionGeometry::Rectangle,{4,3},{13,12}) &&
                rows.layout_selected_layers(LayerLayoutCommand::align_right,0) &&
                near(x(rows.document(),"a"),2) && near(x(rows.document(),"b"),11) &&
                near(x(rows.document(),"c"),21) &&
                near(rows.document().relations.groups.find("g")->mask->transform.translationX,1),
                "alignment did not move a linked outside layer with a masked group");
        require(rows.undo() && rows.snapshot()==linked,"linked group alignment did not undo atomically");
    }

    const std::vector<std::string> ids{"a", "b", "c"};
    require(!plan_layer_layout(art.document(), ids, 0, std::nullopt,
                               LayerLayoutCommand::align_left, 1),
            "layout ignored the caller's scan budget");
    const std::vector<std::string> missing{"missing"};
    require(!plan_layer_layout(art.document(), missing, 0, std::nullopt,
                               LayerLayoutCommand::align_left, 1000),
            "layout accepted a missing layer");
    std::cout << "LAYER_ALIGNMENT_INTEGRATION_OK\n";
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
