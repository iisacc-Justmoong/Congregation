#include <Print/PrintFlow.h>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace congregation::native;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
PrintFlowEvent event(PrintFlowEventKind kind) {
    PrintFlowEvent value; value.kind = kind; value.request_id = "request-1";
    value.document_revision = 42; return value;
}
PrintFlowResult advance(const PrintFlowState& state, const PrintFlowEvent& input) {
    auto result = PrintFlow{}.execute(state, input);
    check(bool(result), "Expected a valid one-copy print transition"); return *result;
}
PrintFlowResult discover() {
    return advance({}, event(PrintFlowEventKind::begin));
}
PrintFlowResult prepare() {
    auto found = event(PrintFlowEventKind::printer_ready);
    found.printer_id = "device-1"; found.printer_revision = "settings-1";
    return advance(discover().state, found);
}
PrintFlowResult submit() {
    auto ready = event(PrintFlowEventKind::page_ready);
    ready.printer_id = "device-1"; ready.printer_revision = "settings-1";
    ready.payload_id = "page-1"; ready.copies = 1;
    return advance(prepare().state, ready);
}
}
int main() try {
    const auto start = discover();
    check(start.state.stage == PrintFlowStage::requesting_printer &&
          start.effect == PrintFlowEffect::request_printer, "Printer discovery was not explicitly requested");
    PrintFlowState forged; forged.stage = PrintFlowStage::submitting; forged.request_id = "request-1";
    auto forged_acceptance = event(PrintFlowEventKind::accepted); forged_acceptance.job_id = "job-1";
    check(!PrintFlow{}.execute(forged, forged_acceptance), "A job without an owned prepared page was accepted");
    PrintFlowState dirty_idle; dirty_idle.job_id = "old-job";
    check(!PrintFlow{}.execute(dirty_idle, event(PrintFlowEventKind::begin)), "Stale state was reused for a new print job");
    check(!PrintFlow{}.execute(start.state, event(PrintFlowEventKind::begin)), "Duplicate begin was accepted");
    auto stale = event(PrintFlowEventKind::printer_ready);
    stale.printer_id = "device-1"; stale.printer_revision = "settings-1"; stale.document_revision = 43;
    check(!PrintFlow{}.execute(start.state, stale), "A changed document revision was accepted");
    stale.document_revision = 42; stale.request_id = "other";
    check(!PrintFlow{}.execute(start.state, stale), "A result for a different request was accepted");
    const auto prepared = prepare();
    check(prepared.state.stage == PrintFlowStage::preparing && prepared.effect == PrintFlowEffect::prepare_page,
          "An exact printer snapshot must be selected before rendering");
    auto bad_page = event(PrintFlowEventKind::page_ready);
    bad_page.printer_id = "device-1"; bad_page.printer_revision = "changed";
    bad_page.payload_id = "page-1"; bad_page.copies = 1;
    check(!PrintFlow{}.execute(prepared.state, bad_page), "Changed printer settings were accepted");
    bad_page.printer_revision = "settings-1"; bad_page.copies = 2;
    check(!PrintFlow{}.execute(prepared.state, bad_page), "More than one copy was accepted");
    const auto pending = submit();
    check(pending.state.stage == PrintFlowStage::submitting && pending.effect == PrintFlowEffect::submit_job,
          "A valid frame must request exactly one submission");
    bad_page.copies = 1;
    check(!PrintFlow{}.execute(pending.state, bad_page), "A repeated page caused duplicate submission");
    const auto unknown = advance(pending.state, event(PrintFlowEventKind::outcome_unknown));
    check(unknown.state.stage == PrintFlowStage::indeterminate && unknown.effect == PrintFlowEffect::none,
          "An uncertain submission must not be retried or reported as failed");
    check(!PrintFlow{}.execute(unknown.state, event(PrintFlowEventKind::begin)), "An uncertain job was retried");
    auto uncertain_with_id = event(PrintFlowEventKind::outcome_unknown);uncertain_with_id.job_id = "job-uncertain";
    const auto known_unknown = advance(pending.state,uncertain_with_id);
    check(known_unknown.state.stage == PrintFlowStage::indeterminate &&
          known_unknown.state.job_id == "job-uncertain" && known_unknown.effect == PrintFlowEffect::none,
          "An uncertain job lost its device-assigned identity");
    check(!PrintFlow{}.execute(known_unknown.state,event(PrintFlowEventKind::begin)),
          "An identified uncertain job was retried");
    auto accepted = event(PrintFlowEventKind::accepted); accepted.job_id = "job-1";
    const auto in_flight = advance(pending.state, accepted);
    check(in_flight.state.stage == PrintFlowStage::submitted && in_flight.state.job_id == "job-1" &&
          in_flight.effect == PrintFlowEffect::none, "Acceptance was confused with physical completion");
    const auto cancelled_before = advance(prepared.state, event(PrintFlowEventKind::cancel));
    check(cancelled_before.state.stage == PrintFlowStage::cancelled && cancelled_before.effect == PrintFlowEffect::none,
          "Cancelling before submission must not contact a device");
    const auto cancel_pending = advance(pending.state, event(PrintFlowEventKind::cancel));
    check(cancel_pending.state.stage == PrintFlowStage::submitting && cancel_pending.state.cancel_pending &&
          cancel_pending.effect == PrintFlowEffect::none, "Cancellation raced with submission");
    const auto cancel_requested = advance(cancel_pending.state, accepted);
    check(cancel_requested.state.stage == PrintFlowStage::cancelling &&
          cancel_requested.effect == PrintFlowEffect::cancel_job, "Accepted job was not explicitly cancelled");
    auto completed_event = event(PrintFlowEventKind::completed); completed_event.job_id = "job-1";
    auto stale_completion = completed_event; stale_completion.job_id = "different-job";
    check(!PrintFlow{}.execute(cancel_requested.state, stale_completion), "A different job completed this request");
    const auto completed = advance(cancel_requested.state, completed_event);
    check(completed.state.stage == PrintFlowStage::completed && completed.effect == PrintFlowEffect::none,
          "Completion must be allowed to win a cancellation race");
    auto cancelled_event = event(PrintFlowEventKind::cancel_confirmed); cancelled_event.job_id = "job-1";
    const auto cancelled = advance(cancel_requested.state, cancelled_event);
    check(cancelled.state.stage == PrintFlowStage::cancelled, "Device-confirmed cancellation was lost");
    auto rejected_event = event(PrintFlowEventKind::cancel_rejected); rejected_event.job_id = "job-1";
    const auto not_cancelled = advance(cancel_requested.state, rejected_event);
    check(not_cancelled.state.stage == PrintFlowStage::submitted && !not_cancelled.state.cancel_pending,
          "Rejected cancellation must leave the job submitted");
    const auto failed = advance(pending.state, event(PrintFlowEventKind::rejected));
    check(failed.state.stage == PrintFlowStage::failed && failed.effect == PrintFlowEffect::none,
          "Definitive rejection must not be retried");
    std::cout << "PRINT_FLOW_OK\n"; return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
