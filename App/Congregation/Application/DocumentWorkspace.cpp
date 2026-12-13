#include "DocumentWorkspace.h"
#include <Canvas/OpenAsCodec.h>

#include <iiFileProvider>
#include <algorithm>
#include <exception>
#include <ranges>
#include <set>
#include <system_error>
#include <type_traits>

namespace congregation::native {
namespace {
namespace fs = std::filesystem;
using namespace ii::document;

// The SDK stores UTF-8 paths as values. Converting explicitly avoids the
// process code page on Windows; the host still owns every filesystem access.
std::string workspace_path_text(const fs::path& path)
{
    const auto utf8 = path.generic_u8string();
    return {reinterpret_cast<const char*>(utf8.data()), utf8.size()};
}

// Transfer owners only after the session confirms closure. The returned owners
// keep borrowed view references valid until the caller has rebound the view.
// The destination is reserved before a potentially closing SDK transition.
void apply_result(DocumentWorkspaceState& state, const Result& result, std::vector<WorkspaceDocument>& closed)
{
    for (const auto& id : result.closed) {
        const auto owner = std::ranges::find(state.documents, id, &WorkspaceDocument::id);
        if (owner != state.documents.end()) {
            closed.push_back(std::move(*owner));
            state.documents.erase(owner);
        }
    }
    const auto active = std::ranges::find(state.documents, result.active, &WorkspaceDocument::id);
    state.active_index = active == state.documents.end()
        ? std::numeric_limits<std::size_t>::max()
        : static_cast<std::size_t>(active - state.documents.begin());
}

// A non-mutating SDK snapshot also retains the pending effect when an error is
// returned. This lets the host present or cancel an existing decision safely.
WorkspaceResult fail(DocumentWorkspaceState& state, std::string message)
{
    Request snapshot;
    auto result = state.session.execute(snapshot);
    std::vector<WorkspaceDocument> closed;
    apply_result(state, result, closed);
    return {std::move(result), std::move(message), std::move(closed)};
}

// Hash committed document data, rather than the edit counter: undo can return
// precisely to a saved state. A live stroke is excluded because its unfinished
// pixels are not represented by the committed snapshot. All documents are
// prepared before publishing any new session metadata.
struct PreparedDocument {
    WorkspaceDocument* owner;
    bool dirty;
    std::uint64_t revision;
};

std::string synchronize(DocumentWorkspaceState& state, const Result& snapshot)
{
    std::vector<PreparedDocument> prepared;
    prepared.reserve(state.documents.size());
    for (auto& owner : state.documents) {
        const auto metadata = std::ranges::find(snapshot.documents, owner.id, &Document::id);
        if (metadata == snapshot.documents.end()) return "Document ownership and session are inconsistent";
        if (!owner.artwork || owner.artwork->stroke_active()) return "Finish the current stroke before changing documents";
        const auto revision = owner.artwork->revision();
        if (revision == owner.observed_revision) continue;
        const auto bytes = owner.artwork->snapshot();
        if (bytes.empty()) return "Unable to inspect the current document";
        const bool dirty = owner.saved_digest.empty() || iiFileProvider::native::sha256(bytes) != owner.saved_digest;
        if (metadata->revision == std::numeric_limits<std::uint64_t>::max())
            return "Document session revision is exhausted";
        prepared.push_back({&owner, dirty, revision});
    }
    for (const auto& item : prepared) {
        Request update;
        update.operation = Operation::mark_dirty;
        update.id = item.owner->id;
        update.document.dirty = item.dirty;
        const auto result = state.session.execute(update);
        if (result.status != Status::ok) return "Unable to update document session state";
        item.owner->observed_revision = item.revision;
    }
    return {};
}

// Resolve an already accessible input without weakening the file provider's
// own access checks by first following a symlink in application code.
fs::path source_identity(const fs::path& source)
{
    if (source.empty() || !source.is_absolute()) return {};
    const auto readable = iiFileProvider::native::File::openRead(source);
    if (!readable) return {};
    std::error_code error;
    const auto resolved = fs::canonical(source, error);
    return error ? fs::path{} : resolved;
}

bool same_file(const fs::path& first, const fs::path& second)
{
    if (first.empty() || second.empty()) return false;
    std::error_code error;
    const bool equivalent = fs::equivalent(first, second, error);
    return !error && equivalent;
}
} // namespace

WorkspaceResult execute_document_workspace(DocumentWorkspaceState& state, const WorkspaceRequest& request)
{
    try {
        // Any transition can complete a queue of close operations. Reserve
        // before touching session state so transferring the confirmed owners
        // cannot fail partway through because the result vector must grow.
        std::vector<WorkspaceDocument> closed;
        closed.reserve(state.documents.size());
        Request session_request;
        auto snapshot = state.session.execute(session_request);
        apply_result(state, snapshot, closed);
        if (request.operation == WorkspaceOperation::snapshot) return {std::move(snapshot), {}, std::move(closed)};

        // Cancellation remains available even if an input gesture is active.
        // All other transitions must account for edits made since a prompt was
        // issued; the SDK then rejects stale discard and save acknowledgements.
        const bool cancellation = (request.operation == WorkspaceOperation::decide && request.decision == Decision::cancel)
            || (request.operation == WorkspaceOperation::complete && request.outcome != Outcome::success);
        if (!cancellation) {
            if (const auto error = synchronize(state, snapshot); !error.empty()) return fail(state, error);
            snapshot = state.session.execute(session_request);
        }
        if (request.operation == WorkspaceOperation::synchronize) return {std::move(snapshot), {}, std::move(closed)};

        if (request.operation == WorkspaceOperation::restore_recent) {
            if (request.recent.size() > 20) return fail(state, "The recent document list is too long");
            std::set<std::string> unique;
            for (const auto& text : request.recent) {
                if (text.empty() || text.find('\0') != std::string::npos || !unique.insert(text).second)
                    return fail(state, "The recent document list has an invalid path");
                const std::u8string utf8(reinterpret_cast<const char8_t*>(text.data()), text.size());
                if (!fs::path(utf8).is_absolute()) return fail(state, "Recent document paths must be absolute");
            }
            session_request.operation = Operation::restore_recent;
            session_request.recent = request.recent;
            auto result = state.session.execute(session_request);
            apply_result(state, result, closed);
            return {std::move(result), {}, std::move(closed)};
        }

        if (request.operation == WorkspaceOperation::adopt) {
            if (snapshot.effect.kind != EffectKind::none) return fail(state, "Complete the current document decision first");
            if (request.id.empty() || std::ranges::find(snapshot.documents, request.id, &Document::id) != snapshot.documents.end())
                return fail(state, "A unique document ID is required");
            if (!request.adopted_artwork || !*request.adopted_artwork)
                return fail(state, "A caller-owned document is required");
            auto& artwork = **request.adopted_artwork;
            if (artwork.stroke_active()) return fail(state, "Finish the current stroke before adopting the document");
            fs::path identity;
            if (!request.path.empty()) {
                identity = source_identity(request.path);
                if (identity.empty() ||
                    (!same_file(identity, artwork.opened_source()) && !same_file(identity, artwork.source())))
                    return fail(state, "The adopted source does not match the opened document");
                for (const auto& document : state.documents)
                    if (same_file(identity, document.identity))
                        return fail(state, "The adopted source is already open");
            }
            if (!request.adopted_dirty && identity.empty())
                return fail(state, "A clean document requires an opened source");
            const auto bytes = artwork.snapshot();
            if (bytes.empty()) return fail(state, "Unable to inspect the adopted document");
            WorkspaceDocument owner{request.id, identity, nullptr,
                request.adopted_dirty ? std::string{} : iiFileProvider::native::sha256(bytes), artwork.revision()};
            if (!identity.empty()) owner.disk_digest = iiFileProvider::native::sha256(iiFileProvider::native::File::read(request.path));
            state.documents.reserve(state.documents.size() + 1);
            session_request.operation = Operation::open;
            session_request.document = {request.id, workspace_path_text(identity), request.adopted_dirty, 0};
            auto result = state.session.execute(session_request);
            if (result.status == Status::ok) {
                owner.artwork = std::move(*request.adopted_artwork);
                state.documents.push_back(std::move(owner));
            }
            apply_result(state, result, closed);
            return {std::move(result), {}, std::move(closed)};
        }

        if (request.operation == WorkspaceOperation::split_scanned_photos) {
            if (snapshot.effect.kind != EffectKind::none) return fail(state, "Complete the current document decision first");
            const bool invalid_name=request.display_name.empty() || request.display_name.size()>1000 ||
                std::ranges::all_of(request.display_name,[](char value) { return value==' '; }) ||
                std::ranges::any_of(request.display_name,[](unsigned char value) { return value<32 || value==127; });
            if (request.id.empty() || request.id.size()>1000 || request.source_id.empty() || invalid_name)
                return fail(state,"A scan source, result identity and name are required");
            const auto source=std::ranges::find(state.documents,request.source_id,&WorkspaceDocument::id);
            const auto metadata=std::ranges::find(snapshot.documents,request.source_id,&Document::id);
            if (source==state.documents.end() || metadata==snapshot.documents.end() || !source->artwork)
                return fail(state,"The scan source is not open");
            if (metadata->revision!=request.expected_revision) {
                snapshot.status=Status::changed;
                return {std::move(snapshot),{},std::move(closed)};
            }
            const auto& document=source->artwork->document();
            const auto width=document.extent.width,height=document.extent.height;
            if (width<=0 || height<=0 || !request.scanned_photo_limits.maximum_pixels ||
                std::uint64_t(width)*std::uint64_t(height)>request.scanned_photo_limits.maximum_pixels)
                return fail(state,"The scan exceeds the source pixel budget");
            std::optional<iiSharedCanvas::CanvasRegion> selection;
            if (source->artwork->has_selection()) {
                // The SDK receives a rectangle, not an arbitrary mask. Only an
                // entirely selected rectangle has identical semantics; do not
                // silently expand ellipses, feathered masks or tiled masks.
                const auto* mask=source->artwork->selection_mask();
                selection=source->artwork->selected_pixel_bounds();
                if (!mask || !selection || mask->extent!=document.extent ||
                    mask->alpha.size()!=std::uint64_t(width)*std::uint64_t(height))
                    return fail(state,"A scan selection must be a dense rectangle");
                const auto origin=iiSharedCanvas::canvasOrigin(document);
                const auto x0=std::int64_t(selection->origin.x)-origin.x,y0=std::int64_t(selection->origin.y)-origin.y;
                if (x0<0 || y0<0 || selection->extent.width<=0 || selection->extent.height<=0 ||
                    x0>width-selection->extent.width || y0>height-selection->extent.height)
                    return fail(state,"The scan selection is outside the source canvas");
                for (std::int64_t y=y0;y<y0+selection->extent.height;++y)
                    for (std::int64_t x=x0;x<x0+selection->extent.width;++x)
                        if (mask->alpha[std::size_t(y)*std::size_t(width)+std::size_t(x)]!=255)
                            return fail(state,"The scan selection must be fully rectangular and unfeathered");
            }
            auto prepared=plan_scanned_photos(document,request.frame,selection,request.scanned_photo_limits);
            if (!prepared) return fail(state,prepared.error());

            // Build all metadata in a detached session first. A conflicting ID
            // or allocation failure cannot expose half of a batch to callers.
            auto next_session=state.session;
            Result next;
            std::vector<std::string> ids;ids.reserve(prepared->size());
            for (std::size_t i=0;i<prepared->size();++i) {
                ids.push_back(request.id+"-"+std::to_string(i+1));
                Request open;open.operation=Operation::open;open.document={ids.back(),{},true,0};
                next=next_session.execute(open);
                if (next.status!=Status::ok) return fail(state,"A generated photograph identity is already in use");
            }
            state.documents.reserve(state.documents.size()+prepared->size());
            // The workspace explicitly owns this private recovery directory.
            // It is discarded on any preparation failure and transferred only
            // once all detached owners and session metadata are ready.
            iiFileProvider::native::TemporaryDirectory staging(state.recovery_directory);
            if (!staging.isValid()) return fail(state,"Cannot prepare photograph recovery storage");
            std::vector<WorkspaceDocument> owners;owners.reserve(prepared->size());
            for (std::size_t i=0;i<prepared->size();++i) {
                auto artwork=std::make_unique<Artwork>(staging.path());
                if (!artwork->replace(std::move((*prepared)[i]))) return fail(state,artwork->error());
                WorkspaceDocument owner{ids[i],{},std::move(artwork),{},0};
                owner.observed_revision=owner.artwork->revision();
                owner.display_name=request.display_name+" "+std::to_string(i+1);
                owners.push_back(std::move(owner));
            }
            // Reserve and prepare every potentially throwing operation above;
            // these moves make the metadata and owners visible as one commit.
            static_assert(std::is_nothrow_move_assignable_v<ii::document::Session>);
            static_assert(std::is_nothrow_move_constructible_v<WorkspaceDocument>);
            state.session=std::move(next_session);
            for (auto& owner:owners) state.documents.push_back(std::move(owner));
            apply_result(state,next,closed);
            staging.release();
            return {std::move(next),{},std::move(closed)};
        }

        if (request.operation == WorkspaceOperation::duplicate) {
            if (snapshot.effect.kind != EffectKind::none) return fail(state, "Complete the current document decision first");
            const bool invalid_name = request.display_name.empty() || request.display_name.size() > 1024 ||
                std::ranges::all_of(request.display_name, [](char value) { return value == ' '; }) ||
                std::ranges::any_of(request.display_name, [](unsigned char value) { return value < 32 || value == 127; });
            if (request.id.empty() || request.source_id.empty() || invalid_name ||
                std::ranges::find(snapshot.documents, request.id, &Document::id) != snapshot.documents.end())
                return fail(state, "A unique duplicate identity, source and name are required");
            const auto source = std::ranges::find(state.documents, request.source_id, &WorkspaceDocument::id);
            const auto metadata = std::ranges::find(snapshot.documents, request.source_id, &Document::id);
            if (source == state.documents.end() || metadata == snapshot.documents.end() || !source->artwork)
                return fail(state, "The source document is not open");
            if (metadata->revision != request.expected_revision) {
                snapshot.status = Status::changed;
                return {std::move(snapshot), {}, std::move(closed)};
            }

            // Reject an oversized render before even copying the source. The
            // owner supplies the pixel and retained-frame budgets explicitly.
            const auto& original = source->artwork->document();
            if (request.merge_visible) {
                const auto width = original.extent.width, height = original.extent.height;
                if (original.canvasMode != iiSharedCanvas::CanvasMode::Finite || !original.artboards.empty() ||
                    width <= 0 || height <= 0 || !duplicate_render_fits(std::uint64_t(width), std::uint64_t(height),
                                                                      original.timeline.frameCount, state.duplicate_limits))
                    return fail(state, "Merged duplication exceeds the supported canvas or render budget");
            }
            // Work entirely on a detached value. Rendering or allocation
            // failure cannot change the source, its history or its selection.
            auto document = original;
            if (request.merge_visible) {
                const auto count = document.timeline.frameCount;
                std::vector<iiSharedCanvas::FrameRenderResult> frames;
                frames.reserve(count);
                for (iiSharedCanvas::FrameIndex frame = 0; frame < count; ++frame) {
                    auto rendered = iiSharedCanvas::renderFrame(document, frame);
                    if (!rendered.ok()) return fail(state, rendered.message.empty() ? "Cannot render the duplicate" : rendered.message);
                    frames.push_back(std::move(rendered));
                }
                // Locks protect the original. The detached merge result owns
                // new layers, so the copied lock table need not constrain it.
                document.relations.locks = {};
                std::string layer_id, prefix;
                for (std::size_t serial = 0; serial < 10000; ++serial) {
                    layer_id = "duplicate-merged-" + std::to_string(serial);
                    prefix = layer_id + "-frame";
                    bool used = iiSharedCanvas::findLayer(document, layer_id) != nullptr;
                    for (std::size_t frame = 0; !used && frame < frames.size(); ++frame) {
                        const auto id = prefix + ":" + std::to_string(frame);
                        used = iiSharedCanvas::findAsset(document, id) || iiSharedCanvas::findAudioAsset(document, id);
                    }
                    if (!used) break;
                    layer_id.clear();
                }
                if (layer_id.empty()) return fail(state, "Cannot allocate duplicate layer identifiers");
                auto plan = iiSharedCanvas::DocumentFlattenTransaction{}(document, frames, layer_id, prefix);
                if (!plan.ok()) return fail(state, plan.error);
                iiSharedCanvas::layerProperties(plan.plan.layers.front()).name = "Merged";
                iiSharedCanvas::DocumentHistory history(document);
                const auto applied = history.applyLayerTransaction(std::move(plan.plan), "Duplicate merged");
                if (!applied.ok() || !applied.changed)
                    return fail(state, applied.ok() ? "Cannot prepare merged duplicate" : std::string(applied.message()));
            }
            auto artwork = std::make_unique<Artwork>(state.recovery_directory);
            if (!artwork->replace(std::move(document))) return fail(state, artwork->error());
            WorkspaceDocument owner{request.id, {}, std::move(artwork), {}, 0};
            owner.observed_revision = owner.artwork->revision();
            owner.display_name = request.display_name;
            state.documents.reserve(state.documents.size() + 1);
            session_request.operation = Operation::open;
            session_request.document = {request.id, {}, true, 0};
            auto result = state.session.execute(session_request);
            if (result.status == Status::ok) state.documents.push_back(std::move(owner));
            apply_result(state, result, closed);
            return {std::move(result), {}, std::move(closed)};
        }

        if (request.operation == WorkspaceOperation::open || request.operation == WorkspaceOperation::open_as ||
            request.operation == WorkspaceOperation::create) {
            if (snapshot.effect.kind != EffectKind::none) return fail(state, "Complete the current document decision first");
            if (request.id.empty() || std::ranges::find(snapshot.documents, request.id, &Document::id) != snapshot.documents.end())
                return fail(state, "A unique document ID is required");
            fs::path identity;
            std::string disk_digest;
            if (request.operation == WorkspaceOperation::open || request.operation == WorkspaceOperation::open_as) {
                identity = source_identity(request.path);
                if (identity.empty()) return fail(state, "The document cannot be opened");
                for (const auto& document : state.documents) {
                    if (same_file(identity, document.identity)) {
                        // An alias of an open source still has to satisfy the
                        // explicit decoder before its existing owner can be
                        // activated. Never replace its edits while checking.
                        if (request.operation == WorkspaceOperation::open_as) {
                            const auto before = iiFileProvider::native::sha256(iiFileProvider::native::File::read(request.path));
                            const auto decoded = decode_open_as(request.path, request.format);
                            if (!decoded) return fail(state, decoded.error());
                            if (before != iiFileProvider::native::sha256(iiFileProvider::native::File::read(request.path)))
                                return fail(state, "The document changed while it was being opened");
                        }
                        session_request.operation = Operation::activate;
                        session_request.id = document.id;
                        auto result = state.session.execute(session_request);
                        if (result.status == Status::ok) {
                            // Remember the original canonical identity rather
                            // than adding a second recent entry for its alias.
                            const auto original = workspace_path_text(document.identity);
                            std::erase(result.recent, original);
                            result.recent.insert(result.recent.begin(), original);
                            session_request = {};
                            session_request.operation = Operation::restore_recent;
                            session_request.recent = result.recent;
                            result = state.session.execute(session_request);
                        }
                        apply_result(state, result, closed);
                        return {std::move(result), {}, std::move(closed)};
                    }
                }
                // Capture the original source before opening and compare it
                // again afterwards; an external writer must not become an
                // accidental authorization to overwrite different contents.
                disk_digest = iiFileProvider::native::sha256(iiFileProvider::native::File::read(request.path));
            }
            auto artwork = std::make_unique<Artwork>(state.recovery_directory);
            std::vector<std::string> import_warnings;
            const bool opened = request.operation == WorkspaceOperation::open ? artwork->open(request.path, &import_warnings)
                : request.operation == WorkspaceOperation::open_as ? artwork->open_as(request.path, request.format)
                : artwork->create(request.width, request.height);
            if (!opened) return fail(state, artwork->error());
            if (!identity.empty() && disk_digest != iiFileProvider::native::sha256(iiFileProvider::native::File::read(request.path)))
                return fail(state, "The document changed while it was being opened");
            const auto bytes = artwork->snapshot();
            if (bytes.empty()) return fail(state, "Unable to inspect the opened document");
            WorkspaceDocument owner{request.id, identity, std::move(artwork),
                identity.empty() ? std::string{} : iiFileProvider::native::sha256(bytes), 0};
            owner.observed_revision = owner.artwork->revision();
            owner.disk_digest = std::move(disk_digest);
            state.documents.reserve(state.documents.size() + 1);
            session_request.operation = Operation::open;
            session_request.document = {request.id, workspace_path_text(identity), identity.empty(), 0};
            auto result = state.session.execute(session_request);
            if (result.status == Status::ok) state.documents.push_back(std::move(owner));
            apply_result(state, result, closed);
            return {std::move(result), {}, std::move(closed), std::move(import_warnings)};
        }

        if (request.operation == WorkspaceOperation::save) {
            const bool pending = snapshot.effect.kind == EffectKind::save && snapshot.effect.token == request.token &&
                snapshot.effect.document_id == request.id;
            if (snapshot.effect.kind != EffectKind::none && !pending) {
                snapshot.status = request.token ? Status::stale : Status::busy;
                return {std::move(snapshot), {}, std::move(closed)};
            }
            if (snapshot.effect.kind == EffectKind::none && request.token) {
                snapshot.status = Status::stale;
                return {std::move(snapshot), {}, std::move(closed)};
            }
            const auto owner = std::ranges::find(state.documents, request.id, &WorkspaceDocument::id);
            const auto metadata = std::ranges::find(snapshot.documents, request.id, &Document::id);
            if (owner == state.documents.end() || metadata == snapshot.documents.end())
                return fail(state, "The document is not open");
            const auto abandon = [&](std::string message, bool changed = false) -> WorkspaceResult {
                if (!pending) {
                    auto result = state.session.execute(Request{});
                    if (changed) result.status = Status::changed;
                    apply_result(state, result, closed);
                    return {std::move(result), std::move(message), std::move(closed)};
                }
                Request completion;
                completion.operation = Operation::complete;
                completion.token = request.token;
                completion.outcome = Outcome::failure;
                auto result = state.session.execute(completion);
                if (changed) result.status = Status::changed;
                apply_result(state, result, closed);
                return {std::move(result), std::move(message), std::move(closed)};
            };
            try {
            if (metadata->revision != request.expected_revision || (pending && snapshot.effect.revision != request.expected_revision))
                return abandon({}, true);
            const auto destination = request.path.empty() ? owner->artwork->source() : request.path;
            if (destination.empty() || !destination.is_absolute()) return abandon("Choose an absolute save destination");
            std::error_code error;
            const auto normalized = fs::weakly_canonical(destination, error);
            if (error) return abandon("Cannot resolve the save destination");
            for (const auto& other : state.documents) {
                if (other.id == owner->id || other.identity.empty()) continue;
                const auto normalized_other = fs::weakly_canonical(other.identity, error);
                if (error) return abandon("Cannot inspect another open document");
                if (normalized == normalized_other || same_file(destination, other.identity))
                    return abandon("Another open document already uses that file");
            }
            bool associated = false;
            if (!owner->artwork->source().empty()) {
                const auto source = fs::weakly_canonical(owner->artwork->source(), error);
                if (error) return abandon("Cannot inspect the saved source");
                associated = source == normalized || same_file(destination, owner->artwork->source());
            }
            const auto status = fs::symlink_status(destination, error);
            if (error && error != std::errc::no_such_file_or_directory)
                return abandon("Cannot inspect the save destination");
            const bool exists = !error && fs::exists(status);
            if (exists && (!fs::is_regular_file(status) || fs::is_symlink(status)))
                return abandon("The save destination is not a regular file");
            if (associated && !exists) return abandon("The saved source was removed outside the application");
            if (!exists && request.allow_replace) return abandon("The confirmed destination no longer exists");
            if (exists && !associated && !request.allow_replace)
                return abandon("The chosen file already exists");
            std::optional<std::string> previous;
            if (exists) {
                previous = iiFileProvider::native::File::read(destination);
                if (associated && (owner->disk_digest.empty() ||
                    iiFileProvider::native::sha256(*previous) != owner->disk_digest))
                    return abandon("The saved source changed outside the application");
                if (!associated && (request.replacement_digest.empty() ||
                    iiFileProvider::native::sha256(*previous) != request.replacement_digest))
                    return abandon("The file changed after replacement was confirmed");
            }
            const std::optional<std::string_view> expected = previous
                ? std::optional<std::string_view>{*previous} : std::nullopt;
            if (!owner->artwork->save_checked(destination, expected)) return abandon(owner->artwork->error());
            auto saved_bytes = owner->artwork->snapshot();
            const auto published = iiFileProvider::native::File::read(destination);
            if (saved_bytes.empty() || published != saved_bytes)
                return abandon("The saved file changed before it could be acknowledged");
            auto next_identity = fs::canonical(destination, error);
            if (error) return abandon("The saved file cannot be identified");
            auto next_digest = iiFileProvider::native::sha256(saved_bytes);
            auto next_disk_digest = iiFileProvider::native::sha256(published);
            Request saved;
            saved.operation = pending ? Operation::complete : Operation::mark_saved;
            saved.id = request.id;
            saved.path = workspace_path_text(next_identity);
            saved.document.revision = request.expected_revision;
            saved.token = request.token;
            saved.outcome = Outcome::success;
            auto result = state.session.execute(saved);
            const bool acknowledged = pending
                ? std::ranges::find(result.closed, request.id) != result.closed.end()
                : result.status == Status::completed;
            if (!acknowledged) {
                apply_result(state, result, closed);
                return {std::move(result), "The file was saved but its session could not be acknowledged", std::move(closed)};
            }
            owner->identity.swap(next_identity);
            owner->saved_digest.swap(next_digest);
            owner->disk_digest.swap(next_disk_digest);
            owner->observed_revision = owner->artwork->revision();
            apply_result(state, result, closed);
            return {std::move(result), {}, std::move(closed)};
            } catch (const std::exception& error) {
                return abandon(error.what());
            }
        }

        session_request.id = request.id;
        session_request.token = request.token;
        session_request.decision = request.decision;
        session_request.outcome = request.outcome;
        session_request.path = workspace_path_text(request.path);
        switch (request.operation) {
        case WorkspaceOperation::activate: session_request.operation = Operation::activate; break;
        case WorkspaceOperation::close: session_request.operation = Operation::close; break;
        case WorkspaceOperation::close_all: session_request.operation = Operation::close_all; break;
        case WorkspaceOperation::close_others: session_request.operation = Operation::close_others; break;
        case WorkspaceOperation::decide: session_request.operation = Operation::decide; break;
        case WorkspaceOperation::complete: session_request.operation = Operation::complete; break;
        case WorkspaceOperation::mark_saved: {
            const auto owner = std::ranges::find(state.documents, request.id, &WorkspaceDocument::id);
            if (owner == state.documents.end()) return fail(state, "The document is not open");
            const auto metadata = std::ranges::find(snapshot.documents, request.id, &Document::id);
            if (metadata == snapshot.documents.end()) return fail(state, "Document ownership and session are inconsistent");
            if (snapshot.effect.kind != EffectKind::none) {
                snapshot.status = Status::busy;
                return {std::move(snapshot), {}, std::move(closed)};
            }
            if (metadata->revision != request.expected_revision) {
                snapshot.status = Status::changed;
                return {std::move(snapshot), {}, std::move(closed)};
            }
            const auto identity = source_identity(request.path);
            if (identity.empty() || !same_file(identity, owner->artwork->source()))
                return fail(state, "The saved file does not match the document source");
            for (const auto& other : state.documents)
                if (other.id != owner->id && same_file(identity, other.identity))
                    return fail(state, "The saved file is already open in another document");
            const auto bytes = owner->artwork->snapshot();
            if (bytes.empty()) return fail(state, "Unable to inspect the saved document");
            const auto published = iiFileProvider::native::File::read(request.path);
            if (published != bytes) return fail(state, "The saved source does not match the current document");
            auto digest = iiFileProvider::native::sha256(bytes);
            auto disk_digest = iiFileProvider::native::sha256(published);
            session_request.operation = Operation::mark_saved;
            session_request.path = workspace_path_text(identity);
            session_request.document.revision = request.expected_revision;
            auto result = state.session.execute(session_request);
            if (result.status == Status::completed) {
                owner->identity = identity;
                owner->saved_digest = std::move(digest);
                owner->disk_digest = std::move(disk_digest);
                owner->observed_revision = owner->artwork->revision();
            }
            apply_result(state, result, closed);
            return {std::move(result), {}, std::move(closed)};
        }
        case WorkspaceOperation::snapshot:
        case WorkspaceOperation::synchronize:
        case WorkspaceOperation::open:
        case WorkspaceOperation::open_as:
        case WorkspaceOperation::create:
        case WorkspaceOperation::duplicate:
        case WorkspaceOperation::split_scanned_photos:
        case WorkspaceOperation::adopt:
        case WorkspaceOperation::restore_recent:
        case WorkspaceOperation::save:
            return fail(state, "Unsupported document workspace operation");
        }
        auto result = state.session.execute(session_request);
        apply_result(state, result, closed);
        return {std::move(result), {}, std::move(closed)};
    } catch (const std::exception& error) {
        return fail(state, error.what());
    }
}

Artwork* active_workspace_artwork(DocumentWorkspaceState& state) noexcept
{
    return state.active_index < state.documents.size() ? state.documents[state.active_index].artwork.get() : nullptr;
}
} // namespace congregation::native
