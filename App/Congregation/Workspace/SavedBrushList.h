#pragma once

#include <iiSDKCore>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace congregation::ui {
// A detached selection intent carries the catalog revision that produced its
// row. The monotonic sequence makes repeated activation of one row observable.
struct SavedBrushRequest final {
    std::string id;
    std::uint64_t generation = 0, sequence = 0;
    friend bool operator==(const SavedBrushRequest&, const SavedBrushRequest&) = default;
};

// A row owns presentation values and explicit write access to an event data
// slot. It does not retain or invoke the application, a document or a brush.
class SavedBrushChoice final {
public:
    SavedBrushChoice(std::string identity, std::string name, std::uint64_t generation,
                     std::shared_ptr<ii::core::Observable<SavedBrushRequest>> request)
        : id(std::move(identity)), label(std::move(name)), generation_(generation), request_(std::move(request)) {}
    const std::string id, label;
    ii::core::Observable<bool> selected{false};
    // Publish one owner-thread intent; an exhausted event sequence is inert.
    void activate() {
        const auto request = request_;
        if (!request || request->get().sequence == std::numeric_limits<std::uint64_t>::max()) return;
        SavedBrushRequest event{id, generation_, request->get().sequence + 1};
        // The owner may replace the row while observing this data publication.
        request->set(std::move(event));
    }
private:
    std::uint64_t generation_;
    std::shared_ptr<ii::core::Observable<SavedBrushRequest>> request_;
};

// Retained data shared by the editor and whichever brush-library view is
// currently mounted. The owner serializes observable updates on its UI thread.
struct SavedBrushList final {
    ii::core::Observable<std::vector<std::shared_ptr<SavedBrushChoice>>> entries{
        std::vector<std::shared_ptr<SavedBrushChoice>>{}};
    ii::core::Observable<bool> has_entries{false};
    std::shared_ptr<ii::core::Observable<SavedBrushRequest>> request =
        std::make_shared<ii::core::Observable<SavedBrushRequest>>(SavedBrushRequest{});
};
} // namespace congregation::ui
