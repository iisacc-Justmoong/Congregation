#include "PrintFlow.h"
#include <utility>

namespace congregation::native {
namespace {
bool valid(const std::string& value, bool required = false) {
    return (!required || !value.empty()) && value.size() <= 4096 && value.find('\0') == std::string::npos;
}
// State is supplied by an external owner, so reject inconsistent or stale
// combinations before emitting any device effect or accepting a job result.
bool valid_state(const PrintFlowState& state) {
    using Stage = PrintFlowStage;
    if (!valid(state.request_id) || !valid(state.printer_id) || !valid(state.printer_revision) ||
        !valid(state.payload_id) || !valid(state.job_id) || !valid(state.message)) return false;
    const bool printer = valid(state.printer_id, true) && valid(state.printer_revision, true);
    const bool no_printer = state.printer_id.empty() && state.printer_revision.empty();
    const bool page = valid(state.payload_id, true);
    const bool job = valid(state.job_id, true);
    if (state.stage == Stage::idle)
        return state.request_id.empty() && no_printer && !page && !job && state.message.empty() &&
               !state.cancel_pending && state.document_revision == 0;
    if (!valid(state.request_id, true) || (!printer && !no_printer)) return false;
    switch (state.stage) {
    case Stage::requesting_printer: return no_printer && !page && !job && !state.cancel_pending;
    case Stage::preparing: return printer && !page && !job && !state.cancel_pending;
    case Stage::submitting: return printer && page && !job;
    case Stage::submitted: return printer && page && job && !state.cancel_pending;
    case Stage::cancelling: return printer && page && job && state.cancel_pending;
    case Stage::completed: return printer && page && job && !state.cancel_pending;
    // A device can assign an ID before the submission result becomes unknown.
    // Retaining it does not authorize a retry or imply physical completion.
    case Stage::indeterminate: return printer && page;
    case Stage::cancelled: return !state.cancel_pending && (!job || (printer && page));
    case Stage::failed: return !job;
    case Stage::idle: break;
    }
    return false;
}
}
std::expected<PrintFlowResult, std::string>
advance_print_flow(const PrintFlowState& input, const PrintFlowEvent& event) {
    using Stage = PrintFlowStage;
    using Kind = PrintFlowEventKind;
    using Effect = PrintFlowEffect;
    if (!valid_state(input)) return std::unexpected("Invalid print flow state");
    if (!valid(event.request_id, true) || !valid(event.printer_id) || !valid(event.printer_revision) ||
        !valid(event.payload_id) || !valid(event.job_id) || !valid(event.message))
        return std::unexpected("Invalid print correlation data");
    if (input.stage != Stage::idle && event.request_id != input.request_id)
        return std::unexpected("Print result belongs to a different request");
    auto state = input;
    Effect effect = Effect::none;
    switch (event.kind) {
    case Kind::begin:
        if (state.stage != Stage::idle) return std::unexpected("Print request has already started");
        state.request_id = event.request_id; state.document_revision = event.document_revision;
        state.stage = Stage::requesting_printer; effect = Effect::request_printer; break;
    case Kind::printer_ready:
        if (state.stage != Stage::requesting_printer || event.document_revision != state.document_revision ||
            !valid(event.printer_id, true) || !valid(event.printer_revision, true))
            return std::unexpected("Printer result is stale or incomplete");
        state.printer_id = event.printer_id; state.printer_revision = event.printer_revision;
        state.stage = Stage::preparing; effect = Effect::prepare_page; break;
    case Kind::printer_failed:
        if (state.stage != Stage::requesting_printer) return std::unexpected("Unexpected printer failure");
        state.stage = Stage::failed; state.message = event.message; break;
    case Kind::page_ready:
        if (state.stage != Stage::preparing || event.document_revision != state.document_revision ||
            event.printer_id != state.printer_id || event.printer_revision != state.printer_revision ||
            !valid(event.payload_id, true) || event.copies != 1)
            return std::unexpected("Prepared page is stale, incomplete, or not one copy");
        state.payload_id = event.payload_id; state.stage = Stage::submitting; effect = Effect::submit_job; break;
    case Kind::page_failed:
        if (state.stage != Stage::preparing) return std::unexpected("Unexpected page preparation failure");
        state.stage = Stage::failed; state.message = event.message; break;
    case Kind::accepted:
        if (state.stage != Stage::submitting || !valid(event.job_id, true))
            return std::unexpected("Unexpected or unidentified printer job");
        state.job_id = event.job_id;
        if (state.cancel_pending) { state.stage = Stage::cancelling; effect = Effect::cancel_job; }
        else state.stage = Stage::submitted;
        break;
    case Kind::rejected:
        if (state.stage != Stage::submitting) return std::unexpected("Unexpected submission rejection");
        state.stage = Stage::failed; state.message = event.message; break;
    case Kind::outcome_unknown:
        if (state.stage != Stage::submitting) return std::unexpected("Unexpected uncertain submission");
        state.stage = Stage::indeterminate; state.job_id = event.job_id; state.message = event.message; break;
    case Kind::cancel:
        if (state.stage == Stage::requesting_printer || state.stage == Stage::preparing)
            state.stage = Stage::cancelled;
        else if (state.stage == Stage::submitting && !state.cancel_pending)
            state.cancel_pending = true;
        else if (state.stage == Stage::submitted) {
            state.cancel_pending = true; state.stage = Stage::cancelling; effect = Effect::cancel_job;
        } else return std::unexpected("Print request cannot be cancelled in this state");
        break;
    case Kind::cancel_confirmed:
    case Kind::cancel_rejected:
        if (state.stage != Stage::cancelling || event.job_id != state.job_id)
            return std::unexpected("Cancellation result belongs to a different job");
        state.cancel_pending = false; state.message = event.message;
        state.stage = event.kind == Kind::cancel_confirmed ? Stage::cancelled : Stage::submitted; break;
    case Kind::completed:
        if ((state.stage != Stage::submitted && state.stage != Stage::cancelling) || event.job_id != state.job_id)
            return std::unexpected("Completion belongs to a different job");
        state.cancel_pending = false; state.stage = Stage::completed; state.message = event.message; break;
    default:
        return std::unexpected("Unknown print event");
    }
    return PrintFlowResult{std::move(state), effect};
}
std::expected<PrintFlowResult, std::string>
PrintFlow::execute(const PrintFlowState& state, const PrintFlowEvent& event) const {
    return advance_print_flow(state, event);
}
} // namespace congregation::native
