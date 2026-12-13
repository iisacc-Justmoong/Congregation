#include "MaskAgent.h"
#if CONGREGATION_SCRIPT_ENGINE
#include "ScriptRunner.h"
#include <chrono>
#endif
#include "LayerAlignmentAgent.h"
#include "Canvas/Artwork.h"
#include "Application/EditCommand.h"
#include "Application/EditFeatures.h"
#include "Canvas/PhysicalZoom.h"
#include "Canvas/PeriodicCanvas.h"
#include "Canvas/SnapLayerTargets.h"
#include "Canvas/LayerContentBounds.h"
#include "Canvas/SnapSolver.h"
#include "Canvas/SnapSettings.h"
#if CONGREGATION_LAYER_SLICE_API
#include "Canvas/LayerSlicePlan.h"
#include "Canvas/LayerSliceBudget.h"
#include "Canvas/SnapSliceTargets.h"
#include "Canvas/GuidePlan.h"
#include "Canvas/EmptyLayerCleanupPolicy.h"
#include "Canvas/AppearanceBakePolicy.h"
#include "Canvas/Scene3DStroke.h"
#endif
#include "Tools/BrushLimits.h"
#include "Canvas/LayerCssExport.h"
#include "Canvas/LayerSvgExport.h"
#include "Canvas/LayerQuickExport.h"
#include "Canvas/LayerQuickExportFiles.h"
#if CONGREGATION_DESKTOP_SEMANTIC
#include "Application/ObjectMaskJob.h"
#include "Application/SemanticSelectionJob.h"
#include "Canvas/SelectionStoragePolicy.h"
#endif
#if CONGREGATION_GENERATION_AGENT
#include "Generation/GenerationApply.h"
#include "Generation/GenerationJob.h"
#include "Generation/GenerationSelection.h"
#include "Generation/LocalDiffusionJob.h"
#include "Generation/LocalDiffusionModelInspection.h"
#include "Generation/SocietyModelCatalog.h"
#include "Storage/SocietyFiles.h"
#include <atomic>
#endif
#include "Canvas/SelectionColorExpansion.h"
#include "Canvas/SelectionEdgesPolicy.h"
#include "Canvas/SelectionCropBounds.h"
#if CONGREGATION_DESKTOP_PRINT
#include "Print/PrintInvocation.h"
#include "Print/PrintResources.h"
#include "Print/PrintSnapshot.h"
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
#include "Application/DocumentWorkspace.h"
#include "Canvas/NoteImport.h"
#include "Application/ProofPreviewResources.h"
#include "Application/ColorModeResources.h"
#include "Application/SequenceRenderCache.h"
#include "Scene/Scene3DJob.h"
#include "Scene/Scene3DMergePlan.h"
#include "Scene/Scene3DWorkPath.h"
#include "Scene/Scene3DPaintable.h"
#include "Scene/Scene3DExtrusionInput.h"
#include "Scene/Scene3DLayerCapture.h"
#include <Document/AlphaPathTrace.h>
#include "Timeline/SequenceCommands.h"
#include "Timeline/SequenceMove.h"
#include "Timeline/TimelineModel.h"
#include "Timeline/SequenceFramePlan.h"
#include "Timeline/SequenceFrameComposite.h"
#include "Application/PixelRatioSession.h"
#include "Application/MeasurementScaleCatalog.h"
#include "Application/MeasurementDataPoints.h"
#include "Application/BrushPresetSession.h"
#include "Application/BrushPresetRuntime.h"
#include "Application/PatternPresetSession.h"
#include "Application/CustomShapePresetSession.h"
#include "Application/PresetMigration.h"
#include "Canvas/SampledBrush.h"
#include "Canvas/VideoReplacement.h"
#include "Canvas/PatternCapture.h"
#include "Application/WorkspaceHistoryPurge.h"
#endif
#include "Timeline/LayerIsolationFilter.h"
#if CONGREGATION_DESKTOP_DOCUMENTS
#include "Timeline/TimelineGap.h"
#endif
#include "Timeline/TimelineSnap.h"
#if CONGREGATION_LAYER_NAME_FILTER
#include "Timeline/LayerNameFilter.h"
#endif
#include <Document/LayerLayout.h>
#include <Stroke/StrokePoint.h>
#include <Shared/Data.h>
#include <iiFileProvider>
#include <algorithm>
#include <unordered_set>
#include <array>
#include <cctype>
#include <cmath>
#include <istream>
#include <limits>
#include <map>
#include <tuple>
#include <ostream>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace congregation::native {
namespace {
using Value = ii::json::Value;
using Object = Value::Object;

// Read an optional JSON member without coercing the containing value.
const Value* member(const Value& value, std::string_view key) {
    auto found = value.find(key);
    return found ? &found->get() : nullptr;
}

// Require nonempty UTF-8 text for identities and filesystem paths.
std::string text(const Value& value, std::string_view key) {
    const auto* entry = member(value, key);
    const auto result = entry ? entry->get<std::string>() : std::unexpected(ii::json::ValueError{});
    if (!result || result->get().empty()) throw std::invalid_argument("Missing or invalid " + std::string(key));
    return result->get();
}

// Accept JSON integer or real numbers, but reject booleans and non-finite values.
double number(const Value& value, std::string_view key) {
    const auto* entry = member(value, key);
    if (!entry) throw std::invalid_argument("Missing " + std::string(key));
    const auto result = std::visit([](const auto& item) -> double {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_arithmetic_v<T> && !std::is_same_v<T, bool>) return static_cast<double>(item);
        else return std::numeric_limits<double>::quiet_NaN();
    }, entry->storage());
    if (!std::isfinite(result)) throw std::invalid_argument("Invalid " + std::string(key));
    return result;
}

// Require an actual JSON boolean for state-changing options.
bool boolean(const Value& value, std::string_view key) {
    const auto* entry = member(value, key);
    const auto result = entry ? entry->get<bool>() : std::unexpected(ii::json::ValueError{});
    if (!result) throw std::invalid_argument("Missing or invalid " + std::string(key));
    return result->get();
}

// Decode explicit visual identities without coercion. The bounded array is
// caller-owned; Artwork validates uniqueness and document membership.
std::vector<std::string> layer_ids(const Value& value, std::string_view key) {
    const auto* entry = member(value, key);
    const auto items = entry ? entry->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
    if (!items || items->get().empty() || items->get().size() > 10000)
        throw std::invalid_argument("Missing or invalid " + std::string(key));
    std::vector<std::string> result; result.reserve(items->get().size());
    for (const auto& item : items->get()) {
        const auto id = item.get<std::string>();
        if (!id || id->get().empty()) throw std::invalid_argument("Invalid layer identity");
        result.push_back(id->get());
    }
    return result;
}

// Decode an optional empty identity set for detached sequence selections.
// The selection planner checks membership and uniqueness against its project.
std::vector<std::string> sequence_ids(const Value& value,std::string_view key) {
    const auto* entry=member(value,key);
    const auto items=entry ? entry->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
    if (!items || items->get().size()>10000) throw std::invalid_argument("Invalid "+std::string(key));
    std::vector<std::string> result;result.reserve(items->get().size());
    for (const auto& item:items->get()) {
        const auto id=item.get<std::string>();
        if (!id || id->get().empty()) throw std::invalid_argument("Invalid sequence identity");
        result.push_back(id->get());
    }
    return result;
}

// Copy explicit bounded PNG input from the caller. Validate the header and
// decoded extent before invoking a codec; no ambient clipboard is consulted.
std::vector<std::uint8_t> paste_png_bytes(const Value& value) {
    const auto* entry = member(value, "png");
    const auto items = entry ? entry->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
    if (!items || items->get().size() < 24 || items->get().size() > 131072)
        throw std::invalid_argument("Invalid PNG byte count");
    std::vector<std::uint8_t> bytes; bytes.reserve(items->get().size());
    for (const auto& item : items->get()) {
        const auto byte = std::visit([](const auto& raw) -> std::int64_t {
            using T = std::decay_t<decltype(raw)>;
            if constexpr (std::is_same_v<T, std::int64_t>) return raw;
            else if constexpr (std::is_same_v<T, std::uint64_t>) return raw <= 255 ? std::int64_t(raw) : -1;
            else return -1;
        }, item.storage());
        if (byte < 0 || byte > 255) throw std::invalid_argument("Invalid PNG byte");
        bytes.push_back(static_cast<std::uint8_t>(byte));
    }
    constexpr std::array<std::uint8_t, 16> header{137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82};
    if (!std::equal(header.begin(), header.end(), bytes.begin())) throw std::invalid_argument("Expected a PNG image");
    const auto word = [&](std::size_t offset) {
        return (std::uint32_t(bytes[offset]) << 24) | (std::uint32_t(bytes[offset + 1]) << 16) |
               (std::uint32_t(bytes[offset + 2]) << 8) | std::uint32_t(bytes[offset + 3]);
    };
    const auto width = word(16), height = word(20);
    if (!width || !height || std::uint64_t(width) * height > 4ULL * 1024 * 1024)
        throw std::invalid_argument("PNG dimensions exceed the agent image budget");
    return bytes;
}

// Preserve exact on-disk rational components; JSON booleans, reals, zero and
// out-of-range integers are rejected rather than rounded or coerced.
std::uint32_t positive_component(const Value& value, std::string_view key) {
    const auto* entry = member(value, key);
    if (!entry) throw std::invalid_argument("Missing " + std::string(key));
    const auto component = std::visit([](const auto& item) -> std::uint64_t {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, std::int64_t>) return item > 0 ? std::uint64_t(item) : 0;
        else if constexpr (std::is_same_v<T, std::uint64_t>) return item;
        else return 0;
    }, entry->storage());
    if (!component || component > std::numeric_limits<std::uint32_t>::max())
        throw std::invalid_argument("Invalid " + std::string(key));
    return static_cast<std::uint32_t>(component);
}

// A failed operation is an ordinary protocol result, not a process crash.
Value failure(std::string error) {
    return Value(Object{{"ok", Value(false)}, {"error", Value(std::move(error))}});
}

// Remember the source's bytes so an explicit save cannot overwrite a later edit.
std::string digest(const std::filesystem::path& path) {
    return iiFileProvider::native::sha256(iiFileProvider::native::File::read(path));
}
// Preserve integer tokens without floating-point conversion or bool coercion.
std::uint64_t unsigned_integer(const Value& value, std::string_view key) {
    const auto* entry = member(value, key);
    if (!entry) throw std::invalid_argument("Missing " + std::string(key));
    if (auto number = entry->get<std::uint64_t>()) return number->get();
    if (auto number = entry->get<std::int64_t>(); number && number->get() >= 0)
        return static_cast<std::uint64_t>(number->get());
    throw std::invalid_argument("Invalid " + std::string(key));
}

// Sequence tick origins may be negative. Preserve the exact signed integer
// supplied by the caller and reject JSON reals or overflowing unsigned input.
std::int64_t signed_integer(const Value& value,std::string_view key) {
    const auto* entry=member(value,key);
    if (!entry) throw std::invalid_argument("Missing "+std::string(key));
    if (auto number=entry->get<std::int64_t>()) return number->get();
    if (auto number=entry->get<std::uint64_t>();number && number->get()<=std::uint64_t(std::numeric_limits<std::int64_t>::max()))
        return std::int64_t(number->get());
    throw std::invalid_argument("Invalid "+std::string(key));
}

#if CONGREGATION_DESKTOP_DOCUMENTS
// Optical-flow matching is opt-in for independent frame requests. The caller
// supplies all search and work limits; the returned policy owns no authority.
std::optional<SequenceOpticalFlowPolicy> optical_flow_from_request(const Value& params) {
    const auto* value=member(params,"optical_flow");
    if (!value) return std::nullopt;
    const auto object=value->get<Value::Object>();
    if (!object || object->get().size()!=4) throw std::invalid_argument("Invalid optical-flow policy");
    const auto search=unsigned_integer(*value,"search_radius"),patch=unsigned_integer(*value,"patch_radius"),
        rows=unsigned_integer(*value,"strip_rows"),work=unsigned_integer(*value,"maximum_comparisons");
    if (search>64 || patch>16 || !rows || rows>std::numeric_limits<std::uint32_t>::max() || !work)
        throw std::invalid_argument("Invalid optical-flow policy");
    return SequenceOpticalFlowPolicy{std::uint32_t(search),std::uint32_t(patch),std::uint32_t(rows),work};
}

// Parse caller-owned caption rasters without consulting a GUI font environment.
// The JSON request owns its bytes only until this synchronous conversion ends;
// each result owns a detached immutable image. Bounds and aggregate pixels are
// checked before allocation, and duplicate identities never alias a cue.
std::vector<SequenceCaptionBitmap> caption_bitmaps_from_request(const Value& params,
    std::size_t maximum_items,std::size_t maximum_pixels,bool allow_legacy) {
    constexpr std::array legacy_fields{"caption_track_id","caption_clip_id","caption_x","caption_y",
        "caption_width","caption_height","caption_pixels_argb"};
    const auto legacy=std::ranges::count_if(legacy_fields,[&](const auto* key){return member(params,key)!=nullptr;});
    const auto* list=member(params,"caption_bitmaps");
    if ((legacy && (!allow_legacy || std::size_t(legacy)!=legacy_fields.size())) || (legacy && list))
        throw std::invalid_argument("Supply one complete caption bitmap format");
    const auto array=list ? list->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
    if (list && (!array || array->get().size()>maximum_items))
        throw std::invalid_argument("Invalid caption bitmap list or item budget");
    std::vector<SequenceCaptionBitmap> result;
    std::set<std::tuple<std::string,std::string,std::string>> identities;
    auto append=[&](const Value& value,bool old_format) {
        const auto key=[&](std::string_view suffix) {return old_format ? "caption_"+std::string(suffix) : std::string(suffix);};
        if (!old_format) {
            const auto object=value.get<Value::Object>();
            if (!object || (object->get().size()!=7 &&
                !(object->get().size()==8 && member(value,"sequence_id"))))
                throw std::invalid_argument("Invalid caption bitmap object");
        }
        const auto x=unsigned_integer(value,key("x")),y=unsigned_integer(value,key("y")),
            width=unsigned_integer(value,key("width")),height=unsigned_integer(value,key("height"));
        const auto* entry=member(value,key("pixels_argb"));
        const auto values=entry ? entry->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
        if (!width || !height || width>8192 || height>8192 || x>std::uint64_t(std::numeric_limits<std::int32_t>::max()) ||
            y>std::uint64_t(std::numeric_limits<std::int32_t>::max()) || width*height>maximum_pixels ||
            !values || values->get().size()!=width*height)
            throw std::invalid_argument("Invalid caption bitmap dimensions or pixel budget");
        auto track=text(value,key("track_id")),clip=text(value,key("clip_id"));
        auto sequence=!old_format && member(value,"sequence_id") ? text(value,"sequence_id") : std::string{};
        if (track.find('\0')!=std::string::npos || clip.find('\0')!=std::string::npos ||
            sequence.find('\0')!=std::string::npos || !identities.emplace(sequence,track,clip).second)
            throw std::invalid_argument("Invalid or duplicate caption bitmap identity");
        RasterLayer image{std::int32_t(width),std::int32_t(height),{}};
        image.pixels.reserve(std::size_t(width*height));
        for (const auto& item:values->get()) {
            std::uint64_t pixel=0;
            if (auto n=item.get<std::uint64_t>()) pixel=n->get();
            else if (auto signed_value=item.get<std::int64_t>();signed_value && signed_value->get()>=0)
                pixel=std::uint64_t(signed_value->get());
            else throw std::invalid_argument("Caption pixels must be unsigned ARGB integers");
            if (pixel>std::numeric_limits<std::uint32_t>::max()) throw std::invalid_argument("Caption ARGB pixel is out of range");
            image.pixels.push_back(std::uint32_t(pixel));
        }
        maximum_pixels-=std::size_t(width*height);
        result.push_back({std::move(track),std::move(clip),std::int32_t(x),std::int32_t(y),
                          std::make_shared<const RasterLayer>(std::move(image)),std::move(sequence)});
    };
    if (legacy) append(params,true);
    else if (list) for (const auto& value:array->get()) append(value,false);
    return result;
}

// Include the complete caller-supplied image contents and placement in a
// deterministic digest. It prevents cache reuse when text raster input has
// changed without a document revision. Identical sets have identical digests
// regardless of the JSON list order. Only detached values are read.
std::string caption_bitmap_digest(std::span<const SequenceCaptionBitmap> values) {
    std::vector<const SequenceCaptionBitmap*> ordered;ordered.reserve(values.size());
    for (const auto& value:values) ordered.push_back(&value);
    std::ranges::sort(ordered,[](const auto* a,const auto* b) {
        return std::tie(a->sequence_id,a->track_id,a->clip_id)<std::tie(b->sequence_id,b->track_id,b->clip_id);
    });
    std::string bytes;
    const auto integer=[&](std::uint64_t value) {for (unsigned n=0;n<8;++n) bytes.push_back(char((value>>(n*8))&255));};
    const auto field=[&](std::string_view value) {integer(value.size());bytes.append(value);};
    integer(ordered.size());
    for (const auto* value:ordered) {
        field(value->sequence_id);field(value->track_id);field(value->clip_id);
        integer(std::uint64_t(value->x));integer(std::uint64_t(value->y));
        integer(std::uint64_t(value->pixels->width));integer(std::uint64_t(value->pixels->height));
        for (auto pixel:value->pixels->pixels) integer(pixel);
    }
    return iiFileProvider::native::sha256(bytes);
}
#endif

#if CONGREGATION_LAYER_SLICE_API
// Decode caller-granted work limits without narrowing or coercion. The
// detached plan borrows neither this JSON request nor the session afterward.
LayerSliceBudgets slice_budgets(const Value& value) {
    const auto frames=unsigned_integer(value,"maximum_frames"), pixels=unsigned_integer(value,"maximum_pixels");
    const auto slices=unsigned_integer(value,"maximum_slices"), work=unsigned_integer(value,"maximum_layout_work");
    if (slices>std::numeric_limits<std::size_t>::max() || work>std::numeric_limits<std::size_t>::max())
        throw std::invalid_argument("Slice work allowance exceeds the platform range");
    return {frames,pixels,static_cast<std::size_t>(slices),static_cast<std::size_t>(work)};
}

// JSON owns each returned integer and retains no canvas or geometry storage.
Value slice_region(const iiSharedCanvas::CanvasRegion& region) {
    return Value(Object{{"x",Value(std::int64_t(region.origin.x))},{"y",Value(std::int64_t(region.origin.y))},
                        {"width",Value(std::int64_t(region.extent.width))},
                        {"height",Value(std::int64_t(region.extent.height))}});
}
#endif

#if CONGREGATION_DESKTOP_DOCUMENTS
std::string_view document_status(ii::document::Status status) {
    using S=ii::document::Status;
    switch(status) {
    case S::ok:return "ok"; case S::pending:return "pending"; case S::completed:return "completed";
    case S::cancelled:return "cancelled"; case S::failed:return "failed"; case S::invalid:return "invalid";
    case S::not_found:return "not_found"; case S::duplicate:return "duplicate"; case S::busy:return "busy";
    case S::stale:return "stale"; case S::changed:return "changed";
    }
    return "invalid";
}
std::string_view document_effect(ii::document::EffectKind effect) {
    using E=ii::document::EffectKind;
    switch(effect) {
    case E::none:return "none"; case E::decide_close:return "decide_close"; case E::decide_revert:return "decide_revert";
    case E::save:return "save"; case E::save_copy:return "save_copy"; case E::revert:return "revert";
    }
    return "none";
}
// Return owned metadata and opaque effect tokens; the agent retains no GUI
// window, file handle or pointer through the serialized response.
Value document_value(const ii::document::Result& state,const DocumentWorkspaceState& workspace) {
    Value::Array documents,recent,closed;
    for(const auto& document:state.documents) {
        const auto owner=std::ranges::find(workspace.documents,document.id,&WorkspaceDocument::id);
        auto name=owner==workspace.documents.end() ? std::string{} : owner->display_name;
        if(!document.path.empty()) name=path_text(native_path(document.path).filename());
        if(name.empty()) name="Untitled";
        documents.emplace_back(Object{{"id",Value(document.id)},{"path",Value(document.path)},
            {"name",Value(name)},{"dirty",Value(document.dirty)},{"revision",Value(document.revision)}});
    }
    for(const auto& path:state.recent) recent.emplace_back(path);
    for(const auto& id:state.closed) closed.emplace_back(id);
    return Value(Object{{"status",Value(document_status(state.status))},{"active",Value(state.active)},
        {"documents",Value(std::move(documents))},{"recent",Value(std::move(recent))},
        {"closed",Value(std::move(closed))},
        {"effect",Value(Object{{"kind",Value(document_effect(state.effect.kind))},
            {"token",Value(state.effect.token)},{"document_id",Value(state.effect.document_id)},
            {"path",Value(state.effect.path)},{"revision",Value(state.effect.revision)}})}});
}
bool successful_document_status(ii::document::Status status) {
    using S=ii::document::Status;
    return status==S::ok || status==S::pending || status==S::completed || status==S::cancelled;
}

// Return detached metadata only; image pixels and storage handles stay in
// this independent agent's explicitly created private workspace.
Value brush_preset_value(const BrushPresetSessionState& state, const std::string& selected) {
    Value::Array entries;
    entries.reserve(state.entries.size());
    for (const auto& entry : state.entries)
        entries.emplace_back(Object{{"id", Value(entry.id)}, {"name", Value(entry.preset.name)},
            {"width", Value(std::uint64_t(entry.preset.tip.width))},
            {"height", Value(std::uint64_t(entry.preset.tip.height))}});
    return Value(Object{{"entries", Value(std::move(entries))}, {"generation", Value(state.generation)},
                        {"selected_id", Value(selected)}});
}

// Publish only detached catalog metadata; pixel storage remains owned by this
// explicitly constructed agent workspace and is never borrowed from a GUI.
Value pattern_preset_value(const PatternPresetSessionState& state) {
    Value::Array entries;
    entries.reserve(state.entries.size());
    for (const auto& entry : state.entries)
        entries.emplace_back(Object{{"id", Value(entry.id)}, {"name", Value(entry.name)},
            {"width", Value(std::uint64_t(entry.tile.width))}, {"height", Value(std::uint64_t(entry.tile.height))}});
    return Value(Object{{"entries", Value(std::move(entries))}, {"generation", Value(state.generation)}});
}

// Expose detached names and dimensions only; geometry stays in this session's
// explicitly owned catalog and is never borrowed from another window.
Value shape_preset_value(const CustomShapePresetSessionState& state) {
    Value::Array entries;
    entries.reserve(state.entries.size());
    for (const auto& entry : state.entries)
        entries.emplace_back(Object{{"id", Value(entry.id)}, {"name", Value(entry.name)},
            {"width", Value(std::uint64_t(entry.shape.asset.viewport.width))},
            {"height", Value(std::uint64_t(entry.shape.asset.viewport.height))}});
    return Value(Object{{"entries", Value(std::move(entries))}, {"generation", Value(state.generation)}});
}

// Serialize only detached preset values and the generation needed to reject
// a stale later request. The session never exposes the GUI's settings owner.
Value pixel_ratio_value(const PixelRatioSessionState& state) {
    Value::Array entries;
    entries.reserve(state.entries.size());
    for (const auto& entry : state.entries)
        entries.emplace_back(Object{{"id",Value(entry.id)},{"name",Value(entry.name)},
            {"numerator",Value(std::uint64_t(entry.numerator))},
            {"denominator",Value(std::uint64_t(entry.denominator))},{"builtin",Value(entry.builtin)}});
    return Value(Object{{"entries",Value(std::move(entries))},{"generation",Value(state.generation)}});
}
Value measurement_scale_catalog_value(const MeasurementScaleSession& state) {
    Value::Array entries;entries.reserve(state.entries.size());
    for (const auto& entry:state.entries)
        entries.emplace_back(Object{{"id",Value(entry.id)},{"name",Value(entry.name)},
            {"pixel_length",Value(entry.scale.pixelLength)},{"logical_length",Value(entry.scale.logicalLength)},
            {"logical_unit",Value(entry.scale.logicalUnit)}});
    return Value(Object{{"entries",Value(std::move(entries))},{"generation",Value(state.generation)}});
}
// Return detached preferences; null selected_points means the default of all
// points, while an empty array is an explicitly empty selection.
Value measurement_data_point_catalog_value(const MeasurementDataPointSession& state) {
    const auto point_values=[](const std::vector<std::string>& points) {
        Value::Array result; result.reserve(points.size());
        for (const auto& point:points) result.emplace_back(point);
        return Value(std::move(result));
    };
    Value::Array entries; entries.reserve(state.entries.size());
    for (const auto& entry:state.entries)
        entries.emplace_back(Object{{"id",Value(entry.id)},{"name",Value(entry.name)},
                                    {"points",point_values(entry.points)}});
    return Value(Object{{"entries",Value(std::move(entries))},{"generation",Value(state.generation)},
        {"selected_points",state.selected_points ? point_values(*state.selected_points) : Value(nullptr)},
        {"selected_preset",state.selected_preset ? Value(*state.selected_preset) : Value(nullptr)}});
}
#endif
#if CONGREGATION_LAYER_SLICE_API
Value measurement_scale_value(const std::optional<iiSharedCanvas::DocumentMeasurementScale>& authored) {
    const auto scale=authored.value_or(iiSharedCanvas::DocumentMeasurementScale{});
    return Value(Object{{"custom",Value(authored.has_value())},{"pixel_length",Value(scale.pixelLength)},
        {"logical_length",Value(scale.logicalLength)},{"logical_unit",Value(scale.logicalUnit)}});
}
Value color_mode_value(const iiSharedCanvas::Document& document) {
    using namespace iiSharedCanvas;
    const auto* encoding=document.colorEncoding ? &*document.colorEncoding : nullptr;
    const auto model=encoding ? encoding->model : DocumentColorModel::Rgb;
    const char* label=model==DocumentColorModel::Gray ? "grayscale" : model==DocumentColorModel::Cmyk ? "cmyk" :
        model==DocumentColorModel::Lab ? "lab" : model==DocumentColorModel::Multichannel ? "multichannel" : "rgb";
    Value::Array channels;
    if (encoding) for (const auto& channel:encoding->channels) {
        Value::Array curve;
        for (const auto& point:channel.curve)
            curve.emplace_back(Value::Array{Value(point.input),Value(point.output)});
        channels.emplace_back(Object{{"kind",Value(channel.kind==DocumentChannelKind::Spot ? "spot" : "alpha")},
            {"name",Value(channel.name)},
            {"lab",Value(Value::Array{Value(channel.lab[0]),Value(channel.lab[1]),Value(channel.lab[2])})},
            {"curve",Value(std::move(curve))}});
    }
    return Value(Object{{"mode",Value(label)},
        {"depth",Value(std::uint64_t(encoding ? static_cast<unsigned>(encoding->depth) : 8U))},
        {"working_profile",Value(encoding ? encoding->working.id : "sRGB")},
        {"channels",Value(std::move(channels))}});
}
#endif
} // namespace

// Keep mutable session state and file conflict tracking behind the public API.
struct MaskAgentSession::Impl final {
    // Give the document owner an isolated working directory for its lifetime.
    explicit Impl(const std::filesystem::path& root) : temporary(root)
#if CONGREGATION_DESKTOP_DOCUMENTS
        , workspace(temporary.path()), fallback(std::make_unique<Artwork>(temporary.path())), artwork(fallback.get()),
          pixel_ratios{temporary.path() / "pixel-ratios.json", default_pixel_ratio_catalog()},
          measurement_scales{temporary.path() / "measurement-scales.json"},
          measurement_data_points{temporary.path() / "measurement-data-points.json"},
          brush_presets{temporary.path() / "brush-presets.json"},
          pattern_presets{temporary.path() / "pattern-presets.json"},
          shape_presets{temporary.path() / "shape-presets.json"}
#endif
    {
        if (!temporary.isValid()) throw std::runtime_error("Cannot create an isolated agent workspace");
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (auto loaded = execute_pixel_ratio_session(pixel_ratios, {}); !loaded)
            throw std::runtime_error(loaded.error());
        if (auto loaded = execute_measurement_scale(measurement_scales, {}); !loaded)
            throw std::runtime_error(loaded.error());
        if (auto loaded = execute_measurement_data_points(measurement_data_points, {}); !loaded)
            throw std::runtime_error(loaded.error());
        if (auto loaded = execute_brush_preset_session(brush_presets, {}); !loaded)
            throw std::runtime_error(loaded.error());
        if (auto loaded = execute_pattern_preset_session(pattern_presets, {}); !loaded)
            throw std::runtime_error(loaded.error());
        if (auto loaded = execute_custom_shape_preset_session(shape_presets, {}); !loaded)
            throw std::runtime_error(loaded.error());
#endif
#if !CONGREGATION_DESKTOP_DOCUMENTS
        artwork = std::make_unique<Artwork>(temporary.path());
#endif
        artwork->pixel_selection_applied = [this] { selection_edges_visible = true; };
    }

#if CONGREGATION_DESKTOP_DOCUMENTS
    // The workspace owns every opened Artwork. A close result keeps former
    // owners alive until this pointer has been rebound by the caller.
    void bind_active() {
        auto* selected=active_workspace_artwork(workspace);
        auto* next=selected ? selected : fallback.get();
        if(artwork==next) return;
        artwork=next;
        pattern_preview=false;
        auto* current=artwork;
        artwork->pixel_selection_applied=[this,current] { if(artwork==current) selection_edges_visible=true; };
        layer_isolation=false;
#if CONGREGATION_LAYER_NAME_FILTER
        layer_name_query.reset();
#endif
    }
#endif

