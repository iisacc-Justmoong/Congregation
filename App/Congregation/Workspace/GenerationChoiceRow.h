#pragma once

#include <string>

namespace congregation::ui {
// A row carries a presentation label and an opaque owner-issued identity.
// Disabled rows describe loading, empty and failure states without executing.
struct GenerationChoiceRow final {
    std::string key, label;
    bool enabled = true;
};
} // namespace congregation::ui
