#pragma once
#include <cstdint>
#include <expected>
#include <string>

namespace congregation::native {
// The flow describes ownership of one explicitly initiated job. In particular,
// submitted is device acceptance, not confirmation of physical printing.
enum class PrintFlowStage {
    idle, requesting_printer, preparing, submitting, submitted, cancelling,
    completed, cancelled, failed, indeterminate
};
// The caller alone may execute the returned effect. None is an explicit no-op;
// the flow itself has no printer, document, filesystem, or global authority.
enum class PrintFlowEffect { none, request_printer, prepare_page, submit_job, cancel_job };
enum class PrintFlowEventKind {
    begin, printer_ready, printer_failed, page_ready, page_failed, accepted,
    rejected, outcome_unknown, cancel, cancel_confirmed, cancel_rejected, completed
};

// Caller-owned, detached correlation data. The printer revision identifies
// the exact settings used to create the page; request and job identities must
// remain unique within the externally controlled lifetimes of pending calls.
struct PrintFlowState final {
    PrintFlowStage stage = PrintFlowStage::idle;
    std::string request_id;
    std::uint64_t document_revision = 0;
    std::string printer_id;
    std::string printer_revision;
    std::string payload_id;
    std::string job_id;
    std::string message;
    bool cancel_pending = false;
};

// Every asynchronous result carries its request identity. The owner supplies
// the current document revision for printer/page results and exactly one copy
// for a page; job outcomes additionally carry the device's accepted job ID.
struct PrintFlowEvent final {
    PrintFlowEventKind kind = PrintFlowEventKind::begin;
    std::string request_id;
    std::uint64_t document_revision = 0;
    std::string printer_id;
    std::string printer_revision;
    std::string payload_id;
    std::string job_id;
    std::string message;
    unsigned copies = 0;
};

struct PrintFlowResult final {
    PrintFlowState state;
    PrintFlowEffect effect = PrintFlowEffect::none;
};

// Pure transition: input state and event remain unchanged on failure. External
// orchestration owns effects and serializes events for a request. An unknown
// submission outcome is terminal to avoid automatically printing twice; a
// device-assigned job ID remains available even when completion is unknown.
[[nodiscard]] std::expected<PrintFlowResult, std::string>
advance_print_flow(const PrintFlowState&, const PrintFlowEvent&);

// Stateless single-entry wrapper; concurrent calls are safe with independent
// input values. No borrowed data is retained beyond execute().
class PrintFlow final {
  public:
    [[nodiscard]] std::expected<PrintFlowResult, std::string>
    execute(const PrintFlowState&, const PrintFlowEvent&) const;
};
} // namespace congregation::native
