#pragma once

#include "Workspace/EditorBackend.h"
#include "Workspace/InspectorSegments.h"
#include <iiSDKCore>
#include <memory>
#include <string>
#include <vector>

namespace congregation::ui {

// A single segment owns its selected presentation and forwards activation.
class InspectorRailItem final {
public:
    InspectorRailItem(std::shared_ptr<EditorBackend> editor, int index,
                      const native::InspectorSegment& segment)
        : id(std::to_string(index)), icon(segment.icon), name(segment.name),
          selected(index == editor->option_tab.get()), editor_(std::move(editor)), index_(index) {}
    const std::string id, icon, name;
    ii::core::Observable<bool> selected;
    // Publish the canonical inspector state; panel switching observes it.
    void activate() { if (auto editor = editor_.lock()) editor->option_tab.set(index_); }
private:
    std::weak_ptr<EditorBackend> editor_;
    int index_;
};

// Keeps one selection model for the rail and changes only the two affected rows.
class InspectorRailState final {
public:
    explicit InspectorRailState(std::shared_ptr<EditorBackend> editor) : editor_(std::move(editor)) {
        std::vector<std::shared_ptr<InspectorRailItem>> items;
        items.reserve(native::inspector_segments.size());
        for (std::size_t i = 0; i < native::inspector_segments.size(); ++i)
            items.push_back(std::make_shared<InspectorRailItem>(editor_, int(i), native::inspector_segments[i]));
        rows.set(std::move(items));
        current_ = editor_->option_tab.get();
        subscription_ = editor_->option_tab.observe([this](auto next, auto) { select(next); });
    }
    InspectorRailState(const InspectorRailState&) = delete;
    InspectorRailState& operator=(const InspectorRailState&) = delete;
    ii::core::Observable<std::vector<std::shared_ptr<InspectorRailItem>>> rows{std::vector<std::shared_ptr<InspectorRailItem>>{}};
private:
    // Ignore invalid indices; keep a single selected segment for valid indices.
    void select(int next) {
        const auto& items = rows.get();
        if (next < 0 || std::size_t(next) >= items.size() || next == current_) return;
        if (current_ >= 0 && std::size_t(current_) < items.size()) items[std::size_t(current_)]->selected.set(false);
        items[std::size_t(next)]->selected.set(true);
        current_ = next;
    }
    std::shared_ptr<EditorBackend> editor_;
    int current_ = 0;
    ii::core::ObservableSubscription subscription_;
};

// Shares the rail state with the LVUI-generated view.
class InspectorRailBackend final {
    std::shared_ptr<InspectorRailState> state_;
public:
    explicit InspectorRailBackend(std::shared_ptr<InspectorRailState> state)
        : state_(std::move(state)), rows(state_->rows) {}
    ii::core::Observable<std::vector<std::shared_ptr<InspectorRailItem>>>& rows;
};
} // namespace congregation::ui
