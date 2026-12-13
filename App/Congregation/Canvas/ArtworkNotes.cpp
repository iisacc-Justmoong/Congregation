#include "Artwork.h"
#include "NoteImport.h"

#include <new>
#include <unordered_set>

namespace congregation::native {
bool Artwork::append_document_notes(std::vector<ImportedDocumentNote> incoming,std::uint64_t expected_revision,
                                    std::uint64_t expected_generation,std::size_t maximum_notes)
{
    using namespace iiSharedCanvas;
    if (!file_.isOpen() || stroke_active()) return fail("Open a document and finish the current interaction before importing notes");
    if (revision()!=expected_revision || history_generation()!=expected_generation)
        return fail("The document changed while importing notes");
    if (!maximum_notes || maximum_notes>SerializationLimits{}.maximumDocumentNotes ||
        incoming.size()>maximum_notes || draft_.notes.size()>maximum_notes-incoming.size())
        return fail("The document note count exceeds its work budget");
    if (incoming.empty()) {error_.clear();return true;}
    try {
        auto notes=draft_.notes;
        std::unordered_set<std::string> ids;ids.reserve(notes.size()+incoming.size());
        for (const auto &note:notes) ids.insert(note.id);
        std::size_t suffix=1;
        for (auto &item:incoming) {
            std::string id;
            do {id="import-note-"+std::to_string(suffix++);} while (ids.contains(id));
            ids.insert(id);
            notes.push_back({std::move(id),std::move(item.text),std::move(item.author),item.x,item.y,item.icon_argb});
        }
        return edit([&](DocumentEditor &editor) {return editor.setDocumentNotes(std::move(notes)).ok();},
                    {DocumentChangeKind::properties});
    } catch (const std::bad_alloc &) {restore_draft();bind();return fail("Insufficient memory to import document notes");}
}
bool Artwork::set_document_count_groups(std::vector<iiSharedCanvas::DocumentCountGroup> groups,
                                        std::uint64_t expected_revision,std::uint64_t expected_generation)
{
    using namespace iiSharedCanvas;
    if (!file_.isOpen() || stroke_active()) return fail("Open a document and finish the current interaction before changing counts");
    if (revision()!=expected_revision || history_generation()!=expected_generation)
        return fail("The document or history changed while editing counts");
    if (draft_.countGroups==groups) {error_.clear();return true;}
    return edit([&](DocumentEditor &editor) {return editor.setDocumentCountGroups(std::move(groups)).ok();},
                {DocumentChangeKind::properties});
}
} // namespace congregation::native
