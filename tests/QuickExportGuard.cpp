#include <Application/QuickExportGuard.h>
#include <array>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() try {
    const QuickExportTicket ticket{"/document/recovery.iisc", 7, {"a", "b"}, "group", 3};
    const std::array selected{std::string("a"), std::string("b")};
    const auto current = [&](const std::filesystem::path& path, std::uint64_t revision,
                             std::span<const std::string> layers, std::string_view group,
                             std::uint32_t frame, bool interacting) {
        return quick_export_request_is_current(ticket, path, revision, layers, group, frame, interacting);
    };
    check(current(ticket.document, 7, selected, "group", 3, false), "unchanged quick export was rejected");
    check(!current("/other.iisc", 7, selected, "group", 3, false) &&
          !current(ticket.document, 8, selected, "group", 3, false) &&
          !current(ticket.document, 7, std::array{std::string("a")}, "group", 3, false) &&
          !current(ticket.document, 7, selected, "other", 3, false) &&
          !current(ticket.document, 7, selected, "group", 4, false) &&
          !current(ticket.document, 7, selected, "group", 3, true),
          "stale quick export response was accepted");
    std::cout << "QUICK_EXPORT_GUARD_OK\n";
    return 0;
} catch (const std::exception& exception) {
    std::cerr << exception.what() << '\n';
    return 1;
}
