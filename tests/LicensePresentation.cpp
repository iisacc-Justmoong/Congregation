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
    return valid && account_link && feedback ? 0 : 1;
}
