#pragma once

#include "Tools/GradientSettings.h"
#include "Document/SelectedContent.h"
#include <iiGUI/Image.h>
#include <iiSDKCore>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace congregation::ui {

// A retained row updates its own text when its corresponding stop changes.
class GradientInspectorStop final {
  public:
    explicit GradientInspectorStop(std::size_t index, const iiSharedCanvas::GradientStop& stop)
        : id(std::to_string(index)), label("Stop " + std::to_string(index + 1)) { update(stop); }
    const std::string id, label;
    ii::core::Observable<std::string> detail{""};
    // Present an actual position and straight-alpha color, not a design sample.
    void update(const iiSharedCanvas::GradientStop& stop) {
        char color[10]{};
        std::snprintf(color, sizeof(color), "#%06X%02X", unsigned(stop.argb & 0xffffffU), unsigned(stop.argb >> 24));
        detail.set(std::to_string(std::lround(stop.position * 100)) + "% · " + color);
    }
};

// Projects the canonical gradient settings into a small renderer-produced ramp.
// Only stop changes redraw the ramp; kind changes affect only
// the selector. No document pixels or copies are involved.
class GradientInspectorState final {
  public:
    GradientInspectorState(std::shared_ptr<native::GradientSettings> settings, std::uint32_t width)
        : settings_(std::move(settings)), width_(width) {
        sync_stops(); sync_type(); draw_preview();
        using F = native::GradientSettings::Field;
        subscriptions_.push_back(settings_->field_revision(F::content).observe([this](auto, auto) { sync_stops(); draw_preview(); }));
        subscriptions_.push_back(settings_->field_revision(F::kind).observe([this](auto, auto) { sync_type(); }));
    }
    GradientInspectorState(const GradientInspectorState&) = delete;
    GradientInspectorState& operator=(const GradientInspectorState&) = delete;

    ii::core::Observable<std::shared_ptr<const ii::gui::RasterImage>> preview{nullptr};
    ii::core::Observable<std::vector<std::shared_ptr<GradientInspectorStop>>> stops{std::vector<std::shared_ptr<GradientInspectorStop>>{}};
    ii::core::Observable<int> type_index{0};
    void choose_type(int index) { if (index == 0 || index == 1) settings_->set_radial(index == 1); }
    void add_stop() { settings_->add(); }

  private:
    void sync_type() { type_index.set(settings_->kind() == iiSharedCanvas::GradientKind::Radial ? 1 : 0); }
    void sync_stops() {
        const auto& current = settings_->stops();
        auto retained = stops.get();
        if (retained.size() == current.size()) {
            for (std::size_t i = 0; i < current.size(); ++i) retained[i]->update(current[i]);
            return;
        }
        std::vector<std::shared_ptr<GradientInspectorStop>> replacement;
        replacement.reserve(current.size());
        for (std::size_t i = 0; i < current.size(); ++i)
            replacement.push_back(std::make_shared<GradientInspectorStop>(i, current[i]));
        stops.set(std::move(replacement));
    }
    void draw_preview() {
        if (!width_) { preview.set(nullptr); return; }
        iiSharedCanvas::GradientDefinition definition;
        definition.start = {0, 0}; definition.end = {double(width_), 0};
        definition.stops = settings_->stops();
        const auto raster = iiSharedCanvas::gradientRaster({int(width_), 1}, definition);
        if (!raster.ok()) { preview.set(nullptr); return; }
        std::vector<std::uint8_t> rgba; rgba.reserve(raster.pixels.pixels.size() * 4);
        for (const auto pixel : raster.pixels.pixels) {
            rgba.push_back(std::uint8_t(pixel >> 16)); rgba.push_back(std::uint8_t(pixel >> 8));
            rgba.push_back(std::uint8_t(pixel)); rgba.push_back(std::uint8_t(pixel >> 24));
        }
        const auto image = ii::gui::rgba_image(width_, 1, std::move(rgba));
        preview.set(image ? *image : nullptr);
    }
    std::shared_ptr<native::GradientSettings> settings_;
    std::uint32_t width_;
    std::vector<ii::core::ObservableSubscription> subscriptions_;
};

// Thin LVUI adapter; the shared state survives view eviction.
class GradientInspectorBackend final {
    std::shared_ptr<GradientInspectorState> state_;
    std::shared_ptr<native::SelectedContentContext> selection_;
  public:
    explicit GradientInspectorBackend(std::shared_ptr<GradientInspectorState> state,
                                      std::shared_ptr<native::SelectedContentContext> selection = {})
        : state_(std::move(state)), selection_(std::move(selection)), preview(state_->preview), stops(state_->stops), type_index(state_->type_index) {}
    // Allow gradient operations to consume the same app-owned selection.
    [[nodiscard]] std::shared_ptr<native::SelectedContentContext> selection_context() const { return selection_; }
    ii::core::Observable<std::shared_ptr<const ii::gui::RasterImage>>& preview;
    ii::core::Observable<std::vector<std::shared_ptr<GradientInspectorStop>>>& stops;
    ii::core::Observable<int>& type_index;
    const std::vector<std::string> types{"Linear", "Radial"};
    void choose_type(int index) { state_->choose_type(index); }
    void add_stop() { state_->add_stop(); }
};

} // namespace congregation::ui
