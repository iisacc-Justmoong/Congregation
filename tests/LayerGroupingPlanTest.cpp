#include <Canvas/LayerGrouping.h>
#include <Application/LayerGroupCommands.h>
#include <iiSharedCanvas>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
Document fixture() {
    Document document; document.extent = {8, 8};
    document.assets.emplace_back(RasterAsset{"pixels", makeRasterLayer(1,1,0xffffffffU)});
    for (const auto* id : {"a", "b", "c"})
        document.layers.emplace_back(StaticBitmapLayer{{id, id}, StaticSource{"pixels"}});
    return document;
}
}
int main() try {
    const auto document = fixture();
    const std::vector<std::string> selected{"a", "c"};
    const auto grouped = plan_layer_group(document, selected, "g", "Group");
    const auto fresh=next_layer_group_identity(document);
    check(fresh.id=="group-1" && fresh.name=="Group 1" &&
          layer_group_menu_state(document,selected,"",false).group &&
          !layer_group_menu_state(document,{},"",false).group &&
          !layer_group_menu_state(document,selected,"",true).group,
          "group menu identity or selection eligibility is incorrect");
    check(grouped && grouped->order == std::vector<std::string>({"b","a","c"}),
          "noncontiguous selection did not preserve member and other-layer order");
    check(grouped->relations.groups.find("g") && grouped->relations.groups.groupOf("a") == "g" &&
          grouped->relations.groups.groupOf("c") == "g" && grouped->relations.groups.groupOf("b").empty(),
          "group membership did not match the selection");
    check(document.relations.groups.groups().empty(), "planning mutated its borrowed document");
    check(!plan_layer_group(document, std::vector<std::string>{"a","a"}, "g", "Group") &&
          !plan_layer_group(document, std::vector<std::string>{"a","missing"}, "g", "Group") &&
          !plan_layer_group(document, selected, "a", "Group"), "invalid selection or ID was accepted");
    auto nested = fixture();
    check(nested.relations.groups.insert({"outer","Outer","",LayerGroupMode::PassThrough,true}) &&
          nested.relations.groups.insert({"inner","Inner","outer",LayerGroupMode::PassThrough,true}) &&
          nested.relations.groups.assign("a","outer") && nested.relations.groups.assign("b","outer") &&
          nested.relations.groups.assign("c","inner"), "nested fixture could not be created");
    const auto ungrouped = plan_layer_ungroup(nested, "outer");
    const auto active_group=layer_group_menu_state(nested,{},"outer",false);
    check(active_group.ungroup && !active_group.group &&
          !layer_group_menu_state(nested,{},"missing",false).ungroup,
          "group menu did not use the selected group identity");
    check(ungrouped && !ungrouped->relations.groups.find("outer") &&
          ungrouped->relations.groups.find("inner") && ungrouped->relations.groups.find("inner")->parentId.empty() &&
          ungrouped->relations.groups.groupOf("a").empty() && ungrouped->relations.groups.groupOf("b").empty() &&
          ungrouped->relations.groups.groupOf("c") == "inner", "ungroup did not preserve child layers and nested group");
    auto clipped = fixture();
    check(clipped.relations.groups.insert({"clip-group","Clips","",LayerGroupMode::PassThrough,true}) &&
          clipped.relations.groups.assign("a","clip-group") && clipped.relations.groups.assign("b","clip-group"),
          "clipping fixture could not be grouped");
    layerProperties(clipped.layers[1]).appearance.clippedToBelow=true;
    check(!plan_layer_ungroup(clipped,"clip-group"), "ungroup accepted a clipping chain without preserving its scope");
    auto hidden = nested; check(hidden.relations.groups.setVisible("outer",false), "cannot hide fixture group");
    check(!plan_layer_ungroup(hidden,"outer"), "ungroup silently changed hidden-group visibility");
    auto masked = nested;
    const auto coverage = TiledMask::fromRaster({{0,0},{8,8}}, {0,0}, RasterMask{{2,2},{255,0,0,255}});
    check(coverage.ok() && masked.relations.groups.setMask("outer", LayerGroupMask{std::make_shared<TiledMask>(coverage.mask)}),
          "cannot prepare a masked group");
    check(!plan_layer_ungroup(masked,"outer") && !layer_group_menu_state(masked,{},"outer",false).ungroup,
          "ungroup must not silently discard an independently owned group mask");
    auto object_group=fixture();
    check(object_group.relations.groups.insert({"objects","Objects","",LayerGroupMode::PassThrough,true}) &&
          object_group.relations.groups.setEmptyGroupAnchor("objects","b") &&
          object_group.relations.groups.setMask("objects",LayerGroupMask{std::make_shared<TiledMask>(coverage.mask)}),
          "cannot prepare an empty object-mask group");
    const auto placed=plan_layer_into_group(object_group,"b","objects");
    check(placed && placed->groups.groupOf("b")=="objects" && placed->groups.find("objects")->mask &&
          placed->groups.find("objects")->emptyAboveLayerId.empty() && object_group.relations.groups.groupOf("b").empty(),
          "moving a layer into its object group must keep the mask and source unchanged until commit");
    auto locked_group=object_group;locked_group.relations.locks.setGroup("objects",LayerLock::Structure);
    check(!plan_layer_into_group(locked_group,"b","objects"),"respect target group structure locks");
    auto clipped_source=object_group;layerProperties(clipped_source.layers[1]).appearance.clippedToBelow=true;
    check(!plan_layer_into_group(clipped_source,"b","objects"),"do not split a clipping chain");
    auto locked = fixture(); locked.relations.locks.setLayer("a", LayerLock::Structure);
    check(!plan_layer_group(locked,selected,"g","Group") && !plan_layer_ungroup(nested,"missing"),
          "group plan ignored a structural lock or missing group");
    std::cout << "LAYER_GROUPING_PLAN_OK\n"; return 0;
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
