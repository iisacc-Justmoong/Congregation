#include <Account/LicensePresentation.h>
#include <iostream>
#include <string>
#include <string_view>

int main() {
    using congregation::license_workspace_visible;
    const bool valid = license_workspace_visible(true, false, true)
        && !license_workspace_visible(true, false, false)
        && license_workspace_visible(true, true, false)
        && license_workspace_visible(false, false, false)
        && congregation::license_local_edits_allowed(true, false, true)
        && !congregation::license_local_edits_allowed(true, false, false)
        && congregation::license_local_edits_allowed(true, true, false)
        && congregation::license_sheet_visible(true, false)
        && !congregation::license_sheet_visible(true, true)
        && !congregation::license_sheet_visible(false, false)
        && !congregation::license_local_edits_allowed(true, false, false)
        && congregation::license_defer_rejection(false, true)
        && congregation::license_defer_rejection(false, false, true)
        && !congregation::license_defer_rejection(false, false)
        && !congregation::license_defer_rejection(true, true)
        && !congregation::license_defer_rejection(true, false, true);
    if (!valid) std::cerr << "License workspace visibility contract failed\n";

    // The injected launcher must receive the account URL admitted by iiGUI,
    // and a platform failure must remain observable to the caller.
    std::string requested_url;
    const auto opened = congregation::open_society_account([&](std::string_view url) {
        requested_url = url;
        return true;
    });
    const auto failed = congregation::open_society_account([](std::string_view) { return false; });
    const bool account_link = opened && !failed && requested_url == "society://account";
    const bool feedback = congregation::license_check_message("Sign in to Society.", false, false) == "Sign in to Society."
        && congregation::license_check_message("Checking…", true, true) == "Checking…"
        && congregation::license_check_message("Sign in to Society.", true, false) == "Checked: Sign in to Society.";
    if (!account_link || !feedback) std::cerr << "Society account action contract failed\n";

    // An unavailable verifier keeps local work available without granting
    // remote capabilities. A definitive denial cannot be cleared by retrying
    // while disconnected; only a later verified grant clears it.
    using congregation::license_offline_transition;
    congregation::LicenseOfflineState offline;
    offline = license_offline_transition(offline, false, false, false, "society_unavailable");
    bool availability = offline.local && !offline.denied &&
        license_workspace_visible(true, false, false, offline.local) &&
        congregation::license_local_edits_allowed(true, false, false, offline.local);
    const auto missing_account=license_offline_transition({},false,false,false,"society_account_required");
    availability &= missing_account.local && !missing_account.denied;
    // The Society broker's legacy spelling means the same missing account;
    // the web authority still treats its own sign-in requirement separately.
    const auto society_sign_in = license_offline_transition({}, false, false, false,
        congregation::society_license_code("sign_in_required"));
    availability &= society_sign_in.local && !society_sign_in.denied;
    availability &= congregation::society_license_code("license_not_owned") == "license_not_owned";
    offline = license_offline_transition(offline, false, true, false, "checking_license");
    availability &= offline.local && !offline.denied;
    offline = license_offline_transition(offline, false, false, false, "cancelled");
    availability &= offline.local && !offline.denied;
    offline = license_offline_transition(offline, false, false, false, "license_not_owned");
    availability &= !offline.local && offline.denied;
    offline = license_offline_transition(offline, false, false, false, "society_unavailable");
    availability &= !offline.local && offline.denied;
    offline = license_offline_transition(offline, true, false, true, "licensed");
    availability &= !offline.local && !offline.denied;
    for (auto code : {"invalid_society_response", "invalid_license_response", "sign_in_required", "unknown_error", ""}) {
        auto denied = license_offline_transition({}, false, false, false, code);
        availability &= !denied.local && denied.denied;
    }
    availability &= congregation::license_http_unavailable(0, true, false, false, false) &&
        congregation::license_http_unavailable(503, false, false, false, false) &&
        !congregation::license_http_unavailable(401, false, false, false, false) &&
        !congregation::license_http_unavailable(200, true, false, true, false) &&
        !congregation::license_http_unavailable(200, true, false, false, true);
    if (!availability) std::cerr << "Offline local availability contract failed\n";
    return valid && account_link && feedback && availability ? 0 : 1;
}