    // Report durable document state and this independent session's view and selection state.
    Value state() const {
        const auto* layer = iiSharedCanvas::findLayer(artwork->document(), artwork->selected());
        const auto* appearance = layer ? &iiSharedCanvas::layerProperties(*layer).appearance : nullptr;
        Value::Array layers;
        std::vector<LayerFilterRow> ordered_rows;
        const auto& document_layers = artwork->document().layers;
        ordered_rows.reserve(document_layers.size());
        for (auto item = document_layers.rbegin(); item != document_layers.rend(); ++item)
            ordered_rows.push_back({iiSharedCanvas::layerProperties(*item).id, false});
        Value::Array visible_layers, selected_layer_ids, selected_layer_node_ids;
        const auto selected = artwork->selected_layers();
        for (const auto& id : selected) selected_layer_ids.emplace_back(id);
        for (const auto& id : artwork->selected_layer_nodes()) selected_layer_node_ids.emplace_back(id);
        auto indexes = visible_layer_rows(ordered_rows, layer_isolation, std::span<const std::string>(selected));
#if CONGREGATION_LAYER_NAME_FILTER
        if (layer_name_query) {
            std::vector<LayerNameRow> names;
            names.reserve(document_layers.size());
            for (auto item = document_layers.rbegin(); item != document_layers.rend(); ++item) {
                const auto& properties = iiSharedCanvas::layerProperties(*item);
                names.push_back({properties.id, properties.name, false});
            }
            auto matches = matching_layer_rows(names, *layer_name_query);
            if (!matches) throw std::runtime_error(matches.error());
            indexes = std::move(*matches);
        }
#endif
        for (const auto index : indexes)
            visible_layers.emplace_back(std::string(ordered_rows[index].id));
        Value::Array groups;
        for (const auto& group : artwork->document().relations.groups.groups()) {
            groups.emplace_back(Object{{"id", Value(group.id)}, {"name", Value(group.name)},
                {"parent_id", Value(group.parentId)}, {"visible", Value(group.visible)},
                {"has_mask", Value(group.mask.has_value())},
                {"mask_enabled", Value(group.mask && group.mask->enabled)},
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
                {"has_vector_mask", Value(group.vectorMask.has_value())},
                {"vector_mask_enabled", Value(group.vectorMask && group.vectorMask->enabled)},
#endif
                {"empty_above_layer", Value(group.emptyAboveLayerId)},
                {"empty_above_node", Value(group.emptyAboveLayerId)},
                {"mode", Value(group.mode == iiSharedCanvas::LayerGroupMode::PassThrough ? "pass_through" : "isolated")}});
        }
#if CONGREGATION_LAYER_SLICE_API
        Value::Array slices;
        for (const auto& slice:artwork->document().relations.slices)
            slices.emplace_back(Object{{"id",Value(slice.id)},{"layer_id",Value(slice.layerId)}});
#endif
        layers.reserve(artwork->document().layers.size());
        for (const auto& item : artwork->document().layers) {
            const auto& properties = iiSharedCanvas::layerProperties(item);
            layers.emplace_back(Object{{"id", Value(properties.id)}, {"name", Value(properties.name)},
                {"group_id", Value(std::string(artwork->document().relations.groups.groupOf(properties.id)))},
                {"artwork", Value(iiSharedCanvas::layerRole(item) == iiSharedCanvas::LayerRole::Artwork)},
                {"has_mask", Value(properties.appearance.rasterMask.has_value())},
                {"has_vector_mask", Value(properties.appearance.vectorMask.has_value())},
                {"vector_mask_enabled", Value(properties.appearance.vectorMask && properties.appearance.vectorMask->enabled)},
                {"clipped", Value(properties.appearance.clippedToBelow)}});
        }
        return Value(Object{{"document_open", Value(!artwork->recovery().empty())},
                            {"layer_id", Value(artwork->selected())},
                            {"selected_layer_ids", Value(std::move(selected_layer_ids))},
                            {"selected_layer_node_ids", Value(std::move(selected_layer_node_ids))},
                            {"active_layer_node", Value(artwork->active_layer_node())},
                            {"layers", Value(std::move(layers))},
                            {"groups", Value(std::move(groups))},
#if CONGREGATION_LAYER_SLICE_API
                            {"slices", Value(std::move(slices))},
#endif
                            {"layer_isolation", Value(layer_isolation)},
                            {"has_copied_layer_style", Value(copied_layer_style.has_value())},
                            {"selection_edges_visible", Value(selection_edges_visible)},
                            {"target_path_visible", Value(target_path_visible)},
                            {"document_notes_visible", Value(document_notes_visible)},
                            {"artboard_names_visible", Value(artboard_names_visible)},
                            {"smart_guides_visible", Value(smart_guides_visible)},
                            {"count_visible", Value(count_visible)},
                            {"extras_visible", Value(extras_visible)},
                            {"layer_edges_visible", Value(layer_edges_visible)},
                            {"grid_visible", Value(grid_visible)},
                            {"pixel_grid_visible", Value(pixel_grid_visible)},
                            {"guides_visible", Value(guides_visible)},
                            {"canvas_guides_visible", Value(canvas_guides_visible)},
                            {"artboard_guides_visible", Value(artboard_guides_visible)},
                            {"slices_visible", Value(slices_visible)},
                            {"view_flipped", Value(view_flipped)},
                            {"pattern_preview", Value(pattern_preview)},
                            {"pixel_aspect_correction", Value(pixel_aspect_correction)},
                            {"snap_enabled", Value(snap_settings.enabled)},
                            {"snap_grid", Value(snap_settings.grid)},
                            {"snap_document_bounds", Value(snap_settings.document_bounds)},
                            {"snap_layers", Value(snap_settings.layers)},
                            {"snap_slices", Value(snap_settings.slices)},
                            {"snap_guides", Value(snap_settings.guides)},
                            {"slices_locked", Value(slices_locked)},
                            {"timeline_snap_enabled", Value(timeline_snap_enabled)},
                            {"pixel_aspect_numerator", Value(std::uint64_t(artwork->document().pixelAspectRatio.numerator))},
                            {"pixel_aspect_denominator", Value(std::uint64_t(artwork->document().pixelAspectRatio.denominator))},
#if CONGREGATION_LAYER_SLICE_API
                            {"measurement_scale",measurement_scale_value(artwork->document().measurementScale)},
                            {"color_mode",color_mode_value(artwork->document())},
                            {"work_path_asset_id",artwork->document().workPathAssetId ?
                                Value(*artwork->document().workPathAssetId) : Value(nullptr)},
                            {"work_path_origin",Value(Value::Array{Value(std::int64_t(artwork->document().workPathOrigin.x)),
                                Value(std::int64_t(artwork->document().workPathOrigin.y))})},
                            {"work_path_transform",Value(Value::Array{Value(artwork->document().workPathTransform.m11),
                                Value(artwork->document().workPathTransform.m12),Value(artwork->document().workPathTransform.m21),
                                Value(artwork->document().workPathTransform.m22),Value(artwork->document().workPathTransform.translationX),
                                Value(artwork->document().workPathTransform.translationY)})},
#endif
#if CONGREGATION_LAYER_NAME_FILTER
                            {"layer_name_search_active", Value(layer_name_query.has_value())},
                            {"layer_name_search_query", Value(layer_name_query.value_or(std::string{}))},
#endif
                            {"visible_layers", Value(std::move(visible_layers))},
                            {"mask_selected", Value(artwork->layer_mask_selected() || artwork->group_mask_selected())},
                            {"has_selection", Value(artwork->has_selection())},
                            {"canvas_width", Value(std::uint64_t(artwork->document().extent.width))},
                            {"canvas_height", Value(std::uint64_t(artwork->document().extent.height))},
                            {"has_mask", Value(appearance && appearance->rasterMask.has_value())},
                            {"has_vector_mask", Value(appearance && appearance->vectorMask.has_value())},
                            {"vector_mask_enabled", Value(appearance && appearance->vectorMask && appearance->vectorMask->enabled)},
                            {"clipped", Value(appearance && appearance->clippedToBelow)},
                            {"can_undo", Value(artwork->can_undo())},
                            {"can_redo", Value(artwork->can_redo())},
                            {"history_generation", Value(artwork->history_generation())},
                            {"revision", Value(artwork->revision())}});
    }

    iiFileProvider::native::TemporaryDirectory temporary;
#if CONGREGATION_DESKTOP_DOCUMENTS
    DocumentWorkspaceState workspace;
    std::unique_ptr<Artwork> fallback;
    Artwork* artwork = nullptr;
    std::uint64_t next_document_id = 0;
    // The headless session owns an independent cache under its temporary
    // workspace; it cannot inspect or delete a live window's render files.
    SequenceRenderCache sequence_cache;
    // Keyed by document identity, revision and sequence. Rendered artifacts
    // may be reused only with the exact same externally supplied captions.
    std::map<std::tuple<std::string,std::string,std::string>,std::string> sequence_caption_digests;
    std::filesystem::path sequence_cache_directory;
    std::uint64_t sequence_cache_generation=0;
    // A headless session owns this timeline-row preference. It is tied to its
    // document and sequence and cannot affect an application's open window.
    CaptionTrackVisibility caption_visibility=CaptionTrackVisibility::all;
    std::string caption_visibility_sequence;
    std::filesystem::path caption_visibility_document;
    std::vector<std::string> caption_visibility_targets;
    // This catalog belongs to the agent's temporary workspace. It never
    // reads or changes settings owned by an already open application window.
    PixelRatioSessionState pixel_ratios;
    MeasurementScaleSession measurement_scales;
    MeasurementDataPointSession measurement_data_points;
    BrushPresetSessionState brush_presets;
    PatternPresetSessionState pattern_presets;
    CustomShapePresetSessionState shape_presets;
    std::optional<BrushPreset> active_sampled_brush;
    std::string active_sampled_brush_id;
#else
    std::unique_ptr<Artwork> artwork;
    std::filesystem::path saved_path;
    std::string saved_digest;
    std::uint64_t saved_revision = 0;
#endif
    // This session owns a detached style value; it never borrows a GUI window
    // or accesses the operating-system clipboard.
    std::optional<CopiedLayerStyle> copied_layer_style;
    bool layer_isolation = false;
    // This preference belongs only to the independent agent session; the
    // session has no authority over any open native window or its renderer.
    bool selection_edges_visible = true;
    bool target_path_visible = true;
    bool document_notes_visible=true, artboard_names_visible=true, smart_guides_visible=true, count_visible=true;
    // Detached presentation preferences are owned by this session. They do
    // not grant access to, or change, a native window's overlay settings.
    bool extras_visible=true, layer_edges_visible=false, grid_visible=false, pixel_grid_visible=false;
    bool guides_visible=true, canvas_guides_visible=true, artboard_guides_visible=true, slices_visible=true;
    bool slices_locked = false;
    // The agent session stores its own view setting; it does not control a GUI.
    bool view_flipped = false;
    bool pattern_preview = false;
    // The independent session has no authority over a native window.
    bool pixel_aspect_correction = true;
    // This detached view preference is owned by the independent agent and
    // never grants access to an application's open windows.
    CanvasSnapSettings snap_settings;
    // This independent session owns its magnet preference; it cannot alter
    // any application's window or document by changing the setting.
    bool timeline_snap_enabled = false;
#if CONGREGATION_LAYER_NAME_FILTER
    std::optional<std::string> layer_name_query;
#endif
};

// Construct and destroy the isolated document owner with the session.
MaskAgentSession::MaskAgentSession(const std::filesystem::path& temporary_root)
    : impl_(std::make_unique<Impl>(temporary_root)) {}
MaskAgentSession::~MaskAgentSession() = default;

