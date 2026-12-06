#include <Application/SemanticSelectionTicket.h>
#include <iiSharedCanvas>
#include <memory>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;

namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
} // namespace

int main() {
    auto selection = std::make_shared<RasterMask>(RasterMask{{2, 2}, {0, 64, 128, 255}});
    SemanticSelectionTicket ticket{"document-a", 17, 23, 2, {selection, {}}, {{5, 8}, {2, 2}}};
    check(semantic_selection_ticket_is_current(ticket, ticket, false), "An unchanged request became stale");
    auto current = ticket;
    current.document_id = "document-b";
    check(!semantic_selection_ticket_is_current(ticket, current, false), "A different document was accepted");
    current = ticket; ++current.revision;
    check(!semantic_selection_ticket_is_current(ticket, current, false), "A modified document was accepted");
    current = ticket; ++current.history_generation;
    check(!semantic_selection_ticket_is_current(ticket, current, false), "A changed history was accepted");
    current = ticket; ++current.frame;
    check(!semantic_selection_ticket_is_current(ticket, current, false), "A changed frame was accepted");
    current = ticket; current.active_canvas.origin.x += 1;
    check(!semantic_selection_ticket_is_current(ticket, current, false), "A changed canvas was accepted");
    current = ticket; current.selection.dense = std::make_shared<RasterMask>(*selection);
    check(!semantic_selection_ticket_is_current(ticket, current, false), "A replaced selection was accepted");
    current = ticket; current.selection.tiled = std::make_shared<TiledMask>();
    check(!semantic_selection_ticket_is_current(ticket, current, false), "A changed tiled selection was accepted");
    check(!semantic_selection_ticket_is_current(ticket, ticket, true), "An active edit was accepted");
    current = ticket; current.document_id.clear();
    check(!semantic_selection_ticket_is_current(current, current, false), "A missing document ID was accepted");
    current = ticket; current.frame = -1;
    check(!semantic_selection_ticket_is_current(current, current, false), "An invalid frame was accepted");
}
