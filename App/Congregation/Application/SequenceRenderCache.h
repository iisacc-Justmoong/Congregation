#pragma once
#include "SequenceRenderJob.h"
#include "SequenceAudioRender.h"
#include "Timeline/SequenceCommands.h"
#include <iiTimelineRender>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace congregation::native {
// The window owns this registry and its private directory. Artifact names are
// opaque tokens, never document-provided paths. The owner serializes access.
struct SequenceRenderArtifact final {
    std::string token,digest;
    std::uint64_t bytes=0;
};
// One complete audio preview owns one registered file and its exact document,
// revision and half-open work area. A range invalidation removes any preview
// that intersects it, because a derived mix cannot be split without re-render.
struct SequenceAudioArtifact final {
    SequenceRenderArtifact file;
    std::string document,revision,sequence;
    iiSharedCanvas::TimelineTickRange ticks;
    iiTimelineRender::FrameRange frames;
};
struct SequenceRenderCache final {
    iiTimelineRender::Cache index;
    std::map<std::string,SequenceRenderArtifact> artifacts;
    std::vector<SequenceAudioArtifact> audio_artifacts;
    std::uint64_t stored_bytes=0;
};
struct SequenceAudioBatchRequest final {
    const iiSharedCanvas::Document& document;
    std::string document_id,revision,sequence_id,token;
    iiSharedCanvas::TimelineTickRange ticks;
    iiTimelineRender::FrameRange frames;
    SequenceRenderPolicy policy;
    std::filesystem::path private_directory;
    std::uint64_t maximum_new_bytes=0;
    std::function<bool()> cancelled;
};
// Create, verify and publish an audio preview using the same private ownership
// rules as visual frames. The successful detached file belongs to the caller
// until adoption; stale or failed publication must explicitly discard it.
[[nodiscard]] std::expected<SequenceAudioArtifact,std::string>
render_sequence_audio_batch(const SequenceAudioBatchRequest&);
[[nodiscard]] std::expected<void,std::string>
adopt_sequence_audio(SequenceRenderCache&,const SequenceAudioArtifact&,std::uint64_t maximum_cache_bytes);
[[nodiscard]] std::expected<SequenceAudio,std::string>
read_sequence_audio_artifact(const std::filesystem::path&,const SequenceAudioArtifact&,std::size_t maximum_frames);
void discard_sequence_audio(const std::filesystem::path&,const SequenceAudioArtifact&) noexcept;
struct SequenceRenderBatch final {
    iiTimelineRender::RenderPlan plan;
    std::vector<iiTimelineRender::FrameArtifact> frames;
    std::vector<SequenceRenderArtifact> artifacts;
};
struct SequenceRenderBatchRequest final {
    const iiSharedCanvas::Document& document;
    const iiTimelineRender::RenderPlan& plan;
    const std::map<std::string,SequenceRenderArtifact>& cached_artifacts;
    std::string sequence_id,token_prefix;
    SequenceRenderPolicy policy;
    std::filesystem::path private_directory;
    std::uint64_t maximum_new_bytes=0;
    std::size_t maximum_frames=0;
    std::function<bool()> cancelled;
    std::span<const SequenceCaptionBitmap> caption_bitmaps;
};

// Convert a nonempty tick interval to the first included and one-past-last
// display frames, using the same integer rounding rule as the editor. The
// returned half-open range cannot exceed the caller's explicit work budget.
[[nodiscard]] std::expected<iiTimelineRender::FrameRange,std::string>
sequence_render_frame_range(const SequenceProjection&,iiSharedCanvas::TimelineTickRange,std::size_t maximum_frames);

// Render a detached plan to exclusively created, checksummed artifacts in the
// explicitly supplied private directory. The caller keeps the directory alive
// and owns cleanup of a successful result. Failure removes every file created
// by this call and never changes cache metadata or document state.
[[nodiscard]] std::expected<SequenceRenderBatch,std::string>
render_sequence_batch(const SequenceRenderBatchRequest&);

// One action may cover separated, uncached effect intervals. Each part owns
// detached artifacts planned against the same immutable cache generation.
// The window or agent owns every file until the complete group is adopted.
struct SequenceRenderBatchGroup final {
    std::uint64_t cache_generation=0;
    iiTimelineRender::RenderRequest request;
    std::size_t maximum_frames=0;
    std::size_t maximum_work=0;
    std::vector<SequenceRenderBatch> batches;
};

// The caller chooses the preview capability policy explicitly. This software
// policy classifies effects, transitions, captions, interpolation, nested
// clips and composition as requiring a preview; it makes no real-time claim.
using SequencePreviewClassifier=std::function<bool(const SequenceFramePlan&)>;
[[nodiscard]] bool software_sequence_frame_requires_preview(const SequenceFramePlan&);

// Render either the complete requested interval or only frames selected by
// the injected capability classifier. Cached frames are reused rather than
// rendered. The caller owns the cache snapshot and keeps all borrowed inputs
// alive for this synchronous, cancellable worker call. A failure removes all
// files it created; it never changes the cache or document.
[[nodiscard]] std::expected<SequenceRenderBatchGroup,std::string>
render_sequence_batch_group(const SequenceRenderBatchRequest&,const iiTimelineRender::Cache&,bool effects_only,
                            const SequencePreviewClassifier&);

// Validate each detached plan against the original generation, then atomically
// adopt all disjoint intervals. Failure preserves the entire caller-owned cache.
[[nodiscard]] std::expected<void,std::string>
adopt_sequence_batch_group(SequenceRenderCache&,const SequenceRenderBatchGroup&,std::uint64_t maximum_cache_bytes);
void discard_sequence_batch_group(const std::filesystem::path&,const SequenceRenderBatchGroup&) noexcept;

// Verify and atomically adopt a completed batch into caller-owned metadata.
// On failure the caller still owns every batch artifact and must discard it.
[[nodiscard]] std::expected<void,std::string>
adopt_sequence_batch(SequenceRenderCache&,const SequenceRenderBatch&,std::uint64_t maximum_cache_bytes);

// Read only an artifact recorded by this cache; dimensions, size, checksum and
// caller-supplied pixel limit are verified before an image is returned.
[[nodiscard]] std::expected<RasterLayer,std::string>
read_sequence_artifact(const std::filesystem::path&,const SequenceRenderArtifact&,std::size_t maximum_pixels);

// Invalidate explicitly selected document/range entries and delete only their
// now-unreferenced registered files. Failed deletions remain registered for a
// later retry; files outside the private directory are never named.
[[nodiscard]] std::expected<std::size_t,std::string>
invalidate_sequence_cache(SequenceRenderCache&,const std::filesystem::path&,
                          const iiTimelineRender::InvalidationRequest&);

// Best-effort cleanup of detached output produced by a cancelled or stale job.
// Every name is validated and remains relative to the caller's private root.
void discard_sequence_batch(const std::filesystem::path&,const SequenceRenderBatch&) noexcept;
} // namespace congregation::native