std::expected<void,std::string> MaskAgentSession::begin_script(
    std::string_view snapshot,const AgentScriptSelection& selection) {
    try {
        if (snapshot.empty() || (selection.dense && selection.tiled))
            return std::unexpected("Invalid script document or selection");
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (!impl_->workspace.documents.empty()) return std::unexpected("The script session already owns a document");
        const auto path=impl_->temporary.path()/"script-input.iisc";
        iiFileProvider::native::File::create(path,snapshot);
        WorkspaceRequest request;request.operation=WorkspaceOperation::open;request.id="script-document";request.path=path;
        const auto opened=execute_document_workspace(impl_->workspace,request);
        impl_->bind_active();
        if (!opened.error.empty() || !successful_document_status(opened.session.status))
            return std::unexpected(opened.error.empty() ? "Cannot open the script document" : opened.error);
#else
        if (!impl_->artwork->receive(snapshot)) return std::unexpected(impl_->artwork->error());
#endif
        auto& art=*impl_->artwork;
        if (!selection.nodes.empty()) {
            if (!art.select_layer_nodes(selection.nodes,selection.active_node) ||
                art.selected_layers()!=selection.layers || art.selected()!=selection.active)
                return std::unexpected("The script's logical layer selection does not match its projection");
        } else if (!art.select_layers(selection.layers,selection.active)) return std::unexpected(art.error());
        if (selection.layer_mask && !art.select_layer_mask(selection.active)) return std::unexpected(art.error());
        if (selection.dense && !art.apply_selection_mask(*selection.dense)) return std::unexpected(art.error());
        if (selection.tiled && !art.apply_tiled_selection_mask(*selection.tiled)) return std::unexpected(art.error());
        return {};
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to initialize the script");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

std::expected<AgentScriptResult,std::string> MaskAgentSession::finish_script(std::size_t maximum_bytes) const {
    try {
        const auto& art=*impl_->artwork;
        if (art.recovery().empty() || art.stroke_active()) return std::unexpected("The script document is unavailable or busy");
        if (!maximum_bytes) return std::unexpected("The script result budget is unavailable");
        iiSharedCanvas::SerializationLimits limits;
        limits.maximumContainerBytes=maximum_bytes;
        limits.maximumTotalRasterPixels=std::min<std::uint64_t>(limits.maximumTotalRasterPixels,maximum_bytes/4);
        const auto checked=iiSharedCanvas::encodeIisc(art.document(),limits);
        if (!checked.ok()) return std::unexpected("The script result exceeds the document budget: "+checked.error.message);
        AgentScriptSelection selection{art.selected_layers(),art.selected(),art.layer_mask_selected(),
                                       art.selection_mask_handle(),art.tiled_selection_handle(),
                                       art.selected_layer_nodes(),art.active_layer_node()};
        return AgentScriptResult{art.document(),std::move(selection)};
    } catch (const std::bad_alloc&) {return std::unexpected("Insufficient memory to collect the script result");}
      catch (const std::exception& error) {return std::unexpected(error.what());}
}

// Validate a requested operation, apply it through Artwork, and return its state.
Value MaskAgentSession::invoke(const Value& request) {
    try {
        const auto method = text(request, "method");
        const Value empty{Object{}};
        const auto* supplied = member(request, "params");
        const auto& params = supplied ? *supplied : empty;
        if (!params.get<Object>()) throw std::invalid_argument("params must be an object");
        if (method=="capabilities") {
            // Compile-time features are returned by the actual worker so the
            // transport never advertises a disabled native command.
            Object features;
            features.emplace("brush_size_max",Value(brush_size_maximum));
            features.emplace("video_import",Value(edit_video_import_available()));
#if CONGREGATION_DESKTOP_DOCUMENTS
            features.emplace("desktop",Value(true));
#else
            features.emplace("desktop",Value(false));
#endif
#if CONGREGATION_DESKTOP_PRINT && CONGREGATION_DESKTOP_DOCUMENTS
            features.emplace("print",Value(true));
#else
            features.emplace("print",Value(false));
#endif
#if CONGREGATION_DESKTOP_SEMANTIC
            features.emplace("semantic",Value(true));
#else
            features.emplace("semantic",Value(false));
#endif
#if CONGREGATION_GENERATION_AGENT
            features.emplace("generation",Value(true));
#else
            features.emplace("generation",Value(false));
#endif
#if CONGREGATION_LAYER_SLICE_API
            features.emplace("slices",Value(true));
#else
            features.emplace("slices",Value(false));
#endif
#if defined(IISHAREDCANVAS_TEXT_LAYER_API) && CONGREGATION_LAYER_SLICE_API
            features.emplace("text",Value(true));
#else
            features.emplace("text",Value(false));
#endif
#if CONGREGATION_LAYER_NAME_FILTER
            features.emplace("layer_search",Value(true));
#else
            features.emplace("layer_search",Value(false));
#endif
#if CONGREGATION_SCRIPT_ENGINE
            features.emplace("script",Value(true));
#else
            features.emplace("script",Value(false));
#endif
            return Value(Object{{"ok",Value(true)},{"result",Value(std::move(features))}});
        }
        if (method=="physical_zoom") {
            // The independent session has no authority over a window or
            // display. Every measurement is supplied by the caller.
            const auto scale=physical_zoom({number(params,"document_pixels_per_inch"),
                number(params,"display_pixel_height"),number(params,"display_height_mm"),
                number(params,"backing_scale")});
            if (!scale) return failure(scale.error());
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{{"scale",Value(*scale)}})}});
        }
        if (method == "purge_clipboard") {
            // An independent headless session owns no GUI image cache and
            // has no authority over an application's or system clipboard.
            const auto bytes = impl_->copied_layer_style
                ? impl_->copied_layer_style->effects.effects.capacity() * sizeof(iiSharedCanvas::LayerStyle) : 0;
            impl_->copied_layer_style.reset();
            return Value(Object{{"ok", Value(true)}, {"result", Value(Object{{"released_bytes", Value(std::uint64_t(bytes))}})}});
        }
        if (method == "purge_video_cache") {
            // Independent agent sessions do not own a canvas view or any
            // preview tiles. No running application's cache is accessible.
            return Value(Object{{"ok", Value(true)}, {"result", Value(Object{{"removed_tiles", Value(std::uint64_t{0})}})}});
        }
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (method=="scene_3d") {
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                impl_->artwork->recovery().empty()) return failure("Open a document before editing its 3D scene");
            auto& art=*impl_->artwork;
            if (art.stroke_active() || art.layer_mask_selected()) return failure("Finish the current interaction first");
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision())
                return failure("The document revision changed");
            const auto operation=text(params,"operation");
            if (operation=="rasterize") {
                if (!art.rasterize_selected_scene_3d()) return failure(art.error());
                return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
            }
            const auto root=native_path(text(params,"resource_directory"));
            if (!root.is_absolute()) return failure("The resource directory must be absolute");
            const auto policy_bytes=iiFileProvider::native::File::read(root/"scene-3d-policy.json",64U*1024U);
            auto policy=parse_scene_3d_policy(policy_bytes);
            if (!policy) return failure(std::string(policy.error()));
            if (operation=="list_mesh_presets") {
                const auto bytes=iiFileProvider::native::File::read(root/"scene-3d-mesh-presets.json",64U*1024U);
                const auto presets=parse_scene_3d_mesh_presets(bytes);if (!presets) return failure(presets.error());
                Value::Array values;values.reserve(presets->size());
                for (const auto& preset:*presets)
                    values.emplace_back(Object{{"id",Value(preset.id)},{"title",Value(preset.title)},
                        {"category",Value(preset.kind==Scene3DMeshKind::depth ? "depth" : "preset")}});
                return Value(Object{{"ok",Value(true)},{"result",Value(Object{{"presets",Value(std::move(values))}})}});
            }
            if (operation=="import") {
                const auto path=native_path(text(params,"path"));
                if (!path.is_absolute()) return failure("The 3D source path must be absolute");
                const auto bytes=iiFileProvider::native::File::read(path,policy->limits.geometry.input_bytes);
                auto extension=path_text(path.extension());
                std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char c){return char(std::tolower(c));});
                const auto region=art.active_canvas_region();
                if (region.extent.width<=0 || region.extent.height<=0) return failure("The destination canvas is unavailable");
                const auto input=std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size());
                auto prepared=prepare_scene_3d_import(input,extension,std::uint32_t(region.extent.width),std::uint32_t(region.extent.height),*policy);
                if (!prepared) return failure(prepared.error());
                auto name=path_text(path.stem());if (name.empty()) name="3D Layer";
                if (!art.insert_scene_3d(std::move(prepared->preview),std::move(prepared->archive),std::move(name),region,art.revision()))
                    return failure(art.error());
                return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
            }
            if (operation=="merge") {
                const auto layers=art.selected_layers();const auto revision=art.revision();
                auto plan=plan_scene_3d_merge(art.document(),layers,art.selected(),policy->limits.maximum_nodes);
                if (!plan) return failure(plan.error());
                auto prepared=prepare_scene_3d_merge(plan->archives,plan->active_index,plan->width,plan->height,*policy);
                if (!prepared) return failure(prepared.error());
                if (!art.merge_scene_3d(std::move(prepared->preview),std::move(prepared->archive),layers,
                                        policy->limits.maximum_nodes,revision)) return failure(art.error());
                return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
            }
            if(operation=="extrude_layer" || operation=="extrude_selection" || operation=="extrude_path") {
                const auto frame=member(params,"frame") ? unsigned_integer(params,"frame") : 0;
                const auto color=operation=="extrude_layer" && !member(params,"argb") ? std::uint64_t{0} : unsigned_integer(params,"argb");
                if(frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || color>std::numeric_limits<std::uint32_t>::max() ||
                   !policy->maximum_extrusion_work)return failure("Invalid extrusion source or policy");
                const auto selected=art.selected();const auto revision=art.revision();const auto region=art.active_canvas_region();
                const auto dense=art.selection_mask_handle();const auto tiled=art.tiled_selection_handle();
                const auto maximum=std::min(policy->limits.maximum_texture_pixels,art.history_budget()/8);
                std::expected<Scene3DExtrusionInput,std::string> input=std::unexpected(std::string("The extrusion source is unavailable"));
                std::string asset;
                std::optional<Scene3DLayerCapturePlan> layer_plan;
                if(operation=="extrude_layer") {
                    const auto layers=art.selected_layers();
                    if(layers.size()!=1)return failure("Select one compatible layer");
                    const auto* layer=iiSharedCanvas::findLayer(art.document(),selected);
                    const auto* source=layer ? iiSharedCanvas::staticLayerSource(*layer) : nullptr;
                    const auto* raster=source ? iiSharedCanvas::findRasterAsset(art.document(),source->assetId) : nullptr;
                    const auto* properties=layer ? &iiSharedCanvas::layerProperties(*layer) : nullptr;
                    const bool direct=layer && std::holds_alternative<iiSharedCanvas::StaticBitmapLayer>(*layer) && raster &&
                        !raster->scene3D && properties->appearance==iiSharedCanvas::LayerAppearance{} && properties->opacity==1 &&
                        properties->blendMode==RasterBlendMode::SourceOver;
                    if (direct) {
                        asset=source->assetId;
                        input=capture_scene_3d_extrusion_layer(art.document(),selected,static_cast<iiSharedCanvas::FrameIndex>(frame),
                            dense.get(),tiled.get(),maximum);
                    } else {
                        auto plan=plan_scene_3d_layer_capture(art.document(),layers,selected,region,
                            policy->limits.maximum_nodes,maximum,policy->maximum_render_work);
                        if (!plan) return failure(plan.error());
                        input=capture_scene_3d_extrusion_composite(art.document(),static_cast<iiSharedCanvas::FrameIndex>(frame),
                            *plan,dense.get(),tiled.get(),maximum);
                        layer_plan=std::move(*plan);
                    }
                } else if(operation=="extrude_selection")
                    input=capture_scene_3d_extrusion_selection(art.document(),region,dense.get(),tiled.get(),std::uint32_t(color),maximum);
                else input=capture_scene_3d_extrusion_path(art.document(),region,std::uint32_t(color),maximum,policy->maximum_extrusion_work);
                if(!input)return failure(input.error());
                auto prepared=prepare_scene_3d_extrusion(input->pixels,input->silhouette,"3D Extrusion",*policy);
                if(!prepared)return failure(prepared.error());
                const bool applied=operation=="extrude_layer" && layer_plan ?
                    art.insert_scene_3d_over_layers(std::move(prepared->preview),std::move(prepared->archive),layer_plan->layers,
                        layer_plan->region,policy->limits.maximum_nodes,policy->limits.maximum_texture_pixels,
                        policy->maximum_render_work,revision,"3D Extrusion") : operation=="extrude_layer" ?
                    art.convert_raster_to_scene_3d(std::move(prepared->preview),std::move(prepared->archive),selected,asset,revision) :
                    art.insert_scene_3d(std::move(prepared->preview),std::move(prepared->archive),"3D Extrusion",region,revision);
                if(!applied)return failure(art.error());
                return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
            }
            if (operation=="tiled_painting") {
                const auto layers=art.selected_layers();
                const auto* item=iiSharedCanvas::findLayer(art.document(),art.selected());
                const auto* source=item ? iiSharedCanvas::staticLayerSource(*item) : nullptr;
                const auto* raster=source ? iiSharedCanvas::findRasterAsset(art.document(),source->assetId) : nullptr;
                const bool simple=layers.size()==1 && item && std::holds_alternative<iiSharedCanvas::StaticBitmapLayer>(*item) &&
                    raster && !raster->scene3D;
                if (!simple) {
                    const auto requested=member(params,"frame") ? unsigned_integer(params,"frame") : 0;
                    if (requested>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid document frame");
                    const auto region=art.active_canvas_region();const auto revision=art.revision();
                    auto plan=plan_scene_3d_layer_capture(art.document(),layers,art.selected(),region,
                        policy->limits.maximum_nodes,policy->limits.maximum_texture_pixels,policy->maximum_render_work);
                    if (!plan) return failure(plan.error());
                    auto pixels=capture_scene_3d_layer_composite(art.document(),static_cast<iiSharedCanvas::FrameIndex>(requested),*plan);
                    if (!pixels) return failure(pixels.error());
                    auto prepared=prepare_scene_3d_tiled_painting(*pixels,"Tiled painting",*policy);
                    if (!prepared) return failure(prepared.error());
                    if (!art.insert_scene_3d_over_layers(std::move(prepared->preview),std::move(prepared->archive),layers,region,
                        policy->limits.maximum_nodes,policy->limits.maximum_texture_pixels,policy->maximum_render_work,revision))
                        return failure(art.error());
                    return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
                }
            }
            if (operation=="postcard" || operation=="tiled_painting" || operation=="mesh_preset") {
                if (art.selected_layers().size()!=1) return failure("Select one static raster layer");
                const auto* layer=iiSharedCanvas::findLayer(art.document(),art.selected());
                const auto* source=layer ? iiSharedCanvas::staticLayerSource(*layer) : nullptr;
                const auto* raster=source ? iiSharedCanvas::findRasterAsset(art.document(),source->assetId) : nullptr;
                if (!layer || !std::holds_alternative<iiSharedCanvas::StaticBitmapLayer>(*layer) || !raster || raster->scene3D)
                    return failure("Select one ordinary static raster layer");
                const auto selected=art.selected(),asset=source->assetId;const auto revision=art.revision();
                std::expected<Scene3DPrepared,std::string> prepared=std::unexpected(std::string("Mesh preset unavailable"));
                if (operation=="postcard") prepared=prepare_scene_3d_postcard(raster->pixels,"Postcard",*policy);
                else if (operation=="tiled_painting") prepared=prepare_scene_3d_tiled_painting(raster->pixels,"Tiled painting",*policy);
                else {
                    const auto bytes=iiFileProvider::native::File::read(root/"scene-3d-mesh-presets.json",64U*1024U);
                    const auto presets=parse_scene_3d_mesh_presets(bytes);if (!presets) return failure(presets.error());
                    const auto id=text(params,"preset_id");
                    const auto preset=std::ranges::find(*presets,id,&Scene3DMeshPreset::id);
                    if (preset==presets->end()) return failure("Unknown 3D mesh preset");
                    prepared=prepare_scene_3d_preset(raster->pixels,*preset,*policy);
                }
                if (!prepared) return failure(prepared.error());
                if (!art.convert_raster_to_scene_3d(std::move(prepared->preview),std::move(prepared->archive),
                                                    selected,asset,revision)) return failure(art.error());
                return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
            }
            if (art.selected_layers().size()!=1) return failure("Select one 3D layer");
            const auto* layer=iiSharedCanvas::findLayer(art.document(),art.selected());
            const auto* source=layer ? iiSharedCanvas::staticLayerSource(*layer) : nullptr;
            const auto* raster=source ? iiSharedCanvas::findRasterAsset(art.document(),source->assetId) : nullptr;
            if (!layer || !std::holds_alternative<iiSharedCanvas::StaticBitmapLayer>(*layer) || !raster || !raster->scene3D)
                return failure("Select one 3D layer");
            const auto asset=source->assetId,selected=art.selected();const auto revision=art.revision();
#if CONGREGATION_LAYER_SLICE_API
            if(operation=="paint") {
                const auto frame=member(params,"frame") ? unsigned_integer(params,"frame") : 0;
                const auto color=unsigned_integer(params,"argb");const auto size=number(params,"size");
                const auto opacity=member(params,"opacity") ? number(params,"opacity") : 1.;
                const bool erase=member(params,"erase") ? boolean(params,"erase") : false;
                if(frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max() ||
                   color>std::numeric_limits<std::uint32_t>::max() || !std::isfinite(size) || size<=0 ||
                   !std::isfinite(opacity) || opacity<0 || opacity>1 || !policy->maximum_paint_bytes)
                    return failure("Invalid 3D brush parameters or resource policy");
                const auto name=member(params,"texture_channel") ? text(params,"texture_channel") : std::string("diffuse");
                constexpr std::array channels{
                    std::pair{"diffuse",Scene3DTextureChannel::diffuse},std::pair{"bump",Scene3DTextureChannel::bump},
                    std::pair{"specular_color",Scene3DTextureChannel::specular_color},std::pair{"opacity",Scene3DTextureChannel::opacity},
                    std::pair{"shininess",Scene3DTextureChannel::shininess},std::pair{"self_illumination",Scene3DTextureChannel::self_illumination},
                    std::pair{"reflectivity",Scene3DTextureChannel::reflectivity},std::pair{"roughness",Scene3DTextureChannel::roughness},
                    std::pair{"depth",Scene3DTextureChannel::depth}};
                const auto choice=std::ranges::find_if(channels,[&](const auto& entry){return name==entry.first;});
                if(choice==channels.end())return failure("Unknown 3D paint texture channel");
                StrokePoint first;first.position={number(params,"x1"),number(params,"y1")};first.pressure=1;first.time=0;
                StrokePoint last=first;last.position={number(params,"x2"),number(params,"y2")};last.time=1./120;
                iiSharedCanvas::BitmapBrush brush;brush.argb=std::uint32_t(color);brush.size=size;brush.opacity=opacity;brush.eraser=erase;
                const auto maximum=policy->maximum_paint_bytes/(8*(sizeof(ii::render3d::Color)+1));
                auto stroke=begin_scene_3d_stroke(art.document(),selected,static_cast<iiSharedCanvas::FrameIndex>(frame),
                    art.selection_mask_handle(),art.tiled_selection_handle(),first,brush,maximum);
                if(!stroke)return failure(stroke.error());
                auto finished=advance_scene_3d_stroke(**stroke,last,true);if(!finished)return failure(finished.error());
                auto pixels=finish_scene_3d_stroke(**stroke);if(!pixels)return failure(pixels.error());
                std::vector<ii::scene3d::Id> objects;
                if(const auto* field=member(params,"object_ids")) {
                    const auto values=field->get<Value::Array>();
                    if(!values || values->get().empty() || values->get().size()>policy->limits.maximum_nodes)
                        return failure("Invalid 3D paint object selection");
                    for(const auto& value:values->get()) {
                        std::uint64_t id=0;
                        if(const auto p=value.get<std::uint64_t>())id=p->get();
                        else if(const auto p=value.get<std::int64_t>();p && p->get()>0)id=std::uint64_t(p->get());
                        if(!id)return failure("Invalid 3D paint object identity");objects.push_back(id);
                    }
                }
                auto painted=prepare_scene_3d_paint(*raster->scene3D,*pixels,choice->second,erase,*policy,objects);
                if(!painted)return failure(painted.error());
                if(*painted && !art.update_scene_3d(std::move((**painted).preview),std::move((**painted).archive),selected,asset,revision))
                    return failure(art.error());
                return Value(Object{{"ok",Value(true)},{"changed",Value(bool(*painted))},{"result",impl_->state()}});
            }
#endif
            if (operation=="select_paintable") {
                const auto frame=member(params,"frame") ? unsigned_integer(params,"frame") : 0;
                if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid 3D selection frame");
                const auto budget=art.history_budget();
                const auto pixels=std::min(policy->maximum_path_pixels,budget/16);
                auto snapshot=snapshot_scene_3d_paintable(art.document(),selected,
                    static_cast<iiSharedCanvas::FrameIndex>(frame),pixels,budget/2);
                if (!snapshot) return failure(snapshot.error());
                iiSharedCanvas::TiledMaskLimits tileLimits;
                tileLimits.maximumDenseBytes=std::min(tileLimits.maximumDenseBytes,budget/4);
                tileLimits.maximumTiles=std::min(tileLimits.maximumTiles,budget/4096);
                auto selection=prepare_scene_3d_paintable(std::move(*snapshot),*policy,tileLimits,pixels);
                if (!selection) return failure(selection.error());
                const bool applied=selection->dense ? art.apply_selection_mask(std::move(*selection->dense)) :
                    selection->tiled ? art.apply_tiled_selection_mask(std::move(*selection->tiled)) : false;
                if (!applied) return failure(art.error().empty() ? "Cannot apply the 3D selection" : art.error());
                return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
            }
            if (operation=="work_path") {
                const auto frame=member(params,"frame") ? unsigned_integer(params,"frame") : 0;
                if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid work path frame");
                const auto region=art.active_canvas_region();const auto generation=art.history_generation();
                const auto allowance=art.history_budget()/4;
                iiSharedCanvas::AlphaPathTraceLimits limits{policy->path_minimum_alpha,
                    std::min(policy->maximum_path_pixels,allowance/sizeof(std::uint32_t)),
                    std::min(policy->maximum_path_edges,allowance/128),
                    std::min(policy->maximum_path_commands,allowance/sizeof(iiSharedCanvas::PathCommand))};
                auto pixels=capture_scene_3d_path_alpha(art.document(),selected,
                    static_cast<iiSharedCanvas::FrameIndex>(frame),region,limits.maximumPixels);
                if (!pixels) return failure(pixels.error());
                auto path=iiSharedCanvas::AlphaPathTrace{}.execute({*pixels,text(params,"asset_id"),limits});
                if (!path.ok()) return failure(path.error);
                if (!art.publish_3d_work_path(std::move(*path.asset),region.origin,selected,asset,revision,generation))
                    return failure(art.error());
                return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
            }
            const auto archive=raster->scene3D;const auto width=std::uint32_t(raster->pixels.width),height=std::uint32_t(raster->pixels.height);
            auto scene=decode_scene_archive(*archive,policy->limits,policy->maximum_archive_bytes,policy->maximum_lights);
            if (!scene) return failure(scene.error());
            if (operation=="inspect") {
                Value::Array objects;objects.reserve(scene->state.graph.objects.size());
                for (const auto& item:scene->state.graph.objects) {
                    const auto label=scene->state.labels.find(item.id);Value::Array matrix;
                    for (double value:item.local.matrix) matrix.emplace_back(value);
                    objects.emplace_back(Object{{"id",Value(std::uint64_t(item.id))},{"parent",Value(std::uint64_t(item.parent))},
                        {"kind",Value(item.kind==ii::scene3d::Kind::group ? "group" : "object")},
                        {"label",Value(label==scene->state.labels.end() ? std::string{} : label->second)},
                        {"geometry",Value(item.geometry)},{"transform",Value(std::move(matrix))}});
                }
                return Value(Object{{"ok",Value(true)},{"result",Value(Object{{"revision",Value(revision)},
                    {"layer_id",Value(selected)},{"asset_id",Value(asset)},{"objects",Value(std::move(objects))}})}});
            }
            std::expected<Scene3DPrepared,std::string> prepared=std::unexpected(std::string("Unknown 3D operation"));
            if (operation=="group_all") prepared=prepare_group_all_scene_3d(*archive,"3D Group",width,height,*policy);
            else if (operation=="unify") prepared=prepare_unify_scene_3d(*archive,width,height,*policy);
            else if (operation=="render") prepared=prepare_scene_3d_edit(*archive,{},"",width,height,*policy);
            else if (operation=="group" || operation=="ground" || operation=="pack" || operation=="split") {
                const auto* field=member(params,"object_ids");
                const auto values=field ? field->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
                if (!values || values->get().empty() || values->get().size()>policy->limits.maximum_nodes)
                    return failure("Select at least one 3D object");
                std::vector<ii::scene3d::Id> ids;
                for (const auto& value:values->get()) {
                    std::uint64_t id=0;
                    if (const auto p=value.get<std::uint64_t>()) id=p->get();
                    else if (const auto p=value.get<std::int64_t>();p && p->get()>0) id=std::uint64_t(p->get());
                    if (!id) return failure("Invalid 3D object identity");
                    ids.push_back(id);
                }
                const auto mode=operation=="group" ? Scene3DSelectionEdit::group :
                    operation=="ground" ? Scene3DSelectionEdit::ground :
                    operation=="split" ? Scene3DSelectionEdit::split : Scene3DSelectionEdit::pack;
                prepared=prepare_scene_3d_selection_edit(*archive,mode,ids,"3D Group",width,height,*policy);
            }
            if (!prepared) return failure(prepared.error());
            if (!art.update_scene_3d(std::move(prepared->preview),std::move(prepared->archive),selected,asset,revision))
                return failure(art.error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
        if (method=="sequence_cache") {
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                !impl_->artwork->document().sequenceProject) return failure("Open a sequence document first");
            auto& artwork=*impl_->artwork;
            if (artwork.stroke_active()) return failure("Finish the current stroke first");
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=artwork.revision())
                return failure("The document revision changed");
            const auto& project=*artwork.document().sequenceProject;
            const auto sequence=member(params,"sequence_id") ? text(params,"sequence_id") : project.activeSequenceId;
            if (!iiSharedCanvas::findTimelineSequence(project,sequence)) return failure("The sequence is unavailable");
            const auto document_id=impl_->workspace.documents[impl_->workspace.active_index].id;
            const auto operation=text(params,"operation");
            if (operation!="render" && operation!="render_effects" && member(params,"caption_bitmaps"))
                return failure("Caption bitmaps are accepted only for frame-cache rendering");
            if (operation=="render_audio") {
                const auto root=native_path(text(params,"resource_directory"));
                if (!root.is_absolute()) return failure("The resource directory must be absolute");
                const auto bytes=iiFileProvider::native::File::read(root/"sequence-render-policy.json",64U*1024U);
                const auto policy=parse_sequence_render_policy(bytes);
                if (!policy) return failure(std::string(policy.error()));
                const auto* source=findTimelineSequence(project,sequence);
                if (!source || !source->workArea || source->workArea->duration<=0)
                    return failure("Set a sequence work area first");
                const auto projection=project_sequence({project,sequence,{},false,policy->maximum_items});
                if (!projection) return failure(projection.error());
                auto range=sequence_render_frame_range(*projection,*source->workArea,policy->maximum_render_batch_frames);
                if (!range) return failure(range.error());
                if (impl_->sequence_cache_generation==std::numeric_limits<std::uint64_t>::max() ||
                    impl_->sequence_cache.stored_bytes>policy->maximum_cached_bytes)
                    return failure("The sequence render cache allowance is exhausted");
                if (impl_->sequence_cache_directory.empty()) {
                    impl_->sequence_cache_directory=std::filesystem::absolute(impl_->temporary.path()/"sequence-render-cache");
                    iiFileProvider::native::File::createDirectories(impl_->sequence_cache_directory);
                }
                const auto generation=++impl_->sequence_cache_generation;
                auto rendered=render_sequence_audio_batch({artwork.document(),document_id,std::to_string(artwork.revision()),sequence,
                    "agent-audio-"+std::to_string(generation),*source->workArea,*range,*policy,impl_->sequence_cache_directory,
                    policy->maximum_cached_bytes-impl_->sequence_cache.stored_bytes,{}});
                if (!rendered) return failure(rendered.error());
                auto adopted=adopt_sequence_audio(impl_->sequence_cache,*rendered,policy->maximum_cached_bytes);
                if (!adopted) {discard_sequence_audio(impl_->sequence_cache_directory,*rendered);return failure(adopted.error());}
            } else if (operation=="render" || operation=="render_effects") {
                const auto root=native_path(text(params,"resource_directory"));
                if (!root.is_absolute()) return failure("The resource directory must be absolute");
                const auto bytes=iiFileProvider::native::File::read(root/"sequence-render-policy.json",64U*1024U);
                auto policy=parse_sequence_render_policy(bytes);
                if (!policy) return failure(std::string(policy.error()));
                const auto first=unsigned_integer(params,"start_frame"),last=unsigned_integer(params,"end_frame");
                if (first>=last || last>std::uint64_t(std::numeric_limits<int>::max()) ||
                    last-first>policy->maximum_render_batch_frames ||
                    impl_->sequence_cache_generation==std::numeric_limits<std::uint64_t>::max())
                    return failure("Invalid sequence render range or frame budget");
                auto checked=project_sequence({project,sequence,{},false,policy->maximum_items});
                if (!checked || !sequence_frame_to_ticks(*checked,first) || !sequence_frame_to_ticks(*checked,last-1))
                    return failure(checked ? "The render range lies outside the sequence" : checked.error());
                if (impl_->sequence_cache.stored_bytes>policy->maximum_cached_bytes)
                    return failure("The sequence render cache exceeds its byte budget");
                const auto bitmaps=caption_bitmaps_from_request(params,policy->maximum_items,
                    std::min<std::size_t>(policy->maximum_total_pixels,ii::json::Limits{}.items),false);
                const auto cache_key=std::tuple{document_id,std::to_string(artwork.revision()),sequence};
                const auto bitmap_digest=iiFileProvider::native::sha256(bytes+caption_bitmap_digest(bitmaps));
                const auto previous=impl_->sequence_caption_digests.find(cache_key);
                if (previous!=impl_->sequence_caption_digests.end() && previous->second!=bitmap_digest)
                    return failure("Clear the sequence render cache before changing caption bitmaps or render policy");
                auto next_digests=impl_->sequence_caption_digests;
                next_digests.insert_or_assign(cache_key,bitmap_digest);
                if (impl_->sequence_cache_directory.empty()) {
                    impl_->sequence_cache_directory=std::filesystem::absolute(impl_->temporary.path()/"sequence-render-cache");
                    iiFileProvider::native::File::createDirectories(impl_->sequence_cache_directory);
                }
                const auto generation=++impl_->sequence_cache_generation;
                const auto plan=iiTimelineRender::plan(impl_->sequence_cache.index,
                    {"agent-batch-"+std::to_string(generation),document_id,std::to_string(artwork.revision()),
                     sequence,{std::int64_t(first),std::int64_t(last)},std::nullopt,std::nullopt});
                auto rendered=render_sequence_batch_group({artwork.document(),plan,impl_->sequence_cache.artifacts,sequence,
                    "agent-batch-"+std::to_string(generation),*policy,impl_->sequence_cache_directory,
                    policy->maximum_cached_bytes-impl_->sequence_cache.stored_bytes,policy->maximum_render_batch_frames,{},bitmaps},
                    impl_->sequence_cache.index,operation=="render_effects",software_sequence_frame_requires_preview);
                if (!rendered) return failure(rendered.error());
                auto adopted=adopt_sequence_batch_group(impl_->sequence_cache,*rendered,policy->maximum_cached_bytes);
                if (!adopted) {discard_sequence_batch_group(impl_->sequence_cache_directory,*rendered);return failure(adopted.error());}
                if (!rendered->batches.empty()) impl_->sequence_caption_digests.swap(next_digests);
            } else if (operation=="clear") {
                const bool has_start=bool(member(params,"start_frame")),has_end=bool(member(params,"end_frame"));
                if (has_start!=has_end) return failure("Both frame range bounds are required");
                std::optional<iiTimelineRender::FrameRange> range;
                if (has_start) {
                    const auto first=unsigned_integer(params,"start_frame"),last=unsigned_integer(params,"end_frame");
                    if (first>=last || last>std::uint64_t(std::numeric_limits<int>::max())) return failure("Invalid frame range");
                    range=iiTimelineRender::FrameRange{std::int64_t(first),std::int64_t(last)};
                }
                std::optional<std::string> clear_error;
                if (!impl_->sequence_cache_directory.empty()) {
                    const auto removed=invalidate_sequence_cache(impl_->sequence_cache,impl_->sequence_cache_directory,
                        {document_id,std::nullopt,sequence,range});
                    if (!removed) clear_error=removed.error();
                }
                for (auto it=impl_->sequence_caption_digests.begin();it!=impl_->sequence_caption_digests.end();) {
                    const auto& [cached_document,cached_revision,cached_sequence]=it->first;
                    const bool alive=std::ranges::any_of(impl_->sequence_cache.index.entries,[&](const auto& entry) {
                        return entry.document==cached_document && entry.revision==cached_revision && entry.profile==cached_sequence;
                    });
                    if (!alive) it=impl_->sequence_caption_digests.erase(it);else ++it;
                }
                if (clear_error) return failure(*clear_error);
            } else if (operation=="audio") {
                const auto maximum=unsigned_integer(params,"maximum_samples");
                const auto limit=ii::json::Limits{}.items;
                if (!maximum || limit<=32 || maximum>limit-32 || maximum>std::numeric_limits<std::size_t>::max())
                    return failure("Invalid audio response budget");
                const auto& previews=impl_->sequence_cache.audio_artifacts;
                const auto found=std::find_if(previews.rbegin(),previews.rend(),[&](const auto& item) {
                    return item.document==document_id && item.sequence==sequence && item.revision==std::to_string(artwork.revision());
                });
                if (found==previews.rend()) return failure("No audio preview exists at this document revision");
                const auto audio=read_sequence_audio_artifact(impl_->sequence_cache_directory,*found,std::size_t(maximum));
                if (!audio) return failure(audio.error());
                if (audio->samples.size()>maximum) return failure("The audio preview exceeds the response budget");
                Value::Array samples;samples.reserve(audio->samples.size());
                for (const auto value:audio->samples) samples.emplace_back(double(value));
                return Value(Object{{"ok",Value(true)},{"result",Value(Object{{"sequence_id",Value(sequence)},
                    {"start_ticks",Value(audio->range.start)},{"duration_ticks",Value(audio->range.duration)},
                    {"sample_rate",Value(std::uint64_t(audio->sample_rate))},{"channels",Value(std::uint64_t(audio->channels))},
                    {"samples",Value(std::move(samples))},{"revision",Value(artwork.revision())}})}});
            } else if (operation=="frame") {
                const auto frame=unsigned_integer(params,"frame"),maximum=unsigned_integer(params,"maximum_pixels");
                const auto limit=ii::json::Limits{}.items;
                if (frame>std::uint64_t(std::numeric_limits<int>::max()) || !maximum || limit<=32 || maximum>limit-32 ||
                    maximum>std::numeric_limits<std::size_t>::max()) return failure("Invalid cache frame or response budget");
                const auto found=std::ranges::find_if(impl_->sequence_cache.index.entries,[&](const auto& entry) {
                    return entry.document==document_id && entry.profile==sequence && entry.frame==std::int64_t(frame) &&
                           entry.revision==std::to_string(artwork.revision());
                });
                if (found==impl_->sequence_cache.index.entries.end()) return failure("The frame has not been rendered at this revision");
                const auto artifact=impl_->sequence_cache.artifacts.find(found->artifact);
                if (artifact==impl_->sequence_cache.artifacts.end()) return failure("The sequence render artifact is unavailable");
                const auto pixels=read_sequence_artifact(impl_->sequence_cache_directory,artifact->second,std::size_t(maximum));
                if (!pixels) return failure(pixels.error());
                Value::Array output;output.reserve(pixels->pixels.size());
                for (const auto pixel:pixels->pixels) output.emplace_back(std::uint64_t(pixel));
                return Value(Object{{"ok",Value(true)},{"result",Value(Object{{"sequence_id",Value(sequence)},
                    {"frame",Value(frame)},{"width",Value(std::uint64_t(pixels->width))},
                    {"height",Value(std::uint64_t(pixels->height))},{"pixels_argb",Value(std::move(output))},
                    {"revision",Value(artwork.revision())}})}});
            } else if (operation!="state") return failure("Unknown sequence cache operation");
            const auto count=std::ranges::count_if(impl_->sequence_cache.index.entries,[&](const auto& entry) {
                return entry.document==document_id && entry.profile==sequence;
            });
            const auto audio_count=std::ranges::count_if(impl_->sequence_cache.audio_artifacts,[&](const auto& entry) {
                return entry.document==document_id && entry.sequence==sequence;
            });
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{{"sequence_id",Value(sequence)},
                {"cached_frames",Value(std::uint64_t(count))},{"cached_audio_previews",Value(std::uint64_t(audio_count))},
                {"stored_bytes",Value(impl_->sequence_cache.stored_bytes)},
                {"revision",Value(artwork.revision())}})}});
        }
        if (method=="sequence_render_frame") {
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                !impl_->artwork->document().sequenceProject) return failure("Open a sequence document first");
            const auto& artwork=*impl_->artwork;
            if (artwork.stroke_active()) return failure("Finish the current stroke before rendering the sequence");
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=artwork.revision())
                return failure("The document revision changed");
            const auto& project=*artwork.document().sequenceProject;
            const auto sequence=member(params,"sequence_id") ? text(params,"sequence_id") : project.activeSequenceId;
            const auto frame=unsigned_integer(params,"frame"),items=unsigned_integer(params,"maximum_items"),
                matches=unsigned_integer(params,"maximum_matches"),media=unsigned_integer(params,"maximum_media_bytes"),
                input=unsigned_integer(params,"maximum_input_bytes"),frame_pixels=unsigned_integer(params,"maximum_frame_pixels"),
                total_pixels=unsigned_integer(params,"maximum_total_pixels"),output_pixels=unsigned_integer(params,"maximum_output_pixels"),
                video_frames=unsigned_integer(params,"maximum_video_frames"),video_bytes=unsigned_integer(params,"maximum_video_decoded_bytes"),
                video_packets=unsigned_integer(params,"maximum_video_packets");
            const auto limits=iiSharedCanvas::SerializationLimits{};
            const auto size_limit=std::numeric_limits<std::size_t>::max();
            const auto response_items=ii::json::Limits{}.items;
            if (!items || items>limits.maximumTotalMotionKeyframes || !matches || matches>items ||
                !media || media>limits.maximumTimelineMediaBytes || !input || input>media ||
                !frame_pixels || frame_pixels>CanvasMaximumPixels || !total_pixels || total_pixels>CanvasMaximumPixels ||
                !output_pixels || response_items<=32 || output_pixels>response_items-32 ||
                video_frames>limits.maximumTotalVideoFrames || video_bytes>limits.maximumTimelineMediaBytes ||
                video_packets>limits.maximumTotalMotionKeyframes ||
                items>size_limit || matches>size_limit || input>size_limit || frame_pixels>size_limit ||
                total_pixels>size_limit || output_pixels>size_limit || video_frames>size_limit ||
                video_bytes>size_limit || video_packets>size_limit)
                return failure("Invalid sequence rendering or agent response budget");
            const auto optical_flow=optical_flow_from_request(params);
            auto plan=plan_sequence_frame({artwork.document(),sequence,frame,std::size_t(items),std::size_t(matches),media});
            if (!plan) return failure(plan.error());
            const auto caption_bitmaps=caption_bitmaps_from_request(params,std::size_t(items),
                std::min<std::size_t>(std::size_t(total_pixels),ii::json::Limits{}.items),true);
            for (const auto& bitmap:caption_bitmaps) {
                const auto wanted=bitmap.sequence_id.empty() ? sequence : bitmap.sequence_id;
                const auto contains=[&](const auto& captions) {
                    return std::ranges::any_of(captions,[&](const auto& caption) {
                    return caption.track_id==bitmap.track_id && caption.clip.properties.id==bitmap.clip_id;
                    });
                };
                const bool match=(wanted==sequence && contains(plan->captions)) ||
                    std::ranges::any_of(plan->nested_frames,[&](const auto& child) {
                        return child.sequence_id==wanted && contains(child.captions);
                });
                if (!match) return failure("The supplied caption bitmap does not match an active caption");
            }
            auto decoded=decode_sequence_frames({*plan,std::size_t(input),std::size_t(frame_pixels),std::size_t(total_pixels),
                                                 std::size_t(video_frames),std::size_t(video_bytes),std::size_t(video_packets)});
            if (!decoded) return failure(decoded.error());
            const auto track_order=text(params,"track_order");
            if (track_order!="first_is_bottom" && track_order!="first_is_top") return failure("Invalid sequence track order");
            const auto crop_units=text(params,"crop_units");
            if (crop_units!="pixels" && crop_units!="percent") return failure("Invalid sequence crop units");
            const auto skew_units=text(params,"skew_units");
            if (skew_units!="factor" && skew_units!="degrees") return failure("Invalid sequence skew units");
            auto pixels=composite_sequence_frame({*plan,*decoded,track_order=="first_is_bottom" ?
                SequenceTrackOrder::first_is_bottom : SequenceTrackOrder::first_is_top,
                crop_units=="pixels" ? SequenceCropUnits::pixels : SequenceCropUnits::percent,
                skew_units=="factor" ? SequenceSkewUnits::factor : SequenceSkewUnits::degrees,std::size_t(output_pixels),
                std::size_t(total_pixels),std::size_t(items),{},caption_bitmaps,optical_flow});
            if (!pixels) return failure(pixels.error());
            Value::Array output;output.reserve(pixels->pixels.size());
            for (const auto pixel:pixels->pixels) output.emplace_back(std::uint64_t(pixel));
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"sequence_id",Value(sequence)},{"frame",Value(frame)},
                {"width",Value(std::uint64_t(pixels->width))},{"height",Value(std::uint64_t(pixels->height))},
                {"pixels_argb",Value(std::move(output))},{"revision",Value(artwork.revision())}})}});
        }
        if (method=="sequence_reverse_match") {
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                !impl_->artwork->document().sequenceProject) return failure("Open a sequence document first");
            const auto& artwork=*impl_->artwork;
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=artwork.revision())
                return failure("The document revision changed");
            const auto& project=*artwork.document().sequenceProject;
            const auto sequence=member(params,"sequence_id") ? text(params,"sequence_id") : project.activeSequenceId;
            const auto frames=unsigned_integer(params,"maximum_frames"),matches=unsigned_integer(params,"maximum_matches"),
                items=unsigned_integer(params,"maximum_items");
            if (!frames || frames>iiSharedCanvas::SerializationLimits{}.maximumTotalVideoFrames || !matches ||
                matches>iiSharedCanvas::SerializationLimits{}.maximumTotalMotionKeyframes ||
                !items || items>iiSharedCanvas::SerializationLimits{}.maximumTotalMotionKeyframes ||
                matches>std::numeric_limits<std::size_t>::max() || items>std::numeric_limits<std::size_t>::max())
                return failure("Invalid reverse-match work budget");
            const auto snapshot=project_sequence({project,sequence,{},false,std::size_t(items)});
            if (!snapshot) return failure(snapshot.error());
            const auto result=iiSharedCanvas::ReverseFrameMatcher{}(project,sequence,text(params,"media_source_id"),
                text(params,"stream_id"),unsigned_integer(params,"source_frame"),frames,std::size_t(matches));
            if (!result.ok()) return failure(result.error);
            Value::Array occurrences;occurrences.reserve(result.occurrences.size());
            for (const auto& occurrence:result.occurrences) {
                Value::Array path;for (const auto& id:occurrence.source.clipPath) path.emplace_back(id);
                occurrences.emplace_back(Object{{"sequence_frame",Value(occurrence.sequenceFrameIndex)},
                    {"representation_id",Value(occurrence.source.representationId)},
                    {"clip_path",Value(std::move(path))}});
            }
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"sequence_id",Value(sequence)},{"occurrences",Value(std::move(occurrences))},
                {"revision",Value(artwork.revision())}})}});
        }
        if (method=="sequence_frame_sources") {
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                !impl_->artwork->document().sequenceProject) return failure("Open a sequence document first");
            const auto& artwork=*impl_->artwork;
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=artwork.revision())
                return failure("The document revision changed");
            const auto& project=*artwork.document().sequenceProject;
            const auto sequence=member(params,"sequence_id") ? text(params,"sequence_id") : project.activeSequenceId;
            const auto maximum=unsigned_integer(params,"maximum_items"),matches=unsigned_integer(params,"maximum_matches"),
                bytes=unsigned_integer(params,"maximum_media_bytes"),frame=unsigned_integer(params,"frame");
            if (!maximum || maximum>iiSharedCanvas::SerializationLimits{}.maximumTotalMotionKeyframes ||
                maximum>std::numeric_limits<std::size_t>::max() || matches>std::numeric_limits<std::size_t>::max() ||
                bytes>iiSharedCanvas::SerializationLimits{}.maximumTimelineMediaBytes)
                return failure("Invalid sequence frame work budget");
            auto plan=plan_sequence_frame({artwork.document(),sequence,frame,std::size_t(maximum),std::size_t(matches),bytes});
            if (!plan) return failure(plan.error());
            const auto exact=[](const iiSharedCanvas::TimelineExactRational& value) {
                return Value(Object{{"numerator",Value(value.numerator)},{"denominator",Value(value.denominator)}});
            };
            const auto curve=[&](const iiSharedCanvas::TimelineBezierSourcePosition& value) {
                Value::Array time,values;
                for (const auto& item:value.timeControl) time.push_back(exact(item));
                for (const auto& item:value.valueControl) values.push_back(exact(item));
                return Value(Object{{"time_control",Value(std::move(time))},{"value_control",Value(std::move(values))},
                                    {"target",exact(value.target)}});
            };
            Value::Array sources;sources.reserve(plan->sources.size());
            for (const auto& source:plan->sources) {
                const auto& match=source.match;
                Value::Array path,interpolations;
                for (const auto& id:match.clipPath) path.emplace_back(id);
                for (const auto& value:match.interpolationPath) {
                    const auto mode=value.mode==iiSharedCanvas::TimelineVideoSampling::Blend ? "blend" : "optical_flow";
                    Object item{{"clip_id",Value(value.clipId)},{"mode",Value(mode)},
                        {"lower_frame",Value(value.lowerFrameIndex)},{"upper_frame",Value(value.upperFrameIndex)},
                        {"lower_time",exact(value.lowerSampleTime)},{"upper_time",exact(value.upperSampleTime)},
                        {"position_numerator",Value(value.sourcePosition.numerator)},
                        {"position_denominator",Value(value.sourcePosition.denominator)},{"upper",Value(value.upper)}};
                    if (value.sourcePositionBezier) item.emplace("position_bezier",curve(*value.sourcePositionBezier));
                    interpolations.emplace_back(std::move(item));
                }
                Object item{{"media_source_id",Value(match.mediaSourceId)},{"representation_id",Value(match.representationId)},
                    {"stream_id",Value(match.streamId)},{"source_frame",Value(match.sourceFrameIndex)},
                    {"position_numerator",Value(match.sourcePosition.numerator)},
                    {"position_denominator",Value(match.sourcePosition.denominator)},
                    {"clip_path",Value(std::move(path))},{"interpolations",Value(std::move(interpolations))},
                    {"owned_media_id",Value(source.owned_media_id)},{"media_type",Value(source.media_type)}};
                if (match.sourcePositionBezier) item.emplace("position_bezier",curve(*match.sourcePositionBezier));
                sources.emplace_back(std::move(item));
            }
            Value::Array captions;
            std::set<std::tuple<std::string,std::string,std::string>> caption_ids;
            const auto append_caption=[&](const std::string& sequence_id,const SequenceFrameCaption& caption) {
                if (!caption_ids.emplace(sequence_id,caption.track_id,caption.clip.properties.id).second) return;
                const auto extent=std::ranges::find(plan->sequences,sequence_id,&SequenceFrameSequence::id);
                if (extent==plan->sequences.end()) throw std::invalid_argument("The caption sequence is unavailable");
                const auto& style=caption.clip.style;
                captions.emplace_back(Object{{"sequence_id",Value(sequence_id)},
                    {"sequence_width",Value(std::uint64_t(extent->extent.width))},
                    {"sequence_height",Value(std::uint64_t(extent->extent.height))},
                    {"track_id",Value(caption.track_id)},{"clip_id",Value(caption.clip.properties.id)},
                    {"text",Value(caption.clip.text)},{"track_opacity",Value(caption.track_opacity)},
                    {"font_family",Value(style.fontFamily)},{"font_size",Value(style.fontSize)},
                    {"fill",Value(Value::Array{Value(style.fill.red),Value(style.fill.green),Value(style.fill.blue),Value(style.fill.alpha)})},
                    {"bold",Value(style.bold)},{"italic",Value(style.italic)},{"underline",Value(style.underline)},
                    {"horizontal_alignment",Value(style.horizontalAlignment)},{"vertical_alignment",Value(style.verticalAlignment)},
                    {"writing_direction",Value(style.writingDirection)}});
            };
            for (const auto& caption:plan->captions) append_caption(plan->sequence_id,caption);
            Value::Array nested_frames;
            for (const auto& child:plan->nested_frames) {
                for (const auto& caption:child.captions) append_caption(child.sequence_id,caption);
                Value::Array path;
                for (const auto& stage:child.path) {
                    Object part{{"sequence_id",Value(stage.sequence_id)},{"track_id",Value(stage.track_id)},
                                {"clip_id",Value(stage.clip.properties.id)}};
                    if (stage.transition) part.emplace("transition_id",Value(stage.transition->id));
                    if (stage.child_interpolation) part.emplace("upper_frame",Value(stage.child_interpolation->upper));
                    path.emplace_back(std::move(part));
                }
                nested_frames.emplace_back(Object{{"sequence_id",Value(child.sequence_id)},
                    {"frame",Value(child.frame)},{"clip_path",Value(std::move(path))}});
            }
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"sequence_id",Value(plan->sequence_id)},{"frame",Value(plan->frame)},
                {"width",Value(std::uint64_t(plan->extent.width))},{"height",Value(std::uint64_t(plan->extent.height))},
                {"sources",Value(std::move(sources))},{"captions",Value(std::move(captions))},
                {"nested_frames",Value(std::move(nested_frames))},
                {"revision",Value(artwork.revision())}})}});
        }
        if (method=="sequence_gap_neighbor" || method=="sequence_snap_position" || method=="sequence_move_clips") {
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                !impl_->artwork->document().sequenceProject) return failure("Open a sequence document first");
            auto& artwork=*impl_->artwork;
            const auto revision=artwork.revision();
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=revision)
                return failure("The document revision changed");
            const auto& project=*artwork.document().sequenceProject;
            const auto sequence=member(params,"sequence_id") ? text(params,"sequence_id") : project.activeSequenceId;
            const auto maximum=unsigned_integer(params,"maximum_items");
            if (!maximum || maximum>iiSharedCanvas::SerializationLimits{}.maximumTotalMotionKeyframes ||
                maximum>std::numeric_limits<std::size_t>::max()) return failure("Invalid sequence work budget");
            if (method=="sequence_gap_neighbor") {
                const auto scope=text(params,"scope"),direction=text(params,"direction");
                if ((scope!="sequence" && scope!="tracks") || (direction!="next" && direction!="previous"))
                    return failure("Unknown sequence gap scope or direction");
                const auto tracks=member(params,"track_ids") ? sequence_ids(params,"track_ids") : std::vector<std::string>{};
                if ((scope=="sequence" && !tracks.empty()) || (scope=="tracks" && tracks.empty()))
                    return failure("Sequence scope has no target tracks; track scope requires targets");
                const auto found=navigate_sequence_gap({project,sequence,tracks,unsigned_integer(params,"frame"),
                    scope=="sequence",direction=="previous",std::size_t(maximum)});
                if (!found) return failure(found.error());
                return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                    {"frame",*found ? Value(std::int64_t(**found)) : Value(nullptr)},
                    {"sequence_id",Value(sequence)},{"revision",Value(revision)}})}});
            }
            if (method=="sequence_snap_position") {
                const auto targets=project_sequence_snap_targets({project,sequence,{},std::nullopt,std::size_t(maximum)});
                if (!targets) return failure(targets.error());
                const auto snapped=resolve_timeline_snap({impl_->timeline_snap_enabled,number(params,"position"),
                    number(params,"pixels_per_frame"),number(params,"tolerance"),*targets,targets->size()});
                if (!snapped) return failure(std::string(snapped.error()));
                return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                    {"position",Value(snapped->position)},{"matched",Value(snapped->matched)},
                    {"sequence_id",Value(sequence)},{"revision",Value(revision)}})}});
            }
            if (artwork.stroke_active() || artwork.recovery().empty())
                return failure("Finish the current stroke before editing the sequence");
            const auto requested=sequence_ids(params,"clip_ids");
            if (requested.empty()) return failure("Select at least one sequence clip");
            const auto selected=SequenceSelectionPlanner{}.execute({project,sequence,{},requested,false,
                member(params,"linked") && boolean(params,"linked"),std::size_t(maximum)});
            if (!selected) return failure(selected.error());
            if (bool(member(params,"source_track_id"))!=bool(member(params,"destination_track_id")))
                return failure("A sequence track move requires both source and destination tracks");
            const auto source=member(params,"source_track_id") ? text(params,"source_track_id") : std::string{};
            const auto destination=member(params,"destination_track_id") ? text(params,"destination_track_id") : std::string{};
            const SequenceClipMoveRequest move{project,sequence,*selected,number(params,"delta_frames"),
                number(params,"pixels_per_frame"),number(params,"tolerance"),unsigned_integer(params,"playhead_frame"),
                impl_->timeline_snap_enabled,std::size_t(maximum),source,destination,
                member(params,"overwrite") && boolean(params,"overwrite")};
            auto candidate=move_sequence_clips(move);
            if (!candidate) return failure(candidate.error());
            const auto plan=candidate->plan;
            if ((plan.delta_ticks || !plan.track_destinations.empty()) &&
                !artwork.publish_sequence_project(std::move(candidate->project),revision))
                return failure(artwork.error());
            Value::Array tracks;
            for (const auto& [from,to]:plan.track_destinations)
                tracks.emplace_back(Object{{"source_track_id",Value(from)},{"destination_track_id",Value(to)}});
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"sequence_id",Value(sequence)},{"delta_ticks",Value(plan.delta_ticks)},
                {"delta_frames",Value(plan.delta_frames)},
                {"snapped_frame",plan.snapped_frame ? Value(*plan.snapped_frame) : Value(nullptr)},
                {"track_destinations",Value(std::move(tracks))},
                {"revision",Value(artwork.revision())}})}});
        }
        if (method=="sequence_caption_neighbor" || method=="sequence_add_caption" ||
            method=="sequence_split_caption" ||
            method=="sequence_caption_visibility" || method=="sequence_merge_captions") {
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                !impl_->artwork->document().sequenceProject) return failure("Open a sequence document first");
            auto& artwork=*impl_->artwork;
            const auto revision=artwork.revision();
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=revision)
                return failure("The document revision changed");
            const auto& project=*artwork.document().sequenceProject;
            const auto sequence=member(params,"sequence_id") ? text(params,"sequence_id") : project.activeSequenceId;
            const auto maximum=unsigned_integer(params,"maximum_items");
            if (!maximum || maximum>iiSharedCanvas::SerializationLimits{}.maximumTotalMotionKeyframes ||
                maximum>std::numeric_limits<std::size_t>::max()) return failure("Invalid sequence work budget");
            if (method=="sequence_caption_visibility") {
                const auto name=text(params,"mode");
                const auto mode=name=="all" ? std::optional{CaptionTrackVisibility::all} :
                    name=="hidden" ? std::optional{CaptionTrackVisibility::hidden} :
                    name=="targeted" ? std::optional{CaptionTrackVisibility::targeted} : std::nullopt;
                if (!mode) return failure("Unknown caption track visibility");
                auto targets=member(params,"track_ids") ? sequence_ids(params,"track_ids") : std::vector<std::string>{};
                if ((*mode==CaptionTrackVisibility::targeted && targets.size()!=1) ||
                    (*mode!=CaptionTrackVisibility::targeted && !targets.empty()))
                    return failure("Targeted visibility requires one active caption track");
                const auto projected=project_sequence({project,sequence,{},false,std::size_t(maximum)});
                if (!projected) return failure(projected.error());
                std::unordered_set<std::string> unique;
                for (const auto& id:targets) {
                    const auto track=std::ranges::find(projected->tracks,id,&SequenceTrackProjection::id);
                    if (!unique.insert(id).second || track==projected->tracks.end() ||
                        track->kind!=iiSharedCanvas::TimelineStreamKind::Subtitle)
                        return failure("A caption track target is unknown or duplicated");
                }
                Value::Array visible;
                for (const auto& track:projected->tracks) {
                    if (track.kind==iiSharedCanvas::TimelineStreamKind::Subtitle &&
                        caption_track_visible(*mode,!targets.empty() && targets.front()==track.id)) visible.emplace_back(track.id);
                }
                auto output=Value(Object{{"ok",Value(true)},{"result",Value(Object{
                    {"mode",Value(name)},{"visible_track_ids",Value(std::move(visible))},
                    {"sequence_id",Value(sequence)},{"revision",Value(revision)}})}});
                auto bound_sequence=sequence;auto bound_document=artwork.recovery();
                impl_->caption_visibility_targets.swap(targets);
                impl_->caption_visibility_sequence.swap(bound_sequence);
                impl_->caption_visibility_document.swap(bound_document);
                impl_->caption_visibility=*mode;
                return output;
            }
            if (method=="sequence_caption_neighbor") {
                const auto direction=text(params,"direction");
                if (direction!="next" && direction!="previous") return failure("Unknown caption navigation direction");
                const auto found=navigate_sequence_caption({project,sequence,unsigned_integer(params,"frame"),
                    direction=="previous",std::size_t(maximum)});
                if (!found) return failure(found.error());
                return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                    {"frame",*found ? Value(std::int64_t(**found)) : Value(nullptr)},
                    {"sequence_id",Value(sequence)},{"revision",Value(revision)}})}});
            }
            if (artwork.stroke_active() || artwork.recovery().empty())
                return failure("Finish the current stroke before editing the sequence");
            if (method=="sequence_split_caption") {
                const auto projection=project_sequence({project,sequence,{},false,std::size_t(maximum)});
                if (!projection) return failure(projection.error());
                const auto tick=sequence_frame_to_ticks(*projection,unsigned_integer(params,"frame"));
                if (!tick) return failure(std::string(tick.error()));
                auto candidate=plan_sequence_caption_split({project,sequence,text(params,"track_id"),text(params,"id_prefix"),
                                                             *tick,std::size_t(maximum)});
                if (!candidate) return failure(candidate.error());
                const auto left=candidate->left_clip_id,right=candidate->right_clip_id;
                if (!artwork.publish_sequence_project(std::move(candidate->project),revision)) return failure(artwork.error());
                return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                    {"left_clip_id",Value(left)},{"right_clip_id",Value(right)},{"sequence_id",Value(sequence)},
                    {"cut_ticks",Value(*tick)},{"revision",Value(artwork.revision())}})}});
            }
            if (method=="sequence_add_caption") {
                const auto duration=unsigned_integer(params,"duration_milliseconds");
                if (!duration || duration>std::numeric_limits<std::uint32_t>::max())
                    return failure("Invalid caption duration");
                const auto projection=project_sequence({project,sequence,{},false,std::size_t(maximum)});
                if (!projection) return failure(projection.error());
                const auto tick=sequence_frame_to_ticks(*projection,unsigned_integer(params,"frame"));
                if (!tick) return failure(std::string(tick.error()));
                auto candidate=plan_sequence_caption_insert({project,sequence,text(params,"track_id"),text(params,"clip_id"),
                    text(params,"text"),*tick,std::uint32_t(duration),std::size_t(maximum)});
                if (!candidate) return failure(candidate.error());
                const auto clip_id=candidate->clip_id;
                const auto start=candidate->start_ticks, length=candidate->duration_ticks;
                if (!artwork.publish_sequence_project(std::move(candidate->project),revision)) return failure(artwork.error());
                return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                    {"clip_id",Value(clip_id)},{"sequence_id",Value(sequence)},{"start_ticks",Value(start)},
                    {"duration_ticks",Value(length)},{"revision",Value(artwork.revision())}})}});
            }
            if (method=="sequence_merge_captions") {
                const auto ids=sequence_ids(params,"clip_ids");
                const auto bytes=unsigned_integer(params,"maximum_text_bytes");
                if (!bytes || bytes>artwork.history_budget() || bytes>std::numeric_limits<std::size_t>::max())
                    return failure("Invalid caption text budget");
                auto candidate=plan_sequence_caption_merge({project,sequence,ids,std::size_t(maximum),std::size_t(bytes)});
                if (!candidate) return failure(candidate.error());
                auto merged_id=std::move(candidate->clip_id);
                if (!artwork.publish_sequence_project(std::move(candidate->project),revision)) return failure(artwork.error());
                return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                    {"clip_id",Value(std::move(merged_id))},{"sequence_id",Value(sequence)},
                    {"revision",Value(artwork.revision())}})}});
            }
        }
        if (method=="sequence_state") {
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                !impl_->artwork->document().sequenceProject) return failure("Open a sequence document first");
            const auto& artwork=*impl_->artwork;
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=artwork.revision())
                return failure("The document revision changed");
            const auto& project=*artwork.document().sequenceProject;
            const auto sequence=member(params,"sequence_id") ? text(params,"sequence_id") : project.activeSequenceId;
            const auto maximum=unsigned_integer(params,"maximum_items");
            if (!maximum || maximum>iiSharedCanvas::SerializationLimits{}.maximumTotalMotionKeyframes ||
                maximum>std::numeric_limits<std::size_t>::max()) return failure("Invalid sequence work budget");
            const auto selected=member(params,"selected_clip_ids") ? sequence_ids(params,"selected_clip_ids") : std::vector<std::string>{};
            auto projection=project_sequence({project,sequence,selected,boolean(params,"show_through_edits"),std::size_t(maximum)});
            if (!projection) return failure(projection.error());
            const bool same_view=impl_->caption_visibility_sequence==sequence &&
                impl_->caption_visibility_document==artwork.recovery();
            const auto caption_mode=same_view ? impl_->caption_visibility : CaptionTrackVisibility::all;
            Value::Array tracks;tracks.reserve(projection->tracks.size());
            for (const auto& track:projection->tracks) {
                Value::Array clips;clips.reserve(track.clips.size());
                for (const auto& clip:track.clips) clips.emplace_back(Object{
                    {"id",Value(clip.id)},{"name",Value(clip.name)},{"display_label",Value(clip.display_label)},
                    {"link_group_id",Value(clip.link_group_id)},
                    {"start_ticks",Value(clip.start_ticks)},{"duration_ticks",Value(clip.duration_ticks)},
                    {"first_frame",Value(clip.first_frame)},{"end_frame",Value(clip.end_frame)},
                    {"enabled",Value(clip.enabled)},{"selected",Value(clip.selected)},
                    {"through_before",Value(clip.through_before)},{"through_after",Value(clip.through_after)}});
                Value::Array transitions;transitions.reserve(track.transitions.size());
                for (const auto& transition:track.transitions) transitions.emplace_back(Object{
                    {"id",Value(transition.id)},{"name",Value(transition.name)},{"type_id",Value(transition.type_id)},
                    {"from_clip_id",Value(transition.from_clip_id)},{"to_clip_id",Value(transition.to_clip_id)},
                    {"start_ticks",Value(transition.start_ticks)},{"duration_ticks",Value(transition.duration_ticks)},
                    {"first_frame",Value(transition.first_frame)},{"end_frame",Value(transition.end_frame)},
                    {"enabled",Value(transition.enabled)}});
                const auto kind=track.kind==iiSharedCanvas::TimelineStreamKind::Video ? "video" :
                    track.kind==iiSharedCanvas::TimelineStreamKind::Audio ? "audio" :
                    track.kind==iiSharedCanvas::TimelineStreamKind::Subtitle ? "subtitle" : "data";
                tracks.emplace_back(Object{{"id",Value(track.id)},{"name",Value(track.name)},{"kind",Value(kind)},
                    {"enabled",Value(track.enabled)},{"locked",Value(track.locked)},{"muted",Value(track.muted)},
                    {"timeline_visible",Value(track.kind!=iiSharedCanvas::TimelineStreamKind::Subtitle ||
                        caption_track_visible(caption_mode,same_view && !impl_->caption_visibility_targets.empty() &&
                            impl_->caption_visibility_targets.front()==track.id))},
                    {"clips",Value(std::move(clips))},{"transitions",Value(std::move(transitions))}});
            }
            Object result{{"id",Value(projection->id)},{"name",Value(projection->name)},
                {"start_ticks",Value(projection->start_ticks)},{"duration_ticks",Value(projection->duration_ticks)},
                {"time_base_numerator",Value(std::uint64_t(projection->time_base.numerator))},
                {"time_base_denominator",Value(std::uint64_t(projection->time_base.denominator))},
                {"frame_rate_numerator",Value(std::uint64_t(projection->frame_rate.numerator))},
                {"frame_rate_denominator",Value(std::uint64_t(projection->frame_rate.denominator))},
                {"tracks",Value(std::move(tracks))},{"revision",Value(artwork.revision())}};
            if (projection->work_area) result.emplace("work_area",Value(Object{
                {"start",Value(projection->work_area->start)},{"duration",Value(projection->work_area->duration)}}));
            return Value(Object{{"ok",Value(true)},{"result",Value(std::move(result))}});
        }
        if (method=="sequence_selection") {
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                !impl_->artwork->document().sequenceProject) return failure("Open a sequence document first");
            const auto& artwork=*impl_->artwork;
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=artwork.revision())
                return failure("The document revision changed");
            const auto& project=*artwork.document().sequenceProject;
            const auto sequence=member(params,"sequence_id") ? text(params,"sequence_id") : project.activeSequenceId;
            const auto maximum=unsigned_integer(params,"maximum_items");
            if (!maximum || maximum>iiSharedCanvas::SerializationLimits{}.maximumTotalMotionKeyframes ||
                maximum>std::numeric_limits<std::size_t>::max()) return failure("Invalid sequence work budget");
            const auto current=member(params,"current") ? sequence_ids(params,"current") : std::vector<std::string>{};
            const auto requested=sequence_ids(params,"requested");
            auto selected=SequenceSelectionPlanner{}.execute({project,sequence,current,requested,
                boolean(params,"additive"),boolean(params,"linked"),std::size_t(maximum)});
            if (!selected) return failure(selected.error());
            Value::Array ids;ids.reserve(selected->size());
            for (const auto& id:*selected) ids.emplace_back(id);
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"sequence_id",Value(sequence)},{"clip_ids",Value(std::move(ids))},{"revision",Value(artwork.revision())}})}});
        }
        if (method=="sequence_default_transitions") {
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                impl_->artwork->recovery().empty()) return failure("Open a sequence document before editing");
            auto& artwork=*impl_->artwork;
            if (artwork.stroke_active()) return failure("Finish the current stroke before editing the sequence");
            const auto revision=artwork.revision();
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=revision)
                return failure("The document revision changed");
            const auto& document=artwork.document();
            if (!document.sequenceProject) return failure("The document has no editable sequence");
            const auto maximum=unsigned_integer(params,"maximum_items"),frames=unsigned_integer(params,"video_frames"),
                       milliseconds=unsigned_integer(params,"audio_milliseconds");
            if (!maximum || maximum>iiSharedCanvas::SerializationLimits{}.maximumTotalMotionKeyframes ||
                maximum>std::numeric_limits<std::size_t>::max() || !frames || !milliseconds ||
                frames>std::numeric_limits<std::uint32_t>::max() || milliseconds>std::numeric_limits<std::uint32_t>::max())
                return failure("Invalid transition policy or work budget");
            const auto name=text(params,"scope");
            const auto scope=name=="video" ? std::optional{SequenceDefaultTransitionScope::video} :
                name=="audio" ? std::optional{SequenceDefaultTransitionScope::audio} :
                name=="selection" ? std::optional{SequenceDefaultTransitionScope::selection} : std::nullopt;
            if (!scope) return failure("Unknown transition scope");
            const auto sequence=member(params,"sequence_id") ? text(params,"sequence_id") : document.sequenceProject->activeSequenceId;
            const auto clips=member(params,"clip_ids") ? sequence_ids(params,"clip_ids") : std::vector<std::string>{};
            const auto tracks=member(params,"track_ids") ? sequence_ids(params,"track_ids") : std::vector<std::string>{};
            auto candidate=plan_default_sequence_transitions({*document.sequenceProject,sequence,text(params,"id_prefix"),
                clips,tracks,signed_integer(params,"playhead_ticks"),*scope,std::uint32_t(frames),
                std::uint32_t(milliseconds),std::size_t(maximum)});
            if (!candidate) return failure(candidate.error());
            if (!artwork.publish_sequence_project(std::move(*candidate),revision)) return failure(artwork.error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
        if (method=="sequence_edit") {
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                impl_->artwork->recovery().empty()) return failure("Open a sequence document before editing");
            auto& artwork=*impl_->artwork;
            if (artwork.stroke_active()) return failure("Finish the current stroke before editing the sequence");
            const auto revision=artwork.revision();
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=revision)
                return failure("The document revision changed");
            const auto& document=artwork.document();
            if (!document.sequenceProject) return failure("The document has no editable sequence");
            const auto maximum=unsigned_integer(params,"maximum_items");
            if (!maximum || maximum>iiSharedCanvas::SerializationLimits{}.maximumTotalMotionKeyframes ||
                maximum>std::numeric_limits<std::size_t>::max()) return failure("Invalid sequence work budget");
            const auto operation=text(params,"operation");
            const auto command=operation=="split" ? std::optional{SequenceCommand::split} :
                operation=="extend_start" ? std::optional{SequenceCommand::extend_start} :
                operation=="extend_end" ? std::optional{SequenceCommand::extend_end} :
                operation=="close_gap" ? std::optional{SequenceCommand::close_gap} :
                operation=="lift" ? std::optional{SequenceCommand::lift} :
                operation=="extract" ? std::optional{SequenceCommand::extract} :
                operation=="make_subsequence" ? std::optional{SequenceCommand::make_subsequence} : std::nullopt;
            if (!command) return failure("Unknown sequence operation");
            SequenceCommandRequest plan{*document.sequenceProject,
                member(params,"sequence_id") ? text(params,"sequence_id") : document.sequenceProject->activeSequenceId,
                *command};
            plan.maximum_items=std::size_t(maximum);
            if (member(params,"clip_ids")) plan.clip_ids=layer_ids(params,"clip_ids");
            if (member(params,"track_ids")) plan.track_ids=layer_ids(params,"track_ids");
            if (member(params,"playhead_ticks")) plan.playhead_ticks=signed_integer(params,"playhead_ticks");
            if (member(params,"range_start")) plan.range.start=signed_integer(params,"range_start");
            if (member(params,"range_duration")) plan.range.duration=signed_integer(params,"range_duration");
            if (member(params,"id_prefix")) plan.id_prefix=text(params,"id_prefix");
            if (member(params,"new_sequence_id")) plan.new_sequence_id=text(params,"new_sequence_id");
            if (*command==SequenceCommand::split) {
                if (!member(params,"playhead_ticks")) return failure("A split playhead is required");
                auto ids=prepare_sequence_split({plan.project,plan.sequence_id,plan.id_prefix,
                                                 plan.clip_ids,plan.playhead_ticks,plan.maximum_items});
                if (!ids) return failure(ids.error());
                plan.split_targets=std::move(ids->clips);plan.split_links=std::move(ids->links);
            }
            if ((*command==SequenceCommand::extend_start || *command==SequenceCommand::extend_end) &&
                !member(params,"playhead_ticks")) return failure("An extension playhead is required");
            if ((*command==SequenceCommand::close_gap || *command==SequenceCommand::lift ||
                 *command==SequenceCommand::extract || *command==SequenceCommand::make_subsequence) &&
                (!member(params,"range_start") || !member(params,"range_duration")))
                return failure("A sequence range is required");
            auto candidate=plan_sequence_command(plan);
            if (!candidate) return failure(candidate.error());
            if (!artwork.publish_sequence_project(std::move(*candidate),revision)) return failure(artwork.error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
        if (method=="convert_color_mode") {
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                impl_->artwork->recovery().empty()) return failure("Open a document before converting its color mode");
            auto& artwork=*impl_->artwork;
            if (artwork.stroke_active()) return failure("Finish the current stroke before converting color");
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=artwork.revision())
                return failure("The document revision changed");
            using M=iiSharedCanvas::DocumentColorModel;using D=iiSharedCanvas::DocumentSampleDepth;
            const auto requested=text(params,"mode");
            const auto mode=requested=="rgb" ? std::optional{M::Rgb} : requested=="grayscale" ? std::optional{M::Gray} :
                requested=="cmyk" ? std::optional{M::Cmyk} : requested=="lab" ? std::optional{M::Lab} :
                requested=="multichannel" ? std::optional{M::Multichannel} : std::nullopt;
            const auto bits=unsigned_integer(params,"depth");
            const auto depth=bits==8 ? std::optional{D::U8} : bits==16 ? std::optional{D::U16} :
                bits==32 ? std::optional{D::F32} : std::nullopt;
            if (!mode || !depth) return failure("Unsupported color mode or depth");
            const auto& document=artwork.document();
            const auto prior=document.colorEncoding ? document.colorEncoding->model : M::Rgb;
            const auto priorDepth=document.colorEncoding ? document.colorEncoding->depth : D::U8;
            if (prior==*mode && priorDepth==*depth)
                return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
            if (*mode==M::Gray && prior!=M::Gray && (!member(params,"allow_color_loss") || !boolean(params,"allow_color_loss")))
                return failure("Grayscale conversion requires allow_color_loss=true");
            if (*mode==M::Multichannel && prior!=M::Multichannel &&
                (!member(params,"allow_color_loss") || !boolean(params,"allow_color_loss")))
                return failure("Flattening for multichannel requires allow_color_loss=true");
            if (prior==M::Multichannel && *mode!=M::Multichannel &&
                (!member(params,"allow_color_loss") || !boolean(params,"allow_color_loss")))
                return failure("Combining multichannel data requires allow_color_loss=true");
            const auto directory=native_path(text(params,"resource_directory"));
            auto proof=load_proof_preview_resources(directory);
            if (!proof) return failure(proof.error());
            const auto bytes=iiFileProvider::native::File::read(directory/"color-mode-policy.json",64U*1024U);
            auto resources=make_color_mode_resources(bytes,*proof);
            if (!resources) return failure(resources.error());
            auto limits=resources->limits;const auto budget=artwork.history_budget();
            const auto work=budget>std::numeric_limits<std::size_t>::max()/4 ? std::numeric_limits<std::size_t>::max() : budget*4;
            limits.maximumBytes=std::min(limits.maximumBytes,work);
            iiSharedCanvas::DocumentColorProfile legacySrgb{resources->rgb.id,resources->rgb.bytes};
            std::expected<ColorModeConversionPlan,std::string> plan=std::unexpected(std::string("Unsupported color conversion"));
            if (prior==M::Multichannel) {
                std::optional<iiSharedCanvas::DocumentColorEncoding> encoding;
                if (*mode==M::Multichannel) {encoding=*document.colorEncoding;encoding->depth=*depth;}
                else {
                    auto resolved=color_mode_encoding(document,*mode,*depth,*resources);
                    if (!resolved) return failure(resolved.error());
                    encoding=std::move(*resolved);
                }
                iiSharedCanvas::DocumentColorProfile gray{resources->gray.id,resources->gray.bytes};
                plan=prepare_multichannel_reencoding(document,std::move(*encoding),gray,legacySrgb,limits);
            } else if (*mode==M::Multichannel) {
                if (*depth!=priorDepth) return failure("Convert bit depth separately before multichannel");
                iiSharedCanvas::DocumentColorProfile lab{resources->lab.id,resources->lab.bytes};
                plan=prepare_multichannel_conversion(document,legacySrgb,lab,limits,congregation::uuid(),congregation::uuid());
            } else {
                auto encoding=color_mode_encoding(document,*mode,*depth,*resources);
                if (!encoding) return failure(encoding.error());
                plan=prepare_color_mode_conversion(document,std::move(*encoding),limits,legacySrgb);
            }
            if (!plan) return failure(plan.error());
            if (!artwork.apply_color_mode_plan(std::move(*plan))) return failure(artwork.error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
        if (method=="proof_preview") {
            // This independent session reads only the caller-named resources
            // and returns detached display pixels; it does not own a GUI view
            // or modify the document, its selection, file, or undo history.
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                impl_->artwork->recovery().empty()) return failure("Open a document before previewing its proof");
            auto& artwork=*impl_->artwork;
            if (artwork.stroke_active()) return failure("Finish the current stroke before previewing its proof");
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=artwork.revision())
                return failure("The document revision changed");
            const auto frame=unsigned_integer(params,"frame"),maximum=unsigned_integer(params,"maximum_pixels");
            const auto& document=artwork.document();
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || frame>=document.timeline.frameCount ||
                !maximum || document.canvasMode!=iiSharedCanvas::CanvasMode::Finite ||
                document.extent.width<=0 || document.extent.height<=0 ||
                std::uint64_t(document.extent.width)*std::uint64_t(document.extent.height)>maximum)
                return failure("The proof frame or caller pixel budget is invalid");
            const auto directory=native_path(text(params,"resource_directory"));
            auto resources=load_proof_preview_resources(directory);
            if (!resources) return failure(resources.error());
            auto& settings=resources->settings;
            const auto count=std::uint64_t(document.extent.width)*std::uint64_t(document.extent.height);
            const auto response_items=ii::json::Limits{}.items;
            if (count>settings.maximum_pixels || response_items<=32 || count>response_items-32)
                return failure("The proof frame exceeds the resource or agent response budget");
            settings.proof_colors=boolean(params,"proof_colors");
            settings.gamut_warning=boolean(params,"gamut_warning");
            const auto proof_type=member(params,"proof_type") ? text(params,"proof_type") : "working_cmyk";
            const auto mode=proof_mode_from_name(proof_type);
            if (!mode || (*mode==ProofMode::legacy_mac_rgb && settings.legacy_mac_gamma<=0)) return failure("Unsupported proof type");
            if (proof_mode_requires_rgb_numbers(*mode) && document.colorEncoding &&
                (document.colorEncoding->model==iiSharedCanvas::DocumentColorModel::Cmyk ||
                 document.colorEncoding->model==iiSharedCanvas::DocumentColorModel::Lab))
                return failure("This RGB proof is unavailable for CMYK or Lab documents");
            if (*mode==ProofMode::monitor_rgb && settings.proof_colors) {
                if (!member(params,"monitor_profile_path")) return failure("Monitor RGB requires a caller-supplied ICC profile");
                const auto path=native_path(text(params,"monitor_profile_path"));
                if (!path.is_absolute()) return failure("The monitor profile path must be absolute");
                const auto bytes=iiFileProvider::native::File::read(path,settings.maximum_profile_bytes);
                settings.monitor_profile=iiColorManager::ProfileData{"caller-monitor-profile",{bytes.begin(),bytes.end()}};
            }
            settings.mode=*mode;
            if (*mode==ProofMode::protanopia) settings.vision_matrix=resources->policy.protanopia_matrix;
            else if (*mode==ProofMode::deuteranopia) settings.vision_matrix=resources->policy.deuteranopia_matrix;
            auto rendered=iiSharedCanvas::renderFrame(document,static_cast<iiSharedCanvas::FrameIndex>(frame));
            if (!rendered.ok() || rendered.origin!=iiSharedCanvas::canvasOrigin(document) ||
                rendered.pixels.width!=document.extent.width || rendered.pixels.height!=document.extent.height ||
                rendered.pixels.pixels.size()!=count)
                return failure(rendered.message.empty() ? "Cannot render the proof frame" : rendered.message);
            auto preview=ProofPreview{}.execute({std::uint32_t(rendered.pixels.width),std::uint32_t(rendered.pixels.height),
                rendered.pixels.pixels,settings.source_profile,settings.display_profile,settings.proof_profile,
                settings.proof_colors,settings.gamut_warning,settings.warning_argb,settings.warning_opacity,
                settings.maximum_pixels,settings.maximum_profile_bytes,settings.display_intent,settings.proof_intent,
                settings.black_point_compensation,settings.mode,settings.vision_matrix,settings.legacy_mac_gamma,
                settings.monitor_profile ? &*settings.monitor_profile : nullptr});
            if (!preview) return failure(preview.error());
            Value::Array pixels;pixels.reserve(preview->size());
            for (const auto pixel:*preview) pixels.emplace_back(std::uint64_t(pixel));
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"width",Value(std::uint64_t(document.extent.width))},
                {"height",Value(std::uint64_t(document.extent.height))},
                {"pixels_argb",Value(std::move(pixels))},{"proof_type",Value(proof_type)},
                {"proof_profile",Value((*mode==ProofMode::working_cmyk || *mode==ProofMode::cyan_plate ||
                    *mode==ProofMode::magenta_plate || *mode==ProofMode::yellow_plate || *mode==ProofMode::black_plate ||
                    *mode==ProofMode::cmy_plates) ? resources->policy.proof_label : proof_type)},
                {"revision",Value(artwork.revision())}})}});
        }
