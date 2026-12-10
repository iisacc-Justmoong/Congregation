#include "Artwork.h"
#include <new>
#include <utility>

namespace congregation::native {
bool Artwork::publish_sequence_project(iiSharedCanvas::TimelineProject project,std::uint64_t expected_revision)
{
    if (!file_.isOpen() || !file_.document()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before editing the sequence");
    if (revision()!=expected_revision || draft_.sequenceProject!=file_.document()->sequenceProject ||
        draft_.sequenceMedia!=file_.document()->sequenceMedia)
        return fail("The sequence document changed before publication");
    if (!draft_.sequenceProject) return fail("The document has no editable sequence");
    try {
        const auto checked=iiSharedCanvas::validateTimelineProject(project);
        if (!checked.ok()) return fail(checked.issues.front().message);
        if (*draft_.sequenceProject==project) { error_.clear();return true; }
        const auto selection=selected_;
        draft_.sequenceProject=std::move(project);
        return commit(selection,std::nullopt,{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to publish the sequence edit");
    } catch (...) {
        restore_draft();bind();return fail("Cannot publish the sequence edit");
    }
}
} // namespace congregation::native
