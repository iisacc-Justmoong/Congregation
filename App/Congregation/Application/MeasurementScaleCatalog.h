#pragma once

#include <Document/Document.h>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace congregation::native {
// A preset is an owned value; identity, display name and calibration remain
// independent of both documents and native menu callbacks.
struct MeasurementScalePreset final {
    std::string id, name;
    iiSharedCanvas::DocumentMeasurementScale scale;
    friend bool operator==(const MeasurementScalePreset&,const MeasurementScalePreset&)=default;
};
enum class MeasurementScaleOperation { load, define, erase };
struct MeasurementScaleRequest final {
    MeasurementScaleOperation operation=MeasurementScaleOperation::load;
    MeasurementScalePreset preset;
    std::uint64_t expected_generation=0;
};
// The owner supplies an absolute path and serializes calls. Original bytes are
// retained for compare-and-replace, so another process's changes are never
// silently overwritten. The catalog has at most 128 validated entries.
struct MeasurementScaleSession final {
    std::filesystem::path path;
    std::vector<MeasurementScalePreset> entries;
    std::optional<std::string> original;
    std::uint64_t generation=0;
    bool loaded=false;
};
// Reads without creating a file or atomically proposes and persists one edit.
// Failure leaves both session state and existing settings unchanged.
[[nodiscard]] std::expected<void,std::string>
execute_measurement_scale(MeasurementScaleSession&,const MeasurementScaleRequest&);
} // namespace congregation::native
