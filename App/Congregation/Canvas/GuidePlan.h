#pragma once
#include <iiSharedCanvas>
#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <vector>
#include "SnapLayerTargets.h"

namespace congregation::native {
enum class GuideOperation { add, move, remove, clear_all, clear_canvas, clear_artboard, move_and_remove };
struct GuideMove final {std::string id;double position=0;};
// The caller owns identities, coordinate scope and work authority. Only one
// operation applies per request; move_and_remove applies both disjoint sets
// atomically. Borrowed arrays remain valid until the synchronous call returns.
struct GuideRequest final {
    GuideOperation operation=GuideOperation::add;
    std::span<const iiSharedCanvas::DocumentGuide> additions;
    std::span<const GuideMove> moves;
    std::span<const std::string> ids;
    std::string artboard;
    std::size_t maximum_guides=0;
};
// Return a detached, validated relationship value. No document, history,
// window selection or external resource is modified, even on failure.
[[nodiscard]] std::expected<iiSharedCanvas::SelectionLayerRelations,std::string>
plan_guide_edit(const iiSharedCanvas::Document&,const GuideRequest&);

// Resolve document guides and the explicitly selected artboard's guides to
// world coordinates. Other artboards never become accidental snap targets.
[[nodiscard]] std::expected<SnapLayerTargets,std::string>
guide_snap_targets(const iiSharedCanvas::Document&,std::string_view artboard,std::size_t maximum_guides);
} // namespace congregation::native
