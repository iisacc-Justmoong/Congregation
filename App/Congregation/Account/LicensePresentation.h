#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace congregation {
// Workspace visibility is independent of authorization for protected commands.
constexpr bool license_workspace_visible(bool enforced, bool licensed,
                                         bool initial_verification_pending) noexcept {
    return !enforced || licensed || initial_verification_pending;
}
// Local edits remain provisional while the first decision is pending. A visible
// workspace does not constitute a verified entitlement for remote services.
constexpr bool license_local_edits_allowed(bool enforced, bool licensed,
                                           bool initial_verification_pending) noexcept {
    return license_workspace_visible(enforced, licensed, initial_verification_pending);
}
constexpr bool license_defer_rejection(bool visible, bool interaction_active,
                                       bool first_presentation_pending = false) noexcept {
    return !visible && (interaction_active || first_presentation_pending);
}

// Delegate the platform action to the host. The only accepted Society URL is
// the account route supported by iiGUI; the host retains ownership of the
// launcher and its result, including failures and any operating-system effects.
template<class Open>
[[nodiscard]] decltype(auto) open_society_account(Open&& open) {
    return std::invoke(std::forward<Open>(open), std::string_view{"society://account"});
}

// A completed user-initiated check must remain distinguishable from the same
// initial denial. This only formats a copied message; it never grants access.
[[nodiscard]] inline std::string license_check_message(std::string message, bool requested, bool checking) {
    if (requested && !checking && !message.empty()) message.insert(0, "Checked: ");
    return message;
}
}