#endif
#if CONGREGATION_DESKTOP_PRINT && CONGREGATION_DESKTOP_DOCUMENTS
        if (method == "print_one_copy") {
            // This independent session never grants access to an open GUI
            // window. The caller authorizes the single job and system-default
            // query and chooses the printer and resource directory explicitly.
            if (!boolean(params,"allow_print") || !boolean(params,"allow_system_defaults"))
                return failure("Printing and system-default access require explicit authorization");
            if (impl_->workspace.active_index>=impl_->workspace.documents.size() || !impl_->artwork ||
                impl_->artwork->recovery().empty()) return failure("Open a document before printing");
            auto& document=*impl_->artwork;
            if (document.stroke_active()) return failure("Finish the current stroke before printing");
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=document.revision())
                return failure("The document changed; request printing again");
            const auto frame=unsigned_integer(params,"frame");
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid print frame");
            const auto printer=text(params,"printer");
            const auto resources=load_print_resources(native_path(text(params,"resource_directory")));
            if (!resources) return failure(resources.error());
            const auto snapshot=prepare_print_snapshot({document.document(),static_cast<iiSharedCanvas::FrameIndex>(frame),
                iiSharedCanvas::canvasRegion(document.document()),resources->defaults.maximum_pixels,
                resources->defaults.maximum_snapshot_bytes});
            if (!snapshot) return failure(std::string(snapshot.error()));
            const auto& owner=impl_->workspace.documents[impl_->workspace.active_index];
            const auto title=!owner.identity.empty() ? path_text(owner.identity.filename()) :
                !owner.display_name.empty() ? owner.display_name : std::string{"Untitled"};
            const auto outcome=execute_desktop_print({snapshot->document,snapshot->frame,snapshot->region,
                resources->defaults,resources->profile_bytes,printer,title,true,true});
            if (outcome.status==DesktopPrintStatus::invalid) return failure(std::string(outcome.message));
            const auto status=outcome.status==DesktopPrintStatus::accepted ? "accepted" :
                outcome.status==DesktopPrintStatus::uncertain ? "uncertain" : "rejected";
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"status",Value(status)},{"job_id",Value(std::uint64_t(std::max(0,outcome.job_id)))},
                {"message",Value(std::string(outcome.message))},{"revision",Value(document.revision())}})}});
        }
