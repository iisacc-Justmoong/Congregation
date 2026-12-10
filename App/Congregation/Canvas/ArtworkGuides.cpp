#include "Artwork.h"
#include "GuidePlan.h"
#include "LayerContentBounds.h"
#include <algorithm>
#include <array>
#include <limits>
#include <new>
#include <unordered_set>

namespace congregation::native {
using namespace iiSharedCanvas;
bool Artwork::set_document_guides(std::vector<DocumentGuide> guides,std::uint64_t expected_revision,
                                  std::size_t maximum_guides)
{
    if (!file_.isOpen() || stroke_active()) return fail("Open a document and finish the current interaction before editing guides");
    if (revision()!=expected_revision) return fail("The document changed while editing guides");
    if (!maximum_guides || maximum_guides>SerializationLimits{}.maximumGuides || guides.size()>maximum_guides)
        return fail("The guide count exceeds its work budget");
    try {
        auto relations=draft_.relations;relations.guides=std::move(guides);
        if (const auto invalid=relations.validate(draft_);!invalid.empty()) return fail(invalid);
        if (relations==draft_.relations) {error_.clear();return true;}
        return edit([&](DocumentEditor& editor){return editor.setSelectionLayerRelations(std::move(relations)).ok();},
                    {DocumentChangeKind::properties});
    } catch (const std::bad_alloc&) {restore_draft();bind();return fail("Insufficient memory to edit guides");}
}

bool Artwork::new_guides_from_selected_layer(FrameIndex frame,std::string prefix,std::uint64_t maximum_pixels,
                                              std::size_t maximum_guides)
{
    if (!file_.isOpen() || stroke_active() || layer_mask_selected() || selected_layers().size()!=1 || prefix.empty() ||
        prefix.size()>128 || !maximum_pixels || maximum_pixels>std::numeric_limits<std::size_t>::max())
        return fail("Select one layer and finish the current interaction before creating guides");
    const auto* layer=findLayer(draft_,selected_);
    if (!layer) return fail("The selected layer is unavailable");
    const auto observed=revision();const auto region=active_canvas_region();
    const auto result=selected_layer_content_bounds(draft_,selected_,frame,region,std::size_t(maximum_pixels));
    if (!result.ok()) return fail(result.error);
    if (!result.bounds) return fail("The selected layer has no visible content");
    try {
        std::unordered_set<std::string> identities;
        for (const auto& guide:draft_.relations.guides) identities.insert(guide.id);
        const auto artboard=layerProperties(*layer).artboardId.value_or(std::string{});
        const double x0=result.bounds->origin.x,y0=result.bounds->origin.y;
        const double x1=x0+result.bounds->extent.width,y1=y0+result.bounds->extent.height;
        const double ox=artboard.empty() ? 0. : region.origin.x,oy=artboard.empty() ? 0. : region.origin.y;
        const std::array values{std::pair{GuideOrientation::Vertical,x0-ox},std::pair{GuideOrientation::Vertical,x1-ox},
                                std::pair{GuideOrientation::Horizontal,y0-oy},std::pair{GuideOrientation::Horizontal,y1-oy}};
        std::vector<DocumentGuide> additions;additions.reserve(values.size());
        std::size_t suffix=1;
        for (const auto& [orientation,position]:values) {
            std::string id;
            do {id=prefix+"-"+std::to_string(suffix++);} while (identities.contains(id) && suffix<=maximum_guides+5);
            if (!identities.insert(id).second) return fail("Guide identities are exhausted");
            additions.push_back({std::move(id),orientation,position,artboard});
        }
        auto plan=plan_guide_edit(draft_,{GuideOperation::add,additions,{},{},{},maximum_guides});
        if (!plan) return fail(plan.error());
        return set_document_guides(std::move(plan->guides),observed,maximum_guides);
    } catch (const std::bad_alloc&) {return fail("Insufficient memory to create guides from the selected layer");}
}
} // namespace congregation::native
