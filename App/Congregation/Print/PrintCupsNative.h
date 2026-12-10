#pragma once
#include "PrintCupsSubmit.h"

namespace congregation::native {
enum class CupsSubmissionStatus { accepted, rejected, uncertain, invalid };
// accepted indicates server acceptance, not physical output. An uncertain
// result retains any job ID already assigned by the server. Diagnostic text
// has static lifetime and is independent of the borrowed request.
struct CupsSubmissionResult final {
    CupsSubmissionStatus status;
    int job_id;
    std::string_view message;
};
// Submit once through the explicit connection, destination and capability
// handles in request. No default printer is opened or implicitly selected.
// The external owner controls the handles and determines subsequent cleanup.
[[nodiscard]] CupsSubmissionResult submit_cups_pdf(const CupsSubmitRequest&) noexcept;
} // namespace congregation::native
