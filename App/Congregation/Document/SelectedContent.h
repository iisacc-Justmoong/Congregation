#pragma once

#include <iiSDKCore>
#include <iiSharedCanvas>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace congregation::native {
class Artwork;
struct DocumentChange;

// A lightweight, versioned identity for the active layer and pixel region.
// Masks remain shared immutable objects; no document or pixel buffer is copied.
struct SelectedContent final {
    std::uint64_t document_generation = 0;
    iiSharedCanvas::FrameIndex frame = 0;
    std::string layer_id;
    std::string asset_id;
    std::shared_ptr<const iiSharedCanvas::RasterMask> dense_mask;
    std::shared_ptr<const iiSharedCanvas::TiledMask> tiled_mask;
    friend bool operator==(const SelectedContent&, const SelectedContent&) = default;
};

// Borrowed canonical objects are valid only during the synchronous visitor.
struct SelectedContentView final {
    const iiSharedCanvas::Document* document = nullptr;
    const iiSharedCanvas::Layer* layer = nullptr;
    const iiSharedCanvas::Asset* asset = nullptr;
    std::shared_ptr<const iiSharedCanvas::RasterMask> dense_mask;
    std::shared_ptr<const iiSharedCanvas::TiledMask> tiled_mask;
    iiSharedCanvas::FrameIndex frame = 0;
};
using SelectedContentVisitor = std::function<void(const SelectedContentView&)>;

// Capture identities and shared masks without copying the document or assets.
[[nodiscard]] SelectedContent describe_selected_content(const Artwork&, iiSharedCanvas::FrameIndex,
                                                         std::uint64_t document_generation = 0);
// Resolve a still-current selection for the duration of a visitor. Stale or empty selections fail.
[[nodiscard]] bool visit_selected_content(const Artwork&, const SelectedContent&, const SelectedContentVisitor&,
                                          std::uint64_t document_generation = 0);

// Report whether a scoped document edit can change the selected content.
[[nodiscard]] bool selected_content_affected(const SelectedContent&, const DocumentChange&) noexcept;

// Shared application-owned context offered to panel view models. A resolver may
// disappear with its document owner; consumers must handle an unavailable selection.
class SelectedContentContext final {
  public:
    using Resolver = std::function<bool(const SelectedContent&, const SelectedContentVisitor&)>;
    ii::core::Observable<SelectedContent> current{SelectedContent{}};
    // Separate change signal for the selected object's contents; identity is unchanged.
    ii::core::Observable<std::uint64_t> content_revision{0};
    // Replace the document resolver without transferring document ownership.
    void set_resolver(Resolver resolver) { resolver_ = std::move(resolver); }
    // Publish only a changed identity, preserving unrelated panel subscriptions.
    void publish(SelectedContent value) { if (!(current.get() == value)) current.set(std::move(value)); }
    // Notify consumers after the selected content itself changes.
    void content_changed() { content_revision.set(content_revision.get() + 1); }
    // Deliver the current selection to a panel using a synchronous borrowed view.
    [[nodiscard]] bool consume(const SelectedContentVisitor& visitor) const {
        return resolver_ && visitor && resolver_(current.get(), visitor);
    }
  private:
    Resolver resolver_;
};
} // namespace congregation::native
