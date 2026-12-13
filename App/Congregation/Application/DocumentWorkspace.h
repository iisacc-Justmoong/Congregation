#pragma once

#include <Canvas/Artwork.h>
#include "DuplicateRenderBudget.h"
#include <Canvas/ScannedPhotoPlan.h>
#include <iiDocumentSession>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace congregation::native {

// A document owner and its last known saved content. The outer application
// owns this value and serializes its lifetime, session transitions and edits.
// The recovery file remains managed by Artwork and is never a recent source.
struct WorkspaceDocument {
    std::string id;
    std::filesystem::path identity;
    std::unique_ptr<Artwork> artwork;
    std::string saved_digest;
    std::uint64_t observed_revision = 0;
    // SHA-256 of the source bytes last observed or successfully published.
    // Empty means no safe overwrite authorization exists for this owner.
    std::string disk_digest;
    // A transient title for an unsaved duplicate; never a filesystem path.
    std::string display_name;
};

// Detached state owned by one application window or independent agent. A
// single owner thread must serialize access; no global resource is acquired.
struct DocumentWorkspaceState {
    explicit DocumentWorkspaceState(std::filesystem::path recovery_directory, DuplicateRenderLimits duplicate_limits = {})
        : recovery_directory(std::move(recovery_directory)), duplicate_limits(duplicate_limits) {}
    std::filesystem::path recovery_directory;
    // Chosen by the workspace owner before a duplicate can allocate frames.
    DuplicateRenderLimits duplicate_limits;
    ii::document::Session session;
    std::vector<WorkspaceDocument> documents;
    // Maintained by the external controller after each session transition.
    // The sentinel makes an empty workspace explicit without retaining a
    // pointer to a document that may be destroyed by a later close.
    std::size_t active_index = std::numeric_limits<std::size_t>::max();
};

enum class WorkspaceOperation {
    snapshot, open, open_as, create, duplicate, adopt, activate, synchronize, restore_recent, save, close, close_all, close_others,
    decide, complete, mark_saved, split_scanned_photos
};

// A host request contains all identity, effect and I/O choices explicitly.
// For mark_saved, expected_revision is the session revision captured before
// the host successfully saved Artwork to path. Completion reports an actual
// externally performed save; the host never reports success before the write.
struct WorkspaceRequest {
    WorkspaceOperation operation = WorkspaceOperation::snapshot;
    std::string id;
    std::filesystem::path path;
    // open_as selects this decoder explicitly; the filename is not an input
    // to format detection. Empty or unsupported names are rejected.
    std::string format;
    // Duplicate uses a distinct source and target identity. The name is only
    // presentation data; no destination is created until an explicit save.
    std::string source_id, display_name;
    bool merge_visible = false;
    int width = 0, height = 0;
    // Scan separation borrows the identified source at its expected session
    // revision. id prefixes every new ID; frame and all limits are explicit.
    iiSharedCanvas::FrameIndex frame = 0;
    ScannedPhotoLimits scanned_photo_limits;
    ii::document::Decision decision = ii::document::Decision::cancel;
    ii::document::Outcome outcome = ii::document::Outcome::cancelled;
    std::uint64_t token = 0, expected_revision = 0;
    std::vector<std::string> recent;
    // Replacing a different existing file requires the explicit decision and
    // the SHA-256 observed when that decision was requested. A later change
    // invalidates it. Another open document can never be its target.
    bool allow_replace = false;
    std::string replacement_digest;
    // For adopt, ownership is moved only after the session accepts the new ID.
    // An optional path must identify the file actually opened by that owner;
    // a clean document requires such a path. Recovered/untitled owners remain
    // dirty and have no recent source until the host performs a real save.
    std::unique_ptr<Artwork>* adopted_artwork = nullptr;
    bool adopted_dirty = true;
};

// Every call returns a fresh metadata snapshot and an owned diagnostic. A
// pending effect is a value: the caller controls the prompt or write and
// submits its result in a later call. No callback or GUI authority is retained.
struct WorkspaceResult {
    ii::document::Result session;
    std::string error;
    // Closed owners are transferred to the caller, which must retain this
    // result until every view and borrowed pointer has detached. Destroying
    // the result then releases their normal Artwork recovery resources.
    std::vector<WorkspaceDocument> closed_documents;
    // Import projections report any loss to the external controller; the
    // document owner and source file remain independent of this diagnostic.
    std::vector<std::string> warnings;
};

// The external controller executes one request against caller-owned state.
// Failed file opens, invalid IDs, stale decisions and snapshot failures retain
// existing owners; each closed ID is released only after the SDK reports it.
[[nodiscard]] WorkspaceResult execute_document_workspace(DocumentWorkspaceState&, const WorkspaceRequest&);

// Borrow the currently active Artwork only while the owner remains alive and
// until the next workspace transition. No document or session is modified.
[[nodiscard]] Artwork* active_workspace_artwork(DocumentWorkspaceState&) noexcept;

} // namespace congregation::native
