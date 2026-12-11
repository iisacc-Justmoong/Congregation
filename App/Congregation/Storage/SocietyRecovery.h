#pragma once
#include <chrono>
#include <filesystem>
#include <string>

namespace congregation::native {
// The window owns the phase; the pure transition never opens a sheet or
// accesses external state. A local failure must reach the account attempt
// before a failed state can request onboarding.
enum class SocietyRecoveryPhase { idle, local, waiting_account, account, selecting, connected, failed };
enum class SocietyRecoveryNext { connected, account, waitForDevice, onboarding };
[[nodiscard]] constexpr SocietyRecoveryNext society_recovery_next(SocietyRecoveryPhase phase, bool connected,
                                                                  bool deviceReady) noexcept {
    if (connected) return SocietyRecoveryNext::connected;
    if (phase==SocietyRecoveryPhase::local)
        return deviceReady ? SocietyRecoveryNext::account : SocietyRecoveryNext::waitForDevice;
    return SocietyRecoveryNext::onboarding;
}

// An owned request for the same-user Society broker. An empty selected package
// asks Society to restore the authenticated account's current-device package.
// A package plus local ID is a previously verified local selection; a package
// without an ID is an explicit user selection. No credentials are shared.
struct SocietyRecoveryRequest final {
    std::filesystem::path socket;
    std::filesystem::path selectedPackage;
    std::string deviceId;
    std::chrono::milliseconds timeout{15000};
    std::string localContainerId;
};
struct SocietyRecoveryResult final {
    bool connected = false;
    std::string code;
};

// Performs one bounded, blocking IPC request; callers must use a worker. A
// successful response is only a request outcome: callers independently reopen
// and validate the selected Society Files before exposing the container.
[[nodiscard]] SocietyRecoveryResult execute_society_recovery(const SocietyRecoveryRequest &request);
}