#endif
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (method == "purge_all") {
            // Each headless session owns its document histories only. It has
            // no authority over any window's caches or the system clipboard.
            const auto ticket = prepare_workspace_history_purge(impl_->workspace);
            if (!ticket) return failure(ticket.error());
            const auto purged = execute_workspace_history_purge(impl_->workspace, *ticket);
            if (!purged) return failure(purged.error());
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"documents",Value(std::uint64_t(ticket->documents.size()))},
                {"released_bytes",Value(std::uint64_t{0})},{"removed_tiles",Value(std::uint64_t{0})}})}});
        }
        if (method == "purge_histories" || method == "purge_undo") {
            if (impl_->workspace.documents.empty()) return failure("Open a document before editing");
            const auto ticket = prepare_workspace_history_purge(impl_->workspace);
            if (!ticket) return failure(ticket.error());
            const auto purged = execute_workspace_history_purge(impl_->workspace, *ticket);
            if (!purged) return failure(purged.error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
        if (method == "brush_preset_catalog")
            return Value(Object{{"ok", Value(true)}, {"result", brush_preset_value(impl_->brush_presets, impl_->active_sampled_brush_id)}});
        if (method == "pattern_preset_catalog")
            return Value(Object{{"ok", Value(true)}, {"result", pattern_preset_value(impl_->pattern_presets)}});
        if (method == "shape_preset_catalog")
            return Value(Object{{"ok", Value(true)}, {"result", shape_preset_value(impl_->shape_presets)}});
        if (method == "migrate_presets") {
            if ((member(params, "expected_brush_generation") &&
                 unsigned_integer(params, "expected_brush_generation") != impl_->brush_presets.generation) ||
                (member(params, "expected_pattern_generation") &&
                 unsigned_integer(params, "expected_pattern_generation") != impl_->pattern_presets.generation) ||
                (member(params, "expected_shape_generation") &&
                 unsigned_integer(params, "expected_shape_generation") != impl_->shape_presets.generation))
                return failure("A preset catalog generation changed");
            auto migrated = execute_preset_migration({native_path(text(params, "source_directory")), impl_->temporary.path()});
            if (!migrated) return failure(migrated.error());
            bool changed = false;
            Value::Array catalogs;
            for (const auto& catalog : migrated->catalogs) {
                changed = changed || catalog.written;
                catalogs.emplace_back(Object{{"kind",Value(catalog.kind)},
                    {"source_entries",Value(std::uint64_t(catalog.source_entries))},
                    {"imported_entries",Value(std::uint64_t(catalog.imported_entries))},
                    {"skipped_entries",Value(std::uint64_t(catalog.skipped_entries))},
                    {"written",Value(catalog.written)}});
            }
            std::string refresh_error;
            if (changed) {
                impl_->brush_presets.loaded = impl_->pattern_presets.loaded = impl_->shape_presets.loaded = false;
                auto brushes = execute_brush_preset_session(impl_->brush_presets, {});
                auto patterns = execute_pattern_preset_session(impl_->pattern_presets, {});
                auto shapes = execute_custom_shape_preset_session(impl_->shape_presets, {});
                if (!brushes) refresh_error += "Brush catalog: " + brushes.error() + "; ";
                if (!patterns) refresh_error += "Pattern catalog: " + patterns.error() + "; ";
                if (!shapes) refresh_error += "Shape catalog: " + shapes.error() + "; ";
            }
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"catalogs",Value(std::move(catalogs))},
                {"complete",Value(migrated->publication_error.empty() && refresh_error.empty())},
                {"publication_error",Value(migrated->publication_error)},
                {"refresh_error",Value(refresh_error)},
                {"brush_generation",Value(impl_->brush_presets.generation)},
                {"pattern_generation",Value(impl_->pattern_presets.generation)},
                {"shape_generation",Value(impl_->shape_presets.generation)}})}});
        }
        if (method == "select_brush_preset") {
            if (member(params, "expected_generation") &&
                unsigned_integer(params, "expected_generation") != impl_->brush_presets.generation)
                return failure("The brush catalog changed; request the operation again");
            const auto id = text(params, "id");
            const auto item = std::ranges::find_if(impl_->brush_presets.entries, [&](const auto& entry) { return entry.id == id; });
            if (item == impl_->brush_presets.entries.end()) return failure("The brush preset does not exist");
            if (const auto checked = apply_sampled_brush_tip(BrushState{}, item->preset); !checked) return failure(checked.error());
            impl_->active_sampled_brush = item->preset;
            impl_->active_sampled_brush_id = id;
            return Value(Object{{"ok", Value(true)}, {"result", brush_preset_value(impl_->brush_presets, id)}});
        }
        if (method == "pixel_ratio_catalog" || method == "define_pixel_ratio" ||
            method == "delete_pixel_ratio" || method == "reset_pixel_ratios") {
            if (method != "pixel_ratio_catalog") {
                PixelRatioSessionRequest operation;
                operation.expected_generation = member(params,"expected_generation")
                    ? unsigned_integer(params,"expected_generation") : impl_->pixel_ratios.generation;
                if (method == "define_pixel_ratio") {
                    operation.operation = PixelRatioSessionOperation::define;
                    operation.id = text(params,"id"); operation.name = text(params,"name");
                    operation.factor = text(params,"factor");
                } else if (method == "delete_pixel_ratio") {
                    operation.operation = PixelRatioSessionOperation::erase;
                    operation.id = text(params,"id");
                } else {
                    const auto mode = text(params,"mode");
                    if (mode == "append") operation.operation = PixelRatioSessionOperation::reset_append;
                    else if (mode == "replace") operation.operation = PixelRatioSessionOperation::reset_replace;
                    else return failure("Unknown pixel ratio reset mode");
                }
                auto updated = execute_pixel_ratio_session(impl_->pixel_ratios, operation);
                if (!updated) return failure(updated.error());
            }
            return Value(Object{{"ok",Value(true)},{"result",pixel_ratio_value(impl_->pixel_ratios)}});
        }
        if (method=="measurement_data_point_catalog" || method=="define_measurement_data_point_preset" ||
            method=="delete_measurement_data_point_preset" || method=="select_measurement_data_point_preset" ||
            method=="select_all_measurement_data_points") {
            if (method!="measurement_data_point_catalog") {
                MeasurementDataPointRequest operation;
                operation.expected_generation=member(params,"expected_generation") ?
                    unsigned_integer(params,"expected_generation") : impl_->measurement_data_points.generation;
                if (method=="select_all_measurement_data_points")
                    operation.operation=MeasurementDataPointOperation::select_all;
                else {
                    operation.preset.id=text(params,"id");
                    if (method=="define_measurement_data_point_preset") {
                        operation.operation=MeasurementDataPointOperation::define;
                        operation.preset.name=text(params,"name");
                        operation.preset.points=sequence_ids(params,"points");
                    } else if (method=="delete_measurement_data_point_preset")
                        operation.operation=MeasurementDataPointOperation::erase;
                    else operation.operation=MeasurementDataPointOperation::select;
                }
                if (const auto updated=execute_measurement_data_points(impl_->measurement_data_points,operation);!updated)
                    return failure(updated.error());
            }
            return Value(Object{{"ok",Value(true)},
                {"result",measurement_data_point_catalog_value(impl_->measurement_data_points)}});
        }
        if (method=="measurement_scale_catalog" || method=="define_measurement_scale" ||
            method=="delete_measurement_scale") {
            if (method!="measurement_scale_catalog") {
                MeasurementScaleRequest operation;
                operation.expected_generation=member(params,"expected_generation") ?
                    unsigned_integer(params,"expected_generation") : impl_->measurement_scales.generation;
                operation.preset.id=text(params,"id");
                if (method=="define_measurement_scale") {
                    operation.operation=MeasurementScaleOperation::define;
                    operation.preset.name=text(params,"name");
                    operation.preset.scale={number(params,"pixel_length"),number(params,"logical_length"),text(params,"logical_unit")};
                } else operation.operation=MeasurementScaleOperation::erase;
                if (const auto updated=execute_measurement_scale(impl_->measurement_scales,operation);!updated)
                    return failure(updated.error());
            }
            return Value(Object{{"ok",Value(true)},{"result",measurement_scale_catalog_value(impl_->measurement_scales)}});
        }
        if (method=="apply_measurement_scale") {
            if (!impl_->artwork || impl_->artwork->recovery().empty()) return failure("Open a document before editing");
            if (member(params,"expected_generation") &&
                unsigned_integer(params,"expected_generation")!=impl_->measurement_scales.generation)
                return failure("The measurement scale list changed; request the operation again");
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=impl_->artwork->revision())
                return failure("The document revision is stale");
            const auto id=text(params,"id");
            const auto preset=std::ranges::find(impl_->measurement_scales.entries,id,&MeasurementScalePreset::id);
            if (preset==impl_->measurement_scales.entries.end()) return failure("The measurement scale preset does not exist");
            if (!impl_->artwork->set_measurement_scale(preset->scale)) return failure(impl_->artwork->error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
        if (method == "apply_pixel_ratio") {
            if (!impl_->artwork || impl_->artwork->recovery().empty())
                return failure("Open a document before editing");
            const auto id = text(params,"id");
            const auto item = std::ranges::find(impl_->pixel_ratios.entries,id,&PixelRatioEntry::id);
            if (item == impl_->pixel_ratios.entries.end()) return failure("The pixel ratio preset does not exist");
            if (member(params,"expected_generation") &&
                unsigned_integer(params,"expected_generation") != impl_->pixel_ratios.generation)
                return failure("The pixel ratio list changed; request the operation again");
            if (!impl_->artwork->set_pixel_aspect_ratio({item->numerator,item->denominator}))
                return failure(impl_->artwork->error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
        if (method=="open" || method=="open_as" || method=="create_document" || method=="duplicate_document" || method=="split_scanned_photos" || method=="document_state" ||
            method=="activate_document" || method=="close_document" || method=="close_all_documents" ||
            method=="close_other_documents" || method=="decide_document_close" ||
            method=="restore_recent_documents" || method=="save") {
            WorkspaceRequest operation;
            if(method=="open" || method=="open_as" || method=="create_document" || method=="duplicate_document" || method=="split_scanned_photos") {
                if(impl_->next_document_id==std::numeric_limits<std::uint64_t>::max())
                    return failure("Document identity space is exhausted");
                operation.id="document-"+std::to_string(++impl_->next_document_id);
                if(method=="open" || method=="open_as") {
                    operation.operation=method=="open_as" ? WorkspaceOperation::open_as : WorkspaceOperation::open;
                    operation.path=std::filesystem::absolute(native_path(text(params,"path")));
                    if(method=="open_as") operation.format=text(params,"format");
                } else if(method=="split_scanned_photos") {
                    WorkspaceRequest sync;sync.operation=WorkspaceOperation::synchronize;
                    auto current=execute_document_workspace(impl_->workspace,sync);
                    if(!current.error.empty()) return failure(current.error);
                    operation.operation=WorkspaceOperation::split_scanned_photos;
                    operation.source_id=member(params,"document_id") ? text(params,"document_id") : current.session.active;
                    const auto source=std::ranges::find(current.session.documents,operation.source_id,&ii::document::Document::id);
                    if(source==current.session.documents.end()) return failure("The scan source is not open");
                    operation.display_name=text(params,"name");
                    operation.expected_revision=member(params,"expected_revision") ? unsigned_integer(params,"expected_revision") : source->revision;
                    const auto frame=unsigned_integer(params,"frame");
                    if(frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid scan frame");
                    operation.frame=static_cast<iiSharedCanvas::FrameIndex>(frame);
                    const auto size=[&](std::string_view key) {
                        const auto value=unsigned_integer(params,key);
                        if(value>std::numeric_limits<std::size_t>::max()) throw std::invalid_argument("Scan work limit exceeds the platform range");
                        return static_cast<std::size_t>(value);
                    };
                    operation.scanned_photo_limits={number(params,"background_tolerance"),number(params,"minimum_rectangularity"),
                        size("minimum_component_pixels"),size("maximum_pixels"),size("maximum_photos"),
                        size("maximum_boundary_points"),size("maximum_geometry_comparisons"),size("maximum_output_pixels"),
                        unsigned_integer(params,"maximum_render_bytes")};
                } else if(method=="duplicate_document") {
                    WorkspaceRequest sync;sync.operation=WorkspaceOperation::synchronize;
                    auto current=execute_document_workspace(impl_->workspace,sync);
                    if(!current.error.empty()) return failure(current.error);
                    operation.operation=WorkspaceOperation::duplicate;
                    operation.source_id=member(params,"document_id") ? text(params,"document_id") : current.session.active;
                    const auto source=std::ranges::find(current.session.documents,operation.source_id,&ii::document::Document::id);
                    if(source==current.session.documents.end()) return failure("The source document is not open");
                    operation.display_name=text(params,"name");
                    operation.expected_revision=member(params,"expected_revision") ? unsigned_integer(params,"expected_revision") : source->revision;
                    if(member(params,"merge_visible")) operation.merge_visible=boolean(params,"merge_visible");
                } else {
                    const auto width=unsigned_integer(params,"width"),height=unsigned_integer(params,"height");
                    if(!width || !height || width>std::numeric_limits<int>::max() || height>std::numeric_limits<int>::max())
                        return failure("Invalid document dimensions");
                    operation.operation=WorkspaceOperation::create;
                    operation.width=static_cast<int>(width);operation.height=static_cast<int>(height);
                }
            } else if(method=="document_state") operation.operation=WorkspaceOperation::synchronize;
            else if(method=="activate_document") {
                operation.operation=WorkspaceOperation::activate;operation.id=text(params,"document_id");
            } else if(method=="close_document") {
                operation.operation=WorkspaceOperation::close;operation.id=text(params,"document_id");
            } else if(method=="close_all_documents") operation.operation=WorkspaceOperation::close_all;
            else if(method=="close_other_documents") operation.operation=WorkspaceOperation::close_others;
            else if(method=="decide_document_close") {
                operation.operation=WorkspaceOperation::decide;operation.token=unsigned_integer(params,"token");
                const auto decision=text(params,"decision");
                if(decision=="save") operation.decision=ii::document::Decision::save;
                else if(decision=="discard") operation.decision=ii::document::Decision::discard;
                else if(decision=="cancel") operation.decision=ii::document::Decision::cancel;
                else return failure("Unknown close decision");
            } else if(method=="restore_recent_documents") {
                operation.operation=WorkspaceOperation::restore_recent;
                const auto* item=member(params,"paths");
                const auto paths=item ? item->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
                if(!paths) return failure("Recent paths must be an array");
                for(const auto& value:paths->get()) {
                    const auto path=value.get<std::string>();
                    if(!path) return failure("Recent paths must be text");
                    operation.recent.push_back(path->get());
                }
            } else {
                WorkspaceRequest sync;sync.operation=WorkspaceOperation::synchronize;
                auto state=execute_document_workspace(impl_->workspace,sync);
                if(!state.error.empty()) return failure(state.error);
                operation.operation=WorkspaceOperation::save;
                operation.id=member(params,"document_id") ? text(params,"document_id") : state.session.active;
                const auto metadata=std::ranges::find(state.session.documents,operation.id,&ii::document::Document::id);
                if(metadata==state.session.documents.end()) return failure("The document is not open");
                if(member(params,"path")) operation.path=std::filesystem::absolute(native_path(text(params,"path")));
                if(member(params,"token")) operation.token=unsigned_integer(params,"token");
                operation.expected_revision=member(params,"expected_revision") ? unsigned_integer(params,"expected_revision") :
                    (operation.token && state.session.effect.token==operation.token ? state.session.effect.revision : metadata->revision);
                if(member(params,"allow_replace")) operation.allow_replace=boolean(params,"allow_replace");
                if(member(params,"replacement_digest")) operation.replacement_digest=text(params,"replacement_digest");
            }
            auto result=execute_document_workspace(impl_->workspace,operation);
            // Keep closed owners alive in result until the active borrow moves.
            impl_->bind_active();
            if(!result.error.empty()) return failure(result.error);
            if(!successful_document_status(result.session.status))
                return failure("Document request " + std::string(document_status(result.session.status)));
            if(method=="open" || method=="open_as" || (method=="save" && operation.token==0)) {
                auto state=impl_->state();
                if (!result.warnings.empty()) {
                    const auto object=state.get<Object>();
                    if (!object) return failure("Cannot encode document import warnings");
                    auto value=object->get(); Value::Array warnings;
                    for (auto& warning:result.warnings) warnings.emplace_back(std::move(warning));
                    value.insert_or_assign("warnings",Value(std::move(warnings)));
                    state=Value(std::move(value));
                }
                return Value(Object{{"ok",Value(true)},{"result",std::move(state)}});
            }
            return Value(Object{{"ok",Value(true)},{"result",document_value(result.session,impl_->workspace)}});
        }
#endif
        auto& art = *impl_->artwork;
        const PixelSelectionIdentity selection_before{art.selection_mask_handle(), art.tiled_selection_handle()};
        if (method != "open" && method != "state" && art.recovery().empty())
            return failure("Open a document before editing");
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (method=="document_notes") {
            Value::Array notes;notes.reserve(art.document().notes.size());
            for (const auto &note:art.document().notes)
                notes.emplace_back(Object{{"id",Value(note.id)},{"text",Value(note.text)},{"author",Value(note.author)},
                    {"x",Value(note.x)},{"y",Value(note.y)},
                    {"color_argb",note.iconArgb ? Value(std::uint64_t(*note.iconArgb)) : Value(nullptr)}});
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{{"notes",Value(std::move(notes))},
                {"revision",Value(art.revision())},{"history_generation",Value(art.history_generation())}})}});
        }
        if (method=="count_groups") {
            Value::Array groups;groups.reserve(art.document().countGroups.size());
            for (const auto &group:art.document().countGroups) {
                Value::Array markers;markers.reserve(group.markers.size());
                for (const auto &marker:group.markers)
                    markers.emplace_back(Object{{"id",Value(marker.id)},{"x",Value(marker.x)},{"y",Value(marker.y)}});
                groups.emplace_back(Object{{"id",Value(group.id)},{"name",Value(group.name)},
                    {"color_argb",Value(std::uint64_t(group.colorArgb))},{"marker_size",Value(std::uint64_t(group.markerSize))},
                    {"label_size",Value(std::uint64_t(group.labelSize))},{"visible",Value(group.visible)},
                    {"markers",Value(std::move(markers))}});
            }
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{{"groups",Value(std::move(groups))},
                {"revision",Value(art.revision())},{"history_generation",Value(art.history_generation())}})}});
        }
        if (method=="set_count_groups") {
            const auto revision=art.revision(),generation=art.history_generation();
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=revision) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=generation))
                return failure("The document or history changed; request the count edit again");
            const auto *field=member(params,"groups");
            const auto input=field ? field->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
            const iiSharedCanvas::SerializationLimits limits;
            if (!input || input->get().size()>limits.maximumDocumentCountGroups) return failure("Invalid count groups");
            std::vector<iiSharedCanvas::DocumentCountGroup> groups;groups.reserve(input->get().size());std::size_t total=0;
            for (const auto &entry:input->get()) {
                const auto color=unsigned_integer(entry,"color_argb"),marker_size=unsigned_integer(entry,"marker_size"),
                           label_size=unsigned_integer(entry,"label_size");
                if (color<0xff000000ULL || color>0xffffffffULL || marker_size<1 || marker_size>10 || label_size<8 || label_size>72)
                    return failure("Invalid count presentation");
                const auto *marker_field=member(entry,"markers");
                const auto markers=marker_field ? marker_field->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
                if (!markers || markers->get().size()>limits.maximumDocumentCountMarkers-total)
                    return failure("Invalid count marker collection");
                total+=markers->get().size();
                iiSharedCanvas::DocumentCountGroup group{text(entry,"id"),text(entry,"name"),std::uint32_t(color),
                    std::uint8_t(marker_size),std::uint8_t(label_size),boolean(entry,"visible"),{}};
                group.markers.reserve(markers->get().size());
                for (const auto &marker:markers->get())
                    group.markers.push_back({text(marker,"id"),number(marker,"x"),number(marker,"y")});
                groups.push_back(std::move(group));
            }
            if (!art.set_document_count_groups(std::move(groups),revision,generation)) return failure(art.error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
        if (method=="import_document_notes") {
            const auto revision=art.revision(),generation=art.history_generation();
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=revision) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=generation))
                return failure("The document or history changed; request the note import again");
            if (art.stroke_active()) return failure("Finish the current interaction before importing notes");
            const auto path=native_path(text(params,"path"));
            if (!path.is_absolute()) return failure("The note source path must be absolute");
            auto limits=ii::document::pdf::TextNoteLimits{};
            limits.maximumInputBytes=std::min(limits.maximumInputBytes,art.history_budget());
            limits.maximumTextBytes=std::min(limits.maximumTextBytes,art.history_budget());
            limits.maximumNotes=std::min<std::size_t>(limits.maximumNotes,iiSharedCanvas::SerializationLimits{}.maximumDocumentNotes);
            if (member(params,"maximum_input_bytes")) {
                const auto requested=unsigned_integer(params,"maximum_input_bytes");
                if (!requested || requested>limits.maximumInputBytes) return failure("Invalid note input budget");
                limits.maximumInputBytes=std::size_t(requested);
            }
            if (member(params,"maximum_notes")) {
                const auto requested=unsigned_integer(params,"maximum_notes");
                if (!requested || requested>limits.maximumNotes) return failure("Invalid note count budget");
                limits.maximumNotes=std::size_t(requested);
            }
            const auto bytes=iiFileProvider::native::File::read(path,limits.maximumInputBytes);
            const auto input=std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes.data()),bytes.size());
            auto source=ii::document::pdf::readTextNotes(input,limits);
            if (!source) return failure(source.error().message);
            auto plan=plan_imported_document_notes(*source,note_import_canvas(art.document()),limits.maximumNotes);
            if (!plan) return failure(plan.error());
            const auto count=plan->size();
            if (!art.append_document_notes(std::move(*plan),revision,generation,limits.maximumNotes)) return failure(art.error());
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{{"imported",Value(std::uint64_t(count))},
                {"state",impl_->state()}})}});
        }
