#include <Timeline/LayerGroupProjection.h>
#include <iiSharedCanvas>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Document fixture() {
    Document doc; doc.extent = {8, 8};
    doc.assets.emplace_back(RasterAsset{"pixels", makeRasterLayer(1, 1, 0xffffffffU)});
    for (const auto* id : {"a", "b", "c", "d", "e"})
        doc.layers.emplace_back(StaticBitmapLayer{{id, id}, StaticSource{"pixels"}});
    check(doc.relations.groups.insert({"outer", "Outer", "", LayerGroupMode::PassThrough, true}) &&
          doc.relations.groups.insert({"inner", "Inner", "outer", LayerGroupMode::PassThrough, true}) &&
          doc.relations.groups.insert({"empty", "Empty", "outer", LayerGroupMode::PassThrough, true}) &&
          doc.relations.groups.insert({"root-empty", "Root Empty", "", LayerGroupMode::PassThrough, true}) &&
          doc.relations.groups.assign("b", "outer") && doc.relations.groups.assign("c", "inner") &&
          doc.relations.groups.assign("d", "outer"), "could not construct projection fixture");
    return doc;
}
}
int main() try {
    auto doc = fixture();
    const auto before = doc.relations;
    const std::vector<LayerGroupRow> expected{
        {"e", "", 0, false}, {"outer", "", 0, true}, {"d", "outer", 1, false},
        {"inner", "outer", 1, true}, {"c", "inner", 2, false}, {"b", "outer", 1, false},
        {"empty", "outer", 1, true}, {"a", "", 0, false}, {"root-empty", "", 0, true}};
    check(project_layer_group_rows(doc, {}) == expected, "group hierarchy did not preserve stack order and depth");
    check(doc.relations == before, "projection changed the borrowed document");
    const std::vector<std::string> collapsed{"outer"};
    const std::vector<LayerGroupRow> expected_collapsed{
        {"e", "", 0, false}, {"outer", "", 0, true}, {"a", "", 0, false},
        {"root-empty", "", 0, true}};
    check(project_layer_group_rows(doc, collapsed) == expected_collapsed,
          "collapsing a group did not hide all nested descendants");
    check(descendant_layer_ids(doc, "outer") == std::vector<std::string>({"d", "c", "b"}) &&
          descendant_layer_ids(doc, "inner") == std::vector<std::string>({"c"}) &&
          descendant_layer_ids(doc, "empty").empty() && descendant_layer_ids(doc, "missing").empty(),
          "group selection did not collect its descendants in visual order");
    auto flat = fixture(); flat.relations.groups = {};
    const std::vector<LayerGroupRow> flat_rows{{"e", "", 0, false}, {"d", "", 0, false},
        {"c", "", 0, false}, {"b", "", 0, false}, {"a", "", 0, false}};
    check(project_layer_group_rows(flat, {}) == flat_rows, "ungrouped layer display changed");
    // Empty object-mask groups are displayed directly above their sibling
    // source, while their containing group's real children keep stack order.
    auto anchored = fixture();
    check(anchored.relations.groups.setEmptyGroupAnchor("root-empty", "a") &&
          anchored.relations.groups.setEmptyGroupAnchor("empty", "d") &&
          anchored.relations.groups.insert({"second", "Second", "outer", LayerGroupMode::PassThrough, true}) &&
          anchored.relations.groups.setEmptyGroupAnchor("second", "d"), "could not anchor empty groups");
    const std::vector<LayerGroupRow> expected_anchors{
        {"e", "", 0, false}, {"outer", "", 0, true}, {"empty", "outer", 1, true},
        {"second", "outer", 1, true}, {"d", "outer", 1, false},
        {"inner", "outer", 1, true}, {"c", "inner", 2, false}, {"b", "outer", 1, false},
        {"root-empty", "", 0, true}, {"a", "", 0, false}};
    check(anchored.relations.validate(anchored).empty() &&
          project_layer_group_rows(anchored, {}) == expected_anchors,
          "empty group anchors did not preserve sibling position and insertion order");
    std::cout << "LAYER_GROUP_PROJECTION_OK\n"; return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
