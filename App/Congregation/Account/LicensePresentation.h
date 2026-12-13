#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace congregation {
// Workspace visibility is independent of authorization for protected commands.
constexpr bool license_workspace_visible(bool enforced, bool licensed,
                                         bool initial_verification_pending,
                                         bool offline_local = false) noexcept {
    return !enforced || licensed || initial_verification_pending || offline_local;
}
// Pending and offline local work never constitute an entitlement for services
// that require a verified license. A signed denial is tracked separately.
constexpr bool license_local_edits_allowed(bool enforced, bool licensed,
                                           bool initial_verification_pending,
                                           bool offline_local = false) noexcept {
    return license_workspace_visible(enforced, licensed, initial_verification_pending, offline_local);
}

// Dismissing the explanation only changes its presentation. The independent
// license decision continues to control local edits and protected services.
[[nodiscard]] constexpr bool license_sheet_visible(bool blocked, bool dismissed) noexcept {
    return blocked && !dismissed;
}

// Value state owned by the UI-thread license facade. An unavailable transport
// permits local-only work, but must never undo a previous definitive denial.
struct LicenseOfflineState final {
    bool local = false;
    bool denied = false;
};

// Society's older broker uses the generic sign-in spelling for the same
// missing-account result. Normalize only at the Society boundary; web login
// requirements and signed license denials retain their separate semantics.
[[nodiscard]] constexpr std::string_view society_license_code(std::string_view code) noexcept {
    return code == "sign_in_required" ? std::string_view{"society_account_required"} : code;
}

[[nodiscard]] constexpr bool license_verification_unavailable(std::string_view code) noexcept {
    return code == "society_unavailable" || code == "verification_unavailable" ||
           code == "request_unavailable" || code == "connection_unavailable" || code == "request_timeout" ||
           code == "society_account_required";
}

// A retry or a cancelled check retains the preceding local decision. Unknown,
// invalid and explicit negative responses fail closed. An unavailable verifier
// or a missing Society account permits only unverified local work and cannot
// undo a previous denial or set the licensed flag.
[[nodiscard]] constexpr LicenseOfflineState license_offline_transition(
    LicenseOfflineState prior, bool licensed, bool checking, bool visible,
    std::string_view code) noexcept {
    if (licensed) return {};
    if (checking || code == "cancelled" || code == "sign_in_cancelled" || (code.empty() && visible)) return prior;
    if (license_verification_unavailable(code)) return {!prior.denied, prior.denied};
    return {false, true};
}

// Distinguish an unreachable verifier from an invalid or rejected HTTP
// response; cancelled and oversized responses are never treated as offline.
[[nodiscard]] constexpr bool license_http_unavailable(long status, bool transport_error, bool timed_out,
                                                       bool cancelled, bool too_large) noexcept {
    return !cancelled && !too_large && (transport_error || timed_out || status == 502 || status == 503 || status == 504);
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