#endif
        // Operations below which consume the flattened layer selection must
        // not silently reinterpret a mixed logical group/layer selection.
        // Explicit-ID, document-wide, view, selection and link methods remain
        // callable while that selection exists.
        constexpr std::string_view individualMethods[]={
            "combine_shapes","merge_down","merge_layers","auto_adjust","sharpen",
            "render_clouds","defringe_layer","adjust_image","raster_filter","layer_css","layer_svg",
            "create_layer_mask","set_layer_mask_enabled","remove_layer_mask","apply_layer_mask",
            "create_mask_from_transparency","create_vector_mask","create_vector_mask_from_work_path",
            "set_vector_mask_enabled","remove_vector_mask","copy_layer_style","paste_layer_style",
            "clear_layer_style","set_clipping_mask","clear_pixels","cut_pixels","paint_layer_mask",
            "rasterize_vector_mask","rasterize_video","rasterize_shape","new_layer_based_slice",
            "replace_video_footage","edit_video_frame"};
        if (std::ranges::find(individualMethods,method)!=std::end(individualMethods)) {
            const auto nodes=art.selected_layer_nodes();
            if (nodes.size()>1 && std::ranges::any_of(nodes,[&](const auto& id) {
                    return art.document().relations.groups.find(id)!=nullptr;
                })) return failure("Select individual layers or a single group for this command");
        }
#if CONGREGATION_SCRIPT_ENGINE
        if (method=="run_script") {
            if (art.group_mask_selected()) return failure("Select group content before running a script");
            const auto revision=art.revision(),generation=art.history_generation();
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=revision) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=generation))
                return failure("The script document or selection is stale");
            const auto root=native_path(text(params,"resource_directory"));
            if (!root.is_absolute()) return failure("The script resource directory must be absolute");
            const auto policy_bytes=iiFileProvider::native::File::read(root/"script-policy.json",64U*1024U);
            const auto policy=parse_script_limits(policy_bytes);if (!policy) return failure(policy.error());
            const auto source=text(params,"source");
            const auto snapshot=art.snapshot();
            if (snapshot.empty() || snapshot.size()>art.history_budget()) return failure("The document exceeds the script snapshot budget");
            AgentScriptSelection selection{art.selected_layers(),art.selected(),art.layer_mask_selected(),
                                             art.selection_mask_handle(),art.tiled_selection_handle(),
                                             art.selected_layer_nodes(),art.active_layer_node()};
            MaskAgentSession isolated(impl_->temporary.path());
            const auto initialized=isolated.begin_script(snapshot,selection);if (!initialized) return failure(initialized.error());
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(policy->timeout_milliseconds);
            const auto executed=run_document_script({source,"agent-script.js",*policy,
                [&](const Value& command){return isolated.invoke(command);},
                [deadline]{return std::chrono::steady_clock::now()>=deadline;}});
            if (!executed) return failure(executed.error());
            auto output=isolated.finish_script(art.history_budget());if (!output) return failure(output.error());
            if (!art.publish_script_result(std::move(output->document),std::move(output->selection.layers),
                std::move(output->selection.active),output->selection.layer_mask,std::move(output->selection.dense),
                std::move(output->selection.tiled),revision,generation,std::move(output->selection.nodes),
                std::move(output->selection.active_node))) return failure(art.error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
#endif
#if CONGREGATION_LAYER_SLICE_API
        if (method=="delete_empty_layers") {
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision())
                return failure("The document revision is stale");
            if (!art.delete_empty_layers(empty_layer_cleanup_limits(art.history_budget()))) return failure(art.error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
        if (method=="flatten_layer_appearance") {
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision())
                return failure("The document revision is stale");
            const auto mode=text(params,"kind");
            if (mode!="masks" && mode!="effects") return failure("Appearance kind must be masks or effects");
            const auto kind=mode=="masks" ? iiSharedCanvas::AppearanceBakeKind::Masks : iiSharedCanvas::AppearanceBakeKind::Effects;
            const auto skipped=art.flatten_layer_appearance(kind,appearance_bake_limits(art.history_budget()));
            if (!skipped) return failure(art.error());
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"skipped_locked",Value(std::uint64_t(*skipped))},{"state",impl_->state()}})}});
        }
        if (method=="dynamic_video_footage") {
            const auto* layer=iiSharedCanvas::findDynamicBitmapLayer(art.document(),text(params,"layer_id"));
            if (!layer) return failure("Dynamic video layer not found");
            if (!layer->sourceFootage) return Value(Object{{"ok",Value(true)},{"result",Value(nullptr)}});
            Value::Array frames;frames.reserve(layer->sourceFootage->frames.size());
            for (const auto& id:layer->sourceFootage->frames) frames.emplace_back(id);
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"frame_rate",Value(Value::Array{Value(std::uint64_t(layer->sourceFootage->frameRate.numerator)),
                    Value(std::uint64_t(layer->sourceFootage->frameRate.denominator))})},
                {"frames",Value(std::move(frames))}})}});
        }
        if (method=="measurement_scale")
            return Value(Object{{"ok",Value(true)},{"result",measurement_scale_value(art.document().measurementScale)}});
        if (method=="measure_pixels") {
            const auto area=member(params,"area") ? boolean(params,"area") : false;
            const auto measured=iiSharedCanvas::calibratedMeasurement(art.document().measurementScale,number(params,"pixels"),area);
            if (!measured) return failure("The measurement cannot be represented");
            const auto unit=art.document().measurementScale ? art.document().measurementScale->logicalUnit : "pixel";
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{{"value",Value(*measured)},
                {"unit",Value(std::string(unit))},{"area",Value(area)}})}});
        }
        if (method=="set_measurement_scale") {
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision())
                return failure("The document revision is stale");
            const auto defaults=member(params,"default") ? boolean(params,"default") : false;
            std::optional<iiSharedCanvas::DocumentMeasurementScale> scale;
            if (defaults) {
                if (member(params,"pixel_length") || member(params,"logical_length") || member(params,"logical_unit"))
                    return failure("Default calibration does not accept custom values");
            } else scale=iiSharedCanvas::DocumentMeasurementScale{
                number(params,"pixel_length"),number(params,"logical_length"),text(params,"logical_unit")};
            if (!art.set_measurement_scale(std::move(scale))) return failure(art.error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
#endif
        if (method == "rasterize_vector_mask") {
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document revision is stale");
            if (!art.rasterize_selected_vector_masks()) return failure(art.error());
            return Value(Object{{"ok", Value(true)}, {"result", impl_->state()}});
        }
        if (method == "rasterize_video") {
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document revision is stale");
            const auto frame = unsigned_integer(params, "frame");
            if (frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max())
                throw std::invalid_argument("The frame exceeds the document index range");
            if (!art.rasterize_selected_videos(static_cast<iiSharedCanvas::FrameIndex>(frame))) return failure(art.error());
            return Value(Object{{"ok", Value(true)}, {"result", impl_->state()}});
        }
        if (method == "rasterize_shape") {
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document revision is stale");
            if (!art.rasterize_selected_shapes()) return failure(art.error());
            return Value(Object{{"ok", Value(true)}, {"result", impl_->state()}});
        }
#if defined(IISHAREDCANVAS_TEXT_LAYER_API) && CONGREGATION_LAYER_SLICE_API
        if (method=="text_layer_info") {
            const auto* layer=findLayer(art.document(),art.selected());
            const auto* source=layer ? staticLayerSource(*layer) : nullptr;
            const auto* raster=source ? findRasterAsset(art.document(),source->assetId) : nullptr;
            if (!raster || !raster->textSource) return failure("Select a text layer first");
            const auto& text=*raster->textSource;
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"layer_id",Value(art.selected())},{"asset_id",Value(raster->id)},
                {"text",Value(text.text)},{"font_family",Value(text.fontFamily)},
                {"font_size",Value(text.fontSize)},{"color_argb",Value(std::uint64_t(text.argb))},
                {"width",Value(std::uint64_t(raster->pixels.width))},{"height",Value(std::uint64_t(raster->pixels.height))},
                {"revision",Value(art.revision())}})}});
        }
        if (method=="text_layer") {
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision())
                return failure("The document revision is stale");
            const auto action=text(params,"action");
            if (action!="create" && action!="replace") return failure("Unknown text layer action");
            const auto width=unsigned_integer(params,"width"),height=unsigned_integer(params,"height");
            const auto maximum=unsigned_integer(params,"maximum_pixels"),color=unsigned_integer(params,"color_argb");
            if (!width || !height || width>std::numeric_limits<int>::max() || height>std::numeric_limits<int>::max() ||
                !maximum || maximum>art.history_budget()/sizeof(std::uint32_t) || color>std::numeric_limits<std::uint32_t>::max())
                return failure("The text preview exceeds its caller or history budget");
            const auto* entry=member(params,"pixels_argb");
            const auto values=entry ? entry->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
            if (!values || width*height>maximum || values->get().size()!=width*height)
                return failure("The caller must supply a complete bounded text preview");
            RasterLayer pixels{static_cast<int>(width),static_cast<int>(height),{}};
            pixels.pixels.reserve(values->get().size());
            for (const auto& item:values->get()) {
                std::uint64_t pixel=std::numeric_limits<std::uint64_t>::max();
                if (auto value=item.get<std::uint64_t>()) pixel=value->get();
                else if (auto value=item.get<std::int64_t>();value && value->get()>=0) pixel=std::uint64_t(value->get());
                if (pixel>std::numeric_limits<std::uint32_t>::max()) return failure("Invalid text preview pixel");
                pixels.pixels.push_back(static_cast<std::uint32_t>(pixel));
            }
            iiSharedCanvas::TextRasterSource source{text(params,"text"),text(params,"font_family"),number(params,"font_size"),
                                    static_cast<std::uint32_t>(color)};
            const auto revision=art.revision();
            const auto label="Text: "+source.text;
            const bool result=action=="create"
                ? art.import_pixels(std::move(pixels),label,number(params,"x"),number(params,"y"),std::nullopt,std::move(source))
                : art.replace_text_layer(std::move(pixels),std::move(source),revision);
            if (!result) return failure(art.error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
#endif
        if (method=="rasterize_layer_content") {
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision())
                return failure("The document revision is stale");
            const auto frame=unsigned_integer(params,"frame");
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("The frame exceeds the document index range");
            const auto kind=text(params,"mode");
            if (kind!="selected" && kind!="all" && kind!="fill_content" && kind!="smart_object" && kind!="type")
                return failure("Unknown layer rasterization mode");
            const auto mode=kind=="all" ? LayerRasterizationMode::all :
                kind=="fill_content" ? LayerRasterizationMode::fill_content :
                kind=="smart_object" ? LayerRasterizationMode::smart_object :
                kind=="type" ? LayerRasterizationMode::type : LayerRasterizationMode::selected;
            if (!art.rasterize_layer_content(mode,static_cast<iiSharedCanvas::FrameIndex>(frame))) return failure(art.error());
            return Value(Object{{"ok",Value(true)},{"result",impl_->state()}});
        }
#if CONGREGATION_DESKTOP_DOCUMENTS
        if (method == "define_shape_preset" || method == "apply_shape_preset") {
            if (art.stroke_active()) return failure("Finish the current stroke before using a shape");
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document revision is stale");
            const auto generation = member(params, "expected_generation")
                ? unsigned_integer(params, "expected_generation") : impl_->shape_presets.generation;
            if (generation != impl_->shape_presets.generation)
                return failure("The shape catalog changed; request the operation again");
            const auto frame = unsigned_integer(params, "frame");
            if (frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("The shape frame is invalid");
            const auto id = text(params, "id");
            if (id.size() > 1024) return failure("The shape identity is too long");
            if (method == "apply_shape_preset") {
                const auto item = std::ranges::find_if(impl_->shape_presets.entries,
                    [&](const auto& entry) { return entry.id == id; });
                if (item == impl_->shape_presets.entries.end()) return failure("The shape preset does not exist");
                const auto color = unsigned_integer(params, "color");
                if (color > std::numeric_limits<std::uint32_t>::max()) return failure("The shape color is invalid");
                if (!art.insert_custom_shape(item->shape, {number(params, "x"), number(params, "y")},
                                             static_cast<std::uint32_t>(color), static_cast<iiSharedCanvas::FrameIndex>(frame)))
                    return failure(art.error());
                return Value(Object{{"ok", Value(true)}, {"result", impl_->state()}});
            }
            const auto name = text(params, "name");
            if (name.size() > 1024 || name.find_first_not_of(" \t\r\n") == std::string::npos)
                return failure("Enter a valid shape name");
            auto captured = capture_custom_shape({art.document(), art.selected(),
                static_cast<iiSharedCanvas::FrameIndex>(frame), CustomShapePresetLimits::paths,
                CustomShapePresetLimits::commands});
            if (!captured) return failure(captured.error());
            CustomShapePresetSessionRequest request;
            request.operation = CustomShapePresetSessionOperation::define;
            request.expected_generation = generation;
            request.entry = {id, name, std::move(*captured)};
            if (auto saved = execute_custom_shape_preset_session(impl_->shape_presets, request); !saved)
                return failure(saved.error());
            return Value(Object{{"ok", Value(true)}, {"result", shape_preset_value(impl_->shape_presets)}});
        }
        if (method == "define_pattern_preset" || method == "apply_pattern_preset") {
            if (art.stroke_active()) return failure("Finish the current stroke before using a pattern");
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document revision is stale");
            const auto generation = member(params, "expected_generation")
                ? unsigned_integer(params, "expected_generation") : impl_->pattern_presets.generation;
            if (generation != impl_->pattern_presets.generation)
                return failure("The pattern catalog changed; request the operation again");
            const auto frame = unsigned_integer(params, "frame");
            if (frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("The pattern frame is invalid");
            const auto id = text(params, "id");
            if (id.size() > 1024) return failure("The pattern identity is too long");
            if (method == "apply_pattern_preset") {
                const auto item = std::ranges::find_if(impl_->pattern_presets.entries,
                    [&](const auto& entry) { return entry.id == id; });
                if (item == impl_->pattern_presets.entries.end()) return failure("The pattern preset does not exist");
                if (!art.apply_pattern(item->tile, static_cast<iiSharedCanvas::FrameIndex>(frame), pattern_catalog_maximum_pixels))
                    return failure(art.error());
                return Value(Object{{"ok", Value(true)}, {"result", impl_->state()}});
            }
            const auto name = text(params, "name");
            if (name.size() > 1024 || name.find_first_not_of(" \t\r\n") == std::string::npos)
                return failure("Enter a valid pattern name");
            const auto dense = art.selection_mask_handle();
            const auto tiled = art.tiled_selection_handle();
            auto captured = capture_pattern({art.document(), dense.get(), tiled.get(),
                static_cast<iiSharedCanvas::FrameIndex>(frame), std::numeric_limits<std::uint32_t>::max(),
                pattern_catalog_maximum_pixels,
                dense || tiled ? std::nullopt : std::optional<iiSharedCanvas::CanvasRegion>{art.active_canvas_region()}});
            if (!captured) return failure(captured.error());
            PatternPresetSessionRequest request;
            request.operation = PatternPresetSessionOperation::define;
            request.expected_generation = generation;
            request.entry = {id, name, std::move(captured->tile)};
            if (auto saved = execute_pattern_preset_session(impl_->pattern_presets, request); !saved) return failure(saved.error());
            return Value(Object{{"ok", Value(true)}, {"result", pattern_preset_value(impl_->pattern_presets)}});
        }
        if (method == "define_brush_preset") {
            if (art.stroke_active()) return failure("Finish the current stroke before defining a brush");
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document revision is stale");
            const auto frame = unsigned_integer(params, "frame");
            if (frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("The brush frame is invalid");
            const auto dense = art.selection_mask_handle();
            const auto tiled = art.tiled_selection_handle();
            BrushPreset base;
            auto sampled = capture_sampled_brush({art.document(), dense.get(), tiled.get(),
                static_cast<iiSharedCanvas::FrameIndex>(frame), base, text(params, "name"), sampled_brush_tip_maximum, 64ULL * 1024 * 1024});
            if (!sampled) return failure(sampled.error());
            BrushPresetSessionRequest request;
            request.operation = BrushPresetSessionOperation::define;
            request.expected_generation = member(params, "expected_generation")
                ? unsigned_integer(params, "expected_generation") : impl_->brush_presets.generation;
            request.entry = {text(params, "id"), std::move(sampled->preset)};
            if (auto saved = execute_brush_preset_session(impl_->brush_presets, request); !saved) return failure(saved.error());
            return Value(Object{{"ok", Value(true)},
                {"result", brush_preset_value(impl_->brush_presets, impl_->active_sampled_brush_id)}});
        }
#endif
        bool success = true;
        std::vector<std::string> copy_warnings;
        std::string video_import_warning;
        std::optional<EditCommandResult> edit_result;
        // The owner supplies identity and revision guards before any edit.
        // GUI, JSON-line and MCP paths all enter the same typed operation.
        const auto run_edit = [&](EditCommand request, bool guarded = true) {
            if (guarded) {
                if (request.layer_id.empty() && member(params,"layer_id")) request.layer_id=text(params,"layer_id");
#if CONGREGATION_DESKTOP_DOCUMENTS
                if (member(params,"document_id") &&
                    (impl_->workspace.active_index >= impl_->workspace.documents.size() ||
                     text(params,"document_id") != impl_->workspace.documents[impl_->workspace.active_index].id)) {
                    edit_result = EditCommandResult{.error="The active document changed"};
                    return false;
                }
#else
                if (member(params,"document_id")) {
                    edit_result = EditCommandResult{.error="Document identities are unavailable in this build"};
                    return false;
                }
#endif
                if (member(params,"expected_revision")) request.expected_revision=unsigned_integer(params,"expected_revision");
                if (member(params,"expected_generation")) request.expected_generation=unsigned_integer(params,"expected_generation");
            }
            edit_result=execute_edit_command(art,request);
            return edit_result->ok;
        };
#if !CONGREGATION_DESKTOP_DOCUMENTS
        if (method == "open") {
            if (!art.recovery().empty() && art.revision() != impl_->saved_revision)
                return failure("Save the current agent document before opening another");
            const auto path = native_path(text(params, "path"));
            const auto before = digest(path);
            auto next = std::make_unique<Artwork>(impl_->temporary.path());
            if (!next->open(path)) return failure(next->error());
            const auto after = digest(path);
            if (before != after) return failure("The source changed while it was opened");
            impl_->saved_path = std::filesystem::weakly_canonical(path);
            impl_->saved_digest = after;
            impl_->saved_revision = next->revision();
            impl_->artwork = std::move(next);
            auto* owner = impl_.get();
            impl_->artwork->pixel_selection_applied = [owner] { owner->selection_edges_visible = true; };
            impl_->layer_isolation = false;
            impl_->pattern_preview = false;
#if CONGREGATION_LAYER_NAME_FILTER
            impl_->layer_name_query.reset();
#endif
        } else
#endif
        if (method == "add_layer") {
            // A typed layer without a name uses the same type-specific label
            // as the GUI's layer menu; the untyped shortcut keeps its legacy name.
            const auto name=member(params,"name") ? text(params,"name") :
                            (member(params,"type") ? std::string{} : std::string("Paint layer"));
            const auto type=member(params,"type") ? text(params,"type") : std::string("raster");
            const auto option=std::ranges::find(layer_creation_options,type,&NewLayerOption::id);
            if (option==layer_creation_options.end() || option->source!=LayerSourceRequirement::none)
                return failure("The requested layer type needs a source or is unknown");
            success=run_edit({.operation=EditOperation::add_layer,.name=name,.layer_type=option->type});
        } else if (method == "duplicate_layer" || method == "delete_layer") {
            const auto id=text(params,"layer_id");
            success=run_edit({.operation=method=="duplicate_layer" ? EditOperation::duplicate_layer : EditOperation::delete_layer,
                              .layer_id=id});
        } else if (method == "paint_stroke") {
            // Validate the complete caller-owned sample sequence before editing.
            // It is not retained as a replay path by the document or engine.
            if (art.stroke_active() || art.layer_mask_selected() || art.group_mask_selected())
                return failure("Select an idle raster layer before painting");
            const auto id=text(params,"layer_id");
            const auto frame=member(params,"frame") ? unsigned_integer(params,"frame") : 0;
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid brush frame");
            const auto* brush_value=member(params,"brush");
            if (!brush_value || !brush_value->get<Object>()) return failure("Invalid brush settings");
            iiSharedCanvas::BitmapBrush brush;
            brush.size=number(*brush_value,"size");
            const auto color=unsigned_integer(*brush_value,"argb");
            if (brush.size<=0 || brush.size>brush_size_maximum || color>std::numeric_limits<std::uint32_t>::max())
                return failure("Invalid brush size or color");
            brush.argb=static_cast<std::uint32_t>(color);
            if (member(params,"use_selected_preset") && boolean(params,"use_selected_preset")) {
#if CONGREGATION_DESKTOP_DOCUMENTS
                if (!impl_->active_sampled_brush) return failure("Select a sampled brush preset first");
                BrushState current;
                current.dynamics.pressureToSize=1.0;
                current.dynamics.pressureToFlow=1.0;
                current.dynamics.pressureToOpacity=1.0;
                current.dynamics.pressureToOpacityEnabled=brush.pressureToOpacityEnabled;
                auto selected=apply_sampled_brush_tip(current,*impl_->active_sampled_brush);
                if (!selected) return failure(selected.error());
                brush.engineState=std::move(*selected);
#else
                return failure("Sampled brush presets are unavailable in this build");
#endif
            }
            if (member(*brush_value,"opacity")) brush.opacity=number(*brush_value,"opacity");
            if (member(*brush_value,"flow")) brush.flow=number(*brush_value,"flow");
            if (member(*brush_value,"hardness")) brush.hardness=number(*brush_value,"hardness");
            if (member(*brush_value,"spacing_ratio")) brush.spacingRatio=number(*brush_value,"spacing_ratio");
            if (member(*brush_value,"eraser")) brush.eraser=boolean(*brush_value,"eraser");
            const auto unit=[](double v) { return std::isfinite(v) && v>=0 && v<=1; };
            if (!unit(brush.opacity) || !unit(brush.flow) || !unit(brush.hardness) ||
                !std::isfinite(brush.spacingRatio) || brush.spacingRatio<=0)
                return failure("Invalid brush properties");
            const auto* field=member(params,"samples");
            const auto samples=field ? field->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
            if (!samples || samples->get().size()<2 || samples->get().size()>4096)
                return failure("A brush stroke needs between 2 and 4096 samples");
            const auto point=[](const Value& input) {
                StrokePoint value;
                value.position={number(input,"x"),number(input,"y")};
                value.time=number(input,"time"); value.pressure=number(input,"pressure");
                if (value.pressure<0 || value.pressure>1) throw std::invalid_argument("Invalid brush pressure");
                if (member(input,"tilt_x")) value.tiltX=number(input,"tilt_x");
                if (member(input,"tilt_y")) value.tiltY=number(input,"tilt_y");
                if (member(input,"rotation")) value.rotationRadians=number(input,"rotation");
                if (member(input,"tangential_pressure")) value.tangentialPressure=number(input,"tangential_pressure");
                return value;
            };
            double previous=-std::numeric_limits<double>::infinity();
            for (const auto& sample:samples->get()) {
                const auto checked=point(sample);
                if (checked.time<previous) return failure("Brush sample times must be monotonic");
                previous=checked.time;
            }
            const auto& values=samples->get();
            success=run_edit({.operation=EditOperation::stroke_begin,.layer_id=id,
                .frame=static_cast<iiSharedCanvas::FrameIndex>(frame),.point=point(values.front()),.brush=brush});
            if (success) {
                for (std::size_t index=1;index+1<values.size() && success;++index)
                    success=run_edit({.operation=EditOperation::stroke_extend,.layer_id=id,.point=point(values[index])},false);
                if (success)
                    success=run_edit({.operation=EditOperation::stroke_end,.layer_id=id,.point=point(values.back())},false);
                if (!success) {
                    const auto original=edit_result;
                    (void)execute_edit_command(art,{.operation=EditOperation::stroke_cancel});
                    edit_result=original;
                }
            }
        } else if (method == "state") {
            // State inspection has no side effects.
        } else if (method == "revert") {
            success = art.revert_to_saved();
        } else if (method == "set_view_flipped") {
            impl_->view_flipped = boolean(params, "flipped");
        } else if (method == "set_pattern_preview") {
            const bool enabled=boolean(params,"enabled");
            const auto& document=art.document();
            if (enabled && (art.recovery().empty() || document.canvasMode!=iiSharedCanvas::CanvasMode::Finite ||
                !document.artboards.empty() || document.extent.width<=0 || document.extent.height<=0))
                return failure("Pattern Preview requires an open finite canvas without artboards");
            if (art.stroke_active()) return failure("Finish the current stroke first");
            impl_->pattern_preview=enabled;
        } else if (method == "render_pattern_preview") {
            if (!impl_->pattern_preview || art.stroke_active()) return failure("Enable Pattern Preview on an idle document first");
            const auto& document=art.document();
            if (document.canvasMode!=iiSharedCanvas::CanvasMode::Finite || !document.artboards.empty() ||
                document.extent.width<=0 || document.extent.height<=0) return failure("The pattern canvas is unavailable");
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision())
                return failure("The document revision changed");
            const auto width=unsigned_integer(params,"width"),height=unsigned_integer(params,"height");
            const auto frame=unsigned_integer(params,"frame"),maximum=unsigned_integer(params,"maximum_source_pixels");
            const auto ox=number(params,"origin_x"),oy=number(params,"origin_y");
            const auto sx=number(params,"scale_x"),sy=number(params,"scale_y");
            if (!width || !height || width>99968 || height>99968/width || !maximum || maximum>16777216 ||
                frame>=document.timeline.frameCount || sx<=0 || sy<=0 ||
                std::uint64_t(document.extent.width)*document.extent.height>maximum)
                return failure("Pattern preview dimensions, frame or work budget are invalid");
            const auto rendered=iiSharedCanvas::renderFrame(document,static_cast<iiSharedCanvas::FrameIndex>(frame));
            if (!rendered.ok() || rendered.pixels.width!=document.extent.width || rendered.pixels.height!=document.extent.height ||
                rendered.pixels.pixels.size()!=std::uint64_t(document.extent.width)*document.extent.height)
                return failure(rendered.message.empty() ? "Cannot render the pattern source" : rendered.message);
            Value::Array pixels;pixels.reserve(std::size_t(width*height));
            for (std::uint64_t y=0;y<height;++y) for (std::uint64_t x=0;x<width;++x) {
                const auto px=periodic_coordinate(ox+(double(x)+.5)/sx,document.extent.width);
                const auto py=periodic_coordinate(oy+(double(y)+.5)/sy,document.extent.height);
                if (!px || !py) return failure("Pattern preview coordinates exceed the numeric range");
                const auto index=std::size_t(*py)*std::size_t(document.extent.width)+std::size_t(*px);
                pixels.emplace_back(std::uint64_t(rendered.pixels.pixels[index]));
            }
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{{"width",Value(width)},{"height",Value(height)},
                {"revision",Value(art.revision())},{"pixels_argb",Value(std::move(pixels))}})}});
        } else if (method == "paint_pattern_stroke") {
            if (!impl_->pattern_preview || art.stroke_active() || art.layer_mask_selected())
                return failure("Enable Pattern Preview and select an idle raster layer first");
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision())
                return failure("The document revision changed");
            const auto& document=art.document();
            const auto x1=number(params,"x1"),y1=number(params,"y1"),x2=number(params,"x2"),y2=number(params,"y2");
            const auto size=number(params,"size");const auto color=unsigned_integer(params,"argb");
            const auto frame=unsigned_integer(params,"frame");
            const auto x=periodic_coordinate(x1,document.extent.width),y=periodic_coordinate(y1,document.extent.height);
            if (!x || !y || size<=0 || color>std::numeric_limits<std::uint32_t>::max() || frame>=document.timeline.frameCount ||
                !std::isfinite(*x+x2-x1) || !std::isfinite(*y+y2-y1)) return failure("Invalid periodic stroke");
            iiSharedCanvas::BitmapBrush brush;brush.size=size;brush.argb=std::uint32_t(color);
            StrokePoint first;first.position={*x,*y};first.pressure=1;first.time=0;
            StrokePoint last=first;last.position={*x+x2-x1,*y+y2-y1};last.time=1./120;
            success=art.begin_input(first,brush,static_cast<iiSharedCanvas::FrameIndex>(frame),{},nullptr,false,true) &&
                art.end_input(last);
            if (!success) art.cancel();
        } else if (method == "set_pixel_aspect_correction") {
            impl_->pixel_aspect_correction = boolean(params, "enabled");
#if CONGREGATION_DESKTOP_DOCUMENTS
        } else if (method == "find_timeline_gap") {
            // The isolated session supplies all query data explicitly; only
            // the returned frame leaves this call and no document is changed.
            const auto position = unsigned_integer(params, "position");
            if (position > std::numeric_limits<iiSharedCanvas::FrameIndex>::max())
                return failure("The timeline position is invalid");
            const auto scope = text(params, "scope");
            const auto direction = text(params, "direction");
            if ((scope != "sequence" && scope != "tracks") || (direction != "next" && direction != "previous"))
                return failure("The timeline gap scope or direction is invalid");
            const auto tracks = scope == "tracks" ? layer_ids(params, "track_ids") : std::vector<std::string>{};
            const auto found = find_timeline_gap({art.document(), tracks, static_cast<iiSharedCanvas::FrameIndex>(position),
                scope == "tracks" ? TimelineGapScope::tracks : TimelineGapScope::sequence,
                direction == "next" ? TimelineGapDirection::next : TimelineGapDirection::previous,
                art.history_budget() / sizeof(iiSharedCanvas::TimelineVideoClip)});
            if (!found) return failure(found.error());
            const auto frame = *found ? Value(static_cast<std::uint64_t>(**found)) : Value(nullptr);
            return Value(Object{{"ok", Value(true)}, {"result", Value(Object{{"frame", frame}})}});
#endif
        } else if (method == "set_timeline_snap") {
            impl_->timeline_snap_enabled = boolean(params,"enabled");
        } else if (method == "snap_timeline_position") {
            const auto position=number(params,"position"), scale=number(params,"pixels_per_frame");
            const auto tolerance=number(params,"tolerance");
            const auto maximum=std::min<std::size_t>(art.history_budget()/sizeof(double),
                static_cast<std::size_t>(iiSharedCanvas::SerializationLimits{}.maximumTotalMotionKeyframes));
            const auto targets=project_timeline_snap_targets(art.document(),maximum);
            if (!targets) return failure(std::string(targets.error()));
            const auto snapped=resolve_timeline_snap({impl_->timeline_snap_enabled,position,scale,
                                                      tolerance,*targets,targets->size()});
            if (!snapped) return failure(std::string(snapped.error()));
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"position",Value(snapped->position)},{"matched",Value(snapped->matched)}})}});
        } else if (method == "set_snap_settings") {
            // Validate every field before publishing any preference.
            const bool slices=member(params,"slices") ? boolean(params,"slices") : false;
            const bool guides=member(params,"guides") ? boolean(params,"guides") : false;
#if CONGREGATION_LAYER_SLICE_API
            if (slices && (art.recovery().empty() || art.document().canvasMode!=iiSharedCanvas::CanvasMode::Finite))
                return failure("Slice targets require an open finite canvas");
            if (guides && art.recovery().empty()) return failure("Guide targets require an open document");
#else
            if (slices) return failure("Slice targets are unavailable");
            if (guides) return failure("Guide targets are unavailable");
#endif
            const CanvasSnapSettings settings{boolean(params, "enabled"), boolean(params, "grid"),
                                               boolean(params, "document_bounds"),
                                               member(params, "layers") ? boolean(params, "layers") : false,slices,guides};
            impl_->snap_settings = settings;
        } else if (method == "snap_to_all") {
            // Grid visibility belongs to this caller; the resulting window
            // preference and all selected targets remain session-local.
            const auto next = update_snap_settings({impl_->snap_settings, SnapSettingsAction::all,
                boolean(params, "grid_visible"),
#if CONGREGATION_LAYER_SLICE_API
                !art.recovery().empty() && art.document().canvasMode==iiSharedCanvas::CanvasMode::Finite,
                !art.recovery().empty()
#else
                false, false
#endif
                });
            if (!next) return failure(std::string(next.error()));
            impl_->snap_settings = *next;
        } else if (method == "snap_position") {
            const auto x = number(params, "x"), y = number(params, "y");
            const auto scale_x = number(params, "scale_x"), scale_y = number(params, "scale_y");
            const auto tolerance = number(params, "tolerance");
            const bool grid_visible = boolean(params, "grid_visible");
            if (scale_x <= 0 || scale_y <= 0 || tolerance < 0) return failure("Invalid snap scale or tolerance");
            std::vector<double> target_x, target_y;
            if (impl_->snap_settings.document_bounds && art.document().canvasMode == iiSharedCanvas::CanvasMode::Finite) {
                const auto region = art.active_canvas_region();
                target_x = {double(region.origin.x), double(region.origin.x) + region.extent.width};
                target_y = {double(region.origin.y), double(region.origin.y) + region.extent.height};
            }
            std::vector<std::string> excluded;
            if (impl_->snap_settings.enabled && (impl_->snap_settings.layers || impl_->snap_settings.slices)) {
                if (const auto* entry = member(params, "excluded_layer_ids")) {
                    const auto items = entry->get<Value::Array>();
                    if (!items || items->get().size() > 4096) return failure("Invalid excluded layer identities");
                    for (const auto& item : items->get()) {
                        const auto id = item.get<std::string>();
                        if (!id || id->get().empty() || !iiSharedCanvas::findLayer(art.document(), id->get()))
                            return failure("An excluded layer does not exist");
                        excluded.push_back(id->get());
                    }
                    auto ordered = excluded;
                    std::sort(ordered.begin(), ordered.end());
                    if (std::adjacent_find(ordered.begin(), ordered.end()) != ordered.end())
                        return failure("Duplicate excluded layer identities");
                }
            }
            if (impl_->snap_settings.enabled && impl_->snap_settings.layers) {
                const auto frame = unsigned_integer(params, "frame");
                if (frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid snap frame");
                auto targets = collect_snap_layer_targets({art.document(), static_cast<iiSharedCanvas::FrameIndex>(frame),
                                                           excluded, 64ULL * 1024 * 1024, 4096,measure_artboard_snap_content});
                if (!targets) return failure(targets.error());
                target_x.insert(target_x.end(), targets->x.begin(), targets->x.end());
                target_y.insert(target_y.end(), targets->y.begin(), targets->y.end());
            }
#if CONGREGATION_LAYER_SLICE_API
            if (impl_->snap_settings.enabled && impl_->snap_settings.slices) {
                auto targets=collect_snap_slice_targets({art.document(),excluded,layer_slice_work_budget(art.history_budget())});
                if (!targets) return failure(targets.error());
                target_x.insert(target_x.end(),targets->x.begin(),targets->x.end());
                target_y.insert(target_y.end(),targets->y.begin(),targets->y.end());
            }
            if (impl_->snap_settings.enabled && impl_->snap_settings.guides) {
                const auto* layer=iiSharedCanvas::findLayer(art.document(),art.selected());
                const auto board=layer ? iiSharedCanvas::layerProperties(*layer).artboardId.value_or(std::string{}) : std::string{};
                auto targets=guide_snap_targets(art.document(),board,iiSharedCanvas::SerializationLimits{}.maximumGuides);
                if (!targets) return failure(targets.error());
                target_x.insert(target_x.end(),targets->x.begin(),targets->x.end());
                target_y.insert(target_y.end(),targets->y.begin(),targets->y.end());
            }
#endif
            std::optional<SnapGrid> grid_x, grid_y;
            if (impl_->snap_settings.enabled && impl_->snap_settings.grid && grid_visible) {
                grid_x = SnapGrid{0, number(params, "grid_interval_x")};
                grid_y = SnapGrid{0, number(params, "grid_interval_y")};
            }
            const std::array anchors_x{x}, anchors_y{y};
            const auto comparisons = target_x.size() + target_y.size() +
                std::size_t(grid_x.has_value()) + std::size_t(grid_y.has_value());
            const auto result = resolve_snap({impl_->snap_settings.enabled, false, tolerance, comparisons + 2,
                {anchors_x, target_x, grid_x, scale_x},
                {anchors_y, target_y, grid_y, scale_y}});
            if (!result) return failure(std::string(result.error()));
            if (!std::isfinite(x + result->x) || !std::isfinite(y + result->y))
                return failure("Snapped coordinates exceed numeric range");
            return Value(Object{{"ok", Value(true)}, {"result", Value(Object{
                {"x", Value(x + result->x)}, {"y", Value(y + result->y)},
                {"matched_x", Value(result->matched_x)}, {"matched_y", Value(result->matched_y)}})}});
        } else if (method == "set_pixel_aspect_ratio") {
            const auto numerator = positive_component(params, "numerator");
            const auto denominator = positive_component(params, "denominator");
            success = art.set_pixel_aspect_ratio({numerator, denominator});
        } else if (method == "set_selection_edges_visible") {
            impl_->selection_edges_visible = boolean(params, "visible");
            if (impl_->selection_edges_visible) impl_->extras_visible=true;
        } else if (method == "set_target_path_visible") {
            impl_->target_path_visible = boolean(params, "visible");
            if (impl_->target_path_visible) impl_->extras_visible=true;
        } else if (method == "set_extra_visibility") {
            const auto name=text(params,"name");
            const bool visible=boolean(params,"visible");
            auto* preference=name=="extras" ? &impl_->extras_visible :
                name=="layer_edges" ? &impl_->layer_edges_visible :
                name=="selection_edges" ? &impl_->selection_edges_visible :
                name=="target_path" ? &impl_->target_path_visible :
                name=="notes" ? &impl_->document_notes_visible :
                name=="artboard_names" ? &impl_->artboard_names_visible :
                name=="smart_guides" ? &impl_->smart_guides_visible :
                name=="count" ? &impl_->count_visible :
                name=="grid" ? &impl_->grid_visible : name=="pixel_grid" ? &impl_->pixel_grid_visible :
                name=="guides" ? &impl_->guides_visible : name=="canvas_guides" ? &impl_->canvas_guides_visible :
                name=="artboard_guides" ? &impl_->artboard_guides_visible :
                name=="slices" ? &impl_->slices_visible : nullptr;
            if (!preference) return failure("Unknown extra visibility preference");
            *preference=visible;
            if (visible && name!="extras") impl_->extras_visible=true;
            if (visible && (name=="canvas_guides" || name=="artboard_guides")) impl_->guides_visible=true;
            if (visible && name=="guides" && !impl_->canvas_guides_visible && !impl_->artboard_guides_visible)
                impl_->canvas_guides_visible=impl_->artboard_guides_visible=true;
        } else if (method == "set_all_extras") {
            const bool visible=boolean(params,"visible");
            impl_->extras_visible=impl_->layer_edges_visible=impl_->selection_edges_visible=
                impl_->target_path_visible=impl_->document_notes_visible=impl_->artboard_names_visible=
                impl_->smart_guides_visible=impl_->count_visible=impl_->grid_visible=impl_->pixel_grid_visible=
                impl_->guides_visible=impl_->canvas_guides_visible=impl_->artboard_guides_visible=
                impl_->slices_visible=visible;
        } else if (method == "set_layer_isolation") {
            const bool enabled = boolean(params, "enabled");
            if (enabled && !iiSharedCanvas::findLayer(art.document(), art.selected()))
                return failure("Select a layer before isolating layers");
#if CONGREGATION_LAYER_NAME_FILTER
            if (enabled) impl_->layer_name_query.reset();
#endif
            impl_->layer_isolation = enabled;
        } else if (method == "select_layers") {
            auto ids = layer_ids(params, "layer_ids");
            success = art.select_layers(std::move(ids), text(params, "active"));
        } else if (method == "select_layer_nodes") {
            auto ids = layer_ids(params, "node_ids");
            success = art.select_layer_nodes(std::move(ids), text(params, "active"));
        } else if (method == "import_video") {
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision()) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=art.history_generation()))
                return failure("The document or history changed; request video import again");
            const auto frame=unsigned_integer(params,"frame");
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid video frame");
            const auto path=text(params,"path");
            if (path.empty()) return failure("A video path is required");
            success=art.import_video(native_path(path),number(params,"x"),number(params,"y"),
                                     static_cast<iiSharedCanvas::FrameIndex>(frame),&video_import_warning);
        } else if (method == "import_image_sequence") {
            // The worker receives every file authority explicitly and checks
            // the caller's observed document generation before reading bytes.
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision()) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=art.history_generation()))
                return failure("The document or history changed; request image import again");
            const auto frame=unsigned_integer(params,"frame");
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid image sequence frame");
            const auto* item=member(params,"paths");
            const auto values=item ? item->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
            if (!values || values->get().empty() || values->get().size()>256) return failure("Choose between one and 256 image paths");
            std::vector<std::filesystem::path> paths;paths.reserve(values->get().size());
            for (const auto& value : values->get()) {
                const auto path=value.get<std::string>();
                if (!path || path->get().empty()) return failure("Image paths must be nonempty text");
                paths.push_back(native_path(path->get()));
            }
            success=art.import_image_sequence(std::move(paths),number(params,"x"),number(params,"y"),
                static_cast<iiSharedCanvas::FrameIndex>(frame),&video_import_warning);
        } else if (method == "edit_video_frame") {
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision()) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=art.history_generation()))
                return failure("The document or history changed; request the video frame edit again");
            const auto frame=unsigned_integer(params,"frame");
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid video frame");
            const auto name=text(params,"operation");
            const auto operation=name=="insert" ? std::optional{VideoFrameOperation::insert_blank} :
                name=="duplicate" ? std::optional{VideoFrameOperation::duplicate} :
                name=="delete" ? std::optional{VideoFrameOperation::remove} : std::nullopt;
            if (!operation) return failure("Unknown video frame operation");
            success=art.edit_video_frame(*operation,static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "new_blank_video_layer") {
            if ((member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision()) ||
                (member(params, "expected_generation") && unsigned_integer(params, "expected_generation") != art.history_generation()))
                return failure("The document or history changed; request the video layer again");
            const auto frame = unsigned_integer(params, "frame");
            if (frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max())
                return failure("The frame exceeds the document index range");
            success = art.add_blank_video_layer(static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "combine_shapes") {
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision()) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=art.history_generation()))
                return failure("The document or history changed; request the combination again");
            const auto name=text(params,"operation");
            const auto operation=name=="union" ? std::optional{iiSharedCanvas::ShapeBooleanOperation::Union} :
                name=="subtract" ? std::optional{iiSharedCanvas::ShapeBooleanOperation::Subtract} :
                name=="intersect" ? std::optional{iiSharedCanvas::ShapeBooleanOperation::Intersect} :
                name=="xor" ? std::optional{iiSharedCanvas::ShapeBooleanOperation::ExclusiveOr} : std::nullopt;
            if (!operation) return failure("Unknown Boolean shape operation");
            success=art.combine_selected_shapes(*operation);
        }
