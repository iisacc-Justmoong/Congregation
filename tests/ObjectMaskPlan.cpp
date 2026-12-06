#include <Canvas/ObjectMaskPlan.h>
#include <iiSharedCanvas>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }

Document fixture() {
    Document doc; doc.extent = {4, 2};
    doc.assets.emplace_back(RasterAsset{"pixels", makeRasterLayer(4, 2, 0xff00ff00U)});
    doc.layers.emplace_back(StaticBitmapLayer{{"base", "Base"}, StaticSource{"pixels"}});
    doc.layers.emplace_back(StaticBitmapLayer{{"top", "Top"}, StaticSource{"pixels"}});
    check(doc.relations.groups.insert({"parent", "Parent", "", LayerGroupMode::PassThrough, true}) &&
          doc.relations.groups.assign("top", "parent"), "prepare the source layer");
    return doc;
}
}

int main() try {
    auto doc = fixture();
    const auto before = doc;
    const CanvasRegion region{{1, 0}, {2, 2}};
    const std::vector<ObjectMaskGroup> objects{
        {"object-1", "Object 1", {{2, 2}, {255, 64, 0, 0}}},
        {"object-2", "Object 2", {{2, 2}, {0, 0, 128, 255}}}};
    // Keep the planning input immutable while the separate history fixture is
    // edited below; the no-op check must still address the original document.
    const ObjectMaskPlanRequest request{before, "top", region, objects, 8, 1024, {8, 16384}};
    const auto result = plan_object_mask_groups(request);
    check(bool(result), "two real object masks should produce a plan");
    const auto* first = result->groups.find("object-1");
    const auto* second = result->groups.find("object-2");
    check(first && second && first->parentId == "parent" && second->parentId == "parent" &&
          first->emptyAboveLayerId == "top" && second->emptyAboveLayerId == "top" &&
          first->mask && second->mask && first->mask->coverage->coverage(1, 0) == 255 &&
          first->mask->coverage->coverage(2, 0) == 64 && second->mask->coverage->coverage(1, 1) == 128 &&
          second->mask->coverage->coverage(2, 1) == 255 && first->mask->coverage->coverage(0, 0) == 0,
          "each object needs an independent document-coordinate group mask above its source");
    check(encodeIisc(doc).ok() && encodeIisc(doc).bytes == encodeIisc(before).bytes,
          "planning must not change its borrowed document");
    DocumentHistory history(doc);
    check(history.setSelectionLayerRelations(*result).changed, "publish all masks as one edit");
    const auto saved = encodeIisc(doc);
    const auto loaded = saved.ok() ? decodeIisc(saved.bytes) : IiscDecodeResult{};
    check(loaded.ok() && loaded.document.relations == doc.relations, "persist object masks and anchors");
    check(history.undo().changed && doc.relations == before.relations && history.redo().changed &&
          doc.relations == *result, "one undo and redo must cover every object group");
    auto none = request; none.objects = {};
    check(plan_object_mask_groups(none).has_value() && *plan_object_mask_groups(none) == before.relations,
          "an empty detection result is a successful no-op");
    auto missing = request; missing.layer_id = "missing";
    check(!plan_object_mask_groups(missing), "reject a missing source layer");
    auto too_few = request; too_few.maximum_objects = 1;
    check(!plan_object_mask_groups(too_few), "bound the number of generated masks");
    auto tile_limited = request; tile_limited.tile_limits.maximumTiles = 1;
    check(!plan_object_mask_groups(tile_limited), "enforce the aggregate tile budget");
    auto outside = request; outside.region.origin.x = 3;
    check(!plan_object_mask_groups(outside), "reject coverage outside the document");
    auto bad = objects; bad[1].id = bad[0].id;
    auto duplicate = request; duplicate.objects = bad;
    check(!plan_object_mask_groups(duplicate), "reject colliding group identities atomically");
    bad = objects; bad[0].coverage.alpha.assign(4, 0);
    auto empty_mask = request; empty_mask.objects = bad;
    check(!plan_object_mask_groups(empty_mask), "reject an empty detected object mask");
    auto locked_doc = before;
    check(locked_doc.relations.locks.setLayer("top", LayerLock::Structure), "prepare structure lock");
    const ObjectMaskPlanRequest locked{locked_doc, "top", region, objects, 8, 1024, {8, 16384}};
    check(!plan_object_mask_groups(locked), "respect source and inherited structural locks");
    std::cout << "OBJECT_MASK_PLAN_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
