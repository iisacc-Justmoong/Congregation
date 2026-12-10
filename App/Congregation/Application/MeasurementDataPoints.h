#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {

// A saved preset owns stable data-point identities. Interpretation and
// measurement calculation belong to the eventual measurement-log consumer.
struct MeasurementDataPointPreset final {
    std::string id;
    std::string name;
    std::vector<std::string> points;
    bool operator==(const MeasurementDataPointPreset&) const = default;
};

enum class MeasurementDataPointOperation { load, define, erase, select, select_all };
struct MeasurementDataPointRequest final {
    MeasurementDataPointOperation operation = MeasurementDataPointOperation::load;
    MeasurementDataPointPreset preset;
    std::uint64_t expected_generation = 0;
};

// The owner supplies an absolute settings path and serializes operations.
// A missing selection means all data points; an explicit empty list means no
// points. A selected list remains owned if its source preset is later erased.
// Original bytes provide compare-and-replace protection against other owners.
struct MeasurementDataPointSession final {
    std::filesystem::path path;
    std::vector<MeasurementDataPointPreset> entries;
    std::optional<std::vector<std::string>> selected_points;
    std::optional<std::string> selected_preset;
    std::optional<std::string> original;
    std::uint64_t generation = 0;
    bool loaded = false;
};

// Load or commit one complete, bounded settings transaction. Invalid, stale,
// conflicting or failed writes leave both the session and the file unchanged.
[[nodiscard]] std::expected<void, std::string>
execute_measurement_data_points(MeasurementDataPointSession&, const MeasurementDataPointRequest&);
} // namespace congregation::native