#if CONGREGATION_LAYER_SLICE_API
        else if (method=="replace_video_footage") {
            const auto revision=art.revision(),generation=art.history_generation();
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=revision) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=generation))
                return failure("The document or history changed; request video replacement again");
            const auto layer=art.selected();
            const auto* video=iiSharedCanvas::findVideoLayer(art.document(),layer);
            const auto* dynamic=iiSharedCanvas::findDynamicBitmapLayer(art.document(),layer);
            if ((!video && (!dynamic || dynamic->originalFrames.empty())) || art.selected_layers().size()!=1 || art.layer_mask_selected() || art.stroke_active() ||
                art.document().relations.locks.effective(art.document(),layer)!=iiSharedCanvas::LayerLock::None)
                return failure("Select one unlocked source video layer");
            const auto* item=member(params,"paths");
            const auto values=item ? item->get<Value::Array>() : std::unexpected(ii::json::ValueError{});
            if (!values || values->get().empty() || values->get().size()>256)
                return failure("Choose between one and 256 source paths");
            VideoReplacementRequest request;request.image_frame_rate=art.document().timeline.frameRate;
            request.paths.reserve(values->get().size());
            for (const auto& value:values->get()) {
                const auto path=value.get<std::string>();
                if (!path || path->get().empty()) return failure("Source paths must be nonempty text");
                request.paths.push_back(native_path(path->get()));
            }
            const auto allowance=art.history_budget()/2;
            request.video.limits.maxDecodedBytes=std::min<std::uint64_t>(request.video.limits.maxDecodedBytes,allowance);
            request.images.limits.maxDecodedBytes=std::min<std::uint64_t>(request.images.limits.maxDecodedBytes,allowance);
            auto prepared=prepare_video_replacement(std::move(request));
            if (!prepared) return failure(prepared.error());
            for (const auto& warning:prepared->warnings) {
                if (!video_import_warning.empty()) video_import_warning+="; ";
                video_import_warning+=warning;
            }
            success=art.publish_video_replacement(std::move(prepared->asset),layer,revision,generation);
        }
        else if (method=="paint_video_frame") {
            const auto revision=art.revision();
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=revision) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=art.history_generation()))
                return failure("The document or history changed; request the video stroke again");
            const auto* dynamic=iiSharedCanvas::findDynamicBitmapLayer(art.document(),art.selected());
            if ((!iiSharedCanvas::findVideoLayer(art.document(),art.selected()) &&
                 (!dynamic || dynamic->originalFrames.empty())) || art.selected_layers().size()!=1)
                return failure("Select one video layer with preserved originals");
            const auto frame=unsigned_integer(params,"frame"),color=unsigned_integer(params,"argb");
            const auto size=number(params,"size");
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max() ||
                color>std::numeric_limits<std::uint32_t>::max() || size<=0)
                return failure("Invalid video frame brush parameters");
            StrokePoint first;first.position={number(params,"x1"),number(params,"y1")};first.pressure=1;first.time=0;
            StrokePoint last=first;last.position={number(params,"x2"),number(params,"y2")};last.time=1./120;
            iiSharedCanvas::BitmapBrush brush;brush.size=size;brush.argb=static_cast<std::uint32_t>(color);
            success=art.begin_input(first,brush,static_cast<iiSharedCanvas::FrameIndex>(frame)) && art.end_input(last);
            if (!success) art.cancel();
        }
        else if (method=="restore_video_frames") {
            const auto revision=art.revision();
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=revision) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=art.history_generation()))
                return failure("The document or history changed; request the restore again");
            const bool all=boolean(params,"all");
            std::optional<iiSharedCanvas::FrameIndex> frame;
            if (!all) {
                const auto value=unsigned_integer(params,"frame");
                if (value>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("Invalid video frame");
                frame=static_cast<iiSharedCanvas::FrameIndex>(value);
            }
            success=art.restore_video_frames(frame,revision);
        }
        else if (method=="merge_shape_components") {
            const auto revision=art.revision();
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=revision) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=art.history_generation()))
                return failure("The document or history changed; request the shape merge again");
            const auto segments=unsigned_integer(params,"maximum_segments"),nodes=unsigned_integer(params,"maximum_nodes"),
                       work=unsigned_integer(params,"maximum_overlay_work"),depth=unsigned_integer(params,"maximum_subdivision_depth");
            const auto tolerance=number(params,"curve_tolerance");
            if (!segments || segments>std::numeric_limits<std::size_t>::max() || !nodes || nodes>4096 ||
                !work || !depth || depth>32 || tolerance<=0 || tolerance>1)
                return failure("Invalid shape merge precision or work limits");
            success=art.merge_shape_components({tolerance,std::size_t(segments),std::size_t(nodes),work,std::uint32_t(depth)},revision);
        }
        else if (method=="set_slices_locked") {
            impl_->slices_locked=boolean(params,"locked");
        }
        else if (method=="guides") {
            using namespace iiSharedCanvas;
            const auto operation=text(params,"operation");
            const auto maximum=unsigned_integer(params,"maximum_guides");
            if (!maximum || maximum>SerializationLimits{}.maximumGuides)
                return failure("Invalid guide work budget");
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision())
                return failure("The document changed; request the guide operation again");
            if (operation=="inspect") {
                const auto& values=art.document().relations.guides;
                if (values.size()>maximum || values.size()>(ii::json::Limits{}.items-32)/8)
                    return failure("Guides exceed the response budget");
                Value::Array output;output.reserve(values.size());
                for (const auto& guide:values) output.emplace_back(Object{{"id",Value(guide.id)},
                    {"orientation",Value(guide.orientation==GuideOrientation::Vertical ? "vertical" : "horizontal")},
                    {"position",Value(guide.position)},{"artboard_id",Value(guide.artboardId)}});
                return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                    {"guides",Value(std::move(output))},{"revision",Value(art.revision())}})}});
            }
            if (operation=="from_shape") {
                const auto frame=unsigned_integer(params,"frame"),pixels=unsigned_integer(params,"maximum_pixels");
                if (frame>std::numeric_limits<FrameIndex>::max() || !pixels || pixels>64ULL*1024*1024)
                    return failure("Invalid guide shape frame or pixel budget");
                success=art.new_guides_from_selected_layer(static_cast<FrameIndex>(frame),text(params,"id_prefix"),pixels,maximum);
            } else {
                GuideRequest request;request.maximum_guides=maximum;
                std::vector<DocumentGuide> additions;std::vector<GuideMove> moves;std::vector<std::string> ids;
                if (operation=="add") {
                    const auto orientation=text(params,"orientation");
                    if (orientation!="vertical" && orientation!="horizontal") return failure("Invalid guide orientation");
                    const auto board=member(params,"artboard_id") ? text(params,"artboard_id") : std::string{};
                    additions.push_back({text(params,"id"),orientation=="vertical" ? GuideOrientation::Vertical : GuideOrientation::Horizontal,
                                         number(params,"position"),board});
                    request.operation=GuideOperation::add;request.additions=additions;
                } else if (operation=="move") {
                    moves.push_back({text(params,"id"),number(params,"position")});
                    request.operation=GuideOperation::move;request.moves=moves;
                } else if (operation=="remove") {
                    ids.push_back(text(params,"id"));request.operation=GuideOperation::remove;request.ids=ids;
                } else if (operation=="clear_all") request.operation=GuideOperation::clear_all;
                else if (operation=="clear_canvas") request.operation=GuideOperation::clear_canvas;
                else if (operation=="clear_artboard") {
                    request.operation=GuideOperation::clear_artboard;request.artboard=text(params,"artboard_id");
                } else return failure("Unknown guide operation");
                const auto revision=art.revision();
                auto plan=plan_guide_edit(art.document(),request);
                if (!plan) return failure(plan.error());
                success=art.set_document_guides(std::move(plan->guides),revision,maximum);
            }
        }
        else if (method == "new_layer_based_slice") {
            if (impl_->slices_locked) return failure("Unlock slices before editing them");
            success=art.new_layer_based_slice(text(params,"slice_id"),slice_budgets(params));
        } else if (method == "clear_layer_slices") {
            if (impl_->slices_locked) return failure("Unlock slices before editing them");
            success=art.clear_layer_slices();
        } else if (method == "layer_slice_layout") {
            const auto layout=derive_layer_slices(art.document(),slice_budgets(params));
            if (!layout) return failure(layout.error());
            Value::Array layers,automatic;
            for (const auto& slice:layout->layers)
                layers.emplace_back(Object{{"id",Value(slice.id)},{"layer_id",Value(slice.layer_id)},
                                           {"bounds",slice_region(slice.bounds)}});
            for (const auto& region:layout->automatic) automatic.push_back(slice_region(region));
            return Value(Object{{"ok",Value(true)},{"result",Value(Object{
                {"layers",Value(std::move(layers))},{"automatic",Value(std::move(automatic))}})}});
        }
