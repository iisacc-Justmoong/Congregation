#pragma once

#include "PixelRatioCatalog.h"
#include <iiGUI>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <string>
#include <vector>

namespace congregation::native {
// Discover the host's declared capacity while preserving compatibility with
// SDK versions that predate the public capacity contract.
template<class MenuItem>
[[nodiscard]] constexpr std::size_t native_menu_capacity() noexcept {
    if constexpr (requires { MenuItem::maximum_tree_items; }) return MenuItem::maximum_tree_items;
    return 512;
}

// A detached projection: callers own the catalog, the document metadata and
// menu callbacks, and must serialize changes on the owning UI thread.
struct PixelRatioMenuState {
    std::vector<PixelRatioEntry> entries;
    std::uint32_t numerator = 1, denominator = 1;
    bool can_apply = true, can_edit = true;
    // Use the SDK's declared tree limit; older SDKs retain their 512-item
    // contract. Hosts can inject a smaller capacity for a specific target.
    std::size_t maximum_menu_items = native_menu_capacity<ii::gui::AppMenuItem>();
    // The owner may reserve space for future rows in another menu.
    std::size_t reserved_menu_items = 0;
    // The owner supplies an optional page; unlimited preserves standalone
    // callers that have no adjacent dynamic document lists.
    std::size_t page = 0, page_size = std::numeric_limits<std::size_t>::max();
};
inline constexpr std::size_t pixel_ratio_menu_page_size = 8;

// Replace ratio rows after validating the whole projection. When a host needs
// room for the current or future pages, decorative separators in unrelated static
// menus may also be removed; commands and their order are preserved. The
// callback receives a copied identity and must revalidate it against current
// state when invoked; old menu snapshots can outlive their visible projection.
[[nodiscard]] bool update_pixel_ratio_menu(std::vector<ii::gui::AppMenuItem>&,
                                           const PixelRatioMenuState&,
                                           std::function<void(std::string)>,
                                           std::function<void(std::size_t)> change_page = {});

// Check a proposed catalog change against the complete native menu before
// the caller writes settings. No menu, catalog or file is modified here.
[[nodiscard]] std::expected<void, std::string>
preflight_pixel_ratio_menu_change(const std::vector<ii::gui::AppMenuItem>&,
                                  const PixelRatioMenuState&,
                                  const std::vector<PixelRatioEntry>& defaults,
                                  const PixelRatioRequest&);
} // namespace congregation::native
