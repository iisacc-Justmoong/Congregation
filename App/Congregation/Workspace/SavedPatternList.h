#pragma once

#include <iiSDKCore>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace congregation::ui {
// Selection and application requests carry the catalog revision that produced
// the visible row. A sequence distinguishes repeated requests of one item.
struct SavedPatternRequest final {
    std::string id;
    std::uint64_t generation = 0, sequence = 0;
    friend bool operator==(const SavedPatternRequest&, const SavedPatternRequest&) = default;
};

// The row owns only presentation data and an explicitly supplied event slot.
// Publishing a selection never touches the document or invokes its owner.
class SavedPatternChoice final {
public:
    SavedPatternChoice(std::string identity, std::string name, std::uint64_t generation,
                       std::shared_ptr<ii::core::Observable<SavedPatternRequest>> request)
        : id(std::move(identity)), label(std::move(name)), generation_(generation), request_(std::move(request)) {}
    const std::string id, label;
    ii::core::Observable<bool> selected{false};
    // The caller serializes observable publication on the owning UI thread.
    void activate() {
        const auto request = request_;
        if (!request || request->get().sequence == std::numeric_limits<std::uint64_t>::max()) return;
        request->set(SavedPatternRequest{id, generation_, request->get().sequence + 1});
    }
private:
    std::uint64_t generation_;
    std::shared_ptr<ii::core::Observable<SavedPatternRequest>> request_;
};

// Window-owned data shared with a mounted LVUI panel. The application owns
// catalog data and validates every selected generation before editing a canvas.
struct SavedPatternList final {
    ii::core::Observable<std::vector<std::shared_ptr<SavedPatternChoice>>> entries{
        std::vector<std::shared_ptr<SavedPatternChoice>>{}};
    ii::core::Observable<bool> has_entries{false}, has_selection{false};
    ii::core::Observable<std::string> selected_id{std::string{}};
    ii::core::Observable<std::uint64_t> selected_generation{0};
    std::shared_ptr<ii::core::Observable<SavedPatternRequest>> select_request =
        std::make_shared<ii::core::Observable<SavedPatternRequest>>(SavedPatternRequest{});
    std::shared_ptr<ii::core::Observable<SavedPatternRequest>> apply_request =
        std::make_shared<ii::core::Observable<SavedPatternRequest>>(SavedPatternRequest{});
};
} // namespace congregation::ui