#endif
        else if (method == "group_layers") {
            success = art.group_selected_layers(text(params, "group_id"), text(params, "name"));
        } else if (method == "ungroup_layers") {
            success = art.ungroup_layer(text(params, "group_id"),
                member(params,"discard_group_properties") && boolean(params,"discard_group_properties"),true);
        } else if (method == "ungroup_selected_groups") {
            const auto groups=art.selected_layer_nodes();
            success = art.ungroup_layers(groups,
                member(params,"discard_group_properties") && boolean(params,"discard_group_properties"),true);
        } else if (method == "set_group_visible") {
            success = art.set_group_visible(text(params, "group_id"), boolean(params, "visible"));
        } else if (method == "set_layer_nodes_visible") {
            success = art.set_selected_layer_nodes_visible(boolean(params, "visible"));
        } else if (method == "link_layers") {
            success = art.set_selected_layers_linked(boolean(params, "linked"));
        } else if (method == "select_linked_layers") {
            success = art.select_linked_layers();
#if CONGREGATION_LAYER_NAME_FILTER
        } else if (method == "find_layers") {
            const auto* supplied_query = member(params, "query");
            const auto query = supplied_query ? supplied_query->get<std::string>() : std::unexpected(ii::json::ValueError{});
            if (!query) throw std::invalid_argument("Missing or invalid query");
            std::vector<LayerNameRow> names;
            for (const auto& item : art.document().layers) {
                const auto& properties = iiSharedCanvas::layerProperties(item);
                names.push_back({properties.id, properties.name, false});
            }
            const auto checked = matching_layer_rows(names, query->get());
            if (!checked) return failure(checked.error());
            impl_->layer_isolation = false;
            impl_->layer_name_query = query->get();
        } else if (method == "clear_layer_filter") {
            impl_->layer_name_query.reset();
            impl_->layer_isolation = false;
#endif
        } else if (method == "select_layer") {
            success = art.select(text(params, "layer_id"));
        } else if (method == "select_all_layers") {
            success = art.select_all_layers();
        } else if (method == "translate_layers") {
            // Coordinates are explicit caller data. Artwork owns atomic
            // publication and rejects nonfinite, locked, or stale targets.
            success = art.translate_selected_layers(number(params, "dx"), number(params, "dy"));
        } else if (method == "layout_layers") {
            const auto operation = layer_layout_command_for_name(text(params, "operation"));
            if (!operation) return failure("Unknown layer layout operation");
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            const auto group = member(params, "group_id") ? text(params, "group_id") : std::string{};
            if (member(params, "group_id") && group.empty()) return failure("Invalid group ID");
            success = art.layout_selected_layers(*operation, static_cast<iiSharedCanvas::FrameIndex>(frame), group);
        } else if (method == "transform_layers") {
            const auto name = text(params, "operation");
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            FixedLayerTransform operation;
            if (name == "rotate_180") operation = FixedLayerTransform::rotate_180;
            else if (name == "rotate_clockwise") operation = FixedLayerTransform::rotate_clockwise;
            else if (name == "rotate_counterclockwise") operation = FixedLayerTransform::rotate_counterclockwise;
            else if (name == "flip_horizontal") operation = FixedLayerTransform::flip_horizontal;
            else if (name == "flip_vertical") operation = FixedLayerTransform::flip_vertical;
            else return failure("Unknown layer transform");
            std::optional<std::uint32_t> background;
            if (member(params,"mask_background_argb")) {
                const auto value=number(params,"mask_background_argb");
                if (!std::isfinite(value) || value<0 || value>std::numeric_limits<std::uint32_t>::max() || std::floor(value)!=value)
                    throw std::invalid_argument("Invalid mask background color");
                background=static_cast<std::uint32_t>(value);
            }
            success = art.transform_fixed_active_target(operation, static_cast<iiSharedCanvas::FrameIndex>(frame),background);
        } else if (method == "deselect_layers") {
            success = art.deselect_layers();
        } else if (method == "rename_layer") {
            success = run_edit({.operation=EditOperation::rename_layer, .layer_id=text(params,"layer_id"), .name=text(params,"name")});
        } else if (method == "flatten_image") {
            success = art.flatten_image();
        } else if (method == "merge_down") {
            success = art.merge_down();
        } else if (method == "merge_layers") {
            success = art.merge_selected_layers();
        } else if (method == "merge_visible") {
            success = art.merge_visible();
        } else if (method == "auto_adjust") {
            const auto operation = text(params, "operation");
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            if (operation != "tone" && operation != "contrast" && operation != "color")
                throw std::invalid_argument("Invalid automatic adjustment");
            const auto kind = operation == "tone" ? AutoAdjustment::tone :
                operation == "contrast" ? AutoAdjustment::contrast : AutoAdjustment::color;
            success = run_edit({.operation=EditOperation::auto_adjust, .frame=static_cast<iiSharedCanvas::FrameIndex>(frame), .adjustment=kind});
        } else if (method == "sharpen") {
            const auto operation = text(params, "operation");
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            if (operation != "sharpen" && operation != "more" && operation != "edges")
                throw std::invalid_argument("Invalid sharpening filter");
            const auto kind = operation == "sharpen" ? SharpenFilter::sharpen :
                operation == "more" ? SharpenFilter::more : SharpenFilter::edges;
            success = run_edit({.operation=EditOperation::sharpen, .frame=static_cast<iiSharedCanvas::FrameIndex>(frame), .sharpening=kind});
        } else if (method == "render_clouds") {
            const auto operation = text(params, "operation");
            CloudRenderKind kind;
            if (operation == "clouds") kind = CloudRenderKind::clouds;
            else if (operation == "difference_clouds") kind = CloudRenderKind::difference_clouds;
            else throw std::invalid_argument("Invalid cloud operation");
            const auto component = [&](std::string_view key) {
                const auto value = unsigned_integer(params, key);
                if (value > std::numeric_limits<std::uint32_t>::max())
                    throw std::invalid_argument("Invalid " + std::string(key));
                return static_cast<std::uint32_t>(value);
            };
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            const CloudRenderRequest request{kind, component("foreground"), component("background"), component("seed")};
            success = art.render_clouds(request, static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "remove_matte") {
            // The session owns the document and executes on its serialized
            // thread. A stale caller revision cannot authorize a pixel edit.
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document changed; request matte removal again");
            const auto matte = text(params, "matte");
            if (matte != "black" && matte != "white") throw std::invalid_argument("Invalid matte color");
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            success = run_edit({.operation=EditOperation::raster_filter, .frame=static_cast<iiSharedCanvas::FrameIndex>(frame),
                                .filter=matte == "black" ? ImmediateRasterFilter::remove_black_matte : ImmediateRasterFilter::remove_white_matte});
        } else if (method == "defringe_layer") {
            // The session owns this document; optional caller-observed values
            // prevent a delayed agent request from editing a newer state.
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision()) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=art.history_generation()))
                return failure("The document or history changed; request defringe again");
            const auto width=unsigned_integer(params,"width");
            const auto frame=member(params,"frame") ? unsigned_integer(params,"frame") : 0;
            if (!width || width>255 || frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max())
                throw std::invalid_argument("Invalid defringe width or frame");
            success=art.defringe_layer(static_cast<std::size_t>(width),static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "equalize_image") {
            // Explicit targets and revision guards are owned by the request;
            // this session serializes the document and history transaction.
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision") != art.revision()) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation") != art.history_generation()))
                return failure("The document changed; request Equalize again");
            const auto target=text(params,"target");
            if (target!="selected_area" && target!="entire_layer")
                throw std::invalid_argument("Invalid Equalize target");
            const auto frame=member(params,"frame") ? unsigned_integer(params,"frame") : 0;
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max())
                throw std::invalid_argument("Invalid Equalize frame");
            success=art.equalize_image(target=="selected_area" ? EqualizeTarget::selected_area : EqualizeTarget::entire_layer,
                                       static_cast<iiSharedCanvas::FrameIndex>(frame));
        } else if (method == "adjust_image") {
            // This session owns the document; caller-supplied guards prevent a
            // stale request from publishing a later edit on the owner thread.
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision") != art.revision()) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation") != art.history_generation()))
                return failure("The document changed; request the adjustment again");
            const auto operation = text(params, "operation");
            if (operation != "invert" && operation != "desaturate") throw std::invalid_argument("Invalid image adjustment");
            const auto frame = member(params,"frame") ? number(params,"frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            success = run_edit({.operation=EditOperation::raster_filter, .frame=static_cast<iiSharedCanvas::FrameIndex>(frame),
                                .filter=operation == "invert" ? ImmediateRasterFilter::invert : ImmediateRasterFilter::desaturate});
        } else if (method == "raster_filter") {
            const auto operation = text(params, "operation");
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            auto kind = ImmediateRasterFilter::blur;
            if (operation == "average") kind = ImmediateRasterFilter::average;
            else if (operation == "blur") kind = ImmediateRasterFilter::blur;
            else if (operation == "blur_more") kind = ImmediateRasterFilter::blur_more;
            else if (operation == "despeckle") kind = ImmediateRasterFilter::despeckle;
            else if (operation == "facet") kind = ImmediateRasterFilter::facet;
            else if (operation == "fragment") kind = ImmediateRasterFilter::fragment;
            else if (operation == "find_edges") kind = ImmediateRasterFilter::find_edges;
            else if (operation == "solarize") kind = ImmediateRasterFilter::solarize;
            else if (operation == "ntsc_colors") kind = ImmediateRasterFilter::ntsc_colors;
            else throw std::invalid_argument("Invalid immediate raster filter");
            success = run_edit({.operation=EditOperation::raster_filter, .frame=static_cast<iiSharedCanvas::FrameIndex>(frame), .filter=kind});
        } else if (method == "quick_export_jpg") {
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            const auto quality = member(params, "quality") ? number(params, "quality") : -1.;
            const auto matte = member(params, "matte_argb") ? number(params, "matte_argb") : 4294967295.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame ||
                quality < -1 || quality > 100 || std::floor(quality) != quality ||
                matte < 4278190080. || matte > 4294967295. || std::floor(matte) != matte)
                throw std::invalid_argument("Invalid quick export frame, quality or opaque matte");
            if (art.stroke_active()) return failure("Finish the current stroke before exporting");
            const auto selected = art.selected_layers();
            const auto group = member(params, "group_id") ? text(params, "group_id") : std::string{};
            auto targets = quick_export_targets(art.document(), selected, group);
            if (!targets) return failure(targets.error());
            const QuickExportSettings settings{.quality = static_cast<int>(quality),
                                               .matte_argb = static_cast<std::uint32_t>(matte)};
            auto images = quick_export_jpg(art.document(), static_cast<iiSharedCanvas::FrameIndex>(frame), *targets, settings);
            if (!images) return failure(images.error());
            const auto output = publish_quick_export(native_path(text(params, "directory")), *images);
            Value::Array paths, warnings;
            for (const auto& path : output.written) paths.emplace_back(path_text(path));
            for (const auto& image : *images)
                for (const auto& warning : image.warnings) warnings.emplace_back(image.label + ": " + warning);
            if (!output.ok()) {
                std::string message = output.error;
                for (const auto& path : output.written) message += " — already exported: " + path_text(path);
                return Value(Object{{"ok", Value(false)}, {"error", Value(std::move(message))},
                                    {"written", Value(std::move(paths))}});
            }
            return Value(Object{{"ok", Value(true)}, {"result", Value(Object{
                {"paths", Value(std::move(paths))}, {"warnings", Value(std::move(warnings))},
                {"revision", Value(art.revision())}})}});
        } else if (method == "layer_css") {
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            if (art.stroke_active()) return failure("Finish the current stroke before copying CSS");
            if (art.selected_layers().size() > 1) return failure("Select one layer for this export");
            auto css = layer_css_export(art.document(), art.selected(), static_cast<iiSharedCanvas::FrameIndex>(frame));
            if (!css) return failure(css.error());
            Value::Array losses;
            losses.reserve(css->losses.size());
            for (const auto& loss : css->losses) losses.emplace_back(loss);
            return Value(Object{{"ok", Value(true)}, {"result", Value(Object{
                {"declarations", Value(std::move(css->declarations))}, {"losses", Value(std::move(losses))}})}});
        } else if (method == "layer_svg") {
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            if (art.stroke_active()) return failure("Finish the current stroke before copying SVG");
            if (art.selected_layers().size() > 1) return failure("Select one layer for this export");
            auto svg = layer_svg_export(art.document(), art.selected(), static_cast<iiSharedCanvas::FrameIndex>(frame),
                                        art.active_canvas_region());
            if (!svg) return failure(svg.error());
            if (svg->svg.size() > 1024 * 1024) return failure("SVG exceeds the agent response budget");
            Value::Array warnings, rasterized_layers;
            for (const auto& value : svg->warnings) warnings.emplace_back(value);
            for (const auto& value : svg->rasterizedLayers) rasterized_layers.emplace_back(value);
            return Value(Object{{"ok", Value(true)}, {"result", Value(Object{
                {"svg", Value(std::move(svg->svg))}, {"rasterized", Value(svg->rasterized)},
                {"warnings", Value(std::move(warnings))}, {"rasterized_layers", Value(std::move(rasterized_layers))}})}});
        } else if (method == "arrange_layer") {
            const auto direction = text(params, "direction");
            using iiSharedCanvas::LayerArrangement;
            LayerArrangement action;
            if (direction == "front") action = LayerArrangement::Front;
            else if (direction == "forward") action = LayerArrangement::Forward;
            else if (direction == "backward") action = LayerArrangement::Backward;
            else if (direction == "back") action = LayerArrangement::Back;
            else if (direction == "reverse") action = LayerArrangement::Reverse;
            else return failure("Unknown layer arrangement direction");
            if (art.stroke_active()) return failure("Finish the current stroke before arranging layers");
            const auto revision = art.revision();
            const auto selected = art.selected_layer_nodes();
            auto plan = iiSharedCanvas::LayerArrangementPlanner{}(art.document(),selected,action);
            if (!plan.ok()) return failure(plan.error);
            success = art.apply_layer_arrangement(std::move(plan),revision,selected);
        } else if (method == "reveal_all") {
            success = art.reveal_all();
        } else if (method == "crop_to_selection") {
            if (art.stroke_active()) return failure("Finish the current stroke before cropping");
            const auto dense = art.selection_mask_handle();
            const auto tiled = art.tiled_selection_handle();
            const auto bounds = selection_crop_bounds({{iiSharedCanvas::canvasOrigin(art.document()),
                                                         art.document().extent}, dense.get(), tiled.get()});
            if (!bounds) return failure(bounds.error());
            success = art.reframe_canvas(*bounds);
        } else if (method == "rotate_canvas") {
            // Signed clockwise degrees are an explicit, finite protocol input.
            success = art.rotate_canvas(number(params, "degrees"));
        } else if (method == "orient_canvas") {
            const auto name = text(params, "operation");
            CanvasOrientation operation;
            if (name == "rotate_180") operation = CanvasOrientation::rotate_180;
            else if (name == "rotate_clockwise") operation = CanvasOrientation::rotate_clockwise;
            else if (name == "rotate_counterclockwise") operation = CanvasOrientation::rotate_counterclockwise;
            else if (name == "flip_horizontal") operation = CanvasOrientation::flip_horizontal;
            else if (name == "flip_vertical") operation = CanvasOrientation::flip_vertical;
            else return failure("Unknown canvas orientation");
            success = art.orient_canvas(operation);
        } else if (method == "select_layer_mask") {
            success = art.select_layer_mask(text(params, "layer_id"));
        } else if (method == "create_layer_mask") {
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            const auto mode = member(params, "mode") ? text(params, "mode") : "automatic";
            auto initialization = LayerMaskInitialization::automatic;
            if (mode == "reveal_all") initialization = LayerMaskInitialization::reveal_all;
            else if (mode == "hide_all") initialization = LayerMaskInitialization::hide_all;
            else if (mode == "reveal_selection") initialization = LayerMaskInitialization::reveal_selection;
            else if (mode == "hide_selection") initialization = LayerMaskInitialization::hide_selection;
            else if (mode != "automatic") return failure("Unknown layer mask initialization");
            success = art.create_layer_mask(static_cast<iiSharedCanvas::FrameIndex>(frame), initialization);
        } else if (method == "set_layer_mask_enabled") {
            success = art.set_layer_mask_enabled(boolean(params, "enabled"));
        } else if (method == "remove_layer_mask") {
            success = art.remove_layer_mask();
        } else if (method == "apply_layer_mask") {
            success = art.apply_layer_mask();
        } else if (method == "create_mask_from_transparency") {
            success = art.create_mask_from_transparency();
        } else if (method == "create_vector_mask") {
            const auto mode = text(params, "mode");
            if (mode != "reveal_all" && mode != "hide_all") return failure("Unknown vector mask initialization");
            success = art.create_vector_mask(mode == "reveal_all" ? VectorMaskInitialization::reveal_all
                                                                  : VectorMaskInitialization::hide_all,
                                             text(params, "asset_id"));
#if CONGREGATION_LAYER_SLICE_API
        } else if (method == "create_vector_mask_from_work_path") {
            if (member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=art.revision())
                return failure("The document revision is stale");
            success=art.create_vector_mask_from_work_path(text(params,"asset_id"));
#endif
        } else if (method == "set_vector_mask_enabled") {
            success = art.set_vector_mask_enabled(boolean(params, "enabled"));
        } else if (method == "remove_vector_mask") {
            success = art.remove_vector_mask();
        } else if (method == "copy_layer_style") {
            auto value = art.copy_layer_style(member(params,"group_id") ? text(params,"group_id") : std::string{});
            if (!value) return failure(value.error());
            impl_->copied_layer_style = std::move(*value);
        } else if (method == "paste_layer_style" || method == "clear_layer_style") {
            if ((member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision()) ||
                (member(params, "expected_generation") && unsigned_integer(params, "expected_generation") != art.history_generation()))
                return failure("The document or history changed; request the style operation again");
            if (method == "paste_layer_style") {
                if (!impl_->copied_layer_style) return failure("Copy a layer style first");
                success = art.paste_layer_style(*impl_->copied_layer_style,
                    member(params,"group_id") ? text(params,"group_id") : std::string{});
            } else success = art.clear_layer_style(member(params,"group_id") ? text(params,"group_id") : std::string{});
        } else if (method == "set_clipping_mask") {
            success = art.set_clipping_mask(boolean(params, "enabled"));
        }
#if CONGREGATION_DESKTOP_SEMANTIC
#if CONGREGATION_GENERATION_AGENT
        else if (method == "generate") {
            // The agent owns this isolated document and supplies an explicit
            // selected Society model. The inference backend receives detached
            // data; no GUI window or remote service is accessed.
            if (art.stroke_active()) return failure("Finish the current stroke before generation");
            const auto revision = art.revision(), history = art.history_generation();
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision") != revision) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation") != history))
                return failure("The document revision or history is stale");
            const auto kind = text(params,"operation");
            if (kind != "image" && kind != "inpaint" && kind != "video") return failure("Unsupported generation operation");
            const auto files = SocietyFiles::discover();
            if (!files || !files->available()) return failure(files ? "Society storage is unavailable" : files.error());
            const auto root = (files->root().parent_path() / "Models").lexically_normal();
            const auto chosen = inspect_generation_model(root,native_path(text(params,"model")),inspect_local_diffusion_model);
            if (!chosen) return failure(chosen.error());
            if (kind == "video" ? !chosen->video : !chosen->image) return failure("The model does not support this operation");
            const auto frame = unsigned_integer(params,"frame");
            if (frame >= art.document().timeline.frameCount) return failure("The generation frame is invalid");
            const auto bounded = [&](std::string_view key) -> int {
                const auto value = unsigned_integer(params,key);
                if (value > std::numeric_limits<int>::max()) throw std::invalid_argument("Generation integer is too large");
                return static_cast<int>(value);
            };
            GenerationJobRequest job;
            job.operation = kind == "video" ? GenerationOperation::video : kind == "inpaint" ? GenerationOperation::inpaint : GenerationOperation::image;
            job.model = root / chosen->relative; job.cache_directory = impl_->temporary.path();
            job.prompt = text(params,"prompt");
            if (const auto* negative = member(params,"negative_prompt")) {
                const auto value = negative->get<std::string>();
                if (!value) return failure("The negative prompt is invalid");
                job.negative_prompt = value->get();
            }
            job.width=bounded("width"); job.height=bounded("height"); job.steps=bounded("steps");
            job.guidance=static_cast<float>(number(params,"guidance")); job.image_strength=static_cast<float>(number(params,"strength"));
            job.seed=signed_integer(params,"seed");
            if (kind == "video") { job.frames=bounded("frames"); job.fps=bounded("fps"); }
            constexpr std::size_t budget=512ULL*1024*1024;
            job.maximum_output_bytes=budget;
            auto origin=art.active_canvas_region().origin;
            if (kind == "inpaint") {
                const auto bounds=art.selected_pixel_bounds();
                if (!bounds) return failure("Select a pixel region to inpaint");
                auto snapshot=prepare_semantic_selection_snapshot({art.document(),static_cast<iiSharedCanvas::FrameIndex>(frame),
                    *bounds,4096,budget/4,budget});
                if (!snapshot) return failure(std::string(snapshot.error()));
                auto image=capture_semantic_selection({snapshot->document,snapshot->frame,snapshot->region,4096,budget/4});
                if (!image) return failure(image.error());
                auto source=prepare_generation_selection(iiSharedCanvas::canvasRegion(snapshot->document),snapshot->region,
                    std::move(image->image.rgba),{art.selection_mask_handle(),art.tiled_selection_handle()},budget/4);
                if (!source) return failure(source.error());
                job.source=std::move(*source); origin=bounds->origin;
            }
            if (auto resolved=resolve_generation_model(root,*chosen); !resolved) return failure(resolved.error());
            const std::atomic_bool cancelled{false};
            auto output=execute_generation_job(job,execute_local_diffusion_job,cancelled);
            if (!output) return failure(output.error());
            const auto now=SocietyFiles::discover();
            if (!now || !now->available() || now->root().parent_path()/"Models" != root ||
                !resolve_generation_model(root,*chosen) || art.revision()!=revision || art.history_generation()!=history)
                return failure("The Society model or document changed during generation");
            auto applied=apply_generation_result(art,std::move(*output),origin.x,origin.y,
                                                  static_cast<iiSharedCanvas::FrameIndex>(frame));
            if (!applied) return failure(applied.error());
            success=true;
        }
#endif
        else if (method == "mask_all_objects") {
            // This session owns its document and model directory. The job
            // receives a detached snapshot and publishes only its own plan.
            if (art.stroke_active() || art.layer_mask_selected()) return failure("Finish the current interaction first");
            const auto revision=art.revision(),generation=art.history_generation();
            if ((member(params,"expected_revision") && unsigned_integer(params,"expected_revision")!=revision) ||
                (member(params,"expected_generation") && unsigned_integer(params,"expected_generation")!=generation))
                return failure("The document revision or history is stale");
            const auto frame=unsigned_integer(params,"frame");
            if (frame>std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("The object frame is invalid");
            const auto layers=art.selected_layers();
            if (layers.size()!=1 || layers.front()!=art.selected()) return failure("Select one layer before detecting objects");
            const auto selected=art.selected();
            const ii::visual::vision::Limits limits;
            auto snapshot=prepare_semantic_selection_snapshot({art.document(),
                static_cast<iiSharedCanvas::FrameIndex>(frame),art.active_canvas_region(),limits.image.dimension,
                limits.image.pixel_bytes/4,limits.image.pixel_bytes});
            if (!snapshot) return failure(std::string(snapshot.error()));
            auto objects=execute_object_mask_job({snapshot->document,selected,snapshot->frame,snapshot->region,
                native_path(text(params,"model_directory")),limits,{}, {}});
            if (!objects) return failure(objects.error());
            success=objects->object_count==0 || art.apply_object_mask_groups(selected,revision,generation,
                std::move(objects->relations),limits.objects);
        }
        else if (method == "select_subject" || method == "select_sky") {
            // The caller supplies the trusted model directory for this one
            // isolated session. Inference owns a detached snapshot and never
            // accesses the GUI's live document or another agent's selection.
            if (art.stroke_active()) return failure("Finish the current stroke before changing selection");
            if (member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision())
                return failure("The document revision is stale");
            const auto frame = unsigned_integer(params, "frame");
            if (frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max()) return failure("The selection frame is invalid");
            const ii::visual::vision::Limits limits;
            auto snapshot = prepare_semantic_selection_snapshot({art.document(),
                static_cast<iiSharedCanvas::FrameIndex>(frame), art.active_canvas_region(),
                limits.image.dimension, limits.image.pixel_bytes / 4, limits.image.pixel_bytes});
            if (!snapshot) return failure(std::string(snapshot.error()));
            const auto& document = art.document();
            const bool tiled = selection_uses_tiled_storage(document.canvasMode, document.extent);
            auto selected = execute_semantic_selection_job({method == "select_subject" ? SemanticSelectionKind::subject : SemanticSelectionKind::sky,
                *snapshot, native_path(text(params, "model_directory")), tiled, limits, {}});
            if (!selected) return failure(selected.error());
            if (selected->dense) success = art.apply_selection_mask(std::move(*selected->dense));
            else if (selected->tiled) success = art.apply_tiled_selection_mask(std::move(*selected->tiled));
            else return failure("The selection result is empty");
        }
#endif
        else if (method == "select_rectangle") {
            success = art.set_selection(iiSharedCanvas::SelectionGeometry::Rectangle,
                {number(params, "x1"), number(params, "y1")}, {number(params, "x2"), number(params, "y2")});
        } else if (method == "feather_selection") {
            success = art.feather_selection(number(params, "radius"));
        } else if (method == "resize_selection") {
            const auto operation=text(params,"operation");
            if (operation!="expand" && operation!="contract")
                throw std::invalid_argument("Invalid selection resize operation");
            success = art.resize_selection(operation=="expand" ? SelectionResize::Expand : SelectionResize::Contract,
                                           positive_component(params,"radius"));
        } else if (method == "border_selection") {
            success = art.refine_selection(SelectionRefinement::Border, positive_component(params,"width"));
        } else if (method == "smooth_selection") {
            success = art.refine_selection(SelectionRefinement::Smooth, positive_component(params,"radius"));
        } else if (method == "grow_selection" || method == "similar_selection") {
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            const auto tolerance = member(params, "tolerance") ? number(params, "tolerance") : 0.;
            const auto current = member(params, "current_layer") ? boolean(params, "current_layer") : false;
            const auto antialias = member(params, "antialias") ? boolean(params, "antialias") : false;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() ||
                std::floor(frame) != frame || tolerance < 0 || tolerance > 1)
                throw std::invalid_argument("Invalid frame or color tolerance");
            if (art.stroke_active()) return failure("Finish the current stroke before changing the selection");
            const auto dense = art.selection_mask_handle();
            const auto tiled = art.tiled_selection_handle();
            auto expanded = expand_selection_colors({art.document(), art.selected(),
                static_cast<iiSharedCanvas::FrameIndex>(frame), dense.get(), tiled.get(), tolerance,
                current, antialias, method == "grow_selection"});
            if (!expanded) return failure(expanded.error());
            success = std::visit([&](auto&& value) {
                using T = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<T, iiSharedCanvas::RasterMask>) return art.apply_selection_mask(std::move(value));
                else return art.apply_tiled_selection_mask(std::move(value));
            }, std::move(*expanded));
        } else if (method == "paste_special_png") {
            if ((member(params, "expected_revision") && unsigned_integer(params, "expected_revision") != art.revision()) ||
                (member(params, "expected_generation") && unsigned_integer(params, "expected_generation") != art.history_generation()))
                return failure("The document changed; request the paste again");
            const auto mode_name = text(params, "mode");
            const auto mode = mode_name == "in_place" ? PasteSpecialMode::in_place :
                              mode_name == "into_selection" ? PasteSpecialMode::into_selection :
                              mode_name == "outside_selection" ? PasteSpecialMode::outside_selection :
                              throw std::invalid_argument("Invalid paste operation");
            const iiSharedCanvas::Point position{number(params, "x"), number(params, "y")};
            auto bytes = paste_png_bytes(params);
            auto decoded = iiSharedCanvas::decodeBitmap(bytes);
            if (!decoded.ok()) return failure(decoded.result.message);
            success = art.paste_special_pixels(std::move(decoded.asset.pixels), "Pasted image", position, mode);
        } else if (method == "clear_pixels" || method == "cut_pixels") {
            const auto frame = member(params, "frame") ? number(params, "frame") : 0.;
            if (frame < 0 || frame > std::numeric_limits<iiSharedCanvas::FrameIndex>::max() || std::floor(frame) != frame)
                throw std::invalid_argument("Invalid frame");
            std::optional<std::uint32_t> background;
            if (member(params,"mask_background_argb")) {
                const auto value=number(params,"mask_background_argb");
                if (!std::isfinite(value) || value<0 || value>std::numeric_limits<std::uint32_t>::max() || std::floor(value)!=value)
                    throw std::invalid_argument("Invalid mask background color");
                background=static_cast<std::uint32_t>(value);
            }
            auto prepared = art.prepare_selected_pixels(static_cast<iiSharedCanvas::FrameIndex>(frame), method == "cut_pixels",background);
            if (!prepared) return failure(art.error());
            if (method == "clear_pixels") {
                success = art.commit_selected_pixels(std::move(*prepared));
            } else {
                // The agent returns detached bytes; it never reads or changes
                // the OS clipboard. Refuse large responses before committing.
                Value::Array bytes;
                if (prepared->clipboard.width > 0 && prepared->clipboard.height > 0) {
                    const auto encoded = iiSharedCanvas::encodeBitmap(prepared->clipboard);
                    if (!encoded.ok()) return failure(encoded.result.message);
                    if (encoded.bytes.size() > 1024 * 1024) return failure("Cut image exceeds the agent response budget");
                    bytes.reserve(encoded.bytes.size());
                    for (const auto byte : encoded.bytes) bytes.emplace_back(std::uint64_t(byte));
                }
                const auto origin = prepared->clipboard_origin;
                if (!art.commit_selected_pixels(std::move(*prepared))) return failure(art.error());
                return Value(Object{{"ok", Value(true)}, {"result", Value(Object{
                    {"state", impl_->state()}, {"clipboard_png", Value(std::move(bytes))},
                    {"origin_x", Value(std::int64_t(origin.x))}, {"origin_y", Value(std::int64_t(origin.y))}})}});
            }
        } else if (method == "paint_layer_mask") {
            if (!art.layer_mask_selected() && !art.group_mask_selected()) return failure("Select a layer or group mask before painting");
            const auto x1 = number(params, "x1"), y1 = number(params, "y1");
            const auto x2 = number(params, "x2"), y2 = number(params, "y2");
            const auto size = number(params, "size"), color = number(params, "argb");
            if (size <= 0 || color < 0 || color > std::numeric_limits<std::uint32_t>::max() || std::floor(color) != color)
                throw std::invalid_argument("Invalid brush size or ARGB color");
            iiSharedCanvas::BitmapBrush brush;
            brush.size = size; brush.argb = static_cast<std::uint32_t>(color);
#if CONGREGATION_DESKTOP_DOCUMENTS
            if (impl_->active_sampled_brush) {
                BrushState current;
                current.dynamics.pressureToSize = 1.0;
                current.dynamics.pressureToFlow = 1.0;
                current.dynamics.pressureToOpacity = 1.0;
                current.dynamics.pressureToOpacityEnabled = brush.pressureToOpacityEnabled;
                auto selected = apply_sampled_brush_tip(current, *impl_->active_sampled_brush);
                if (!selected) return failure(selected.error());
                brush.engineState = std::move(*selected);
            }
#endif
            success = art.begin({x1, y1}, 1, brush) && art.end({x2, y2}, 1);
            if (!success) art.cancel();
        } else if (method == "purge_histories" || method == "purge_undo") {
            success = art.purge_histories();
        } else if (method == "undo") {
            success = run_edit({.operation=EditOperation::undo});
        } else if (method == "redo") {
            success = run_edit({.operation=EditOperation::redo});
        } else if (method == "save_copy") {
            const auto requested = native_path(text(params, "path"));
            const auto name=member(params,"format") ? text(params,"format") : "native";
            const auto format=save_copy_format_from_name(name);
            if (!format) return failure("Unknown copy format");
            success = run_edit({.operation=EditOperation::save_copy, .destination=requested, .format=*format});
            if (edit_result) copy_warnings=edit_result->warnings;
        }
#if !CONGREGATION_DESKTOP_DOCUMENTS
        else if (method == "save") {
            const auto path = std::filesystem::weakly_canonical(native_path(text(params, "path")));
            if (art.stroke_active()) return failure("Finish the current stroke before saving");
            const auto encoded = iiSharedCanvas::encodeIisc(art.document());
            if (!encoded.ok()) return failure("Cannot encode the canonical document");
            const std::string_view desired{reinterpret_cast<const char*>(encoded.bytes.data()), encoded.bytes.size()};
            if (path == impl_->saved_path) {
                const auto expected = iiFileProvider::native::File::read(path);
                if (iiFileProvider::native::sha256(expected) != impl_->saved_digest)
                    return failure("The source changed since it was opened; save to another path");
                // The file provider checks the expected bytes again while
                // replacing the file, rather than relying on a prior stat.
                iiFileProvider::native::File::update(path, expected, desired);
            } else {
                success = art.save(path);
            }
            if (success) {
                impl_->saved_path = path; impl_->saved_digest = iiFileProvider::native::sha256(desired);
                impl_->saved_revision = art.revision();
            }
        }
#endif
        else {
            return failure("Unknown mask agent method");
        }
        if (!success) return failure(edit_result && !edit_result->error.empty() ? edit_result->error :
                                     (art.error().empty() ? "The operation could not be completed" : art.error()));
        // The open operation may replace Artwork, so inspect the current owner
        // rather than retaining the earlier borrowed reference after dispatch.
        const PixelSelectionIdentity selection_after{impl_->artwork->selection_mask_handle(),
                                                       impl_->artwork->tiled_selection_handle()};
        if (selection_edges_should_restore(selection_before, selection_after))
            impl_->selection_edges_visible = true;
        auto state=impl_->state();
        if (edit_result) {
            const auto object=state.get<Object>();
            if (!object) return failure("Cannot encode the edit result");
            auto result=object->get();
            result.insert_or_assign("changed",Value(edit_result->changed));
            result.insert_or_assign("committed",Value(edit_result->committed));
#if CONGREGATION_DESKTOP_DOCUMENTS
            if (impl_->workspace.active_index<impl_->workspace.documents.size())
                result.insert_or_assign("document_id",Value(impl_->workspace.documents[impl_->workspace.active_index].id));
#endif
            state=Value(std::move(result));
        }
        if (method=="save_copy") {
            const auto object=state.get<Object>();
            if (!object) return failure("Cannot encode the copy result");
            auto result=object->get();
            Value::Array output;
            for (auto& warning:copy_warnings) output.emplace_back(std::move(warning));
            result.insert_or_assign("warnings",Value(std::move(output)));
            state=Value(std::move(result));
        }
        if (method=="import_video" || method=="import_image_sequence" || method=="replace_video_footage") {
            const auto object=state.get<Object>();
            if (!object) return failure("Cannot encode the video import result");
            auto result=object->get();Value::Array warnings;
            if (!video_import_warning.empty()) warnings.emplace_back(std::move(video_import_warning));
            result.insert_or_assign("warnings",Value(std::move(warnings)));
            state=Value(std::move(result));
        }
        return Value(Object{{"ok", Value(true)}, {"result", std::move(state)}});
    } catch (const std::exception& error) {
        return failure(error.what());
    }
}

// Keep protocol responses separate from diagnostics for stdio clients.
bool serve_mask_agent(std::istream& input, std::ostream& output, const std::filesystem::path& temporary_root) {
    try {
        MaskAgentSession session(temporary_root);
        std::string line;
        while (std::getline(input, line)) {
            const auto parsed = ii::json::parse(line, {.input_bytes = 1024 * 1024});
            const auto response = parsed ? session.invoke(*parsed) : failure("Invalid JSON request");
            auto encoded = ii::json::stringify(response);
            if (!encoded) {
                // A bounded oversized response must not close the agent
                // session or leak a partial JSON record to the caller.
                encoded=ii::json::stringify(failure("The response exceeds the agent serialization budget"));
                if (!encoded) return false;
            }
            output << *encoded << '\n' << std::flush;
            if (!output) return false;
        }
        return input.eof();
    } catch (...) {
        return false;
    }
}
} // namespace congregation::native
