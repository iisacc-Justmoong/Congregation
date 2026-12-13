#include "Artwork.h"
#include "LayerContentGeometry.h"
#include "SelectionAffineTransform.h"
#include "SelectionStoragePolicy.h"
#include "Tools/StreamingBrush.h"
#include "Tools/StrokeProfile.h"
#include <Render/Compositor.h>
#include "Shapes.h"
#include "Document/LegacyCanvas.h"
#include "Document/ImageSequencePlan.h"
#include "Document/VideoExtensions.h"
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
#include "ColorModeConversion.h"
#endif
#if CONGREGATION_VIDEO_IMPORT
#include "VideoDecoder.h"
#endif
#include <Shared/Data.h>
#include <iiFileProvider>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <numbers>
#include <optional>
#include <set>
#include <type_traits>
#include <unordered_set>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace congregation::native
{
using namespace iiSharedCanvas;
namespace
{
struct FileIdentity final { std::uint64_t device, inode; };
std::optional<FileIdentity> file_identity(const std::filesystem::path& path) noexcept
{
#ifdef _WIN32
    HANDLE handle = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return std::nullopt;
    BY_HANDLE_FILE_INFORMATION info{};
    const bool ok = GetFileInformationByHandle(handle, &info) &&
        !(info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY));
    CloseHandle(handle);
    if (!ok) return std::nullopt;
    return FileIdentity{info.dwVolumeSerialNumber,
                        (std::uint64_t(info.nFileIndexHigh) << 32) | info.nFileIndexLow};
#else
    struct stat info{};
    if (lstat(path.c_str(), &info) != 0 || !S_ISREG(info.st_mode)) return std::nullopt;
    return FileIdentity{std::uint64_t(info.st_dev), std::uint64_t(info.st_ino)};
#endif
}
std::optional<std::string> document_digest(const Document& document,
                                           const DocumentAuthorship& authorship,
                                           FormatVersion format)
{
    const auto digest = [](const Document& value) -> std::optional<std::string> {
        const auto bytes = encodeIisc(value);
        if (!bytes.ok()) return std::nullopt;
        return iiFileProvider::native::sha256({reinterpret_cast<const char*>(bytes.bytes.data()), bytes.bytes.size()});
    };
    if (document.authorship.dump() == authorship.dump() &&
        document.formatVersion.major == format.major && document.formatVersion.minor == format.minor)
        return digest(document);
    Document copy = document;
    copy.authorship = authorship;
    copy.formatVersion = format;
    return digest(copy);
}
constexpr std::size_t HistoryCount = 32;
bool currentBitmapFormat(FormatVersion version) noexcept
{
    return version.major == CurrentFormatMajor && version.minor == CurrentFormatMinor;
}
DevicePixelRect unionStrokeDamage(DevicePixelRect a, DevicePixelRect b) noexcept
{
    if (a.width <= 0 || a.height <= 0) return b;
    if (b.width <= 0 || b.height <= 0) return a;
    const auto left = std::min<std::int64_t>(a.origin.x, b.origin.x);
    const auto top = std::min<std::int64_t>(a.origin.y, b.origin.y);
    const auto right = std::max(std::int64_t(a.origin.x) + a.width, std::int64_t(b.origin.x) + b.width);
    const auto bottom = std::max(std::int64_t(a.origin.y) + a.height, std::int64_t(b.origin.y) + b.height);
    return {{int(left), int(top)}, int(right - left), int(bottom - top)};
}
std::optional<CanvasRegion> intersectCanvasRegions(CanvasRegion a, CanvasRegion b)
{
    const auto left=std::max<std::int64_t>(a.origin.x,b.origin.x),top=std::max<std::int64_t>(a.origin.y,b.origin.y);
    const auto right=std::min(std::int64_t(a.origin.x)+a.extent.width,std::int64_t(b.origin.x)+b.extent.width);
    const auto bottom=std::min(std::int64_t(a.origin.y)+a.extent.height,std::int64_t(b.origin.y)+b.extent.height);
    if(right<=left || bottom<=top)return std::nullopt;
    return CanvasRegion{{int(left),int(top)},{int(right-left),int(bottom-top)}};
}
// Builds canonical finite 256px chunks from non-overlapping 64px mask regions.
class SparseRasterBuilder final {
public:
    explicit SparseRasterBuilder(std::size_t budget):budget_(budget){}
    bool add(CanvasRegion region,const ::RasterLayer& pixels) {
        constexpr int side=256;
        if(std::none_of(pixels.pixels.begin(),pixels.pixels.end(),[](std::uint32_t p){return p>>24;}))return true;
        const int column=region.origin.x/side,row=region.origin.y/side;
        const int ox=region.origin.x%side,oy=region.origin.y%side;
        if(region.origin.x<0 || region.origin.y<0 || ox+region.extent.width>side || oy+region.extent.height>side ||
           pixels.width!=region.extent.width || pixels.height!=region.extent.height) {error_="Sparse raster tile alignment is invalid";return false;}
        auto it=tiles_.find({row,column});
        if(it==tiles_.end()) {
            constexpr std::size_t cost=std::size_t(side)*side*sizeof(std::uint32_t)+sizeof(RasterChunk);
            if(tiles_.size()>=budget_/cost){error_="Sparse raster exceeds the working or history budget";return false;}
            it=tiles_.emplace(std::pair{row,column},makeRasterLayer(side,side,0)).first;
        }
        for(int y=0;y<region.extent.height;++y)
            std::copy_n(pixels.pixels.begin()+std::size_t(y)*region.extent.width,region.extent.width,
                        it->second.pixels.begin()+std::size_t(oy+y)*side+ox);
        return true;
    }
    bool empty() const noexcept {return tiles_.empty();}
    const std::string& error() const noexcept {return error_;}
    ChunkedRasterAsset take() {
        ChunkedRasterAsset result;result.chunks.reserve(tiles_.size());
        for(auto& [key,pixels]:tiles_)result.chunks.push_back({key.second,key.first,std::move(pixels)});
        return result;
    }
private:
    std::size_t budget_;
    std::map<std::pair<int,int>,::RasterLayer> tiles_;
    std::string error_;
};
const iiSharedCanvas::Layer* layer(const Document& d, std::string_view key)
{
    auto p = std::ranges::find_if(d.layers, [&](const auto& value)
                                  { return layerProperties(value).id == key; });
    return p == d.layers.end() ? nullptr : &*p;
}
const Artboard* layer_artboard(const Document& document, std::string_view key)
{
    const auto* item = layer(document, key);
    return item && layerProperties(*item).artboardId ? findArtboard(document, *layerProperties(*item).artboardId) : nullptr;
}
bool matches_new_layer_type(const iiSharedCanvas::Layer& item, NewLayerType type)
{
    if (type == NewLayerType::video) return std::holds_alternative<VideoLayer>(item);
    const auto kind = controlNetKind(item);
    if (!kind) return false;
    switch (type) {
    case NewLayerType::semantic_segment: return *kind == ControlNetKind::SemanticSegment;
    case NewLayerType::pose: return *kind == ControlNetKind::Pose;
    case NewLayerType::depth: return *kind == ControlNetKind::Depth;
    case NewLayerType::line_art: return *kind == ControlNetKind::LineArt;
    case NewLayerType::canny: return *kind == ControlNetKind::Canny;
    case NewLayerType::scribble: return *kind == ControlNetKind::Scribble;
    case NewLayerType::mlsd: return *kind == ControlNetKind::Mlsd;
    case NewLayerType::normal_map: return *kind == ControlNetKind::NormalMap;
    case NewLayerType::shuffle: return *kind == ControlNetKind::Shuffle;
    case NewLayerType::tile: return *kind == ControlNetKind::Tile;
    case NewLayerType::reference: return *kind == ControlNetKind::Reference;
    case NewLayerType::ip_adapter: return *kind == ControlNetKind::IpAdapter;
    default: return false;
    }
}
DocumentEditResult insert_imported_asset(DocumentEditor& editor, Asset asset)
{
    return std::visit([&](auto value) -> DocumentEditResult {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::same_as<T, RasterAsset>) return editor.insertRasterAsset(std::move(value.id), std::move(value.pixels));
        else if constexpr (std::same_as<T, ChunkedRasterAsset>) return editor.insertChunkedRasterAsset(std::move(value));
        else if constexpr (std::same_as<T, VectorAsset>) return editor.insertVectorAsset(std::move(value.id), value.viewport, std::move(value.paths));
        else if constexpr (std::same_as<T, VideoAsset>) return editor.insertVideoAsset(std::move(value));
        else if constexpr (std::same_as<T, PoseAsset>) return editor.insertPoseAsset(std::move(value));
        else if constexpr (std::same_as<T, DepthAsset>) return editor.insertDepthAsset(std::move(value));
        else if constexpr (std::same_as<T, LineArtAsset>) return editor.insertLineArtAsset(std::move(value));
        else if constexpr (std::same_as<T, CannyAsset>) return editor.insertCannyAsset(std::move(value));
        else if constexpr (std::same_as<T, ScribbleAsset>) return editor.insertScribbleAsset(std::move(value));
        else if constexpr (std::same_as<T, MlsdAsset>) return editor.insertMlsdAsset(std::move(value));
        else if constexpr (std::same_as<T, NormalMapAsset>) return editor.insertNormalMapAsset(std::move(value));
        else if constexpr (std::same_as<T, ShuffleAsset>) return editor.insertShuffleAsset(std::move(value));
        else if constexpr (std::same_as<T, TileAsset>) return editor.insertTileAsset(std::move(value));
        else if constexpr (std::same_as<T, ReferenceAsset>) return editor.insertReferenceAsset(std::move(value));
        else if constexpr (std::same_as<T, IpAdapterAsset>) return editor.insertIpAdapterAsset(std::move(value));
        // An SDK may add other asset variants. Reject them atomically until
        // this import path can preserve their own dependency and layer rules.
        else return {DocumentEditCode::InvalidArgument, false, {}, "Unsupported imported asset kind"};
    }, std::move(asset));
}
std::optional<DocumentPoint> localPoint(DocumentPoint point, const AffineTransform& t)
{
    const double determinant = t.m11 * t.m22 - t.m12 * t.m21;
    if (!std::isfinite(point.x) || !std::isfinite(point.y) ||
        !std::isfinite(determinant) || determinant == 0)
        return {};
    const auto x = point.x - t.translationX, y = point.y - t.translationY;
    const DocumentPoint result{(t.m22 * x - t.m21 * y) / determinant,
                               (-t.m12 * x + t.m11 * y) / determinant};
    if (!std::isfinite(result.x) || !std::isfinite(result.y))
        return {};
    return result;
}

// Compose a mask's local transform after its owning layer's sampled transform.
AffineTransform compose_mask_transform(const AffineTransform& layer, const AffineTransform& mask) noexcept
{
    return {layer.m11*mask.m11 + layer.m21*mask.m12,
            layer.m12*mask.m11 + layer.m22*mask.m12,
            layer.m11*mask.m21 + layer.m21*mask.m22,
            layer.m12*mask.m21 + layer.m22*mask.m22,
            layer.m11*mask.translationX + layer.m21*mask.translationY + layer.translationX,
            layer.m12*mask.translationX + layer.m22*mask.translationY + layer.translationY};
}

std::optional<CanvasRegion> assetBoundsForCanvas(CanvasRegion canvas, const AffineTransform& transform)
{
    const double left=canvas.origin.x,top=canvas.origin.y,right=left+canvas.extent.width,bottom=top+canvas.extent.height;
    const std::array corners{localPoint({left,top},transform),localPoint({right,top},transform),
                             localPoint({left,bottom},transform),localPoint({right,bottom},transform)};
    double x0=std::numeric_limits<double>::infinity(),y0=x0,x1=-x0,y1=-x0;
    for(const auto& corner:corners) {
        if(!corner)return std::nullopt;
        x0=std::min(x0,corner->x);y0=std::min(y0,corner->y);x1=std::max(x1,corner->x);y1=std::max(y1,corner->y);
    }
    x0=std::floor(x0);y0=std::floor(y0);x1=std::ceil(x1);y1=std::ceil(y1);
    if(x0 < -1000000000. || y0 < -1000000000. || x1 > 1000000000. || y1 > 1000000000. || x1<=x0 || y1<=y0)return std::nullopt;
    return CanvasRegion{{int(x0),int(y0)},{int(x1-x0),int(y1-y0)}};
}

// A full-canvas opaque vector underneath all visible bitmap layers supplies a
// uniform exterior. Other vector content remains unsupported by the bounded
// composite reference because it may vary outside the rendered region.
std::optional<std::uint32_t> uniformCanvasBackground(const Document& document,const iiSharedCanvas::Layer& layer,FrameIndex frame)
{
    if(document.canvasMode!=CanvasMode::Finite || !std::holds_alternative<StaticVectorLayer>(layer))return std::nullopt;
    const auto& props=layerProperties(layer);const auto sample=sampleLayerAt(document,layer,frame);const auto& t=sample.transform;
    if(!sample.visible || sample.opacity!=1 || props.blendMode!=RasterBlendMode::SourceOver || props.artboardId ||
       !(props.appearance==LayerAppearance{}) || t.m11!=1 || t.m12!=0 || t.m21!=0 || t.m22!=1 || t.translationX!=0 || t.translationY!=0)return std::nullopt;
    const auto* source=resolveAssetAt(document,layer,frame);const auto* vector=source?std::get_if<VectorAsset>(source):nullptr;
    if(!vector || vector->viewport!=document.extent || vector->paths.size()!=1)return std::nullopt;
    const auto& path=vector->paths[0];if(!path.fill || (path.fill->argb>>24)!=255 || path.stroke || path.commands.size()!=5)return std::nullopt;
    const auto* first=std::get_if<iiSharedCanvas::MoveTo>(&path.commands[0]);const auto* second=std::get_if<iiSharedCanvas::LineTo>(&path.commands[1]);
    const auto* third=std::get_if<iiSharedCanvas::LineTo>(&path.commands[2]);const auto* fourth=std::get_if<iiSharedCanvas::LineTo>(&path.commands[3]);
    if(!first || !second || !third || !fourth || !std::holds_alternative<iiSharedCanvas::ClosePath>(path.commands[4]))return std::nullopt;
    const double w=document.extent.width,h=document.extent.height;
    if(first->point!=Point{0,0} || second->point!=Point{w,0} || third->point!=Point{w,h} || fourth->point!=Point{0,h})return std::nullopt;
    return path.fill->argb;
}

struct ReferenceBounds final {
    bool any=false;
    double left=std::numeric_limits<double>::infinity(),top=left,right=-left,bottom=-left;
};
bool includeReferenceAsset(const Asset& asset,const Document& document,const AffineTransform& transform,ReferenceBounds& result)
{
    double left=0,top=0,right=0,bottom=0;
    if(const auto* raster=std::get_if<RasterAsset>(&asset)) {
        if(raster->pixels.width<=0 || raster->pixels.height<=0 ||
           std::uint64_t(raster->pixels.width)*raster->pixels.height>64ULL*1024*1024)return false;
        right=raster->pixels.width;bottom=raster->pixels.height;
    } else if (const auto* vector=std::get_if<VectorAsset>(&asset)) {
        std::uint64_t work=64ULL*1024*1024;
        const auto bounds=vector_content_bounds(*vector,work);
        if (!bounds) return false;
        if (!bounds->any) return true;
        left=bounds->left;top=bounds->top;right=bounds->right;bottom=bounds->bottom;
    } else if (const auto* fill=std::get_if<FillLayerContent>(&asset)) {
        if (fill->extent.width<=0 || fill->extent.height<=0) return false;
        right=fill->extent.width;bottom=fill->extent.height;
    } else if (const auto* adjustment=std::get_if<AdjustmentLayerContent>(&asset)) {
        if (adjustment->extent.width<=0 || adjustment->extent.height<=0) return false;
        right=adjustment->extent.width;bottom=adjustment->extent.height;
    } else if (const auto* video=std::get_if<VideoAsset>(&asset)) {
        if (video->frames.empty()) return false;
        for (const auto& frame:video->frames) {
            if (frame.width<=0 || frame.height<=0) return false;
            right=std::max(right,double(frame.width));bottom=std::max(bottom,double(frame.height));
        }
    } else if(const auto* chunks=std::get_if<ChunkedRasterAsset>(&asset)) {
        const auto size=document.infiniteCanvas.chunkSize;
        if(size<=0 || size>4096 || chunks->chunks.size()>65536)return false;
        if(chunks->chunks.empty())return true;
        std::int64_t x0=std::numeric_limits<std::int64_t>::max(),y0=x0,x1=std::numeric_limits<std::int64_t>::min(),y1=x1;
        for(const auto& chunk:chunks->chunks) {
            if(chunk.pixels.width!=size || chunk.pixels.height!=size ||
               chunk.pixels.pixels.size()!=std::size_t(size)*size)return false;
            const auto x=std::int64_t(chunk.column)*size,y=std::int64_t(chunk.row)*size;
            x0=std::min(x0,x);y0=std::min(y0,y);x1=std::max(x1,x+size);y1=std::max(y1,y+size);
        }
        left=double(x0);top=double(y0);right=double(x1);bottom=double(y1);
    } else return false;
    const std::array<Point,4> corners{{{left,top},{right,top},{right,bottom},{left,bottom}}};
    for(const auto& point:corners) {
        const double x=transform.m11*point.x+transform.m21*point.y+transform.translationX;
        const double y=transform.m12*point.x+transform.m22*point.y+transform.translationY;
        if(!std::isfinite(x)||!std::isfinite(y))return false;
        result.left=std::min(result.left,x);result.right=std::max(result.right,x);
        result.top=std::min(result.top,y);result.bottom=std::max(result.bottom,y);
    }
    result.any=true;return true;
}

} // namespace
std::filesystem::path native_path(std::string_view value)
{
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(value.data()), value.size()));
}
std::string path_text(const std::filesystem::path& p)
{
    auto value = p.u8string();
    return {reinterpret_cast<const char*>(value.data()), value.size()};
}
Artwork::Artwork(std::filesystem::path directory, std::size_t history_budget)
    : history_budget_(history_budget), directory_(std::move(directory))
{
    iiFileProvider::native::File::createDirectories(directory_);
}
Artwork::~Artwork()
{
    // A detached group-mask scratch must outlive its bitmap-editor binding.
    if (group_mask_stroke_) {
        try {cancel();} catch (...) {raster_.unbind();group_mask_stroke_.reset();}
    }
    close_temporary();
}
bool Artwork::create_startup_placeholder()
{
    if (file_.isOpen()) return fail("A startup placeholder requires an empty artwork owner");
    if (!create(1,1)) return false;
    try {
        const auto identity=file_identity(recovery_);
        const auto digest=document_digest(draft_,draft_.authorship,draft_.formatVersion);
        if (!identity || !digest) return fail("Cannot verify the startup placeholder");
        startup_placeholder_.emplace(StartupPlaceholder{recovery_,*digest,draft_.authorship,
                                                          draft_.formatVersion,identity->device,identity->inode});
        return true;
    } catch (...) { return fail("Cannot prepare the startup placeholder"); }
}
bool Artwork::removable_startup_placeholder() const noexcept
{
    try {
        if (!startup_placeholder_ || !file_.isOpen() || !source_.empty() || stroke_active() || file_.revision()!=0) return false;
        const auto& temp=*startup_placeholder_;
        if (temp.path!=recovery_ || temp.path.parent_path().lexically_normal()!=directory_.lexically_normal()) return false;
        const auto identity=file_identity(temp.path);
        if (!identity || identity->device!=temp.device || identity->inode!=temp.inode) return false;
        DocumentFileInfo info;
        if (!DocumentFile::readStorageInfo(path_text(temp.path),info).ok() || info.revision!=0) return false;
        const auto current=document_digest(draft_,temp.authorship,temp.format);
        if (!current || *current!=temp.initial_digest || draft_.authorship.dump()!=temp.authorship.dump()) return false;
        Document disk;
        if (!DocumentFile::readSnapshot(path_text(temp.path),disk).ok() || disk.authorship.dump()!=temp.authorship.dump()) return false;
        const auto persisted=document_digest(disk,temp.authorship,temp.format);
        return persisted && *persisted==temp.initial_digest;
    } catch (...) { return false; }
}
void Artwork::remove_startup_placeholder(const StartupPlaceholder& temp) noexcept
{
    try {
        const auto identity=file_identity(temp.path);
        if (identity && identity->device==temp.device && identity->inode==temp.inode)
            (void)iiFileProvider::native::File::remove(temp.path);
    } catch (...) {}
}
bool Artwork::removable_temporary() const noexcept
{
    try {
        if (!society_temporary_ || stroke_active() || !file_.isOpen()) return false;
        const auto& temp = *society_temporary_;
        const auto identity = file_identity(temp.path);
        if (!temp.files.available() || !identity || identity->device != temp.device || identity->inode != temp.inode) return false;
        DocumentFileInfo info;
        if (!DocumentFile::readStorageInfo(path_text(temp.path), info).ok() || info.revision != file_.revision()) return false;
        const auto current = document_digest(draft_, temp.authorship, temp.format);
        if (!current) return false;
        if (source_.empty()) {
            // Editing timestamps and revision may change after an Undo, but
            // author profiles, links and the active author are document data.
            if (*current != temp.initial_digest ||
                draft_.authorship.firstEditor() != temp.authorship.firstEditor() ||
                draft_.authorship.participants() != temp.authorship.participants() ||
                draft_.authorship.links() != temp.authorship.links() ||
                draft_.authorship.hasActiveAuthor() != temp.authorship.hasActiveAuthor()) return false;
        } else {
            const auto saved_identity = file_identity(source_);
            if (source_ != temp.saved_path || !temp.files.destination(source_) || !saved_identity ||
                saved_identity->device != temp.saved_device || saved_identity->inode != temp.saved_inode ||
                file_.revision() != temp.saved_revision) return false;
            Document saved;
            if (!DocumentFile::readSnapshot(path_text(source_), saved).ok()) return false;
            if (saved.authorship.dump() != draft_.authorship.dump()) return false;
            const auto saved_digest = document_digest(saved, temp.authorship, temp.format);
            if (!saved_digest || *saved_digest != *current) return false;
        }
        Document disk;
        if (!DocumentFile::readSnapshot(path_text(temp.path), disk).ok()) return false;
        if (disk.authorship.dump() != draft_.authorship.dump()) return false;
        const auto persisted = document_digest(disk, temp.authorship, temp.format);
        return persisted && *persisted == *current;
    } catch (...) { return false; }
}
void Artwork::remove_temporary(const TemporaryCanvas& temp) noexcept
{
    try {
        const auto identity = file_identity(temp.path);
        const auto saved_identity = temp.saved_path.empty() ? std::optional<FileIdentity>{} : file_identity(temp.saved_path);
        const bool saved_unchanged = temp.saved_path.empty() ||
            (saved_identity && saved_identity->device == temp.saved_device && saved_identity->inode == temp.saved_inode &&
             bool(temp.files.destination(temp.saved_path)));
        if (saved_unchanged && temp.files.available() && identity && identity->device == temp.device && identity->inode == temp.inode)
            (void)iiFileProvider::native::File::remove(temp.path);
    } catch (...) {}
}
void Artwork::close_temporary() noexcept
{
    if (!society_temporary_ && !startup_placeholder_) return;
    try {
        const auto& path=society_temporary_ ? society_temporary_->path : startup_placeholder_->path;
        iiFileProvider::native::SourceAccess access(path);
        std::lock_guard lock(access);
        bool remove = removable_temporary(), remove_placeholder=removable_startup_placeholder();
        try { cancel(); } catch (...) { remove = false; remove_placeholder=false; }
        file_.close();
        if (remove) remove_temporary(*society_temporary_);
        if (remove_placeholder) remove_startup_placeholder(*startup_placeholder_);
    } catch (...) {
        try { cancel(); } catch (...) {}
        file_.close();
    }
    society_temporary_.reset();
    startup_placeholder_.reset();
}
bool Artwork::has_selection() const noexcept { return bool(selection_); }
const RasterMask* Artwork::selection_mask() const noexcept { return selection_ ? selection_->dense.get() : nullptr; }
std::shared_ptr<const RasterMask> Artwork::selection_mask_handle() const noexcept { return selection_ ? selection_->dense : nullptr; }
std::shared_ptr<const TiledMask> Artwork::tiled_selection_handle() const noexcept { return selection_ ? selection_->tiled : nullptr; }
// Invalidate pending owner-thread confirmations before publishing a document
// event; callback observers borrow the change only during this invocation.
void Artwork::notify(const DocumentChange& change)
{
    reconcile_layer_selection();
    ++history_generation_;
    if (document_changed) document_changed(change);
    if (changed) changed();
}
// Selection-only edits can change history without changing the file revision,
// so they invalidate a pending confirmation before observers are called.
void Artwork::notify_selection()
{
    reconcile_layer_selection();
    ++history_generation_;
    if (document_changed) document_changed({DocumentChangeKind::selection, selected_});
    if (selection_changed) selection_changed();
}
DocumentChange Artwork::pixel_change(std::string id, FrameIndex frame) const
{
    DocumentChange change{DocumentChangeKind::pixels, std::move(id), {}, frame};
    if (const auto* item = layer(draft_, change.layer))
        if (const auto* asset = resolveAssetAt(draft_, *item, frame)) change.asset = assetId(*asset);
    return change;
}
bool Artwork::fail(std::string message)
{
    error_ = std::move(message);
    return false;
}
void Artwork::restore_draft()
{
    // A conflict invalidates further writes but must not discard the last
    // state this owner successfully committed. The borrowed snapshot remains
    // owned by DocumentFile and does not describe the current disk contents.
#if defined(IISHAREDCANVAS_LAST_ACKNOWLEDGED_DOCUMENT_API)
    const auto* saved = file_.lastAcknowledgedDocument();
#else
    const auto* saved = file_.document();
#endif
    if (saved) {
        auto repair = encodeIiscEdit(draft_, *saved);
        if (repair.ok()) applyIiscEdit(draft_, repair.bytes);
    }
}
bool Artwork::prepare_event(DocumentChange& change, bool bitmap, bool scene_transaction)
{
    const auto* before = file_.document();
    if (!before) return fail("The working file is unavailable");
    auto delta = bitmap ? encodeIiscBitmapEdit(*before, draft_, change.asset, change.region)
                        : encodeIiscEdit(*before, draft_);
    if (!delta.ok()) return fail(delta.error.message);
    return prepare_event(change, std::make_shared<const std::vector<std::uint8_t>>(std::move(delta.bytes)),scene_transaction);
}
bool Artwork::prepare_event(DocumentChange& change, std::shared_ptr<const std::vector<std::uint8_t>> bytes, bool scene_transaction)
{
    auto impact = std::make_shared<IiscEditImpact>();
    if (const auto error = describeIiscEdit(*bytes, *impact); error.code != IiscErrorCode::None)
        return fail(error.message);
    const auto& before = *file_.document();
#if CONGREGATION_LAYER_SLICE_API
    // A 3D layer's raster is its preview, not the authoritative scene. Reject
    // ordinary pixel edits that would leave the retained source out of sync.
    // An explicit scene transaction may replace both archive and preview.
    const auto check_scene_preview=[&](const std::string& id) {
        const auto* old=findRasterAsset(before,id);const auto* next=findRasterAsset(draft_,id);
        if (!old || !old->scene3D) return true;
        if (scene_transaction) return true;
        if (!next) return !findAsset(draft_,id);
        if (!next->scene3D) return false;
        const bool same=old->scene3D==next->scene3D || *old->scene3D==*next->scene3D;
        return same && old->pixels.width==next->pixels.width && old->pixels.height==next->pixels.height &&
               old->pixels.pixels==next->pixels.pixels;
    };
    for (const auto& id:impact->assets) if (!check_scene_preview(id))
        return fail("Rasterize the 3D layer before editing its preview pixels");
    for (const auto& pixels:impact->pixels) if (!check_scene_preview(pixels.asset))
        return fail("Rasterize the 3D layer before editing its preview pixels");
#if defined(IISHAREDCANVAS_TEXT_LAYER_API)
    const auto check_text_preview=[&](const std::string& id) {
        const auto* old=findRasterAsset(before,id);const auto* next=findRasterAsset(draft_,id);
        if (!old || !old->textSource || scene_transaction) return true;
        if (!next) return !findAsset(draft_,id);
        if (!next->textSource) return false;
        const bool same=old->textSource==next->textSource || *old->textSource==*next->textSource;
        return same && old->pixels.width==next->pixels.width && old->pixels.height==next->pixels.height &&
            old->pixels.pixels==next->pixels.pixels;
    };
    for (const auto& id:impact->assets) if (!check_text_preview(id))
        return fail("Rasterize the text layer before editing its preview pixels");
    for (const auto& pixels:impact->pixels) if (!check_text_preview(pixels.asset))
        return fail("Rasterize the text layer before editing its preview pixels");
#endif
    if (!scene_transaction) for (const auto& old_layer:before.layers) {
        const auto* old_source=staticLayerSource(old_layer);
        const auto* old_raster=old_source ? findRasterAsset(before,old_source->assetId) : nullptr;
        if (!old_raster) continue;
#if defined(IISHAREDCANVAS_TEXT_LAYER_API)
        if (!old_raster->scene3D && !old_raster->textSource) continue;
#else
        if (!old_raster->scene3D) continue;
#endif
        const auto* next_layer=findLayer(draft_,layerProperties(old_layer).id);
        if (!next_layer) continue; // Explicit layer deletion or flattening.
        const auto* next_source=staticLayerSource(*next_layer);
        const auto* next_raster=next_source ? findRasterAsset(draft_,next_source->assetId) : nullptr;
        if (old_raster->scene3D && (!next_raster || !next_raster->scene3D))
            return fail("Rasterize the 3D layer before replacing its source");
#if defined(IISHAREDCANVAS_TEXT_LAYER_API)
        if (old_raster->textSource && (!next_raster || !next_raster->textSource))
            return fail("Rasterize the text layer before replacing its source");
#endif
    }
#endif
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    if (draft_.colorEncoding) {
        // Newly introduced visual pixels must be converted before publication;
        // otherwise a gray/CMYK/high-depth document could silently acquire an
        // ordinary RGB8 layer that does not belong to its working color space.
        std::unordered_set<std::string> nativeIds,dynamicLayers;
        for (const auto& asset:draft_.assets)
            if (const auto* raster=std::get_if<RasterAsset>(&asset);raster && raster->nativeColor)
                nativeIds.insert(raster->id);
        for (const auto& group:draft_.relations.groups.groups())
            if (!group.appearance.styles.effects.empty())
                return fail("Group effects need color-aware rendering in this document mode");
        for (const auto& layer:draft_.layers) {
            const auto& properties=layerProperties(layer);const auto& appearance=properties.appearance;
            for (const auto* mask:{&appearance.rasterMask,&appearance.vectorMask,&appearance.filterMask})
                if (*mask && nativeIds.contains((*mask)->assetId))
                    return fail("A native color source cannot also be used as a mask");
            for (const auto& mask:appearance.maskStack)
                if (nativeIds.contains(mask.mask.assetId)) return fail("A native color source cannot also be used as a mask");
            if (layerRole(layer)!=LayerRole::Artwork) continue;
            if (!appearance.styles.effects.empty() || !appearance.filters.empty())
                return fail("Layer effects need color-aware rendering in this document mode");
            if (const auto* source=staticLayerSource(layer)) {
                if (!std::holds_alternative<StaticBitmapLayer>(layer) || !nativeIds.contains(source->assetId))
                    return fail("The new visual source needs native color channels");
            } else if (const auto* dynamic=std::get_if<DynamicBitmapLayer>(&layer)) {
                dynamicLayers.insert(properties.id);
                for (const auto& frame:dynamic->originalFrames)
                    if (!nativeIds.contains(frame.assetId)) return fail("A video original needs native color channels");
                if (dynamic->sourceFootage) for (const auto& id:dynamic->sourceFootage->frames)
                    if (!nativeIds.contains(id)) return fail("Source footage needs native color channels");
            } else return fail("This visual source needs color-aware rendering in the document mode");
        }
        for (const auto& frame:draft_.frames) for (const auto& key:frame.keyframes)
            if (dynamicLayers.contains(key.layerId) && !nativeIds.contains(key.assetId))
                return fail("A visual frame needs native color channels");
    }
    // A native raster owns more information than its display preview. An
    // ordinary source replacement may not discard that information while the
    // same layer survives. A mode transaction changes the document encoding
    // and is validated with all native rasters together by DocumentEditor.
    if (before.colorEncoding==draft_.colorEncoding) {
        const auto preserves_color=[&](const std::string& id) {
            const auto* old=findRasterAsset(before,id);
            if (!old || !old->nativeColor) return true;
            const auto* next=findRasterAsset(draft_,id);
            return !next ? !findAsset(draft_,id) : bool(next->nativeColor);
        };
        for (const auto& id:impact->assets) if (!preserves_color(id))
            return fail("The edit must preserve the raster's native color channels");
        for (const auto& old_layer:before.layers) {
            const auto* old_source=staticLayerSource(old_layer);
            const auto* old_raster=old_source ? findRasterAsset(before,old_source->assetId) : nullptr;
            if (!old_raster || !old_raster->nativeColor) continue;
            const auto* next_layer=findLayer(draft_,layerProperties(old_layer).id);
            if (!next_layer) continue;
            const auto* next_source=staticLayerSource(*next_layer);
            const auto* next_raster=next_source ? findRasterAsset(draft_,next_source->assetId) : nullptr;
            if (!next_raster || !next_raster->nativeColor)
                return fail("The replacement source must retain native color channels");
        }
    }
#endif
    change.timing = before.timeline.frameCount != draft_.timeline.frameCount ||
                    before.timeline.frameRate.numerator != draft_.timeline.frameRate.numerator ||
                    before.timeline.frameRate.denominator != draft_.timeline.frameRate.denominator;
    change.geometry = canvasRegion(before) != canvasRegion(draft_) || !impact->artboards.empty() ||
                      before.pixelAspectRatio != draft_.pixelAspectRatio;
    change.edit = std::move(bytes);
    change.impact = std::move(impact);
    if (document_prepared) document_prepared(change, before, draft_);
    return true;
}
void Artwork::retain_history(std::size_t cost)
{
    for (const auto& entry : redo_) history_bytes_ -= entry.bytes();
    redo_.clear();
    history_bytes_ += cost;
    while (history_bytes_ > history_budget_ || undo_.size() > HistoryCount) {
        history_bytes_ -= undo_.front().bytes();
        undo_.pop_front();
    }
}
bool Artwork::replace(Document document)
{
    if (pending_society_ && !pending_society_->available())
        return fail("Society Files storage is unavailable or has changed");
    auto next = (pending_society_ ? pending_society_->root() : directory_) / (uuid() + ".iisc");
    auto staged = std::make_unique<DocumentFile>();
    auto created = staged->create(path_text(next), document);
    if (!created.ok())
        return fail(created.message);
    std::optional<TemporaryCanvas> next_temporary;
    if (pending_society_) {
        try {
            const auto identity = file_identity(next);
            const auto digest = document_digest(*staged->document(), staged->document()->authorship,
                                                staged->document()->formatVersion);
            if (!identity || !digest) {
                staged->close();
                return fail("Cannot verify the new Society canvas");
            }
            next_temporary.emplace(TemporaryCanvas{*pending_society_, next, *digest,
                staged->document()->authorship, staged->document()->formatVersion, identity->device, identity->inode});
        } catch (...) {
            staged->close();
            return fail("Cannot prepare the new Society canvas");
        }
    }
    std::unique_ptr<iiFileProvider::native::SourceAccess> previous_access;
    std::unique_lock<iiFileProvider::native::SourceAccess> previous_lock;
    if (society_temporary_ || startup_placeholder_) {
        try {
            const auto& path=society_temporary_ ? society_temporary_->path : startup_placeholder_->path;
            previous_access = std::make_unique<iiFileProvider::native::SourceAccess>(path);
            previous_lock = std::unique_lock<iiFileProvider::native::SourceAccess>(*previous_access);
        } catch (...) {}
    }
    const bool remove_previous = previous_lock.owns_lock() && removable_temporary();
    const bool remove_placeholder = previous_lock.owns_lock() && removable_startup_placeholder();
    const auto previous_path = recovery_;
    cancel();
    staged->close();
    file_.close();
    auto opened = file_.open(path_text(next));
    if (!opened.ok()) {
        if (!previous_path.empty()) (void)file_.open(path_text(previous_path));
        return fail(opened.message);
    }
    if (remove_previous && society_temporary_) remove_temporary(*society_temporary_);
    if (remove_placeholder && startup_placeholder_) remove_startup_placeholder(*startup_placeholder_);
    society_temporary_ = std::move(next_temporary);
    startup_placeholder_.reset();
    draft_ = *file_.document();
    recovery_ = next;
    source_.clear();
    opened_source_.clear();
    creation_.reset();
    selected_ = draft_.layers.empty() ? "" : layerProperties(draft_.layers.back()).id;
    multi_selected_layers_.clear(); multi_selection_anchor_.clear();
    mask_edit_layer_.clear();group_mask_edit_group_.clear();
    undo_.clear();
    redo_.clear();
    history_bytes_ = 0;
    toggle_next_redo_ = false;
    selection_.reset();
    last_deselected_selection_.reset();
    last_deselected_domain_.reset();
    stroke_original_.reset(); stroke_original_chunks_.reset(); stroke_asset_region_.reset(); stroke_compact_ = false;
    bind();
    error_.clear();
    notify({});
    return true;
}
bool Artwork::create_in_society(const CanvasDefinition& value, const SocietyFiles& files)
{
    if (!files.available()) return fail("Society Files storage is unavailable or has changed");
    pending_society_ = files;
    try {
        const bool result = create(value);
        pending_society_.reset();
        return result;
    } catch (...) {
        pending_society_.reset();
        return fail("Cannot create the Society canvas");
    }
}
bool Artwork::create(int width, int height, bool infinite)
{
    if (infinite)
        return fail("Infinite canvas is no longer supported");
    if (width < 1 || height < 1 || width > CanvasMaximumDimension || height > CanvasMaximumDimension ||
        std::uint64_t(width) * height > CanvasMaximumPixels)
        return fail("Canvas extent exceeds the document limit");
    Document document;
    document.extent = {width, height};
    if (std::uint64_t(width) * height > 64ULL * 1024 * 1024)
        document.assets.emplace_back(ChunkedRasterAsset{"paint", {}});
    else
        document.assets.emplace_back(RasterAsset{"paint", makeRasterLayer(width, height, 0)});
    document.layers.emplace_back(
        StaticBitmapLayer{{"paint-layer", "Paint layer"}, StaticSource{"paint"}});
    return replace(std::move(document));
}
bool Artwork::create(const CanvasDefinition& value)
{
    if (value.pixel_width < 1 || value.pixel_height < 1 || value.pixel_width > CanvasMaximumDimension ||
        value.pixel_height > CanvasMaximumDimension ||
        std::uint64_t(value.pixel_width) * value.pixel_height > CanvasMaximumPixels ||
        !std::isfinite(value.ppi) || value.ppi<=0 || value.ppi>2400 ||
        (value.background != "White" && value.background != "Transparent" &&
         value.background != "Black"))
        return fail("Enter valid canvas dimensions and background");
    Document document;
    document.extent = {value.pixel_width, value.pixel_height};
#if CONGREGATION_LAYER_SLICE_API
    // Preserve the authored physical density with the document; older SDK
    // kits keep their existing format and do not infer a monitor resolution.
    document.pixelsPerInch=value.ppi;
#endif
    if (value.background != "Transparent")
    {
        VectorPath path;
        const double w = value.pixel_width, h = value.pixel_height;
        path.commands = {iiSharedCanvas::MoveTo{{0, 0}}, iiSharedCanvas::LineTo{{w, 0}}, iiSharedCanvas::LineTo{{w, h}}, iiSharedCanvas::LineTo{{0, h}},
                         iiSharedCanvas::ClosePath{}};
        path.fill = SolidPaint{value.background == "Black" ? 0xff000000U : 0xffffffffU};
        document.assets.emplace_back(VectorAsset{"canvas.background", document.extent, {path}});
        document.layers.emplace_back(StaticVectorLayer{{"canvas.background.layer", "Background"},
                                                       StaticSource{"canvas.background"}});
    }
    if (std::uint64_t(value.pixel_width) * value.pixel_height > 64ULL * 1024 * 1024)
        document.assets.emplace_back(ChunkedRasterAsset{"paint", {}});
    else
        document.assets.emplace_back(
            RasterAsset{"paint", makeRasterLayer(value.pixel_width, value.pixel_height, 0)});
    document.layers.emplace_back(
        StaticBitmapLayer{{"paint-layer", "Paint layer"}, StaticSource{"paint"}});
    if (!replace(std::move(document)))
        return false;
    creation_ = value;
    return true;
}
bool Artwork::open(const std::filesystem::path& path, std::vector<std::string>* warnings)
{
    std::string prefix;
    std::filesystem::path opened_source;
    try
    {
        // Preserve the caller's resolved source identity even for imports that
        // intentionally have no native Save association.
        opened_source = std::filesystem::absolute(path);
        auto reader = iiFileProvider::native::File::openRead(path);
        prefix = reader->read(16);
    }
    catch (const std::exception& error)
    {
        return fail(error.what());
    }
    Document doc;
    const bool native = prefix.starts_with(std::string_view{"IISC\r\n\x1a\n", 8}) ||
                        prefix.starts_with(std::string_view{"SQLite format 3\0", 16});
    if (native)
    {
        const auto read = DocumentFile::readSnapshot(path_text(path), doc);
        if (!read.ok())
            return fail(read.message.empty() ? "Cannot read the native document" : read.message);
        if (doc.canvasMode == CanvasMode::Infinite)
            return fail("Infinite canvas documents are no longer supported");
        if (!replace(std::move(doc)))
            return false;
        source_ = path;
        opened_source_ = std::move(opened_source);
        return true;
    }
    const auto extension = lower(path.extension().string());
    if ((extension == ".vrc" || extension == ".iisc") && prefix.starts_with("CONGREGATIONRC"))
    {
        try
        {
            auto bytes = iiFileProvider::native::File::read(path, maximum_canvas_bytes);
            auto legacy = decode_canvas(bytes);
            if (!legacy)
                return fail(legacy.error());
            auto migrated = migrate_legacy_canvas(*legacy);
            if (!migrated)
                return fail(migrated.error());
            if (migrated->canvasMode == CanvasMode::Infinite)
                return fail("Infinite canvas documents are no longer supported");
            if (!replace(std::move(*migrated))) return false;
            opened_source_ = std::move(opened_source);
            return true;
        }
        catch (const std::exception& error)
        {
            return fail(error.what());
        }
    }
    if (extension == ".psd" || extension == ".ora")
    {
        auto decoded = importLayeredDocument(path_text(path));
#if CONGREGATION_LAYER_SLICE_API
        // A caller that can display warnings may explicitly accept the cached
        // layer pixels of a PSD Smart Object. Other unsupported features still
        // fail, and the source file is never overwritten by this import.
        if (warnings && extension == ".psd" && !decoded.ok() &&
            decoded.result.code == MediaIoCode::UnsupportedFeature &&
            (decoded.result.message == "PSD layer feature is not supported: PlLd" ||
             decoded.result.message == "PSD layer feature is not supported: SoLd"))
            decoded = importPsdSmartObjectCaches(path_text(path));
#endif
        if (!decoded.ok())
            return fail(decoded.result.message);
        auto prepared_warnings = std::move(decoded.result.warnings);
        std::stable_partition(prepared_warnings.begin(), prepared_warnings.end(), [](const std::string& warning) {
            return warning.find("Smart Objects were imported as raster caches") != std::string::npos;
        });
        if (!replace(std::move(decoded.document)))
            return false;
        opened_source_ = std::move(opened_source);
        if (warnings) warnings->swap(prepared_warnings);
        return true;
    }
    auto bitmap = importBitmap(path_text(path));
    if (!bitmap.ok())
        return fail(bitmap.result.message);
    doc.extent = {bitmap.asset.pixels.width, bitmap.asset.pixels.height};
#if CONGREGATION_LAYER_SLICE_API
    doc.pixelsPerInch=bitmap.pixelsPerInch;
#endif
    doc.layers.emplace_back(StaticBitmapLayer{{"image-layer", path_text(path.filename())},
                                              StaticSource{bitmap.asset.id}});
    doc.assets.emplace_back(std::move(bitmap.asset));
    if (!replace(std::move(doc))) return false;
    opened_source_ = std::move(opened_source);
    return true;
}
bool Artwork::recover(const std::filesystem::path& path)
{
    if (!open(path))
        return false;
    source_.clear();
    return true;
}
bool Artwork::save(const std::filesystem::path& path)
{
    if (stroke_active())
        return fail("Finish the current stroke before saving");
    auto encoded = encodeIisc(draft_);
    if (!encoded.ok())
        return fail("Cannot encode the canonical document");
    try
    {
        iiFileProvider::native::writeCompatible(
            path, {reinterpret_cast<const char*>(encoded.bytes.data()), encoded.bytes.size()});
        source_ = path;
        error_.clear();
        return true;
    }
    catch (const std::exception& e)
    {
        return fail(e.what());
    }
}
bool Artwork::save_checked(const std::filesystem::path& path, std::optional<std::string_view> expected)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before saving");
    if (path.empty() || !path.is_absolute() || lower(path.extension().string()) != ".iisc")
        return fail("Choose an absolute Congregation canvas path");
    try {
        auto destination = path;
        if (society_temporary_) {
            const auto authorized = society_temporary_->files.destination(path);
            if (!authorized) return fail(authorized.error());
            destination = *authorized;
        }
        std::error_code error;
        const auto normalized = std::filesystem::weakly_canonical(destination, error);
        if (error) return fail("Cannot resolve the save destination");
        const auto working = std::filesystem::weakly_canonical(recovery_, error);
        if (error || normalized == working) return fail("Choose a different path from the working file");
        const auto destination_status = std::filesystem::symlink_status(destination, error);
        if (error && error != std::errc::no_such_file_or_directory)
            return fail("Cannot inspect the save destination");
        if (!error && std::filesystem::exists(destination_status)) {
            if (!std::filesystem::is_regular_file(destination_status) || std::filesystem::is_symlink(destination_status))
                return fail("The save destination must be a regular file");
            error.clear();
            if (std::filesystem::equivalent(destination, recovery_, error) && !error)
                return fail("The save destination aliases the working file");
            if (error && error != std::errc::no_such_file_or_directory)
                return fail("Cannot verify the save destination identity");
        }
        auto encoded = encodeIisc(draft_);
        if (!encoded.ok()) return fail("Cannot encode the canonical document");
        // Complete all potentially allocating source-path preparation before
        // publication. Association changes only after the checked write.
        auto next_source = destination;
        auto next_society_saved_path = destination;
        const std::string_view bytes(reinterpret_cast<const char*>(encoded.bytes.data()), encoded.bytes.size());
        if (expected) iiFileProvider::native::File::update(destination, *expected, bytes);
        else iiFileProvider::native::File::create(destination, bytes);
        source_.swap(next_source);
        if (society_temporary_) {
            if (const auto saved = file_identity(destination)) {
                society_temporary_->saved_path.swap(next_society_saved_path);
                society_temporary_->saved_device = saved->device;
                society_temporary_->saved_inode = saved->inode;
                society_temporary_->saved_revision = file_.revision();
            }
        }
        error_.clear();
        return true;
    } catch (const std::exception& error) {
        return fail(error.what());
    }
}
bool Artwork::revert_to_saved()
{
    if (stroke_active()) return fail("Finish the current stroke before reverting");
    if (source_.empty()) return fail("Save the document before reverting");
    const auto* before = file_.document();
    if (!file_.isOpen() || !before) return fail("The working file is unavailable");
    try {
        Document saved;
        const auto read = DocumentFile::readSnapshot(path_text(source_), saved);
        if (!read.ok()) return fail(read.message.empty() ? "Cannot read the saved document" : read.message);
        if (saved.canvasMode != CanvasMode::Finite) return fail("Infinite canvas documents are no longer supported");
        auto edit = encodeIiscEdit(*before, saved);
        if (!edit.ok()) return fail(edit.error.message);
        IiscEditImpact impact;
        if (const auto error = describeIiscEdit(edit.bytes, impact); error.code != IiscErrorCode::None)
            return fail(error.message);
        if (!impact.changed && before->formatVersion.major == saved.formatVersion.major &&
            before->formatVersion.minor == saved.formatVersion.minor) {
            error_.clear();
            return true;
        }
        // The ordinary edit publisher validates the working revision, owns the
        // inverse payload and selection transition, and commits atomically.
        return receive_edit({reinterpret_cast<const char*>(edit.bytes.data()), edit.bytes.size()});
    } catch (const std::bad_alloc&) {
        return fail("Insufficient memory to restore the saved document");
    }
}
bool Artwork::save_in_society(const std::filesystem::path& path)
{
    if (!society_temporary_) return fail("The canvas is not associated with Society Files");
    const auto destination = society_temporary_->files.destination(path);
    if (!destination) return fail(destination.error());
    if (*destination == recovery_) return fail("Choose a new path for the saved canvas");
    if (!save(*destination)) return false;
    const auto saved = file_identity(*destination);
    if (saved) {
        society_temporary_->saved_path = *destination;
        society_temporary_->saved_device = saved->device;
        society_temporary_->saved_inode = saved->inode;
        society_temporary_->saved_revision = file_.revision();
    }
    return true;
}
bool Artwork::export_image(const std::filesystem::path& path, std::string format)
{
    if (stroke_active())
        return fail("Finish the current stroke before export");
    MediaIoResult result;
    if (format == "psd")
        result = exportPsd(draft_, path_text(path), {.overwrite = true});
    else
    {
        BitmapExportOptions options;
        options.format = std::move(format);
        options.overwrite = true;
        result = exportBitmapFrame(draft_, 0, path_text(path), options);
    }
    if (!result.ok())
        return fail(result.message);
    error_.clear();
    return true;
}
bool Artwork::bind()
{
    raster_.unbind();
    chunks_.unbind();
    auto* current = layer(draft_, selected_);
    if (!current) {
        mask_edit_layer_.clear();
        return false;
    }
    if (mask_edit_layer_ != selected_) mask_edit_layer_.clear();
    if (!mask_edit_layer_.empty()) {
        const auto& mask = layerProperties(*current).appearance.rasterMask;
        if (mask) if (const auto* value=findRasterAsset(draft_,mask->assetId)) {
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
            // A high-precision mask is bound to a detached preview when a
            // stroke starts, so selecting it must not bind its durable data.
            if (value->nativeMask) return true;
#endif
            return raster_.bind(draft_,mask->assetId);
        }
        mask_edit_layer_.clear();
    }
    auto* source = staticLayerSource(*current);
    if (!source)
        return false;
    auto* asset = findAsset(draft_, source->assetId);
    if (!asset)
        return false;
    if (std::holds_alternative<RasterAsset>(*asset))
        return raster_.bind(draft_, source->assetId);
    if (std::holds_alternative<ChunkedRasterAsset>(*asset))
        return chunks_.bind(draft_, source->assetId);
    return false;
}
bool Artwork::replace_frame_bitmap(DocumentEditor& editor, FrameIndex frame,
                                   RasterLayer pixels, std::string& replacement
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                                   ,std::shared_ptr<const NativeRasterColor> preparedColor
#endif
                                   )
{
    const auto* selected = layer(draft_, selected_);
    if (!selected || frame >= draft_.timeline.frameCount)
        return fail("Select a bitmap layer on the current frame");
    const auto* asset = resolveAssetAt(draft_, *selected, frame);
    const auto* bitmap = asset ? std::get_if<RasterAsset>(asset) : nullptr;
    if (!bitmap) return fail("The current frame has no editable bitmap");
    const std::string prior = bitmap->id;
    const bool dynamic = std::holds_alternative<DynamicBitmapLayer>(*selected);
    const bool is_static = std::holds_alternative<StaticBitmapLayer>(*selected);
    if (!dynamic && !is_static) return fail("Select a bitmap layer on the current frame");
    const auto range = layerProperties(*selected).frameRange;
    const bool one_frame = draft_.timeline.frameCount == 1 ||
        (range && range->firstFrame == frame && range->lastFrame == frame);
    const bool restore_next = dynamic && frame + 1 < draft_.timeline.frameCount &&
        !findKeyframe(draft_, selected_, frame + 1);
    replacement = uuid();
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    std::shared_ptr<const NativeRasterColor> nativeColor;
    if (preparedColor) {
        if (!bitmap->nativeColor || !draft_.colorEncoding || preparedColor->preview!=pixels.pixels)
            return fail("The prepared native color replacement is invalid");
        nativeColor=std::move(preparedColor);
    } else if (bitmap->nativeColor) {
        if (!draft_.colorEncoding) return fail("The native raster has no color encoding");
        if (pixels.width==bitmap->pixels.width && pixels.height==bitmap->pixels.height &&
            pixels.pixels==bitmap->pixels.pixels) nativeColor=bitmap->nativeColor;
        else {
            auto converted=prepare_native_preview_edit(*draft_.colorEncoding,*bitmap,replacement,pixels,history_budget_);
            if (!converted) return fail(converted.error());
            pixels=std::move(converted->pixels);nativeColor=std::move(converted->nativeColor);
        }
    }
#endif
    auto apply = [&](const DocumentEditResult& result) {
        return result.ok() || fail(result.message.empty() ? "Cannot replace frame bitmap" : result.message);
    };
    if (dynamic) {
        RasterAsset content{replacement,std::move(pixels)};
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        content.nativeColor=std::move(nativeColor);
#endif
        if (!apply(editor.setDynamicFrameContent(selected_, frame, std::move(content)))) return false;
        if (restore_next && !apply(editor.insertKeyframe(selected_, frame + 1, prior))) return false;
    } else {
        if (!apply(editor.insertRasterAsset(replacement, std::move(pixels)))) return false;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        if (nativeColor) {
            auto* inserted=findRasterAsset(draft_,replacement);
            if (!inserted) return fail("The native raster replacement is unavailable");
            inserted->nativeColor=std::move(nativeColor);
        }
#endif
        if (one_frame) {
            if (!apply(editor.setStaticSource(selected_, replacement))) return false;
        } else {
            std::vector<KeyframePlacement> keys;
            if (frame > 0) keys.push_back({0, prior});
            keys.push_back({frame, replacement});
            if (frame + 1 < draft_.timeline.frameCount) keys.push_back({frame + 1, prior});
            if (!apply(editor.setKeyframedSource(selected_, std::move(keys)))) return false;
        }
    }
    if (assetReferences(draft_, prior).empty() && !apply(editor.removeAsset(prior))) return false;
    return true;
}

#if CONGREGATION_LAYER_SLICE_API
bool Artwork::replace_video_frame_bitmap(DocumentEditor& editor,FrameIndex frame,
                                         RasterLayer pixels,std::string& replacement
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                                         ,std::shared_ptr<const NativeRasterColor> preparedColor
#endif
                                         )
{
    const auto* video=findVideoLayer(draft_,selected_);
    if (!video || !draft_.timeline.frameCount) return fail("Select a source video layer");
    const auto range=video->properties.frameRange.value_or(LayerFrameRange{0,draft_.timeline.frameCount-1});
    if (frame<range.firstFrame || frame>range.lastFrame || frame>=draft_.timeline.frameCount)
        return fail("The frame is outside the video exposure");
    auto playback=video->playback;
    const auto offset=FrameIndex(frame-range.firstFrame);
    auto entry=std::lower_bound(playback.editedFrames.begin(),playback.editedFrames.end(),offset,
        [](const VideoFrameOverride& value,FrameIndex position){return value.offset<position;});
    const std::string previous=entry!=playback.editedFrames.end() && entry->offset==offset ? entry->assetId : std::string{};
    replacement=uuid();
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    const auto* original=previous.empty() ? nullptr : findRasterAsset(draft_,previous);
    std::shared_ptr<const NativeRasterColor> nativeColor;
    if (preparedColor) {
        if (!original || !original->nativeColor || !draft_.colorEncoding || preparedColor->preview!=pixels.pixels)
            return fail("The prepared native video frame is invalid");
        nativeColor=std::move(preparedColor);
    } else if (original && original->nativeColor) {
        if (!draft_.colorEncoding) return fail("The native video frame has no color encoding");
        if (pixels.width==original->pixels.width && pixels.height==original->pixels.height &&
            pixels.pixels==original->pixels.pixels) nativeColor=original->nativeColor;
        else {
            auto converted=prepare_native_preview_edit(*draft_.colorEncoding,*original,replacement,pixels,history_budget_);
            if (!converted) return fail(converted.error());
            pixels=std::move(converted->pixels);nativeColor=std::move(converted->nativeColor);
        }
    }
#endif
    if (entry!=playback.editedFrames.end() && entry->offset==offset) entry->assetId=replacement;
    else playback.editedFrames.insert(entry,{offset,replacement});
    const auto apply=[&](const DocumentEditResult& result) {
        return result.ok() || fail(result.message.empty() ? "Cannot replace the video frame" : result.message);
    };
    if (!apply(editor.insertRasterAsset(replacement,std::move(pixels)))) return false;
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    if (nativeColor) {
        auto* inserted=findRasterAsset(draft_,replacement);
        if (!inserted) return fail("The native video frame replacement is unavailable");
        inserted->nativeColor=std::move(nativeColor);
    }
#endif
    if (!apply(editor.setVideoPlayback(selected_,std::move(playback)))) return false;
    if (!previous.empty() && assetReferences(draft_,previous).empty() &&
        !apply(editor.removeAsset(previous))) return false;
    return true;
}
#endif

std::optional<Artwork::FrameSourceHistory> Artwork::capture_frame_source(const Document& doc, const std::string& id)
{
    const auto* item=layer(doc,id);if(!item)return std::nullopt;
    FrameSourceHistory result;
    if(const auto* source=staticLayerSource(*item)) result.asset=source->assetId;
    else if(keyframedLayerSource(*item)) {
        result.dynamic=true;
        for(const auto& frame:doc.frames)for(const auto& key:frame.keyframes)
            if(key.layerId==id)result.keyframes.push_back({frame.index,key.assetId});
    } else return std::nullopt;
    return result;
}
bool Artwork::restore_frame_source(const std::string& id, const FrameSourceHistory& source)
{
    DocumentEditor editor(draft_);
    const auto result=source.dynamic ? editor.setKeyframedSource(id,source.keyframes) : editor.setStaticSource(id,source.asset);
    if(!result.ok())return fail(result.message.empty()?"Cannot restore frame source":result.message);
    return true;
}

bool Artwork::replace_frame_chunked(DocumentEditor& editor, FrameIndex frame,
                                    ChunkedRasterAsset content, std::string& replacement)
{
    const auto* selected = layer(draft_, selected_);
    if (!selected || frame >= draft_.timeline.frameCount)
        return fail("Select a chunk bitmap layer on the current frame");
    const auto* resolved = resolveAssetAt(draft_, *selected, frame);
    const auto* current = resolved ? std::get_if<ChunkedRasterAsset>(resolved) : nullptr;
    if (!current || current->id != content.id) return fail("The current frame has no editable chunk bitmap");
    const auto prior = content.id;
    const bool dynamic = std::holds_alternative<DynamicBitmapLayer>(*selected);
    const bool is_static = std::holds_alternative<StaticBitmapLayer>(*selected);
    if (!dynamic && !is_static) return fail("Select a bitmap layer on the current frame");
    const auto range = layerProperties(*selected).frameRange;
    const bool one_frame = draft_.timeline.frameCount == 1 ||
        (range && range->firstFrame == frame && range->lastFrame == frame);
    const bool existing_key = dynamic && findKeyframe(draft_, selected_, frame);
    const bool restore_next = dynamic && frame + 1 < draft_.timeline.frameCount &&
        !findKeyframe(draft_, selected_, frame + 1);
    const auto apply = [&](const DocumentEditResult& result) {
        return result.ok() || fail(result.message.empty() ? "Cannot replace frame chunks" : result.message);
    };
    replacement = uuid(); content.id = replacement;
    if (!apply(editor.insertChunkedRasterAsset(std::move(content)))) return false;
    if (dynamic) {
        if (!apply(existing_key ? editor.setKeyframeAsset(selected_, frame, replacement)
                                : editor.insertKeyframe(selected_, frame, replacement))) return false;
        if (restore_next && !apply(editor.insertKeyframe(selected_, frame + 1, prior))) return false;
    } else if (one_frame) {
        if (!apply(editor.setStaticSource(selected_, replacement))) return false;
    } else {
        std::vector<KeyframePlacement> keys;
        if (frame > 0) keys.push_back({0, prior});
        keys.push_back({frame, replacement});
        if (frame + 1 < draft_.timeline.frameCount) keys.push_back({frame + 1, prior});
        if (!apply(editor.setKeyframedSource(selected_, std::move(keys)))) return false;
    }
    if (assetReferences(draft_, prior).empty() && !apply(editor.removeAsset(prior))) return false;
    return true;
}

// Reconcile session IDs after document publication. Deleted layers never
// reappear through undo as an accidental continuation of an old selection.
void Artwork::reconcile_layer_selection()
{
    if (multi_selection_anchor_ != selected_) {
        multi_selected_layers_.clear(); multi_selection_anchor_.clear(); return;
    }
    std::erase_if(multi_selected_layers_, [&](const auto& id) { return !findLayer(draft_, id); });
    if (multi_selected_layers_.size() <= 1) { multi_selected_layers_.clear(); multi_selection_anchor_.clear(); }
}

std::vector<std::string> Artwork::selected_layers() const
{
    std::vector<std::string> result;
    if (!findLayer(draft_, selected_)) return result;
    if (multi_selected_layers_.empty() || multi_selection_anchor_ != selected_) {
        result.push_back(selected_); return result;
    }
    result.reserve(multi_selected_layers_.size());
    for (const auto& item : draft_.layers) {
        const auto& id = layerProperties(item).id;
        if (std::ranges::find(multi_selected_layers_, id) != multi_selected_layers_.end()) result.push_back(id);
    }
    return result;
}

bool Artwork::select_all_layers()
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before selecting layers");
    try {
        std::vector<std::string> next; next.reserve(draft_.layers.size());
        for (const auto& item : draft_.layers) next.push_back(layerProperties(item).id);
        auto active = findLayer(draft_, selected_) ? selected_ : next.empty() ? std::string{} : next.back();
        auto anchor = active; // Complete allocations before publishing session state.
        const bool different = selected_layers() != next || selected_ != active || !mask_edit_layer_.empty() ||
                               !selected_layer_nodes_.empty();
        if (!different) { error_.clear(); return true; }
        selected_layer_nodes_.clear(); selected_node_projection_.clear(); selected_node_active_.clear();
        selected_node_layer_anchor_.clear();
        selected_.swap(active); mask_edit_layer_.clear();group_mask_edit_group_.clear();
        if (next.size() > 1) { multi_selected_layers_.swap(next); multi_selection_anchor_.swap(anchor); }
        else { multi_selected_layers_.clear(); multi_selection_anchor_.clear(); }
        (void)bind(); error_.clear();
        if (different) notify_selection();
        return true;
    } catch (const std::bad_alloc&) { return fail("Insufficient memory to select layers"); }
}

bool Artwork::select(std::string key)
{
    if (stroke_active())
        cancel();
    if (!layer(draft_, key) && !findAudioTrack(draft_, key))
        return fail("Layer no longer exists");
    const bool different = selected_ != key || !mask_edit_layer_.empty() || selected_layers().size() > 1 ||
                           !selected_layer_nodes_.empty();
    selected_layer_nodes_.clear(); selected_node_projection_.clear(); selected_node_active_.clear();
    selected_node_layer_anchor_.clear();
    selected_ = std::move(key);
    multi_selected_layers_.clear(); multi_selection_anchor_.clear();
    mask_edit_layer_.clear();group_mask_edit_group_.clear();
    bind();
    if (different) notify_selection();
    return true;
}

// Clearing an edit target unbinds the raster editors but leaves their document
// and history ownership unchanged. No external resource is accessed.
bool Artwork::deselect_layers()
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before deselecting layers");
    const bool different = !selected_.empty() || !mask_edit_layer_.empty() || !selected_layer_nodes_.empty();
    selected_layer_nodes_.clear(); selected_node_projection_.clear(); selected_node_active_.clear();
    selected_node_layer_anchor_.clear();
    selected_.clear();
    multi_selected_layers_.clear(); multi_selection_anchor_.clear();
    mask_edit_layer_.clear();group_mask_edit_group_.clear();
    (void)bind();
    error_.clear();
    if (different) notify_selection();
    return true;
}

// A mask target belongs to the selected layer and is only session state.
bool Artwork::layer_mask_selected() const noexcept
{
    if (mask_edit_layer_.empty() || mask_edit_layer_ != selected_) return false;
    const auto* item = layer(draft_, selected_);
    return item && layerProperties(*item).appearance.rasterMask.has_value();
}

bool Artwork::group_mask_selected() const
{
    if (group_mask_edit_group_.empty()) return false;
    const auto* group=draft_.relations.groups.find(group_mask_edit_group_);
    if (!group || !group->mask) return false;
    const auto nodes=selected_layer_nodes();
    return nodes.size()==1 && nodes.front()==group_mask_edit_group_ && active_layer_node()==group_mask_edit_group_;
}

// Select the owning layer or logical group's raster mask without changing
// document contents; the group path never selects a descendant as its target.
bool Artwork::select_layer_mask(std::string key)
{
    if (stroke_active()) cancel();
    if (const auto* group=draft_.relations.groups.find(key)) {
        if (!group->mask || !group->mask->coverage) return fail("The group has no raster mask");
        if (!select_layer_nodes({key},key)) return false;
        group_mask_edit_group_=std::move(key);mask_edit_layer_.clear();
        error_.clear();notify_selection();return true;
    }
    const auto* item = layer(draft_, key);
    if (!item || layerRole(*item) != LayerRole::Artwork)
        return fail("Select an artwork layer with a raster mask");
    const auto& mask = layerProperties(*item).appearance.rasterMask;
    if (!mask || !findRasterAsset(draft_, mask->assetId)) return fail("The layer has no raster mask");
    group_mask_edit_group_.clear();
    const bool different = selected_ != key || mask_edit_layer_ != key || selected_layers().size() > 1 ||
                           !selected_layer_nodes_.empty();
    selected_layer_nodes_.clear(); selected_node_projection_.clear(); selected_node_active_.clear();
    selected_node_layer_anchor_.clear();
    selected_ = key;
    multi_selected_layers_.clear(); multi_selection_anchor_.clear();
    mask_edit_layer_ = std::move(key);
    if (!bind()) { mask_edit_layer_.clear(); return fail("Cannot bind the layer mask"); }
    error_.clear();
    if (different) notify_selection();
    return true;
}
bool Artwork::select_canvas_at(Point point, FrameIndex frame)
{
    if (draft_.artboards.empty()) return true;
    if (!std::isfinite(point.x) || !std::isfinite(point.y)) return fail("Choose a point inside a canvas");
    const Artboard* target = nullptr;
    for (auto it = draft_.artboards.rbegin(); it != draft_.artboards.rend(); ++it) {
        const auto& r = it->region;
        if (it->visible && point.x >= r.origin.x && point.y >= r.origin.y &&
            point.x < double(r.origin.x) + r.extent.width && point.y < double(r.origin.y) + r.extent.height) {
            target = &*it; break;
        }
    }
    if (!target) return fail("Choose a point inside a canvas");
    if (layer_mask_selected()) {
        const auto* current = layer(draft_, selected_);
        const auto& board = current ? layerProperties(*current).artboardId : std::optional<std::string>{};
        if (board && *board == target->id && sampleLayerAt(draft_, *current, frame).visible) return true;
        return fail("The active mask belongs to a different canvas");
    }
    const auto editable = [&](const iiSharedCanvas::Layer& item) {
        const auto& p = layerProperties(item);
        return p.artboardId && *p.artboardId == target->id &&
            (std::holds_alternative<StaticBitmapLayer>(item) || std::holds_alternative<DynamicBitmapLayer>(item)) &&
            sampleLayerAt(draft_, item, frame).visible;
    };
    if (const auto* current = layer(draft_, selected_); current && editable(*current)) return true;
    for (auto it = draft_.layers.rbegin(); it != draft_.layers.rend(); ++it)
        if (editable(*it)) return select(layerProperties(*it).id);
    return fail("This canvas has no visible paint layer");
}

bool Artwork::apply_canvas_insertion(const CanvasInsertion& record, bool forward)
{
    DocumentEditor editor(draft_);
    const auto apply = [&](const DocumentEditResult& result, const char* fallback) {
        return result.ok() ? true : fail(result.message.empty() ? fallback : result.message);
    };
    if (forward) {
        if (draft_.extent != record.before || findArtboard(draft_, record.added.id) ||
            findAsset(draft_, record.asset_id) || layer(draft_, record.layer_id))
            return fail("Canvas cannot be restored in the current document");
        if (!apply(editor.setCanvasExtent(record.after), "Cannot extend the workspace")) return false;
        if (record.original) {
            if (!draft_.artboards.empty() || !apply(editor.insertArtboard(*record.original), "Cannot preserve the original canvas")) return false;
            // The original origin is zero. Assign all layers together so clipped
            // layer groups are never transiently split between artboards.
            for (const auto& id : record.original_layers) {
                auto* existing = findLayer(draft_, id);
                if (!existing || layerProperties(*existing).artboardId) return fail("Original canvas layer changed");
                layerProperties(*existing).artboardId = record.original->id;
            }
        }
        if (!apply(editor.insertArtboard(record.added), "Cannot insert the canvas")) return false;
        if (record.chunked) {
            if (!apply(editor.insertChunkedRasterAsset({record.asset_id, {}}), "Cannot create paint tiles")) return false;
        } else {
            auto pixels=makeRasterLayer(record.added.region.extent.width,record.added.region.extent.height,0);
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            std::shared_ptr<const NativeRasterColor> nativeColor;
            if (draft_.colorEncoding) {
                auto prepared=prepare_native_color_source(*draft_.colorEncoding,record.asset_id,std::move(pixels),history_budget_);
                if (!prepared) return fail(prepared.error());
                pixels=std::move(prepared->pixels);nativeColor=std::move(prepared->nativeColor);
            }
#endif
            if (!apply(editor.insertRasterAsset(record.asset_id,std::move(pixels)),"Cannot create paint pixels")) return false;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            if (nativeColor) {
                auto* inserted=findRasterAsset(draft_,record.asset_id);
                if (!inserted) return fail("The canvas paint source is unavailable");
                inserted->nativeColor=std::move(nativeColor);
            }
#endif
        }
        LayerProperties p{record.layer_id, record.added.name + " · Paint layer"};
        p.artboardId = record.added.id;
        if (!apply(editor.insertLayer(StaticBitmapLayer{std::move(p), StaticSource{record.asset_id}}),
                   "Cannot create the canvas paint layer")) return false;
    } else {
        const auto* item = layer(draft_, record.layer_id);
        const auto* source = item ? staticLayerSource(*item) : nullptr;
        if (!item || !source || source->assetId != record.asset_id ||
            layerProperties(*item).artboardId != std::optional<std::string>{record.added.id} ||
            assetReferences(draft_, record.asset_id).size() != 1)
            return fail("Canvas paint layer has unexpected references");
        for (const auto& other : draft_.layers)
            if (layerProperties(other).artboardId == std::optional<std::string>{record.added.id} &&
                layerProperties(other).id != record.layer_id)
                return fail("Canvas contains additional layers");
        if (!apply(editor.removeLayer(record.layer_id), "Cannot remove the canvas layer") ||
            !apply(editor.removeAsset(record.asset_id), "Cannot remove the canvas pixels") ||
            !apply(editor.removeArtboard(record.added.id), "Cannot remove the canvas")) return false;
        if (record.original) {
            for (const auto& id : record.original_layers) {
                auto* existing = findLayer(draft_, id);
                if (!existing || layerProperties(*existing).artboardId != std::optional<std::string>{record.original->id})
                    return fail("Original canvas layer changed");
                layerProperties(*existing).artboardId.reset();
            }
            if (!apply(editor.removeArtboard(record.original->id), "Cannot restore the original canvas")) return false;
        }
        if (!apply(editor.setCanvasExtent(record.before), "Cannot restore the workspace")) return false;
    }
    return true;
}

bool Artwork::add_canvas(const CanvasDefinition& value)
{
    if (!file_.isOpen()) return fail("The working file is unavailable; reopen it to resolve the external change");
    if (stroke_active()) return fail("Finish the current stroke before adding a canvas");
    if (draft_.canvasMode != CanvasMode::Finite || value.pixel_width < 1 || value.pixel_height < 1 ||
        value.pixel_width > CanvasMaximumDimension || value.pixel_height > CanvasMaximumDimension ||
        std::uint64_t(value.pixel_width) * value.pixel_height > CanvasMaximumPixels ||
        (value.background != "White" && value.background != "Black" && value.background != "Transparent"))
        return fail("Enter valid finite canvas dimensions and background");
    constexpr std::int64_t gap = 64;
    std::int64_t occupied_right = draft_.extent.width, occupied_bottom = draft_.extent.height;
    for (const auto& board : draft_.artboards) {
        if (board.region.origin.x < 0 || board.region.origin.y < 0)
            return fail("Documents with negative-position canvases cannot yet accept an additional canvas");
        occupied_right = std::max(occupied_right, std::int64_t(board.region.origin.x) + board.region.extent.width);
        occupied_bottom = std::max(occupied_bottom, std::int64_t(board.region.origin.y) + board.region.extent.height);
    }
    const auto right = occupied_right + gap + value.pixel_width;
    const auto height = std::max(occupied_bottom, std::int64_t(value.pixel_height));
    if (right > CanvasMaximumDimension || height > CanvasMaximumDimension ||
        std::uint64_t(right) * std::uint64_t(height) > CanvasMaximumPixels)
        return fail("The canvases exceed the finite workspace limit");
    const auto previous = selected_;
    DocumentChange event{DocumentChangeKind::structure};
    bool pendingInserted = false;
    const auto rollback = [&](std::string reason) {
        restore_draft(); selected_ = previous; bind(); return fail(std::move(reason));
    };
    try {
        auto record = std::make_shared<CanvasInsertion>();
        record->before = draft_.extent;
        record->after = {int(right), int(height)};
        if (draft_.artboards.empty()) {
            record->original = Artboard{uuid(), creation_ && !creation_->name.empty() ? creation_->name : "Canvas 1",
                                         {{0, 0}, draft_.extent}, 0, true};
            record->original_layers.reserve(draft_.layers.size());
            for (const auto& item : draft_.layers) record->original_layers.push_back(layerProperties(item).id);
        }
        const auto name = value.name.empty() ? "Canvas " + std::to_string(draft_.artboards.size() + (record->original ? 2 : 1)) : value.name;
        const auto background = value.background == "White" ? 0xffffffffU : value.background == "Black" ? 0xff000000U : 0U;
        record->added = {uuid(), name, {{int(occupied_right + gap), 0}, {value.pixel_width, value.pixel_height}}, background, true};
        record->asset_id = uuid(); record->layer_id = uuid();
        record->chunked = std::uint64_t(value.pixel_width) * value.pixel_height > 64ULL * 1024 * 1024;
        History pending;
        pending.before_selection = previous; pending.after_selection = record->layer_id;
        pending.canvas_insertion = record;
        pending.change = {DocumentChangeKind::structure};
        if (selection_) { pending.mask_change = true; pending.mask_before = selection_; }
        if (!apply_canvas_insertion(*record, true)) { auto reason = error_; return rollback(std::move(reason)); }
        selected_ = record->layer_id;
        if (draft_.authorship.dump() == file_.document()->authorship.dump()) recordDocumentChange(draft_);
        auto metadata = std::make_shared<BitmapHistoryMetadata>();
        metadata->before = file_.document()->authorship; metadata->before_version = file_.document()->formatVersion;
        metadata->after = draft_.authorship; metadata->after_version = draft_.formatVersion;
        metadata->authored_bytes = metadata->before.dump().size() + metadata->after.dump().size();
        pending.bitmap_metadata = std::move(metadata);
        const auto cost = pending.bytes();
        if (cost > history_budget_) return rollback("Canvas addition exceeds the undo budget");
        if (!prepare_event(event)) return rollback(error_);
        undo_.push_back(std::move(pending)); pendingInserted = true;
        const auto committed = file_.publishEdit(draft_, file_.revision());
        if (!committed.ok() || !committed.changed) {
            undo_.pop_back(); pendingInserted = false;
            return rollback(committed.ok() ? "Canvas addition did not change the document" : committed.message);
        }
        pendingInserted = false;
        for (const auto& entry : redo_) history_bytes_ -= entry.bytes();
        redo_.clear(); history_bytes_ += cost;
        while (history_bytes_ > history_budget_ || undo_.size() > HistoryCount) {
            history_bytes_ -= undo_.front().bytes(); undo_.pop_front();
        }
        selection_.reset();
        try { bind(); } catch (const std::bad_alloc&) { raster_.unbind(); chunks_.unbind(); }
        error_.clear();
    } catch (const std::bad_alloc&) {
        if (pendingInserted) undo_.pop_back();
        return rollback("Insufficient memory to add a canvas");
    }
    notify(event);
    return true;
}
bool Artwork::commit(std::string before_selection, std::optional<SelectionTransition> selection,
                     DocumentChange change, bool scene_transaction)
{
    const auto rollback = [&](std::string message) {
        restore_draft();
        selected_ = before_selection;
        bind();
        return fail(std::move(message));
    };
    if (change.kind == DocumentChangeKind::pixels && change.asset.empty())
        change = pixel_change(change.layer, change.frame);
    bool staged = false;
    try {
        if (!prepare_event(change,false,scene_transaction)) return rollback(error_);
        if (!change.impact->changed) {
            selected_ = before_selection;
            bind();
            error_.clear();
            return true;
        }
        if (draft_.authorship.dump() == file_.document()->authorship.dump()) {
            recordDocumentChange(draft_);
            if (!prepare_event(change,false,scene_transaction)) return rollback(error_);
        }
        auto inverse = encodeIiscEdit(draft_, *file_.document());
        if (!inverse.ok()) return rollback(inverse.error.message);
        History entry{std::move(inverse.bytes), *change.edit, before_selection, selected_};
        entry.change = {change.kind, change.layer, change.asset, change.frame, change.region, change.property};
        if (selection) {
            entry.mask_change = true;
            entry.mask_before = selection->before;
            entry.mask_after = selection->after;
        }
        const auto cost = entry.bytes();
        if (cost > history_budget_) return rollback("Edit exceeds the undo budget");
        undo_.push_back(std::move(entry));
        staged = true;
        const auto published = file_.publishEdit(draft_, file_.revision());
        if (!published.ok() || !published.changed) {
            undo_.pop_back();
            staged = false;
            return rollback(published.ok() ? "The edit did not change the document" : published.message);
        }
        staged = false;
        retain_history(cost);
        if (selection) selection_ = selection->after;
    } catch (const std::bad_alloc&) {
        if (staged) undo_.pop_back();
        return rollback("Insufficient memory for document history");
    }
    bind();
    error_.clear();
    notify(change);
    return true;
}
bool Artwork::supports_layer_property_history() const noexcept
{
    const auto* document = file_.document();
    if (!document || file_.storageVersion() != 2 || document->formatVersion.major != CurrentFormatMajor)
        return false;
    const auto minor = document->formatVersion.minor;
    return minor == CurrentFormatMinor || minor == CurrentFormatMinor - 1;
}

bool Artwork::edit_layer_property(std::string key, LayerPropertyField field, LayerPropertyValue value, DocumentChange change)
{
    cancel();
    change.property = field;
    bool pending = false;
    try {
        auto* item = findLayer(draft_, key);
        const auto* saved = file_.document() ? findLayer(*file_.document(), key) : nullptr;
        if (!item || !saved) return fail("Layer not found");
        if (!LayerChange::same(field, LayerChange::read(draft_, *item, field),
                               LayerChange::read(*file_.document(), *saved, field)) ||
            draft_.authorship.dump() != file_.document()->authorship.dump() ||
            draft_.formatVersion.major != file_.document()->formatVersion.major ||
            draft_.formatVersion.minor != file_.document()->formatVersion.minor)
            return fail("Layer state changed outside the edit history");

        auto record = std::make_shared<LayerChange>(LayerChange{
            std::move(key), field, LayerChange::read(draft_, *item, field), std::move(value)});
        if (LayerChange::same(field, record->before, record->after)) {
            const auto result = file_.publishLayerProperties(draft_, record->id, draft_.authorship,
                                                              draft_.formatVersion, file_.revision());
            if (!result.ok()) return fail(result.message);
            error_.clear();
            return true;
        }

        LayerPropertyGuard rollback(draft_, *item, field);
        DocumentEditor editor(draft_);
        const auto edited = record->apply(editor, true);
        if (!edited.ok() || !edited.changed)
            return fail(edited.message.empty() ? "Document edit was rejected" : edited.message);

        auto metadata = std::make_shared<BitmapHistoryMetadata>();
        metadata->before = rollback.beforeAuthorship(); metadata->before_version = rollback.beforeVersion();
        metadata->after = draft_.authorship; metadata->after_version = draft_.formatVersion;
        metadata->authored_bytes = metadata->before.dump().size() + metadata->after.dump().size();
        History entry;
        entry.before_selection = selected_; entry.after_selection = selected_;
        entry.change = change; entry.layer_property = std::move(record); entry.bitmap_metadata = metadata;
        const auto cost = entry.bytes();
        if (cost > history_budget_) return fail("Edit exceeds the undo budget");

        if (!prepare_event(change)) return false;
        undo_.push_back(std::move(entry)); pending = true;
        const auto savedResult = file_.publishLayerProperties(draft_, undo_.back().layer_property->id,
            metadata->before, metadata->before_version, file_.revision());
        if (!savedResult.ok() || !savedResult.changed) {
            undo_.pop_back(); pending = false;
            return fail(savedResult.ok() ? "Layer edit did not change the document" : savedResult.message);
        }
        rollback.commit(); pending = false;
        for (const auto& old : redo_) history_bytes_ -= old.bytes();
        redo_.clear(); history_bytes_ += cost;
        while (history_bytes_ > history_budget_ || undo_.size() > HistoryCount) {
            history_bytes_ -= undo_.front().bytes(); undo_.pop_front();
        }
        error_.clear();
    } catch (const std::bad_alloc&) {
        if (pending) undo_.pop_back();
        return fail("Insufficient memory for layer edit history");
    } catch (const std::exception& exception) {
        if (pending) undo_.pop_back();
        return fail(exception.what());
    }
    notify(change);
    return true;
}

bool Artwork::edit(const std::function<bool(DocumentEditor&)>& action, DocumentChange change, bool scene_transaction)
{
    if (!file_.isOpen())
        return fail("The working file is unavailable; reopen it to resolve the external change");
    cancel();
    auto selection = selected_;
    DocumentEditor editor(draft_);
    if (!action(editor))
    {
        auto failure = editor.lastResult().message;
        restore_draft();
        selected_ = std::move(selection);
        bind();
        return fail(failure.empty() ? "Document edit was rejected" : failure);
    }
    return commit(std::move(selection), std::nullopt, std::move(change),scene_transaction);
}
bool Artwork::add_layer(std::string name)
{
    return add_layer(NewLayerType::raster, std::move(name));
}

bool Artwork::apply_empty_layer_insertion(const EmptyLayerInsertion& record, bool forward)
{
    DocumentEditor editor(draft_);
    const auto apply = [&](const DocumentEditResult& result, const char* fallback) {
        return result.ok() ? true : fail(result.message.empty() ? fallback : result.message);
    };
    if (record.type == NewLayerType::audio) {
        if (forward) return apply(editor.insertAudioTrack({record.layer_id, record.name}), "Cannot create audio track");
        const auto* track = findAudioTrack(draft_, record.layer_id);
        if (!track || !track->clips.empty()) return fail("Audio track has unexpected content");
        return apply(editor.removeAudioTrack(record.layer_id), "Cannot remove audio track");
    }
    const auto before = record.frame_count_before;
    const auto after = record.frame_range ? std::max(before, record.frame_range->lastFrame + 1) : before;
    const bool extends_timeline = after != before;
    if (extends_timeline && draft_.timeline.frameCount != (forward ? before : after))
        return fail("Layer history no longer matches the document timing");

    if (forward) {
        if (findAsset(draft_, record.asset_id) || layer(draft_, record.layer_id))
            return fail("The new layer identity is already in use");
        if (extends_timeline && !apply(editor.setFrameCount(after), "Cannot extend the document timeline"))
            return false;
        const bool bitmap = record.type == NewLayerType::raster || record.type == NewLayerType::animated_raster;
        if (bitmap) {
            if (record.chunked) {
                if (!apply(editor.insertChunkedRasterAsset({record.asset_id, {}}), "Cannot create raster tiles")) return false;
            } else {
                auto pixels=makeRasterLayer(record.extent.width,record.extent.height,0);
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                std::shared_ptr<const NativeRasterColor> nativeColor;
                if (draft_.colorEncoding) {
                    auto converted=prepare_native_color_source(*draft_.colorEncoding,record.asset_id,pixels,history_budget_);
                    if (!converted) return fail(converted.error());
                    pixels=std::move(converted->pixels);nativeColor=std::move(converted->nativeColor);
                }
#endif
                if (!apply(editor.insertRasterAsset(record.asset_id,std::move(pixels)),"Cannot create raster pixels")) return false;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                if (nativeColor) {
                    auto* inserted=findRasterAsset(draft_,record.asset_id);
                    if (!inserted) return fail("The native raster source is unavailable");
                    inserted->nativeColor=std::move(nativeColor);
                }
#endif
            }
        } else if (!apply(editor.insertVectorAsset(record.asset_id, record.extent, {}), "Cannot create vector content")) return false;
        LayerProperties properties{record.layer_id, record.name};
        properties.artboardId = record.artboard;
        properties.frameRange = record.frame_range;
        const auto representation = bitmap ? LayerRepresentation::Bitmap : LayerRepresentation::Vector;
        if (record.frame_range) {
#if CONGREGATION_LAYER_SLICE_API
            if (record.type==NewLayerType::animated_raster) {
                // Keep the sparse or finite transparent original independently
                // referenced so each painted frame can later be restored.
                DynamicBitmapLayer layer{std::move(properties),{},{{0,record.asset_id}}};
                return apply(editor.insertKeyframedLayer(std::move(layer),{{0,record.asset_id}}),
                             "Cannot create an animated layer");
            }
#endif
            return apply(editor.insertDynamicLayer(std::move(properties), representation,
                         // The SDK's frame-zero owner is hidden outside the
                         // layer's exposure; it does not move the playhead.
                         {{0, record.asset_id}}), "Cannot create animated layer");
        }
        return apply(editor.insertStaticLayer(std::move(properties), representation, record.asset_id), "Cannot create layer");
    }
    const auto* item = layer(draft_, record.layer_id);
    const auto refs = assetReferences(draft_, record.asset_id);
    if (!item || refs.empty() || std::ranges::any_of(refs,[&](const auto& ref) {
        return ref.layerIndex>=draft_.layers.size() || layerProperties(draft_.layers[ref.layerIndex]).id!=record.layer_id;
    }))
        return fail("New layer has unexpected asset references");
    if (!apply(editor.removeLayer(record.layer_id), "Cannot remove the new layer") ||
        !apply(editor.removeAsset(record.asset_id), "Cannot remove the new layer content"))
        return false;
    return !extends_timeline || apply(editor.setFrameCount(before), "Cannot restore the document timeline");
}

bool Artwork::add_layer(NewLayerType type, std::string name)
{
    return add_layer_at(type, std::move(name), 0);
}

bool Artwork::add_blank_video_layer(iiSharedCanvas::FrameIndex frame, std::string name)
{
    return add_layer_at(NewLayerType::animated_raster, std::move(name), frame);
}

bool Artwork::add_layer_at(NewLayerType type, std::string name, iiSharedCanvas::FrameIndex start)
{
    if (!file_.isOpen()) return fail("The working file is unavailable; reopen it to resolve the external change");
    if (stroke_active()) return fail("Finish the current stroke before creating a layer");
    const auto option = std::ranges::find(layer_creation_options, type, &NewLayerOption::type);
    if (option == layer_creation_options.end() || option->source != LayerSourceRequirement::none)
        return fail("This layer type requires a source file");
    const auto previous = selected_;
    DocumentChange event{DocumentChangeKind::structure};
    bool pendingInserted = false;
    const auto rollback = [&](std::string reason) {
        restore_draft(); selected_ = previous; bind(); return fail(std::move(reason));
    };
    try {
        auto record = std::make_shared<EmptyLayerInsertion>();
        record->type = type; record->layer_id = uuid(); record->asset_id = uuid();
        record->name = name.empty() ? std::string(option->label) : std::move(name);
        record->extent = draft_.extent;
        record->frame_count_before = draft_.timeline.frameCount;
        if (type == NewLayerType::animated_raster || type == NewLayerType::animated_vector) {
            record->frame_range = iiSharedCanvas::defaultDynamicLayerTimelineRange(draft_.timeline.frameRate);
            if (!record->frame_range) return fail("Cannot represent a five-second layer at this frame rate");
            // The document stores a frame count, so the last occupied frame
            // must leave room for the exclusive end without unsigned wrap.
            if (start >= draft_.timeline.frameCount ||
                record->frame_range->lastFrame >= std::numeric_limits<iiSharedCanvas::FrameIndex>::max() - start)
                return fail("The playhead or video duration is outside the document timeline");
            record->frame_range->firstFrame = start;
            record->frame_range->lastFrame += start;
        }
        if (type != NewLayerType::audio) {
            if (const auto* board = layer_artboard(draft_, previous)) {
                record->artboard = board->id; record->extent = board->region.extent;
            }
            record->chunked = draft_.canvasMode == CanvasMode::Infinite ||
                std::uint64_t(record->extent.width) * record->extent.height > 64ULL * 1024 * 1024;
        }
        History pending; pending.before_selection = previous; pending.after_selection = record->layer_id;
        pending.empty_layer_insertion = record;
        pending.change = {DocumentChangeKind::structure};
        if (!apply_empty_layer_insertion(*record, true)) { auto reason = error_; return rollback(std::move(reason)); }
        selected_ = record->layer_id;
        if (draft_.authorship.dump() == file_.document()->authorship.dump()) recordDocumentChange(draft_);
        auto metadata = std::make_shared<BitmapHistoryMetadata>();
        metadata->before = file_.document()->authorship; metadata->before_version = file_.document()->formatVersion;
        metadata->after = draft_.authorship; metadata->after_version = draft_.formatVersion;
        metadata->authored_bytes = metadata->before.dump().size() + metadata->after.dump().size();
        pending.bitmap_metadata = std::move(metadata);
        const auto cost = pending.bytes();
        if (cost > history_budget_) return rollback("Layer creation exceeds the undo budget");
        if (!prepare_event(event)) return rollback(error_);
        undo_.push_back(std::move(pending)); pendingInserted = true;
        const auto committed = file_.publishEdit(draft_, file_.revision());
        if (!committed.ok() || !committed.changed) {
            undo_.pop_back(); pendingInserted = false;
            return rollback(committed.ok() ? "Layer creation did not change the document" : committed.message);
        }
        pendingInserted = false;
        for (const auto& entry : redo_) history_bytes_ -= entry.bytes();
        redo_.clear(); history_bytes_ += cost;
        while (history_bytes_ > history_budget_ || undo_.size() > HistoryCount) {
            history_bytes_ -= undo_.front().bytes(); undo_.pop_front();
        }
        try { bind(); } catch (const std::bad_alloc&) { raster_.unbind(); chunks_.unbind(); }
        error_.clear();
    } catch (const std::bad_alloc&) {
        if (pendingInserted) undo_.pop_back();
        return rollback("Insufficient memory to create a layer");
    }
    notify(event);
    return true;
}

bool Artwork::add_layer_from_file(NewLayerType type, const std::filesystem::path& path)
{
    if (stroke_active()) return fail("Finish the current stroke before importing a layer");
    const auto option = std::ranges::find(layer_creation_options, type, &NewLayerOption::type);
    if (option == layer_creation_options.end() || option->source != LayerSourceRequirement::native_layer)
        return fail("This layer type does not use a native source file");
    try {
        Document source;
        const auto read = DocumentFile::readSnapshot(path_text(path), source);
        if (!read.ok()) return fail(read.message.empty() ? "Cannot read the source document" : read.message);
        const auto found = std::ranges::find_if(source.layers, [&](const auto& item) { return matches_new_layer_type(item, type); });
        if (found == source.layers.end()) return fail("The source document has no matching layer type");
        const auto index = std::size_t(found - source.layers.begin());
        auto imported = *found;
        auto& properties = layerProperties(imported);
        const auto original_id = properties.id;
        if (properties.appearance.clippedToBelow)
            return fail("Import the clipping base together with this layer before creating it");
        const auto* board = layer_artboard(draft_, selected_);
        properties.id = uuid();
        properties.artboardId = board ? std::optional<std::string>{board->id} : std::nullopt;
        std::map<std::string, std::string> ids;
        std::vector<Asset> assets;
        for (const auto& asset : source.assets) {
            const auto& old_id = assetId(asset);
            const auto refs = assetReferences(source, old_id);
            if (std::ranges::none_of(refs, [&](const auto& ref) { return ref.layerIndex == index; })) continue;
            auto copy = asset;
            const auto next_id = uuid(); ids.emplace(old_id, next_id);
            std::visit([&](auto& value) { value.id = next_id; }, copy);
            assets.push_back(std::move(copy));
        }
        const auto remap = [&](std::string& id) {
            const auto it = ids.find(id);
            if (it == ids.end()) return false;
            id = it->second; return true;
        };
        if (auto* content = staticLayerSource(imported); content && !remap(content->assetId))
            return fail("The source layer content is missing");
#if CONGREGATION_LAYER_SLICE_API
        if (auto* video=std::get_if<VideoLayer>(&imported))
            for (auto& frame:video->playback.editedFrames)
                if (!remap(frame.assetId)) return fail("The edited source video frame is missing");
        if (auto* video=std::get_if<DynamicBitmapLayer>(&imported))
        {
            for (auto& frame:video->originalFrames)
                if (!remap(frame.assetId)) return fail("The original video frame is missing");
            if (video->sourceFootage) for (auto& id:video->sourceFootage->frames)
                if (!remap(id)) return fail("The source footage frame is missing");
        }
#endif
        auto remap_mask = [&](std::optional<iiSharedCanvas::LayerMask>& mask) { return !mask || remap(mask->assetId); };
        auto& appearance = properties.appearance;
        if (!remap_mask(appearance.rasterMask) || !remap_mask(appearance.vectorMask) || !remap_mask(appearance.filterMask))
            return fail("The source layer mask is missing");
        for (auto& entry : appearance.maskStack)
            if (!remap(entry.mask.assetId)) return fail("The source layer mask is missing");
        std::vector<KeyframePlacement> keys;
        if (keyframedLayerSource(imported)) {
            for (const auto& frame : source.frames) for (const auto& key : frame.keyframes) {
                if (key.layerId != original_id) continue;
                if (frame.index >= draft_.timeline.frameCount)
                    return fail("The source layer has keyframes beyond the current timeline");
                auto asset = key.assetId;
                if (!remap(asset)) return fail("The source layer keyframe content is missing");
                keys.push_back({frame.index, std::move(asset)});
            }
        }
        const auto selected = properties.id;
        return edit([&](DocumentEditor& editor) {
            for (auto& asset : assets) if (!insert_imported_asset(editor, std::move(asset)).ok()) return false;
            const auto result = keyframedLayerSource(imported)
                ? editor.insertKeyframedLayer(std::move(imported), std::move(keys))
                : editor.insertLayer(std::move(imported));
            if (!result.ok()) return false;
            selected_ = selected; return true;
        });
    } catch (const std::bad_alloc&) {
        return fail("Insufficient memory to import the source layer");
    }
}
bool Artwork::duplicate_layer()
{
    if (selected_layers().size() > 1) return fail("This command requires a single selected layer");
    cancel();
    auto* original = layer(draft_, selected_);
    if (!original)
        return false;
    auto copy = *original;
    auto& properties = layerProperties(copy);
    properties.id = uuid();
    properties.name += " copy";
    auto* source = staticLayerSource(copy);
    if (!source)
        return fail("Animated layer duplication needs an explicit frame");
    auto* original_asset = findAsset(draft_, source->assetId);
    if (!original_asset)
        return false;
    auto asset = *original_asset;
    std::visit(
        [&](auto& value)
        {
            value.id = uuid();
            source->assetId = value.id;
        },
        asset);
    return edit(
        [&](DocumentEditor& editor)
        {
            auto inserted = std::visit(
                [&](auto value) -> DocumentEditResult
                {
                    using T = std::decay_t<decltype(value)>;
                    if constexpr (std::same_as<T, RasterAsset>) {
                        const auto id=value.id;
#if CONGREGATION_LAYER_SLICE_API
                        auto scene=value.scene3D;
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                        auto nativeColor=value.nativeColor;
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
                        auto nativeMask=value.nativeMask;
#endif
#endif
#endif
#if defined(IISHAREDCANVAS_TEXT_LAYER_API)
                        auto result=value.textSource
                            ? editor.insertTextRasterAsset(std::move(value.id),std::move(value.pixels),*value.textSource)
                            : editor.insertRasterAsset(std::move(value.id),std::move(value.pixels));
#else
                        auto result=editor.insertRasterAsset(std::move(value.id),std::move(value.pixels));
#endif
#if CONGREGATION_LAYER_SLICE_API
                        if (result.ok() && (scene
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                            || nativeColor
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
                            || nativeMask
#endif
#endif
                            )) {
                            auto* inserted=findRasterAsset(draft_,id);
                            if (!inserted) return {DocumentEditCode::InvalidArgument,false,{},"The copied raster is unavailable"};
                            inserted->scene3D=std::move(scene);
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                            inserted->nativeColor=std::move(nativeColor);
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
                            inserted->nativeMask=std::move(nativeMask);
#endif
#endif
                        }
#endif
                        return result;
                    }
                    else if constexpr (std::same_as<T, ChunkedRasterAsset>)
                        return editor.insertChunkedRasterAsset(std::move(value));
                    else if constexpr (std::same_as<T, VectorAsset>)
                        return editor.insertVectorAsset(std::move(value.id), value.viewport,
                                                        std::move(value.paths));
                    else
                        return {DocumentEditCode::InvalidArgument,
                                false,
                                {},
                                "Duplicate requires a bitmap or vector layer"};
                },
                asset);
            if (!inserted.ok())
                return false;
            const auto key = properties.id;
            auto result = editor.insertLayer(std::move(copy));
            if (result.ok())
                selected_ = key;
            return result.ok();
        });
}
bool Artwork::remove_layer()
{
    if (selected_layers().size() > 1) return fail("This command requires a single selected layer");
    auto key = selected_;
    if (findAudioTrack(draft_, key))
        return edit([&](DocumentEditor& editor) {
            if (!editor.removeAudioTrack(key).ok()) return false;
            selected_ = draft_.layers.empty() ? "" : layerProperties(draft_.layers.back()).id;
            return true;
        });
    return edit(
        [&](DocumentEditor& editor)
        {
            auto* current = layer(draft_, key);
            const auto* source = current ? staticLayerSource(*current) : nullptr;
            std::vector<std::string> assets;
            if (source) assets.push_back(source->assetId);
            if (current && keyframedLayerSource(*current))
                for (const auto& frame:draft_.frames) for (const auto& entry:frame.keyframes)
                    if (entry.layerId==key) assets.push_back(entry.assetId);
            if (current) {
#if CONGREGATION_LAYER_SLICE_API
                if (const auto* video=std::get_if<VideoLayer>(current))
                    for (const auto& frame:video->playback.editedFrames) assets.push_back(frame.assetId);
                if (const auto* video=std::get_if<DynamicBitmapLayer>(current))
                {
                    for (const auto& frame:video->originalFrames) assets.push_back(frame.assetId);
                    if (video->sourceFootage) for (const auto& id:video->sourceFootage->frames) assets.push_back(id);
                }
#endif
                const auto& appearance = layerProperties(*current).appearance;
                // Masks can be shared with other layers or other mask slots.
                for (const auto* mask : {&appearance.rasterMask, &appearance.vectorMask, &appearance.filterMask})
                    if (*mask) assets.push_back((*mask)->assetId);
                for (const auto& entry : appearance.maskStack) assets.push_back(entry.mask.assetId);
            }
            if (!editor.removeLayer(key).ok())
                return false;
            std::ranges::sort(assets);
            assets.erase(std::unique(assets.begin(), assets.end()), assets.end());
            for (const auto& asset : assets) {
                if (findAsset(draft_, asset) && assetReferences(draft_, asset).empty() &&
                    !editor.removeAsset(asset).ok())
                    return false;
            }
            selected_ = draft_.layers.empty() ? "" : layerProperties(draft_.layers.back()).id;
            return true;
        });
}

// Initialize mask coverage from the canvas selection in the layer's coordinates.
bool Artwork::create_layer_mask(FrameIndex frame, LayerMaskInitialization initialization)
{
    const auto nodes=selected_layer_nodes();
    if (std::ranges::any_of(nodes,[&](const auto& id){return draft_.relations.groups.find(id)!=nullptr;})) {
        if (nodes.size()!=1) return fail("Select one layer or group before creating a mask");
        return create_group_mask(nodes.front(),frame,initialization);
    }
    if (selected_layers().size() > 1) return fail("This command requires a single selected layer");
    if (stroke_active()) return fail("Finish the current stroke before creating a mask");
    const auto* item = layer(draft_, selected_);
    if (!item || layerRole(*item) != LayerRole::Artwork)
        return fail("Select an artwork layer before creating a mask");
    if (initialization != LayerMaskInitialization::automatic &&
        initialization != LayerMaskInitialization::reveal_all &&
        initialization != LayerMaskInitialization::hide_all &&
        initialization != LayerMaskInitialization::reveal_selection &&
        initialization != LayerMaskInitialization::hide_selection)
        return fail("Invalid layer mask initialization");
    if (layerProperties(*item).appearance.rasterMask) {
        if (initialization == LayerMaskInitialization::automatic) return select_layer_mask(selected_);
        return fail("The selected layer already has a raster mask");
    }
    if (frame >= draft_.timeline.frameCount) return fail("The current frame is outside the document timeline");
    const bool use_selection = initialization == LayerMaskInitialization::reveal_selection ||
        initialization == LayerMaskInitialization::hide_selection ||
        (initialization == LayerMaskInitialization::automatic && selection_);
    const bool inverted = initialization == LayerMaskInitialization::hide_all ||
        initialization == LayerMaskInitialization::hide_selection;
    if (use_selection && !selection_) return fail("Select pixels before creating a selection-based mask");

    const auto sampled = sampleLayerAt(draft_, *item, frame);
    const auto bounds = assetBoundsForCanvas(active_canvas_region(), sampled.transform);
    if (!bounds) return fail("Cannot map the canvas to the selected layer");
    const auto count = std::uint64_t(bounds->extent.width) * std::uint64_t(bounds->extent.height);
    if (count > history_budget_ / sizeof(std::uint32_t))
        return fail("Layer mask exceeds the working or undo budget");
    try {
        auto pixels = makeRasterLayer(bounds->extent.width, bounds->extent.height,
                                      inverted ? 0xff000000U : 0xffffffffU);
        if (use_selection) {
            for (int y = 0; y < pixels.height; ++y) for (int x = 0; x < pixels.width; ++x) {
                const double lx = bounds->origin.x + x + .5, ly = bounds->origin.y + y + .5;
                const double wx = sampled.transform.m11*lx + sampled.transform.m21*ly + sampled.transform.translationX;
                const double wy = sampled.transform.m12*lx + sampled.transform.m22*ly + sampled.transform.translationY;
                const auto coverage = std::uint32_t(selection_coverage(wx, wy));
                const auto value = inverted ? 255U - coverage : coverage;
                pixels.pixels[std::size_t(y)*pixels.width+x] = 0xff000000U | (value<<16) | (value<<8) | value;
            }
        }
        const auto key = selected_, asset = uuid();
        auto appearance = layerProperties(*item).appearance;
        iiSharedCanvas::LayerMask value;
        value.assetId = asset;
        value.outsideCoverage = use_selection ? (inverted ? 1 : 0) : (inverted ? 0 : 1);
        value.transform.translationX = bounds->origin.x;
        value.transform.translationY = bounds->origin.y;
        appearance.rasterMask = std::move(value);
        if (!edit([&](DocumentEditor& editor) {
                return editor.insertRasterAsset(asset, std::move(pixels)).ok() &&
                       editor.setLayerAppearance(key, std::move(appearance)).ok();
            }, {DocumentChangeKind::properties, key})) return false;
        return select_layer_mask(key);
    } catch (const std::bad_alloc&) {
        return fail("Insufficient memory to create a layer mask");
    }
}

// Keep coverage pixels and mask ownership intact while changing whether the
// renderer applies the mask. Existing document history owns the reversible edit.
bool Artwork::set_layer_mask_enabled(bool enabled)
{
    const auto nodes=selected_layer_nodes();
    if (std::ranges::any_of(nodes,[&](const auto& id){return draft_.relations.groups.find(id)!=nullptr;})) {
        if (nodes.size()!=1) return fail("Select one layer or group before changing a mask");
        return set_group_mask_enabled(nodes.front(),enabled);
    }
    if (selected_layers().size() > 1) return fail("This command requires a single selected layer");
    if (stroke_active()) return fail("Finish the current stroke before changing a mask");
    const auto* item = layer(draft_, selected_);
    if (!item || !layerProperties(*item).appearance.rasterMask)
        return fail("The selected layer has no raster mask");
    const auto key = selected_;
    auto appearance = layerProperties(*item).appearance;
    if (appearance.rasterMask->enabled == enabled) { error_.clear(); return true; }
    appearance.rasterMask->enabled = enabled;
    return edit([&](DocumentEditor& editor) {
        return editor.setLayerAppearance(key, std::move(appearance)).ok();
    }, {DocumentChangeKind::properties, key});
}

// Remove the mask reference and discard its asset only when it is unshared.
bool Artwork::remove_layer_mask()
{
    const auto nodes=selected_layer_nodes();
    if (std::ranges::any_of(nodes,[&](const auto& id){return draft_.relations.groups.find(id)!=nullptr;})) {
        if (nodes.size()!=1) return fail("Select one layer or group before removing a mask");
        return remove_group_mask(nodes.front());
    }
    if (selected_layers().size() > 1) return fail("This command requires a single selected layer");
    if (stroke_active()) return fail("Finish the current stroke before removing a mask");
    const auto* item = layer(draft_, selected_);
    if (!item || !layerProperties(*item).appearance.rasterMask)
        return fail("The selected layer has no raster mask");
    const auto key = selected_;
    auto appearance = layerProperties(*item).appearance;
    const auto asset = appearance.rasterMask->assetId;
    appearance.rasterMask.reset();
    return edit([&](DocumentEditor& editor) {
        if (!editor.setLayerAppearance(key, std::move(appearance)).ok()) return false;
        return !assetReferences(draft_, asset).empty() || editor.removeAsset(asset).ok();
    }, {DocumentChangeKind::properties, key});
}

// Toggle clipping against the base validated by the document editor.
bool Artwork::toggle_clipping_mask()
{
    if (selected_nodes_include_group()) return fail("Select an individual layer before changing clipping");
    const auto* item = layer(draft_, selected_);
    if (!item || layerRole(*item) != LayerRole::Artwork)
        return fail("Select an artwork layer before changing clipping");
    return set_clipping_mask(!layerProperties(*item).appearance.clippedToBelow);
}

// Set clipping idempotently and publish the same undoable document change as the UI.
bool Artwork::set_clipping_mask(bool enabled)
{
    if (selected_nodes_include_group()) return fail("Select an individual layer before changing clipping");
    if (selected_layers().size() > 1) return fail("Clipping requires a single selected layer");
    if (stroke_active()) return fail("Finish the current stroke before changing clipping");
    const auto* item = layer(draft_, selected_);
    if (!item || layerRole(*item) != LayerRole::Artwork)
        return fail("Select an artwork layer before changing clipping");
    const auto key = selected_;
    auto appearance = layerProperties(*item).appearance;
    if (appearance.clippedToBelow == enabled) { error_.clear(); return true; }
    appearance.clippedToBelow = enabled;
    return edit([&](DocumentEditor& editor) {
        return editor.setLayerAppearance(key, std::move(appearance)).ok();
    }, {DocumentChangeKind::properties, key});
}

bool Artwork::rename(std::string key, std::string name)
{
    if (const auto* track = findAudioTrack(draft_, key)) {
        auto updated = *track; updated.name = std::move(name);
        return edit([&](DocumentEditor& editor) { return editor.replaceAudioTrack(key, std::move(updated)).ok(); }, {DocumentChangeKind::name, key});
    }
    if (supports_layer_property_history())
        return edit_layer_property(key, LayerPropertyField::Name, std::move(name), {DocumentChangeKind::name, key});
    return edit([&](DocumentEditor& e) { return e.setLayerName(key, std::move(name)).ok(); }, {DocumentChangeKind::name, key});
}
bool Artwork::visible(std::string key, bool value)
{
    if (const auto* track = findAudioTrack(draft_, key)) {
        auto updated = *track; updated.muted = !value;
        return edit([&](DocumentEditor& editor) { return editor.replaceAudioTrack(key, std::move(updated)).ok(); }, {DocumentChangeKind::properties, key});
    }
    if (supports_layer_property_history())
        return edit_layer_property(key, LayerPropertyField::Visible, value, {DocumentChangeKind::properties, key});
    return edit([&](DocumentEditor& e) { return e.setLayerVisible(key, value).ok(); }, {DocumentChangeKind::properties, key});
}
bool Artwork::opacity(std::string key, double value)
{
    if (supports_layer_property_history())
        return edit_layer_property(key, LayerPropertyField::Opacity, std::clamp(value, 0., 1.), {DocumentChangeKind::properties, key});
    return edit([&](DocumentEditor& e)
                { return e.setLayerOpacity(key, std::clamp(value, 0., 1.)).ok(); }, {DocumentChangeKind::properties, key});
}
bool Artwork::cycle_blend(std::string key)
{
    auto found = std::ranges::find_if(draft_.layers,
                                      [&](const auto& l) { return layerProperties(l).id == key; });
    if (found == draft_.layers.end())
        return fail("Layer not found");
    const auto mode = layerProperties(*found).blendMode;
    const auto next = mode == RasterBlendMode::SourceOver ? RasterBlendMode::Multiply
                      : mode == RasterBlendMode::Multiply ? RasterBlendMode::Screen
                                                          : RasterBlendMode::SourceOver;
    if (supports_layer_property_history())
        return edit_layer_property(key, LayerPropertyField::Blend, next, {DocumentChangeKind::properties, key});
    return edit([&](DocumentEditor& e) { return e.setLayerBlendMode(key, next).ok(); }, {DocumentChangeKind::properties, key});
}
bool Artwork::timing(int rate, int frames)
{
    if (rate < 1 || rate > 240 || frames < 1)
        return fail("Invalid document timing");
    return edit(
        [&](DocumentEditor& e)
        {
            return e.setFrameRate({std::uint32_t(rate), 1}).ok() &&
                   e.setFrameCount(std::uint32_t(frames)).ok();
        }, {DocumentChangeKind::frames});
}
bool Artwork::move(std::string key, std::string before)
{
    return edit(
        [&](DocumentEditor& e)
        {
            // The UI exposes the compositing stack from top to bottom.
            // "before" identifies the next row in that displayed order.
            std::size_t index = 0;
            if (!before.empty())
            {
                auto p = std::ranges::find_if(draft_.layers, [&](const auto& v)
                                              { return layerProperties(v).id == before; });
                if (p == draft_.layers.end())
                    return false;
                const auto source =
                    std::ranges::find_if(draft_.layers, [&](const auto& value)
                                         { return layerProperties(value).id == key; });
                if (source == draft_.layers.end())
                    return false;
                if (source == p)
                    return true;
                index = std::size_t(p - draft_.layers.begin()) + 1 - (source < p ? 1 : 0);
            }
            return e.moveLayer(key, index).ok();
        });
}
// Publish one validated, revision-bound order as a single Artwork history
// entry. The temporary SDK history performs an atomic layer-only transaction
// on our detached draft; Artwork alone publishes it to the working file.
bool Artwork::apply_layer_order(std::span<const std::string> order, std::uint64_t expected_revision,
                                std::string_view expected_selected_layer)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before arranging layers");
    if (file_.revision() != expected_revision) return fail("The document changed before layer arrangement");
    if (expected_selected_layer.empty() || selected_ != expected_selected_layer)
        return fail("The selected layer changed before layer arrangement");
    return edit([&](DocumentEditor&) {
        DocumentHistory transaction(draft_);
        const auto result = transaction.applyLayerOrder(order);
        return result.ok();
    });
}

bool Artwork::apply_layer_arrangement(LayerArrangementResult plan,std::uint64_t expected_revision,
                                      std::span<const std::string> expected_nodes)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before arranging layers");
    if (file_.revision()!=expected_revision) return fail("The document changed before layer arrangement");
    const auto current=selected_layer_nodes();
    if (expected_nodes.empty() || !std::ranges::equal(current,expected_nodes))
        return fail("The selected rows changed before layer arrangement");
    if (!plan.ok()) return fail(plan.error);
    return edit([&](DocumentEditor&) {
        DocumentHistory transaction(draft_);
        return transaction.applyLayerArrangement(std::move(plan)).ok();
    },{DocumentChangeKind::structure});
}

// Render before mutating the draft, then publish the SDK transaction through
// Artwork's file-bound history. The temporary frames and transaction are
// owned by this call; no source file is written. A bounded all-frame request
// prevents an animated or very large document from allocating without limit.
bool Artwork::flatten_image()
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before flattening");
    if (draft_.canvasMode != CanvasMode::Finite || !draft_.artboards.empty())
        return fail("Flatten requires a finite document without artboards");
    const auto width = draft_.extent.width, height = draft_.extent.height;
    const auto frames_count = draft_.timeline.frameCount;
    constexpr std::uint64_t maximum_pixels = 64ULL * 1024 * 1024;
    if (width <= 0 || height <= 0 || frames_count == 0 ||
        std::uint64_t(width) * std::uint64_t(height) > maximum_pixels / frames_count)
        return fail("Flatten exceeds the all-frame render budget");
    try {
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        if (draft_.colorEncoding) {
            const auto working=history_budget_>std::numeric_limits<std::size_t>::max()/4 ?
                std::numeric_limits<std::size_t>::max() : history_budget_*4;
            const ColorModeConversionLimits limits{frames_count,maximum_pixels,working,maximum_pixels*16};
            auto prepared=prepare_native_flatten(draft_,limits,uuid(),uuid());
            if (!prepared) return fail(prepared.error());
            return apply_color_mode_plan(std::move(*prepared));
        }
#endif
        std::vector<FrameRenderResult> frames;
        frames.reserve(frames_count);
        for (FrameIndex frame = 0; frame < frames_count; ++frame) {
            auto rendered = renderFrame(draft_, frame);
            if (!rendered.ok()) return fail(rendered.message.empty() ? "Cannot render the document" : rendered.message);
            for (auto& pixel : rendered.pixels.pixels)
                pixel = compositeRasterPixel(pixel, 0xffffffffU, RasterBlendMode::SourceOver);
            frames.push_back(std::move(rendered));
        }
        const auto output_layer = uuid();
        auto plan = DocumentFlattenTransaction{}(draft_, frames, output_layer, uuid());
        if (!plan.ok()) return fail(plan.error);
        layerProperties(plan.plan.layers.front()).name = "Background";
        const auto before_selection = selected_;
        DocumentHistory transaction(draft_);
        const auto applied = transaction.applyLayerTransaction(std::move(plan.plan), "Flatten image");
        if (!applied.ok() || !applied.changed) {
            restore_draft(); bind();
            return fail(applied.ok() ? "Flatten did not change the document" : std::string(applied.message()));
        }
        selected_ = output_layer;
        return commit(before_selection, std::nullopt, {DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to flatten the document");
    } catch (const std::exception& exception) {
        restore_draft(); bind(); return fail(exception.what());
    }
}

// The single-selection menu uses Photoshop's adjacent-layer merge behavior.
bool Artwork::merge_down()
{
    if (selected_nodes_include_group()) return fail("Select individual layers before merging down");
    if (selected_layers().size() > 1) return fail("This command requires a single selected layer");
    const auto current = std::ranges::find_if(draft_.layers, [&](const auto& layer) {
        return layerProperties(layer).id == selected_;
    });
    if (current == draft_.layers.end() || current == draft_.layers.begin())
        return fail("Select a layer above a visible bitmap layer");
    try {
        const std::array ids{layerProperties(*(current - 1)).id, layerProperties(*current).id};
        return merge_bitmap_layers(ids, false);
    } catch (const std::bad_alloc&) {
        return fail("Insufficient memory to merge layers");
    }
}

// All selected layers form one verified transaction; a single selected layer
// retains the established adjacent-layer menu behavior.
bool Artwork::merge_selected_layers()
{
    if (selected_nodes_include_group()) return fail("Select individual layers before merging");
    const auto ids = selected_layers();
    if (ids.size() <= 1) return merge_down();
    return merge_bitmap_layers(ids, true);
}

// Composite all currently visible artwork, including nested group appearance,
// while leaving hidden layers in place. The detached output region includes
// source content and style halos beyond the original canvas.
bool Artwork::merge_visible()
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before merging layers");
    if (draft_.canvasMode!=CanvasMode::Finite || !draft_.artboards.empty())
        return fail("Visible merge requires a finite document without artboards");
    try {
        ReferenceBounds total;total.any=true;total.left=0;total.top=0;
        total.right=draft_.extent.width;total.bottom=draft_.extent.height;
        bool hasVisible=false;
        std::vector<std::string> visibleIds;
        for (const auto& layer:draft_.layers) {
            const auto& p=layerProperties(layer);
            if (layerRole(layer)!=LayerRole::Artwork || !p.visible) continue;
            double groupX=0,groupY=0;auto group=draft_.relations.groups.groupOf(p.id);
            bool visible=true;std::size_t depth=0;
            while (!group.empty()) {
                if (++depth>draft_.relations.groups.groups().size()) return fail("Invalid layer group");
                const auto* parent=draft_.relations.groups.find(group);
                if (!parent) return fail("The layer group is unavailable");
                visible=visible&&parent->visible;
                double x=0,y=0;
                for (const auto& effect:parent->appearance.styles.effects) if (effect.enabled) {
                    x=std::max(x,3*effect.radius+std::abs(effect.offsetX)+2);
                    y=std::max(y,3*effect.radius+std::abs(effect.offsetY)+2);
                }
                groupX+=x;groupY+=y;group=parent->parentId;
            }
            if (!visible) continue;
            hasVisible=true;
            visibleIds.push_back(p.id);
            double layerX=0,layerY=0;
            for (const auto& effect:p.appearance.styles.effects) if (effect.enabled) {
                layerX=std::max(layerX,3*effect.radius+std::abs(effect.offsetX)+2);
                layerY=std::max(layerY,3*effect.radius+std::abs(effect.offsetY)+2);
            }
            for (FrameIndex frame=0;frame<draft_.timeline.frameCount;++frame) {
                const auto sampled=sampleLayerAt(draft_,layer,frame);
                if (!sampled.visible) continue;
                const auto* asset=resolveAssetAt(draft_,layer,frame);
                if (const auto* video=std::get_if<VideoLayer>(&layer))
                    if (const auto* edited=videoFrameOverrideAt(draft_,*video,frame)) asset=findAsset(draft_,edited->id);
                if (!asset) continue;
                ReferenceBounds bounds;
                if (!includeReferenceAsset(*asset,draft_,sampled.transform,bounds))
                    return fail("Visible merge cannot determine a layer's complete bounds");
                if (!bounds.any) continue;
                total.left=std::min(total.left,bounds.left-layerX-groupX);
                total.top=std::min(total.top,bounds.top-layerY-groupY);
                total.right=std::max(total.right,bounds.right+layerX+groupX);
                total.bottom=std::max(total.bottom,bounds.bottom+layerY+groupY);
            }
        }
        if (!hasVisible) return fail("The document contains no visible artwork");
        const auto left=std::floor(total.left),top=std::floor(total.top);
        const auto right=std::ceil(total.right),bottom=std::ceil(total.bottom);
        if (!std::isfinite(left) || !std::isfinite(top) || !std::isfinite(right) || !std::isfinite(bottom) ||
            left<std::numeric_limits<std::int32_t>::min() || top<std::numeric_limits<std::int32_t>::min() ||
            right>std::numeric_limits<std::int32_t>::max() || bottom>std::numeric_limits<std::int32_t>::max() ||
            right-left>std::numeric_limits<std::int32_t>::max() || bottom-top>std::numeric_limits<std::int32_t>::max() ||
            right<=left || bottom<=top) return fail("Visible merge bounds exceed the supported coordinates");
        const CanvasRegion region{{std::int32_t(left),std::int32_t(top)},
                                  {std::int32_t(right-left),std::int32_t(bottom-top)}};
        constexpr std::size_t maximum_pixels=64ULL*1024*1024;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        if (draft_.colorEncoding) {
            const auto working=history_budget_>std::numeric_limits<std::size_t>::max()/4 ?
                std::numeric_limits<std::size_t>::max() : history_budget_*4;
            const ColorModeConversionLimits limits{draft_.timeline.frameCount,maximum_pixels,working,maximum_pixels*16};
            auto native=prepare_native_layer_merge(draft_,visibleIds,region,limits,uuid(),uuid(),true);
            if (!native) return fail(native.error());
            return apply_color_mode_plan(std::move(*native));
        }
#endif
        const auto resultId=uuid();
        auto prepared=prepareVisibleLayerMerge(draft_,region,maximum_pixels,resultId,uuid());
        if (!prepared.ok()) return fail(prepared.error);
        auto resultLayer=std::ranges::find_if(prepared.plan.layers,[&](const auto& layer) {
            return layerProperties(layer).id==resultId;
        });
        if (resultLayer==prepared.plan.layers.end()) return fail("Visible merge did not produce a layer");
        layerProperties(*resultLayer).name=layerProperties(*findLayer(draft_,visibleIds.front())).name;
        // In an ungrouped stack the bottommost visible layer is the stable
        // base. Keep hidden layers on their original side of the result so
        // unhiding one later does not silently change its stacking order.
        // Grouped stacks retain the SDK's group-safe appended placement.
        if (draft_.relations.groups.groups().empty()) {
            const auto first=std::ranges::find_if(draft_.layers,[&](const auto& layer) {
                return layerProperties(layer).id==visibleIds.front();
            });
            const auto insertion=std::size_t(std::distance(draft_.layers.begin(),first));
            const auto current=std::size_t(std::distance(prepared.plan.layers.begin(),resultLayer));
            if (insertion<current)
                std::rotate(prepared.plan.layers.begin()+static_cast<std::ptrdiff_t>(insertion),
                            prepared.plan.layers.begin()+static_cast<std::ptrdiff_t>(current),
                            prepared.plan.layers.begin()+static_cast<std::ptrdiff_t>(current+1));
        }
        const auto before=selected_;
        DocumentHistory history(draft_);
        const auto applied=history.applyLayerTransaction(std::move(prepared.plan),"Merge visible");
        if (!applied.ok() || !applied.changed) {restore_draft();bind();return fail("Cannot publish the visible merge");}
        selected_=resultId;
        return commit(before,std::nullopt,{DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft();bind();
        return fail("Insufficient memory to merge layers");
    } catch (const std::exception& exception) {
        restore_draft();bind();return fail(exception.what());
    }
}

// A detached world-space render retains source pixels outside the canvas.
// Noncontiguous selections are made contiguous only in the working copy; the
// final layer order and the complete bounded composite are verified again.
bool Artwork::merge_bitmap_layers(std::span<const std::string> ids, bool visible_stack)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before merging layers");
    if (draft_.canvasMode != CanvasMode::Finite || !draft_.artboards.empty())
        return fail("Merge requires a finite document without artboards");
    if (ids.size() < 2) return fail("At least two bitmap layers are required");
    const auto frames = draft_.timeline.frameCount;
    constexpr std::uint64_t maximum_pixels = 64ULL * 1024 * 1024;
    if (draft_.extent.width<=0 || draft_.extent.height<=0 || frames==0 ||
        draft_.layers.size()>maximum_pixels/frames)
        return fail("Merge exceeds the all-frame render budget");
    ReferenceBounds total;total.any=true;total.left=0;total.top=0;
    total.right=draft_.extent.width;total.bottom=draft_.extent.height;
    for (const auto& id : ids) {
        const auto* source = findLayer(draft_, id);
        if (!source) return fail("A merge layer is unavailable");
        const auto& properties = layerProperties(*source);
        if (layerRole(*source)!=LayerRole::Artwork || !properties.visible || properties.artboardId ||
            hasLayerLock(draft_.relations.locks.effective(draft_, properties.id), LayerLock::Structure))
            return fail("Merge requires visible, unlocked artwork layers in the same canvas");
        auto group = draft_.relations.groups.groupOf(properties.id);
        std::size_t depth = 0;
        while (!group.empty()) {
            if (++depth > draft_.relations.groups.groups().size()) return fail("Invalid layer group");
            const auto* parent = draft_.relations.groups.find(group);
            if (!parent || !parent->visible) return fail("Merge requires visible layer groups");
            group = parent->parentId;
        }
        double haloX=0,haloY=0;
        for (const auto& effect:properties.appearance.styles.effects) if (effect.enabled) {
            haloX=std::max(haloX,3*effect.radius+std::abs(effect.offsetX)+2);
            haloY=std::max(haloY,3*effect.radius+std::abs(effect.offsetY)+2);
        }
        for (FrameIndex frame = 0; frame < frames; ++frame) {
            const auto* asset = resolveAssetAt(draft_, *source, frame);
            if (const auto* video=std::get_if<VideoLayer>(source))
                if (const auto* edited=videoFrameOverrideAt(draft_,*video,frame)) asset=findAsset(draft_,edited->id);
            if (!asset) continue;
            ReferenceBounds bounds;
            if (!includeReferenceAsset(*asset, draft_, sampleLayerAt(draft_, *source, frame).transform, bounds))
                return fail("Merge cannot prove the source bitmap bounds");
            if (bounds.any) {
                total.left=std::min(total.left,bounds.left-haloX);total.top=std::min(total.top,bounds.top-haloY);
                total.right=std::max(total.right,bounds.right+haloX);total.bottom=std::max(total.bottom,bounds.bottom+haloY);
            }
        }
    }
    try {
        const auto left=std::floor(total.left),top=std::floor(total.top);
        const auto right=std::ceil(total.right),bottom=std::ceil(total.bottom);
        if (!std::isfinite(left) || !std::isfinite(top) || !std::isfinite(right) || !std::isfinite(bottom) ||
            left<std::numeric_limits<std::int32_t>::min() || top<std::numeric_limits<std::int32_t>::min() ||
            right>std::numeric_limits<std::int32_t>::max() || bottom>std::numeric_limits<std::int32_t>::max() ||
            right-left>std::numeric_limits<std::int32_t>::max() || bottom-top>std::numeric_limits<std::int32_t>::max() ||
            right<=left || bottom<=top) return fail("Merge bounds exceed the supported coordinates");
        const CanvasRegion region{{std::int32_t(left),std::int32_t(top)},
                                  {std::int32_t(right-left),std::int32_t(bottom-top)}};
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        if (draft_.colorEncoding) {
            const auto budget=history_budget_>std::numeric_limits<std::size_t>::max()/4 ?
                std::numeric_limits<std::size_t>::max() : history_budget_*4;
            const ColorModeConversionLimits limits{frames,maximum_pixels,budget,maximum_pixels*16};
            auto native=prepare_native_layer_merge(draft_,ids,region,limits,uuid(),uuid(),false);
            if (!native) return fail(native.error());
            return apply_color_mode_plan(std::move(*native));
        }
#endif
        auto working = draft_;
        if (visible_stack) {
            std::vector<iiSharedCanvas::Layer> contiguous;
            contiguous.reserve(draft_.layers.size());
            bool inserted = false;
            for (const auto& layer : draft_.layers) {
                const auto selected = std::ranges::find(ids, layerProperties(layer).id) != ids.end();
                if (selected && !inserted) {
                    for (const auto& source : draft_.layers)
                        if (std::ranges::find(ids, layerProperties(source).id) != ids.end())
                            contiguous.push_back(source);
                    inserted = true;
                } else if (!selected) contiguous.push_back(layer);
            }
            working.layers = std::move(contiguous);
        }
        const auto result_id = uuid();
        auto plan = prepareVerifiedLayerMergeRegion(working,ids,region,maximum_pixels,result_id,uuid());
        if (!plan.ok()) return fail(plan.error);
        const auto output = std::ranges::find_if(plan.plan.layers, [&](const auto& value) {
            return layerProperties(value).id == result_id;
        });
        if (output == plan.plan.layers.end()) return fail("Merge did not produce a layer");
        layerProperties(*output).name = layerProperties(*findLayer(draft_, ids.front())).name;
        if (visible_stack) {
            auto merged = std::move(*output);
            std::vector<iiSharedCanvas::Layer> ordered;
            ordered.reserve(draft_.layers.size() - ids.size() + 1);
            bool inserted = false;
            for (const auto& layer : draft_.layers) {
                const auto selected = std::ranges::find(ids, layerProperties(layer).id) != ids.end();
                if (selected && !inserted) { ordered.push_back(std::move(merged)); inserted = true; }
                else if (!selected) ordered.push_back(layer);
            }
            plan.plan.layers = std::move(ordered);
            auto candidate = draft_;
            DocumentHistory verification(candidate);
            const auto staged = verification.applyLayerTransaction(plan.plan, "Verify visible merge");
            if (!staged.ok() || !staged.changed) return fail("Cannot verify the visible merge transaction");
            auto original=draft_;
            original.canvasMode=CanvasMode::Infinite;original.infiniteCanvas.origin=region.origin;
            original.extent=region.extent;original.formatVersion.minor=CurrentFormatMinor;
            candidate.canvasMode=CanvasMode::Infinite;candidate.infiniteCanvas.origin=region.origin;
            candidate.extent=region.extent;candidate.formatVersion.minor=CurrentFormatMinor;
            for (FrameIndex frame = 0; frame < frames; ++frame) {
                const auto before = renderFrameRegion(original,frame,region,region.extent,RasterSampling::Nearest);
                const auto after = renderFrameRegion(candidate,frame,region,region.extent,RasterSampling::Nearest);
                if (!before.ok() || !after.ok() || before.origin != after.origin ||
                    before.pixels.width != after.pixels.width || before.pixels.height != after.pixels.height ||
                    before.pixels.pixels != after.pixels.pixels)
                    return fail("Visible merge would change the composite");
            }
        }
        const auto before_selection = selected_;
        DocumentHistory transaction(draft_);
        const auto applied = transaction.applyLayerTransaction(std::move(plan.plan), "Merge layers");
        if (!applied.ok() || !applied.changed) {
            restore_draft(); bind();
            return fail(applied.ok() ? "Merge did not change the document" : std::string(applied.message()));
        }
        selected_ = result_id;
        return commit(before_selection, std::nullopt, {DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory to merge layers");
    } catch (const std::exception& exception) {
        restore_draft(); bind(); return fail(exception.what());
    }
}
bool Artwork::translate_selected_layers(double dx, double dy)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before moving layers");
    if (!std::isfinite(dx) || !std::isfinite(dy)) return fail("Layer movement must be finite");
    try {
        const auto groups=linked_transform_groups();
        auto relations=draft_.relations;
        bool masksChanged=false;
        for (const auto& id : groups) {
            const auto* group=relations.groups.find(id);
            if (!group) return fail("A linked group no longer exists");
            if (hasLayerLock(draft_.relations.locks.effectiveGroup(draft_,id),LayerLock::Transform))
                return fail("A linked group is locked");
            if (group->mask) {
                auto mask=*group->mask;
                mask.transform.translationX+=dx;mask.transform.translationY+=dy;
                if (!valid_layer_affine(mask.transform) || !relations.groups.setMask(id,std::move(mask)))
                    return fail("The resulting group mask transform is invalid");
                masksChanged=true;
            }
#if defined(IISHAREDCANVAS_GROUP_VECTOR_MASK_API)
            if (group->vectorMask) {
                auto mask=*group->vectorMask;
                mask.transform.translationX+=dx;mask.transform.translationY+=dy;
                if (!valid_layer_affine(mask.transform) || !relations.groups.setVectorMask(id,std::move(mask)))
                    return fail("The resulting group vector mask transform is invalid");
                masksChanged=true;
            }
#endif
        }
        const auto ids = linked_transform_layers();
        if (ids.empty() && !masksChanged) return fail("Select at least one layer or masked group to move");
        std::vector<std::pair<std::string, AffineTransform>> targets;
        targets.reserve(ids.size());
        for (const auto& id : ids) {
            const auto* item = findLayer(draft_, id);
            if (!item) return fail("A selected layer no longer exists");
            auto transform = layerProperties(*item).transform;
            double localX=dx,localY=dy;
            if (const auto& boardId=layerProperties(*item).artboardId;boardId) {
                const auto* board=findArtboard(draft_,*boardId);
                if (!board) return fail("The layer's artboard is unavailable");
                if (board->geometry) {
                    const auto& t=board->geometry->transform;
                    const auto determinant=t.m11*t.m22-t.m12*t.m21;
                    if (!std::isfinite(determinant) || determinant==0) return fail("The artboard transform is invalid");
                    localX=(t.m22*dx-t.m21*dy)/determinant;
                    localY=(-t.m12*dx+t.m11*dy)/determinant;
                }
            }
            transform.translationX += localX; transform.translationY += localY;
            if (!std::isfinite(transform.translationX) || !std::isfinite(transform.translationY))
                return fail("Layer movement exceeds the coordinate range");
            targets.emplace_back(id, transform);
        }
        return edit([&](DocumentEditor& editor) {
            for (const auto& [id, transform] : targets)
                if (!editor.setLayerTransform(id, transform).ok()) return false;
            if (masksChanged && !editor.setSelectionLayerRelations(std::move(relations)).ok()) return false;
            return true;
        }, {DocumentChangeKind::properties});
    } catch (const std::bad_alloc&) { return fail("Insufficient memory to move layers"); }
}

bool Artwork::transform(AffineTransform transform)
{
    if (selected_layers().size() > 1) return fail("This command requires a single selected layer");
    if (supports_layer_property_history())
        return edit_layer_property(selected_, LayerPropertyField::Transform, transform, {DocumentChangeKind::properties, selected_});
    return edit([&](DocumentEditor& e) { return e.setLayerTransform(selected_, transform).ok(); }, {DocumentChangeKind::properties, selected_});
}
bool Artwork::transform(LayerTransform command)
{
    if (selected_layers().size() > 1) return fail("This command requires a single selected layer");
    const auto* current = layer(draft_, selected_);
    if (!current)
        return fail("Layer not found");
    const auto old = layerProperties(*current).transform;
    auto next = old;
    if (command == LayerTransform::flip_horizontal)
    {
        next.m11 = -old.m11;
        next.m21 = -old.m21;
        next.translationX = draft_.extent.width - old.translationX;
    }
    else if (command == LayerTransform::flip_vertical)
    {
        next.m12 = -old.m12;
        next.m22 = -old.m22;
        next.translationY = draft_.extent.height - old.translationY;
    }
    else
    {
        const double direction = command == LayerTransform::rotate_left ? -1 : 1;
        next.m11 = -direction * old.m12;
        next.m21 = -direction * old.m22;
        next.m12 = direction * old.m11;
        next.m22 = direction * old.m21;
        const double x = draft_.extent.width / 2., y = draft_.extent.height / 2.;
        next.translationX = x - direction * (old.translationY - y);
        next.translationY = y + direction * (old.translationX - x);
    }
    return transform(next);
}
bool Artwork::import_pixels(RasterLayer pixels, std::string name, double x, double y,
                            std::optional<std::string> target_artboard
#if defined(IISHAREDCANVAS_TEXT_LAYER_API)
                            ,std::optional<TextRasterSource> text_source
#endif
                            )
{
#if defined(IISHAREDCANVAS_TEXT_LAYER_API) && !CONGREGATION_LAYER_SLICE_API
    if (text_source) return fail("Editable text sources are unavailable in this SDK kit");
#endif
    const auto asset = uuid(), key = uuid();
    const auto* board = target_artboard ? findArtboard(draft_, *target_artboard) : layer_artboard(draft_, selected_);
    if (target_artboard && !board) return fail("The destination canvas is unavailable");
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    std::shared_ptr<const NativeRasterColor> nativeColor;
    if (draft_.colorEncoding) {
        auto converted=prepare_native_color_source(*draft_.colorEncoding,asset,pixels,history_budget_);
        if (!converted) return fail(converted.error());
        pixels=std::move(converted->pixels);nativeColor=std::move(converted->nativeColor);
    }
#endif
    return edit(
        [&](DocumentEditor& e)
        {
            const auto inserted=
#if defined(IISHAREDCANVAS_TEXT_LAYER_API)
                text_source ? e.insertTextRasterAsset(asset,std::move(pixels),std::move(*text_source)) :
#endif
                e.insertRasterAsset(asset, std::move(pixels));
            if (!inserted.ok())
                return false;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            if (nativeColor) {
                auto* inserted=findRasterAsset(draft_,asset);
                if (!inserted) return false;
                inserted->nativeColor=std::move(nativeColor);
            }
#endif
            LayerProperties properties{key, std::move(name)};
            properties.transform.translationX = x;
            properties.transform.translationY = y;
            if (board) {
                properties.artboardId = board->id;
                properties.transform.translationX -= board->region.origin.x;
                properties.transform.translationY -= board->region.origin.y;
            }
            if (!e.insertLayer(StaticBitmapLayer{std::move(properties), StaticSource{asset}}).ok())
                return false;
            selected_ = key;
            return true;
        });
}
Point Artwork::active_canvas_origin() const noexcept
{
    if (const auto* board = layer_artboard(draft_, selected_))
        return {double(board->region.origin.x), double(board->region.origin.y)};
    const auto origin = canvasOrigin(draft_);
    return {double(origin.x), double(origin.y)};
}
CanvasRegion Artwork::active_canvas_region() const noexcept
{
    if (const auto* board = layer_artboard(draft_, selected_)) return board->region;
    return {canvasOrigin(draft_), draft_.extent};
}
bool Artwork::import_image(const std::filesystem::path& path)
{
    const auto origin = active_canvas_origin();
    return import_image(path, origin.x, origin.y);
}
bool Artwork::import_image(const std::filesystem::path& path, double x, double y,
                           std::optional<std::string> target_artboard)
{
    auto decoded = importBitmap(path_text(path));
    if (!decoded.ok())
        return fail(decoded.result.message);
    return import_pixels(std::move(decoded.asset.pixels), path_text(path.filename()), x, y,
                         std::move(target_artboard));
}

// Resolve a visible artboard, or the finite/infinite root canvas, independently
// of the selected layer's visibility and editability.
bool Artwork::import_canvas_at(Point point, std::optional<std::string>& target_artboard)
{
    target_artboard.reset();
    if (!std::isfinite(point.x) || !std::isfinite(point.y)) return fail("Choose a point inside a canvas");
    if (!draft_.artboards.empty()) {
        for (auto it = draft_.artboards.rbegin(); it != draft_.artboards.rend(); ++it) {
            const auto& region = it->region;
            if (it->visible && point.x >= region.origin.x && point.y >= region.origin.y &&
                point.x < double(region.origin.x) + region.extent.width &&
                point.y < double(region.origin.y) + region.extent.height) {
                target_artboard = it->id;
                return true;
            }
        }
        return fail("Choose a point inside a canvas");
    }
    if (draft_.canvasMode == CanvasMode::Infinite) return true;
    const auto region = canvasRegion(draft_);
    if (point.x < region.origin.x || point.y < region.origin.y ||
        point.x >= double(region.origin.x) + region.extent.width ||
        point.y >= double(region.origin.y) + region.extent.height)
        return fail("Choose a point inside a canvas");
    return true;
}

bool video_import_supported() noexcept
{
#if CONGREGATION_VIDEO_IMPORT
    return true;
#else
    return false;
#endif
}

// Decode one local file before publishing its complete, undoable layer edit.
bool Artwork::import_media(const std::filesystem::path& path, double x, double y,
                           FrameIndex frame, std::string* warning,
                           std::optional<std::string> target_artboard)
{
    if (warning) warning->clear();
    auto extension = path_text(path.extension());
    const bool video = supported_video_extension(extension);
    if (!video) return import_image(path, x, y, std::move(target_artboard));
#if CONGREGATION_VIDEO_IMPORT
    if (stroke_active()) return fail("Finish the current stroke before importing video");
    if (frame >= draft_.timeline.frameCount) return fail("The video start frame is outside the timeline");
    try {
        VideoDecodeRequest request;
        const auto bytes = iiFileProvider::native::File::read(path, request.limits.maxInputBytes);
        const auto asset_id = uuid(), layer_id = uuid();
        VideoDecoder decoder;
        auto decoded = decodeVideoAsset(
            {reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()}, decoder, asset_id, request);
        if (!decoded.ok()) return fail(decoded.result.message);
        const auto& rate = decoded.asset.frameRate;
        const auto& timeline = draft_.timeline.frameRate;
        const long double duration = std::ceil(
            static_cast<long double>(decoded.asset.frames.size()) * timeline.numerator * rate.denominator /
            (static_cast<long double>(timeline.denominator) * rate.numerator));
        const auto available = std::numeric_limits<FrameIndex>::max() - frame;
        if (!std::isfinite(duration) || duration < 1 || duration > available)
            return fail("Video duration exceeds the document timeline");
        const auto end = frame + static_cast<FrameIndex>(duration);
        const auto* board = target_artboard ? findArtboard(draft_, *target_artboard) : layer_artboard(draft_, selected_);
        if (target_artboard && !board) return fail("The destination canvas is unavailable");
        LayerProperties properties{layer_id, path_text(path.filename())};
        properties.transform.translationX = x;
        properties.transform.translationY = y;
        properties.frameRange = LayerFrameRange{frame, end - 1};
        if (board) {
            properties.artboardId = board->id;
            properties.transform.translationX -= board->region.origin.x;
            properties.transform.translationY -= board->region.origin.y;
        }
        const auto count = draft_.timeline.frameCount;
        // Construct warning text before publishing so allocation failure cannot
        // turn a committed import into a reported failure.
        std::string prepared_warning;
        if (warning) for (const auto& message : decoded.result.warnings) {
            if (!prepared_warning.empty()) prepared_warning += "; ";
            prepared_warning += message;
        }
        const bool imported = edit([&](DocumentEditor& editor) {
            try {
                if (end > count && !editor.setFrameCount(end).ok()) return false;
                if (!editor.insertVideoAsset(std::move(decoded.asset)).ok()) return false;
                if (!editor.insertLayer(VideoLayer{std::move(properties), StaticSource{asset_id}}).ok()) return false;
                selected_ = layer_id;
                return true;
            } catch (...) {
                // Let the owner restore the draft if an SDK allocation throws
                // after an earlier step changed the candidate document.
                return false;
            }
        }, {DocumentChangeKind::structure});
        if (imported && warning) warning->swap(prepared_warning);
        return imported;
    } catch (const std::exception& exception) {
        return fail(std::string("Cannot import video: ") + exception.what());
    }
#else
    (void)x; (void)y; (void)frame;
    return fail("Video import is unavailable in this build");
#endif
}
bool Artwork::import_video(const std::filesystem::path& path, double x, double y,
                           FrameIndex frame, std::string* warning,
                           std::optional<std::string> target_artboard)
{
    if (warning) warning->clear();
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (!std::isfinite(x) || !std::isfinite(y)) return fail("Invalid video placement");
    if (!supported_video_extension(path_text(path.extension()))) return fail("Choose a supported video file");
    return import_media(path,x,y,frame,warning,std::move(target_artboard));
}

// Publish detached generated frames as a single document transaction. The
// caller retains model and execution authority; this method only owns pixels.
bool Artwork::import_generated_video(std::vector<::RasterLayer> frames, std::uint32_t fps,
                                     double x, double y, FrameIndex frame,
                                     std::optional<std::string> target_artboard)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before inserting video");
    if (!std::isfinite(x) || !std::isfinite(y) || !fps || fps > 120 || frames.empty() ||
        frame >= draft_.timeline.frameCount) return fail("Invalid generated video placement or timing");
    try {
        const auto width = frames.front().width, height = frames.front().height;
        if (width <= 0 || height <= 0 || std::uint64_t(width) * std::uint64_t(height) >
            std::numeric_limits<std::size_t>::max()) return fail("Invalid generated video dimensions");
        const auto size = std::size_t(width) * std::size_t(height);
        for (const auto& pixels : frames)
            if (pixels.width != width || pixels.height != height || pixels.pixels.size() != size)
                return fail("Generated video frames are incomplete");
        const auto& timeline = draft_.timeline.frameRate;
        if (!timeline.numerator || !timeline.denominator) return fail("Invalid document frame rate");
        const long double duration = std::ceil(static_cast<long double>(frames.size()) * timeline.numerator /
            (static_cast<long double>(timeline.denominator) * fps));
        if (!std::isfinite(duration) || duration < 1 ||
            duration > std::numeric_limits<FrameIndex>::max() - frame)
            return fail("Generated video exceeds the document timeline");
        const auto end = frame + static_cast<FrameIndex>(duration);
        const auto* board = target_artboard ? findArtboard(draft_, *target_artboard) : layer_artboard(draft_, selected_);
        if (target_artboard && !board) return fail("The destination canvas is unavailable");
        const auto asset_id = uuid(), layer_id = uuid();
        LayerProperties properties{layer_id, "Generated video"};
        properties.transform.translationX = x;
        properties.transform.translationY = y;
        properties.frameRange = LayerFrameRange{frame, end - 1};
        if (board) {
            properties.artboardId = board->id;
            properties.transform.translationX -= board->region.origin.x;
            properties.transform.translationY -= board->region.origin.y;
        }
        VideoAsset asset{asset_id, FrameRate{fps, 1}, std::move(frames)};
        const auto count = draft_.timeline.frameCount;
        return edit([&](DocumentEditor& editor) {
            try {
                if (end > count && !editor.setFrameCount(end).ok()) return false;
                if (!editor.insertVideoAsset(std::move(asset)).ok()) return false;
                if (!editor.insertLayer(VideoLayer{std::move(properties), StaticSource{asset_id}}).ok()) return false;
                selected_ = layer_id;
                return true;
            } catch (...) { return false; }
        }, {DocumentChangeKind::structure});
    } catch (const std::exception& exception) {
        return fail(std::string("Cannot insert generated video: ") + exception.what());
    }
}

// Decode into detached, bounded raster values first. The editor then publishes
// every asset, keyframe, timeline extension and selection as one transaction;
// the file paths and decoded buffers are never retained outside that edit.
bool Artwork::import_image_sequence(std::vector<std::filesystem::path> paths, double x, double y,
                                    FrameIndex frame, std::string* warning,
                                    std::optional<std::string> target_artboard)
{
    if (warning) warning->clear();
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before importing images");
    if (!std::isfinite(x) || !std::isfinite(y)) return fail("Invalid image sequence placement");
    if (frame>=draft_.timeline.frameCount) return fail("The image sequence start frame is outside the timeline");
    try {
        auto selection=plan_video_import_selection(std::move(paths));
        if (!selection) return fail(selection.error());
        if (selection->kind!=VideoImportSelectionKind::images) return fail("Choose only image files");
        for (const auto& path : selection->paths)
            if (!path.is_absolute()) return fail("Image sequence paths must be absolute");
        const auto end=std::uint64_t(frame)+selection->paths.size();
        if (end>std::numeric_limits<FrameIndex>::max()) return fail("Image sequence duration exceeds the timeline");
        const auto* board=target_artboard ? findArtboard(draft_,*target_artboard) : layer_artboard(draft_,selected_);
        if (target_artboard && !board) return fail("The destination canvas is unavailable");

        BitmapImportOptions options;
        const auto input_budget=options.limits.maxInputBytes;
        const auto decoded_budget=options.limits.maxDecodedBytes;
        std::uint64_t encoded_total=0,decoded_total=0;
        std::vector<RasterLayer> frames;frames.reserve(selection->paths.size());
        std::vector<std::string> warnings;
        int width=0,height=0;
        for (const auto& path : selection->paths) {
            if (encoded_total>=input_budget || decoded_total>=decoded_budget)
                return fail("The image sequence exceeds the import budget");
            const auto remaining_input=input_budget-encoded_total;
            const auto bytes=iiFileProvider::native::File::read(path,remaining_input);
            encoded_total+=bytes.size();
            options.limits.maxInputBytes=remaining_input;
            options.limits.maxDecodedBytes=decoded_budget-decoded_total;
            options.format=path_text(path.extension()).substr(1);
            auto decoded=decodeBitmap({reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()},options);
            if (!decoded.ok()) return fail(decoded.result.message);
            auto& raster=decoded.asset.pixels;
            if (raster.width<=0 || raster.height<=0) return fail("An image frame is empty");
            if (frames.empty()) { width=raster.width;height=raster.height; }
            else if (width!=raster.width || height!=raster.height) return fail("Image sequence frames must have matching dimensions");
            const auto bytes_needed=std::uint64_t(raster.width)*std::uint64_t(raster.height)*sizeof(std::uint32_t);
            if (bytes_needed>decoded_budget-decoded_total) return fail("The image sequence exceeds the import budget");
            decoded_total+=bytes_needed;
            for (auto& message : decoded.result.warnings)
                if (std::ranges::find(warnings,message)==warnings.end()) warnings.push_back(std::move(message));
            frames.push_back(std::move(raster));
        }

        // Prepare the potentially allocating output before publication. A
        // successful commit must never be reported as failed by warning text.
        std::string prepared_warning;
        for (const auto& message : warnings) {
            if (!prepared_warning.empty()) prepared_warning+="; ";
            prepared_warning+=message;
        }

        // Convert all frames before any document mutation. Each frame keeps
        // its own channels and the eventual edit publishes the complete
        // sequence, originals and exposure keys together.
        std::vector<std::string> frame_ids;frame_ids.reserve(frames.size());
        for (std::size_t i=0;i<frames.size();++i) frame_ids.push_back(uuid());
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        std::vector<std::shared_ptr<const NativeRasterColor>> native_frames(frames.size());
        if (draft_.colorEncoding) {
            std::size_t retained=0;
            for (std::size_t i=0;i<frames.size();++i) {
                if (retained>=history_budget_) return fail("Image sequence color channels exceed the undo budget");
                auto prepared=prepare_native_color_source(*draft_.colorEncoding,frame_ids[i],std::move(frames[i]),history_budget_-retained);
                if (!prepared) return fail(prepared.error());
                frames[i]=std::move(prepared->pixels);native_frames[i]=std::move(prepared->nativeColor);
                if (!native_frames[i]) return fail("The converted image sequence frame has no native color channels");
                const auto& native=*native_frames[i];
                if (native.samples.size()>history_budget_-retained) return fail("Image sequence color channels exceed the undo budget");
                retained+=native.samples.size();
                if (native.preview.size()>(history_budget_-retained)/sizeof(std::uint32_t))
                    return fail("Image sequence color previews exceed the undo budget");
                retained+=native.preview.size()*sizeof(std::uint32_t);
            }
        }
#endif

        const auto layer_id=uuid();
        LayerProperties properties{layer_id,path_text(selection->paths.front().filename())};
        properties.transform.translationX=x;properties.transform.translationY=y;
        properties.frameRange=LayerFrameRange{frame,static_cast<FrameIndex>(end-1)};
        if (board) {
            properties.artboardId=board->id;
            properties.transform.translationX-=board->region.origin.x;
            properties.transform.translationY-=board->region.origin.y;
        }
        const auto before_count=draft_.timeline.frameCount;
        const bool imported=edit([&](DocumentEditor& editor) {
            try {
                if (end>before_count && !editor.setFrameCount(static_cast<FrameIndex>(end)).ok()) return false;
                std::vector<KeyframePlacement> keys;keys.reserve(frames.size());
#if CONGREGATION_LAYER_SLICE_API
                std::vector<DynamicVideoOriginal> originals;originals.reserve(frames.size());
#endif
                for (std::size_t i=0;i<frames.size();++i) {
                    const auto& id=frame_ids[i];
                    if (!editor.insertRasterAsset(id,std::move(frames[i])).ok()) return false;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                    if (native_frames[i]) {
                        auto* inserted=findRasterAsset(draft_,id);
                        if (!inserted) return false;
                        inserted->nativeColor=std::move(native_frames[i]);
                    }
#endif
                    // Dynamic sources always own frame zero; exposure hides
                    // the first image until the requested nonzero start.
                    keys.push_back({i==0 ? FrameIndex{0} : static_cast<FrameIndex>(frame+i),id});
#if CONGREGATION_LAYER_SLICE_API
                    originals.push_back({static_cast<FrameIndex>(i),id});
#endif
                }
#if CONGREGATION_LAYER_SLICE_API
                if (!editor.insertKeyframedLayer(DynamicBitmapLayer{std::move(properties),{},std::move(originals)},std::move(keys)).ok()) return false;
#else
                if (!editor.insertDynamicLayer(std::move(properties),LayerRepresentation::Bitmap,std::move(keys)).ok()) return false;
#endif
                selected_=layer_id;
                return true;
            } catch (...) {
                // Return through Artwork::edit so its ordinary rollback
                // restores the draft and selection after any partial plan.
                return false;
            }
        },{DocumentChangeKind::structure});
        if (imported && warning) warning->swap(prepared_warning);
        return imported;
    } catch (const std::exception& error) {
        return fail(std::string("Cannot import image sequence: ")+error.what());
    }
}
bool Artwork::grow(DocumentPoint point, double radius)
{
    if (draft_.canvasMode != CanvasMode::Infinite || (selection_ && selection_->tiled))
        return true;
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || std::abs(point.x) > 1e8 ||
        std::abs(point.y) > 1e8)
        return fail("Painting coordinates exceed the canvas range");
    DocumentEditor editor(draft_);
    auto result = editor.ensureInfiniteCanvasRegion(
        {{int(std::floor(point.x - radius)), int(std::floor(point.y - radius))},
         {int(std::ceil(radius * 2 + 2)), int(std::ceil(radius * 2 + 2))}});
    return result.ok() || fail(result.message);
}
bool Artwork::set_selection(SelectionGeometry shape, Point first, Point second, MaskOperation op, SelectionOptions options)
{
    if (stroke_active()) return fail("Finish the current stroke before changing selection");
    if (op!=MaskOperation::Replace && op!=MaskOperation::Add && op!=MaskOperation::Subtract && op!=MaskOperation::Intersect)
        return fail("Invalid selection operation");
    if (!std::isfinite(options.feather) || options.feather < 0 || options.feather > 256) return fail("Invalid selection feather radius");
    const auto origin = canvasOrigin(draft_);
    const bool tiled = selection_uses_tiled_storage(draft_.canvasMode, draft_.extent);
    try {
        if (tiled) {
            if (shape != SelectionGeometry::Rectangle && shape != SelectionGeometry::Ellipse)
                return fail("Unsupported tiled selection geometry");
            auto made = shape == SelectionGeometry::Rectangle ?
                TiledMask::rectangle({origin,draft_.extent},first,second,options.antialias) :
                TiledMask::ellipse({origin,draft_.extent},first,second,options.antialias);
            if (!made) return fail(made.error);
            if (options.feather>0) { made=made->feathered(options.feather);if(!made)return fail(made.error); }
            return combine_tiled_selection(std::move(*made),op);
        }
        if (selection_ && !selection_->dense) return fail("Selection representation does not match the canvas");
        first.x -= origin.x; first.y -= origin.y;
        second.x -= origin.x; second.y -= origin.y;
        auto made = selectionGeometry(draft_.extent, shape, first, second, options.antialias);
        if (!made.ok()) return fail(made.error);
        if (options.feather > 0) {
            made = featherMask(made.mask, options.feather);
            if (!made.ok()) return fail(made.error);
        }
        return combine_selection(std::move(made.mask), op);
    } catch (const std::bad_alloc&) { return fail("Insufficient memory for selection"); }
}
bool Artwork::set_polygon_selection(std::span<const Point> points, MaskOperation op, SelectionOptions options)
{
    if (stroke_active()) return fail("Finish the current stroke before changing selection");
    if (!std::isfinite(options.feather) || options.feather < 0 || options.feather > 256) return fail("Invalid selection feather radius");
    if (points.size() > 65536) return fail("Selection path has too many points");
    try {
        const auto origin = canvasOrigin(draft_);
        const bool tiled=selection_uses_tiled_storage(draft_.canvasMode, draft_.extent);
        if (tiled) {
            auto made=TiledMask::polygon({origin,draft_.extent},points,options.antialias);
            if (!made) return fail(made.error);
            if (options.feather>0) { made=made->feathered(options.feather);if(!made)return fail(made.error); }
            return combine_tiled_selection(std::move(*made),op);
        }
        std::vector<Point> local; local.reserve(points.size());
        for (const auto& point : points) local.push_back({point.x - origin.x, point.y - origin.y});
        auto made = selectionPolygon(draft_.extent, local, options.antialias);
        if (!made.ok()) return fail(made.error);
        if (options.feather > 0) {
            made = featherMask(made.mask, options.feather);
            if (!made.ok()) return fail(made.error);
        }
        return combine_selection(std::move(made.mask), op);
    } catch (const std::bad_alloc&) { return fail("Insufficient memory for selection"); }
}
bool Artwork::set_wand_selection(Point point, FrameIndex frame, double tolerance, bool contiguous, MaskOperation op, bool current_layer, SelectionOptions options)
{
    if (stroke_active()) return fail("Finish the current stroke before changing selection");
    if (frame >= draft_.timeline.frameCount) return fail("The current frame is outside the document timeline");
    if (!std::isfinite(options.feather) || options.feather < 0 || options.feather > 256) return fail("Invalid selection feather radius");
    const bool tiled=selection_uses_tiled_storage(draft_.canvasMode, draft_.extent);
    if (tiled) {
        TiledMask mask;if(!tiled_wand_mask(point,frame,tolerance,contiguous,options.antialias,current_layer,mask))return false;
        if(options.feather>0) {auto softened=mask.feathered(options.feather);if(!softened)return fail(softened.error);mask=std::move(*softened);}
        return combine_tiled_selection(std::move(mask),op);
    }
    if (draft_.canvasMode != CanvasMode::Finite) return fail("Selection currently requires a finite canvas");
    const auto origin = canvasOrigin(draft_);
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || point.x < origin.x || point.y < origin.y ||
        point.x >= origin.x + draft_.extent.width || point.y >= origin.y + draft_.extent.height)
        return fail("Choose a point inside the canvas");
    if (std::uint64_t(draft_.extent.width) * draft_.extent.height > 64ULL * 1024 * 1024)
        return fail("Wand selection exceeds the 64 megapixel working budget");
    try {
        RasterLayer pixels;
        if (!reference_pixels(frame, current_layer, pixels)) return false;
        auto mask = selectionWand(pixels,
            {int(std::floor(point.x - origin.x)), int(std::floor(point.y - origin.y))}, tolerance, contiguous);
        if (!mask.ok()) return fail(mask.error);
        if(options.antialias) {mask=antialiasBinaryMask(mask.mask);if(!mask.ok())return fail(mask.error);}
        if(options.feather>0) {mask=featherMask(mask.mask,options.feather);if(!mask.ok())return fail(mask.error);}
        return combine_selection(std::move(mask.mask), op);
    } catch (const std::bad_alloc&) { return fail("Insufficient memory for wand selection"); }
}
bool Artwork::sparse_current_wand(Point point,FrameIndex frame,double tolerance,TiledMask& output)
{
    const auto* selected=layer(draft_,selected_);if(!selected)return fail("Select a bitmap reference");
    const auto* asset=resolveAssetAt(draft_,*selected,frame);const auto* chunks=asset?std::get_if<ChunkedRasterAsset>(asset):nullptr;
    if(!chunks)return fail("Sparse reference requires a chunked bitmap");
    const auto found=std::find_if(draft_.layers.begin(),draft_.layers.end(),[&](const auto& l){return layerProperties(l).id==selected_;});
    const auto index=std::size_t(std::distance(draft_.layers.begin(),found));const auto origin=canvasOrigin(draft_);const CanvasRegion domain{origin,draft_.extent};
    const auto read=[&](CanvasRegion region)->std::optional<::RasterLayer>{
        auto rendered=renderFrameLayerTiles(draft_,frame,index,{{region,region.extent}});
        if(!rendered.ok() || !rendered.visible || !rendered.spatial || rendered.tiles.size()!=1)return std::nullopt;
        return std::move(rendered.tiles.front().pixels);
    };
    const CanvasRegion seedRegion{{int(std::floor(point.x)),int(std::floor(point.y))},{1,1}};
    auto seed=read(seedRegion);if(!seed)return fail("Cannot render the current layer reference");
    auto probe=makeRasterLayer(2,1,0);probe.pixels[0]=seed->pixels[0];auto outside=selectionWand(probe,{0,0},tolerance,false);
    if(!outside.ok())return fail(outside.error);const std::uint8_t background=outside.mask.alpha[1];
    RasterMask initial{{1,1},{background}};auto mask=TiledMask::fromRaster(domain,origin,initial,background);if(!mask)return fail(mask.error);
    std::vector<TiledMaskPatch> patches;patches.reserve(chunks->chunks.size());std::uint64_t total=0;
    const auto side=draft_.infiniteCanvas.chunkSize;
    for(const auto& chunk:chunks->chunks) {
        const auto left=std::max<std::int64_t>(origin.x,std::int64_t(chunk.column)*side),top=std::max<std::int64_t>(origin.y,std::int64_t(chunk.row)*side);
        const auto right=std::min(std::int64_t(origin.x)+draft_.extent.width,std::int64_t(chunk.column)*side+side),bottom=std::min(std::int64_t(origin.y)+draft_.extent.height,std::int64_t(chunk.row)*side+side);
        if(right<=left || bottom<=top)continue;
        const CanvasRegion region{{int(left),int(top)},{int(right-left),int(bottom-top)}};
        total+=std::uint64_t(region.extent.width)*region.extent.height;if(total>64ULL*1024*1024)return fail("Sparse current-layer reference exceeds the working budget");
        auto pixels=read(region);if(!pixels)return fail("Cannot render the current layer reference");
        auto comparison=makeRasterLayer(region.extent.width+1,region.extent.height,0);
        for(int y=0;y<region.extent.height;++y)std::copy_n(pixels->pixels.begin()+std::size_t(y)*region.extent.width,region.extent.width,comparison.pixels.begin()+std::size_t(y)*comparison.width);
        comparison.pixels[region.extent.width]=seed->pixels[0];
        auto matched=selectionWand(comparison,{region.extent.width,0},tolerance,false);if(!matched.ok())return fail(matched.error);
        RasterMask values{region.extent,std::vector<std::uint8_t>(std::size_t(region.extent.width)*region.extent.height)};
        for(int y=0;y<region.extent.height;++y)std::copy_n(matched.mask.alpha.begin()+std::size_t(y)*comparison.width,region.extent.width,values.alpha.begin()+std::size_t(y)*region.extent.width);
        patches.push_back({region.origin,std::move(values)});
    }
    auto patched=mask->patched(patches);if(!patched)return fail(patched.error);output=std::move(*patched);return true;
}

bool Artwork::tiled_wand_mask(Point point,FrameIndex frame,double tolerance,bool contiguous,bool antialias,bool current_layer,TiledMask& output)
{
    if (frame>=draft_.timeline.frameCount) return fail("The current frame is outside the document timeline");
    if (!std::isfinite(tolerance) || tolerance<0 || tolerance>1) return fail("Invalid wand tolerance");
    const auto origin=canvasOrigin(draft_);const CanvasRegion domain{origin,draft_.extent};
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || point.x<origin.x || point.y<origin.y ||
        point.x>=double(origin.x)+draft_.extent.width || point.y>=double(origin.y)+draft_.extent.height)
        return fail("Choose a point inside the canvas");
    try {
        // Noncontiguous matching of widely separated, untransformed chunks can
        // be evaluated independently without rendering their empty gap.
        if(current_layer && !contiguous && !antialias && draft_.canvasMode==CanvasMode::Finite) {
            const auto* item=layer(draft_,selected_);const auto* asset=item?resolveAssetAt(draft_,*item,frame):nullptr;
            const auto* chunked=asset?std::get_if<ChunkedRasterAsset>(asset):nullptr;
            if(item && chunked && layerProperties(*item).appearance.filters.empty()) {
                const auto sample=sampleLayerAt(draft_,*item,frame);const auto& t=sample.transform;
                if(sample.visible && t.m11==1 && t.m12==0 && t.m21==0 && t.m22==1 && t.translationX==0 && t.translationY==0) {
                    ReferenceBounds bounds;
                    if(includeReferenceAsset(*asset,draft_,t,bounds) && bounds.any &&
                       (bounds.right-bounds.left+2)*(bounds.bottom-bounds.top+2)>double(64ULL*1024*1024))
                        return sparse_current_wand(point,frame,tolerance,output);
                }
            }
        }
        CanvasRegion region;RasterLayer reference;std::uint32_t exterior=0;
        if (!(current_layer ? bounded_current_reference(frame,region,reference) : bounded_composite_reference(frame,region,reference,exterior))) return false;
        const auto left=std::int64_t(region.origin.x),top=std::int64_t(region.origin.y);
        const auto right=left+region.extent.width,bottom=top+region.extent.height;
        const auto x=std::clamp<std::int64_t>(std::int64_t(std::floor(point.x)),left,right-1);
        const auto y=std::clamp<std::int64_t>(std::int64_t(std::floor(point.y)),top,bottom-1);
        const CanvasOrigin seed{int(x-left),int(y-top)};
        auto selected=selectionWand(reference,seed,tolerance,contiguous);
        if (!selected.ok()) return fail(selected.error);
        const bool gapLeft=left>origin.x,gapTop=top>origin.y;
        const bool gapRight=right<std::int64_t(origin.x)+draft_.extent.width;
        const bool gapBottom=bottom<std::int64_t(origin.y)+draft_.extent.height;
        // Every unrendered pixel must have the same appearance as the halo.
        // Fully transparent pixels are equivalent regardless of hidden RGB.
        const auto matchesExterior=[&](int col,int row){const auto pixel=reference.pixels[std::size_t(row)*region.extent.width+col];return pixel==exterior || (!(pixel>>24) && !(exterior>>24));};
        if (gapLeft || gapRight) for(int row=0;row<region.extent.height;++row)
            if ((gapLeft && !matchesExterior(0,row)) || (gapRight && !matchesExterior(region.extent.width-1,row)))
                return fail("Reference has no uniform exterior halo");
        if (gapTop || gapBottom) for(int col=0;col<region.extent.width;++col)
            if ((gapTop && !matchesExterior(col,0)) || (gapBottom && !matchesExterior(col,region.extent.height-1)))
                return fail("Reference has no uniform exterior halo");
        bool reachesOutside=false;
        if (!contiguous) {
            auto probe=makeRasterLayer(2,1,0);probe.pixels[0]=reference.pixels[std::size_t(seed.y)*region.extent.width+seed.x];probe.pixels[1]=exterior;
            const auto matching=selectionWand(probe,{0,0},tolerance,false);
            if(!matching.ok())return fail(matching.error);
            reachesOutside=(gapLeft||gapRight||gapTop||gapBottom) && matching.mask.alpha[1]!=0;
        } else {
            const auto& a=selected.mask.alpha;const int w=region.extent.width,h=region.extent.height;
            if (gapLeft || gapRight) for(int row=0;row<h && !reachesOutside;++row)
                reachesOutside=(gapLeft && a[std::size_t(row)*w]) || (gapRight && a[std::size_t(row)*w+w-1]);
            if (gapTop || gapBottom) for(int col=0;col<w && !reachesOutside;++col)
                reachesOutside=(gapTop && a[col]) || (gapBottom && a[std::size_t(h-1)*w+col]);
            if (reachesOutside && ((gapLeft && gapRight && !gapTop && !gapBottom) ||
                                   (gapTop && gapBottom && !gapLeft && !gapRight)))
                return fail("Tiled wand cannot safely join disconnected exterior regions");
        }
        if (antialias) {
            auto softened=antialiasBinaryMask(selected.mask);
            if (!softened.ok()) return fail(softened.error);
            selected=std::move(softened);
        }
        auto mask=TiledMask::fromRaster(domain,region.origin,selected.mask,reachesOutside?255:0);
        if (!mask) return fail(mask.error);
        output=std::move(*mask);return true;
    } catch(const std::bad_alloc&) { return fail("Insufficient memory for wand selection"); }
}
bool Artwork::bounded_current_reference(FrameIndex frame,CanvasRegion& region,::RasterLayer& pixels)
{
    const auto* selected=layer(draft_,selected_);
    if (!selected || (!std::holds_alternative<StaticBitmapLayer>(*selected) && !std::holds_alternative<DynamicBitmapLayer>(*selected)))
        return fail("Select a bitmap layer for the reference");
    const auto sample=sampleLayerAt(draft_,*selected,frame);
    if (!sample.visible || !localPoint({0,0},sample.transform)) return fail("The reference layer is hidden or has a degenerate transform");
    const auto* resolved=resolveAssetAt(draft_,*selected,frame);
    if(!resolved || !layerProperties(*selected).appearance.filters.empty())return fail("The reference requires an unfiltered raster layer");
    ReferenceBounds bounds;if(!includeReferenceAsset(*resolved,draft_,sample.transform,bounds))return fail("Current-layer reference has an unsupported or oversized asset");
    const auto origin=canvasOrigin(draft_);
    if(!bounds.any) {region={origin,{1,1}};pixels=makeRasterLayer(1,1,0);return true;}
    double left=bounds.left,top=bounds.top,right=bounds.right,bottom=bounds.bottom;
    // One transparent pixel on each available side preserves exterior connectivity.
    left=std::clamp(std::floor(left)-1.,double(origin.x),double(origin.x)+draft_.extent.width);
    top=std::clamp(std::floor(top)-1.,double(origin.y),double(origin.y)+draft_.extent.height);
    right=std::clamp(std::ceil(right)+1.,double(origin.x),double(origin.x)+draft_.extent.width);
    bottom=std::clamp(std::ceil(bottom)+1.,double(origin.y),double(origin.y)+draft_.extent.height);
    if(right<=left || bottom<=top)return fail("The current layer reference is outside the canvas");
    region={{int(left),int(top)},{int(right-left),int(bottom-top)}};
    if(std::uint64_t(region.extent.width)*region.extent.height>64ULL*1024*1024)
        return fail("Current-layer reference exceeds the working budget");
    const auto found=std::find_if(draft_.layers.begin(),draft_.layers.end(),[&](const auto& l){return layerProperties(l).id==selected_;});
    const auto index=std::size_t(std::distance(draft_.layers.begin(),found));
    auto rendered=renderFrameLayerTiles(draft_,frame,index,{{region,region.extent}});
    if(!rendered.ok() || !rendered.visible || !rendered.spatial || rendered.tiles.size()!=1)
        return fail(rendered.message.empty()?"Cannot render the current layer reference":rendered.message);
    pixels=std::move(rendered.tiles.front().pixels);return true;
}
bool Artwork::bounded_composite_reference(FrameIndex frame,CanvasRegion& region,::RasterLayer& pixels,std::uint32_t& exterior)
{
    if(!draft_.artboards.empty())return fail("Composite reference does not yet support artboards");
    const auto origin=canvasOrigin(draft_);ReferenceBounds bounds;exterior=0;bool seenVisible=false;
    for(const auto& item:draft_.layers) {
        if(!layerExistsAt(draft_,item,frame))continue;
        const auto sample=sampleLayerAt(draft_,item,frame);if(!sample.visible)continue;
        if(!std::holds_alternative<StaticBitmapLayer>(item) && !std::holds_alternative<DynamicBitmapLayer>(item)) {
            const auto background=seenVisible ? std::optional<std::uint32_t>{} : uniformCanvasBackground(draft_,item,frame);
            if(!background)return fail("Composite reference requires bitmap layers over a uniform background");
            exterior=*background;seenVisible=true;continue;
        }
        seenVisible=true;
        if(!layerProperties(item).appearance.filters.empty() || !localPoint({0,0},sample.transform))
            return fail("Composite reference requires unfiltered, nondegenerate bitmap layers");
        const auto* resolved=resolveAssetAt(draft_,item,frame);
        if(!resolved || !includeReferenceAsset(*resolved,draft_,sample.transform,bounds))
            return fail("Composite reference has an unsupported or oversized asset");
    }
    bool any=bounds.any;double left=bounds.left,top=bounds.top,right=bounds.right,bottom=bounds.bottom;
    if(any) {
        left=std::clamp(std::floor(left)-2.,double(origin.x),double(origin.x)+draft_.extent.width);
        top=std::clamp(std::floor(top)-2.,double(origin.y),double(origin.y)+draft_.extent.height);
        right=std::clamp(std::ceil(right)+2.,double(origin.x),double(origin.x)+draft_.extent.width);
        bottom=std::clamp(std::ceil(bottom)+2.,double(origin.y),double(origin.y)+draft_.extent.height);
        any=right>left && bottom>top;
    }
    if(any)region={{int(left),int(top)},{int(right-left),int(bottom-top)}};
    else region={origin,{1,1}};
    if(std::uint64_t(region.extent.width)*region.extent.height>64ULL*1024*1024)
        return fail("Composite reference exceeds the working budget");
    auto rendered=renderFrameRegion(draft_,frame,region,region.extent);
    if(!rendered.ok())return fail(rendered.message.empty()?"Cannot render the composite reference":rendered.message);
    pixels=std::move(rendered.pixels);return true;
}
bool Artwork::reference_pixels(FrameIndex frame, bool current_layer, RasterLayer& pixels)
{
    if (current_layer) {
        auto found = std::find_if(draft_.layers.begin(), draft_.layers.end(),
                                  [&](const auto& value) { return layerProperties(value).id == selected_; });
        if (found == draft_.layers.end()) return fail("Select a layer to use as the reference");
        const auto index = std::size_t(std::distance(draft_.layers.begin(), found));
        const auto origin = canvasOrigin(draft_);
        auto rendered = renderFrameLayerTiles(draft_, frame, index, {{{origin, draft_.extent}, draft_.extent}});
        if (!rendered.ok()) return fail(rendered.message);
        if (!rendered.visible || !rendered.spatial || rendered.tiles.size() != 1)
            return fail("The selected layer is not a visible image reference");
        pixels = std::move(rendered.tiles.front().pixels);
    } else {
        auto rendered = renderFrame(draft_, frame);
        if (!rendered.ok()) return fail(rendered.message);
        pixels = std::move(rendered.pixels);
    }
    return true;
}
bool Artwork::clone_target_ready(FrameIndex frame)
{
    const auto* selected=layer(draft_,selected_);const auto* asset=selected?resolveAssetAt(draft_,*selected,frame):nullptr;
    const auto* raster=asset?std::get_if<RasterAsset>(asset):nullptr;
    bool editable=selected && raster && (std::holds_alternative<StaticBitmapLayer>(*selected) || std::holds_alternative<DynamicBitmapLayer>(*selected));
#if CONGREGATION_LAYER_SLICE_API
    if (const auto* video=selected ? std::get_if<VideoLayer>(selected) : nullptr)
        editable=resolveVideoFrameAt(draft_,*video,frame) && draft_.relations.locks.effective(draft_,selected_)==LayerLock::None;
#endif
    if(!editable)return fail("Clone target requires an editable raster or video frame");
    const auto sample=sampleLayerAt(draft_,*selected,frame);const auto& t=sample.transform;
    if(!sample.visible || t.m11!=1 || t.m12!=0 || t.m21!=0 || t.m22!=1 || t.translationX!=0 || t.translationY!=0 || !layerProperties(*selected).appearance.filters.empty())
        return fail("Clone target requires a visible, untransformed raster layer without filters");
    return true;
}
bool Artwork::clone_reference(FrameIndex frame,bool current_layer,::RasterLayer& pixels)
{
    if(stroke_active())return fail("Finish the current stroke before sampling");
    if(frame>=draft_.timeline.frameCount || draft_.canvasMode!=CanvasMode::Finite ||
       std::uint64_t(draft_.extent.width)*draft_.extent.height>16ULL*1024*1024)
        return fail("Clone source requires a finite canvas within the working budget");
    if(!clone_target_ready(frame))return false;
    try {if(!reference_pixels(frame,current_layer,pixels))return false;error_.clear();return true;}
    catch(const std::bad_alloc&){return fail("Insufficient memory for clone source");}
}
std::optional<SelectionPreview> Artwork::clone_preview(const ::RasterLayer& source,const ::RasterLayer& stroke,CanvasOrigin offset,FrameIndex frame,::DevicePixelRect dirty) const
{
    const auto extent=draft_.extent;const auto count=std::uint64_t(extent.width)*extent.height;
    if(frame>=draft_.timeline.frameCount || draft_.canvasMode!=CanvasMode::Finite || count>16ULL*1024*1024 ||
       source.width!=extent.width || source.height!=extent.height || source.pixels.size()!=count ||
       stroke.width!=extent.width || stroke.height!=extent.height || stroke.pixels.size()!=count)return std::nullopt;
    const auto* selected=layer(draft_,selected_);const auto* asset=selected?resolveAssetAt(draft_,*selected,frame):nullptr;
    const auto* raster=asset?std::get_if<RasterAsset>(asset):nullptr;
    const RasterLayer* target=raster ? &raster->pixels : nullptr;
    std::string overlayId=raster ? raster->id : std::string{};
#if CONGREGATION_LAYER_SLICE_API
    const auto* video=selected ? std::get_if<VideoLayer>(selected) : nullptr;
    if (video && asset) {
        target=resolveVideoFrameAt(draft_,*video,frame);
        const auto* edited=videoFrameOverrideAt(draft_,*video,frame);
        overlayId=edited ? edited->id : assetId(*asset);
    }
#endif
    if(!selected || !target)return std::nullopt;
    const auto sample=sampleLayerAt(draft_,*selected,frame);const auto& t=sample.transform;
    if(!sample.visible || t.m11!=1 || t.m12!=0 || t.m21!=0 || t.m22!=1 || t.translationX!=0 || t.translationY!=0 || !layerProperties(*selected).appearance.filters.empty())return std::nullopt;
    constexpr int side=BitmapPreviewTileSide;
    const auto left=std::max(0,dirty.origin.x),top=std::max(0,dirty.origin.y);
    const auto right=std::min<std::int64_t>({extent.width,target->width,std::int64_t(dirty.origin.x)+dirty.width});
    const auto bottom=std::min<std::int64_t>({extent.height,target->height,std::int64_t(dirty.origin.y)+dirty.height});
    SelectionPreview preview;preview.asset_id=std::move(overlayId);
#if CONGREGATION_LAYER_SLICE_API
    if (video) preview.layer_id=selected_;
#endif
    if(right<=left || bottom<=top)return preview;
    const auto x0=(left/side)*side,y0=(top/side)*side;const auto tiles=std::uint64_t((right-x0+side-1)/side)*std::uint64_t((bottom-y0+side-1)/side);
    if(tiles>1024)return std::nullopt;
    try {
        preview.pixels.reserve(std::size_t(tiles));std::vector<DevicePixelRect> regions;regions.reserve(std::size_t(tiles));
        for(int y=y0;y<bottom;y+=side)for(int x=x0;x<right;x+=side) {
            std::vector<std::uint32_t> pixels(side*side,0);bool changed=false;
            for(int dy=0;dy<side;++dy)for(int dx=0;dx<side;++dx) {
                const int px=x+dx,py=y+dy;if(px>=target->width || py>=target->height || px>=extent.width || py>=extent.height)continue;
                auto& value=pixels[std::size_t(dy)*side+dx];value=target->pixels[std::size_t(py)*target->width+px];
                const auto sx=std::int64_t(px)+offset.x,sy=std::int64_t(py)+offset.y;if(sx<0 || sy<0 || sx>=extent.width || sy>=extent.height)continue;
                const auto sourcePixel=source.pixels[std::size_t(sy)*extent.width+std::size_t(sx)];
                const auto mask=stroke.pixels[std::size_t(py)*extent.width+px]>>24;
                const auto alpha=(unsigned(sourcePixel>>24)*mask*selection_coverage(px+.5,py+.5)+32512)/65025;if(!alpha)continue;
                const auto next=compositeRasterPixel((sourcePixel&0xffffffU)|(alpha<<24),value,RasterBlendMode::SourceOver);changed|=next!=value;value=next;
            }
            if(changed){preview.pixels.push_back(std::move(pixels));regions.push_back({{x,y},side,side});}
        }
        preview.tiles.reserve(regions.size());for(std::size_t i=0;i<regions.size();++i)preview.tiles.push_back({regions[i],preview.pixels[i]});
        return preview;
    } catch(const std::bad_alloc&){return std::nullopt;}
}

bool Artwork::clone_stamp(const ::RasterLayer& source,const RasterMask& stroke,CanvasOrigin offset,FrameIndex frame)
{
    if(stroke_active())return fail("Finish the current stroke before cloning");
    const auto extent=draft_.extent;const auto count=std::uint64_t(extent.width)*extent.height;
    if(frame>=draft_.timeline.frameCount || draft_.canvasMode!=CanvasMode::Finite || count>16ULL*1024*1024 ||
       source.width!=extent.width || source.height!=extent.height || source.pixels.size()!=count ||
       stroke.extent!=extent || stroke.alpha.size()!=count)return fail("Invalid clone source or stroke mask");
    if(selection_ && ((selection_->dense && selection_->dense->extent!=extent) ||
       (selection_->tiled && selection_->tiled->domain()!=CanvasRegion{{0,0},extent})))return fail("Selection no longer matches the canvas");
    if(!clone_target_ready(frame))return false;
    const auto* selected=layer(draft_,selected_);const auto* asset=resolveAssetAt(draft_,*selected,frame);
    const auto* raster=asset ? std::get_if<RasterAsset>(asset) : nullptr;
    const RasterLayer* target=raster ? &raster->pixels : nullptr;
#if CONGREGATION_LAYER_SLICE_API
    const bool video=std::holds_alternative<VideoLayer>(*selected);
    if (video) target=resolveVideoFrameAt(draft_,std::get<VideoLayer>(*selected),frame);
#endif
    if (!target) return fail("The clone target is unavailable");
    try {
        auto output=*target;bool changed=false;
        for(int y=0;y<output.height && y<extent.height;++y)for(int x=0;x<output.width && x<extent.width;++x) {
            const auto i=std::size_t(y)*extent.width+x;const auto sx=std::int64_t(x)+offset.x,sy=std::int64_t(y)+offset.y;
            if(!stroke.alpha[i] || sx<0 || sy<0 || sx>=extent.width || sy>=extent.height)continue;
            const auto sourcePixel=source.pixels[std::size_t(sy)*extent.width+std::size_t(sx)];
            const auto alpha=(unsigned(sourcePixel>>24)*unsigned(stroke.alpha[i])*selection_coverage(x+.5,y+.5)+32512)/65025;
            if(!alpha)continue;auto& destination=output.pixels[std::size_t(y)*output.width+x];
            const auto value=compositeRasterPixel((sourcePixel&0xffffffU)|(alpha<<24),destination,RasterBlendMode::SourceOver);
            if(value!=destination){destination=value;changed=true;}
        }
        if(!changed){error_.clear();return true;}
        return edit([&](DocumentEditor& editor){
            std::string replacement;
#if CONGREGATION_LAYER_SLICE_API
            if (video) return replace_video_frame_bitmap(editor,frame,std::move(output),replacement);
#endif
            return replace_frame_bitmap(editor,frame,std::move(output),replacement);
        }, {DocumentChangeKind::pixels, selected_, {}, frame});
    } catch(const std::bad_alloc&){return fail("Insufficient memory for clone stroke");}
}

bool Artwork::combine_tiled_selection(TiledMask mask, MaskOperation op)
{
    if (op!=MaskOperation::Replace && op!=MaskOperation::Add && op!=MaskOperation::Subtract && op!=MaskOperation::Intersect)
        return fail("Invalid selection operation");
    try {
        if (op!=MaskOperation::Replace && selection_) {
            if (!selection_->tiled) return fail("Selection representation does not match the canvas");
            auto combined=selection_->tiled->combine(mask,op);
            if (!combined) return fail(combined.error);
            mask=std::move(*combined);
        } else if ((op==MaskOperation::Subtract || op==MaskOperation::Intersect) && !selection_) return true;
        auto value=std::make_shared<SelectionValue>();value->tiled=std::make_shared<TiledMask>(std::move(mask));
        return change_selection_value(std::move(value));
    } catch (const std::bad_alloc&) { return fail("Insufficient memory for selection"); }
}
bool Artwork::combine_selection(RasterMask mask, MaskOperation op)
{
    if (op!=MaskOperation::Replace && op!=MaskOperation::Add && op!=MaskOperation::Subtract && op!=MaskOperation::Intersect)
        return fail("Invalid selection operation");
    try {
        if (selection_ && !selection_->dense) return fail("Tiled selection is not supported by this operation");
        if (op != MaskOperation::Replace && selection_) {
            auto combined = combineMasks(*selection_->dense, mask, op);
            if (!combined.ok()) return fail(combined.error);
            mask = std::move(combined.mask);
        } else if ((op == MaskOperation::Subtract || op == MaskOperation::Intersect) && !selection_)
            return true;
        return change_selection(std::make_shared<RasterMask>(std::move(mask)));
    } catch (const std::bad_alloc&) { return fail("Insufficient memory for selection"); }
}
bool Artwork::change_selection(std::shared_ptr<const RasterMask> next)
{
    try {
        if (!next) return change_selection_value({});
        auto value=std::make_shared<SelectionValue>();value->dense=std::move(next);
        return change_selection_value(std::move(value));
    } catch (const std::bad_alloc&) { return fail("Insufficient memory for selection"); }
}
bool Artwork::change_selection_value(std::shared_ptr<const SelectionValue> next)
{
    if ((!next && !selection_) || (next && selection_ && next->dense && selection_->dense &&
        next->dense->extent == selection_->dense->extent && next->dense->alpha == selection_->dense->alpha) ||
        (next && selection_ && next->tiled && selection_->tiled && next->tiled->equivalent(*selection_->tiled))) {
        error_.clear();
        if (next && pixel_selection_applied) pixel_selection_applied();
        return true;
    }
    History entry; entry.mask_change = true; entry.mask_before = selection_; entry.mask_after = next;
    const auto bytes = entry.bytes();
    if (bytes > history_budget_) return fail("Selection exceeds the history budget");
    try { undo_.push_back(std::move(entry)); }
    catch (const std::bad_alloc&) { return fail("Insufficient memory for selection history"); }
    for (const auto& item : redo_) history_bytes_ -= item.bytes();
    redo_.clear(); history_bytes_ += bytes;
    while (history_bytes_ > history_budget_ || undo_.size() > HistoryCount) {
        history_bytes_ -= undo_.front().bytes(); undo_.pop_front();
    }
    selection_ = std::move(next);
    error_.clear();
    notify_selection();
    if (selection_ && pixel_selection_applied) pixel_selection_applied();
    return true;
}
bool Artwork::apply_selection_mask(RasterMask mask)
{
    if (stroke_active()) return fail("Finish the current stroke before changing selection");
    if (selection_uses_tiled_storage(draft_.canvasMode, draft_.extent) || mask.extent != draft_.extent ||
        mask.extent.width <= 0 || mask.extent.height <= 0 ||
        mask.alpha.size() != std::size_t(mask.extent.width)*mask.extent.height)
        return fail("Quick mask no longer matches the finite canvas");
    return combine_selection(std::move(mask), MaskOperation::Replace);
}
bool Artwork::apply_tiled_selection_mask(TiledMask mask)
{
    if (stroke_active()) return fail("Finish the current stroke before changing selection");
    if (!mask || mask.domain()!=CanvasRegion{canvasOrigin(draft_),draft_.extent} ||
        !selection_uses_tiled_storage(draft_.canvasMode, draft_.extent))
        return fail("Quick mask no longer matches the tiled canvas");
    return combine_tiled_selection(std::move(mask),MaskOperation::Replace);
}
bool Artwork::reframe_canvas(CanvasRegion region)
{
    if (stroke_active()) return fail("Finish the current stroke before cropping");
    const auto& extent=draft_.extent;const auto x=region.origin.x,y=region.origin.y,w=region.extent.width,h=region.extent.height;
    if (draft_.canvasMode!=CanvasMode::Finite || x<0 || y<0 || w<=0 || h<=0 ||
        std::int64_t(x)+w>extent.width || std::int64_t(y)+h>extent.height)
        return fail("Crop region must lie within a finite canvas");
    if (x==0 && y==0 && region.extent==extent) {error_.clear();return true;}
    try {
        std::optional<SelectionTransition> selection;
        if (selection_) {
            const auto pixels=std::uint64_t(w)*h;
            auto value=std::make_shared<SelectionValue>();
            if(selection_->tiled) {
                if(selection_->tiled->domain()!=CanvasRegion{canvasOrigin(draft_),extent})
                    return fail("Selection no longer matches the canvas");
                if(pixels<=64ULL*1024*1024) {
                    if(pixels>history_budget_ || selection_->bytes()>history_budget_-pixels)
                        return fail("Crop exceeds the selection history budget");
                    auto next=selection_->tiled->materialize(region);
                    if(!next)return fail(next.error());
                    value->dense=std::make_shared<RasterMask>(std::move(*next));
                } else {
                    auto next=selection_->tiled->reframed(region,{0,0});
                    if(!next)return fail(next.error);
                    value->tiled=std::make_shared<TiledMask>(std::move(*next));
                }
            } else {
                if(!selection_->dense || selection_->dense->extent!=extent || selection_->dense->alpha.size()!=std::size_t(extent.width)*extent.height)
                    return fail("Selection no longer matches the canvas");
                auto next=std::make_shared<RasterMask>(RasterMask{region.extent,std::vector<std::uint8_t>(std::size_t(w)*h)});
                for(int row=0;row<h;++row) std::copy_n(selection_->dense->alpha.begin()+std::size_t(y+row)*extent.width+x,w,next->alpha.begin()+std::size_t(row)*w);
                value->dense=std::move(next);
            }
            selection=SelectionTransition{selection_,std::move(value)};
        }
        DocumentEditor editor(draft_);auto result=editor.reframeCanvas(region);
        if (!result.ok()) return fail(result.message);
        if (!result.changed) {error_.clear();return true;}
        return commit(selected_, std::move(selection), {DocumentChangeKind::structure});
    } catch(const std::bad_alloc&) {restore_draft();bind();return fail("Insufficient memory for crop");}
}
bool Artwork::orient_canvas(CanvasOrientation operation)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before rotating the canvas");
    try {
        CanvasAffinePlan plan;
        if (operation == CanvasOrientation::rotate_180 || operation == CanvasOrientation::rotate_clockwise ||
            operation == CanvasOrientation::rotate_counterclockwise) {
            const double degrees = operation == CanvasOrientation::rotate_180 ? 180.0 :
                operation == CanvasOrientation::rotate_clockwise ? 90.0 : -90.0;
            auto result = ImageRotationPlan{}(draft_, degrees);
            if (!result.ok()) return fail(result.error);
            plan = std::move(result.plan);
        } else if (operation == CanvasOrientation::flip_horizontal || operation == CanvasOrientation::flip_vertical) {
            const auto region = canvasRegion(draft_);
            decltype(plan.transform) orientation_transform;
            if (operation == CanvasOrientation::flip_horizontal) {
                orientation_transform.m11 = -1;
                orientation_transform.translationX = 2.0 * region.origin.x + region.extent.width;
            } else {
                orientation_transform.m22 = -1;
                orientation_transform.translationY = 2.0 * region.origin.y + region.extent.height;
            }
            plan = {draft_.authorship.revision(), draft_.canvasMode, region, region, orientation_transform,
                    RasterResamplingMode::PreserveSource};
        } else return fail("Unknown canvas orientation");

        return apply_canvas_orientation(std::move(plan));
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory for canvas orientation");
    }
}

// Planning and publishing remain on the document owner thread. Whole turns
// are successful no-ops so they cannot invalidate redo or dirty a document.
bool Artwork::rotate_canvas(double degrees)
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before rotating the canvas");
    if (!std::isfinite(degrees)) return fail("The rotation angle must be finite");
    if (std::remainder(degrees, 360.0) == 0) { error_.clear(); return true; }
    try {
        auto result = ImageRotationPlan{}(draft_, degrees);
        if (!result.ok()) return fail(result.error);
        return apply_canvas_orientation(std::move(result.plan));
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory for canvas rotation");
    }
}

// This common publisher keeps document geometry, the live selection and one
// undo record synchronized. Borrowed selection data never escapes this call.
bool Artwork::apply_canvas_orientation(CanvasAffinePlan plan)
{
    try {
        std::optional<SelectionTransition> selection;
        if (selection_) {
            if (draft_.canvasMode != CanvasMode::Finite)
                return fail("Selected infinite canvases cannot be oriented");
            constexpr std::uint64_t limit = 64ULL * 1024 * 1024;
            const auto source_pixels = std::uint64_t(plan.source.extent.width) * plan.source.extent.height;
            const auto target_pixels = std::uint64_t(plan.target.extent.width) * plan.target.extent.height;
            if (source_pixels > limit || target_pixels > limit || target_pixels > history_budget_ ||
                selection_->bytes() > history_budget_ - target_pixels)
                return fail("Selection exceeds the orientation work or history budget");
            std::optional<RasterMask> materialized;
            const RasterMask* source = selection_->dense.get();
            if (selection_->tiled) {
                if (selection_->tiled->domain() != plan.source)
                    return fail("Selection no longer matches the canvas");
                auto result = selection_->tiled->materialize(plan.source);
                if (!result) return fail(result.error());
                materialized = std::move(*result);
                source = &*materialized;
            }
            if (!source) return fail("Selection no longer matches the canvas");
            auto transformed = transform_canvas_selection(*source, plan);
            if (!transformed) return fail(transformed.error());
            auto value = std::make_shared<SelectionValue>();
            value->dense = std::make_shared<RasterMask>(std::move(*transformed));
            selection = SelectionTransition{selection_, std::move(value)};
        }
        DocumentHistory transaction(draft_);
        const auto applied = transaction.applyCanvasAffine(plan, "Orient canvas");
        if (!applied.ok()) { restore_draft(); bind(); return fail(std::string(applied.message())); }
        if (!applied.changed) { error_.clear(); return true; }
        return commit(selected_, std::move(selection), {DocumentChangeKind::structure});
    } catch (const std::bad_alloc&) {
        restore_draft(); bind(); return fail("Insufficient memory for canvas orientation");
    }
}
bool Artwork::select_all()
{
    const auto origin = canvasOrigin(draft_);
    return set_selection(SelectionGeometry::Rectangle,
                         {double(origin.x), double(origin.y)},
                         {double(origin.x) + draft_.extent.width, double(origin.y) + draft_.extent.height},
                         MaskOperation::Replace, {.antialias = false, .feather = 0});
}
bool Artwork::clear_selection()
{
    if (stroke_active()) return fail("Finish the current stroke before changing selection");
    const auto previous = last_deselected_selection_;
    const auto previous_domain = last_deselected_domain_;
    if (selection_) {
        last_deselected_selection_ = selection_;
        last_deselected_domain_ = CanvasRegion{canvasOrigin(draft_), draft_.extent};
    }
    if (change_selection({})) return true;
    last_deselected_selection_ = previous;
    last_deselected_domain_ = previous_domain;
    return false;
}
bool Artwork::reselect()
{
    if (stroke_active()) return fail("Finish the current stroke before changing selection");
    if (selection_) return fail("Deselect the current selection before reselecting");
    if (!last_deselected_selection_ || !last_deselected_domain_)
        return fail("There is no previous selection to restore");
    if (*last_deselected_domain_ != CanvasRegion{canvasOrigin(draft_), draft_.extent})
        return fail("The previous selection no longer matches the canvas");
    return change_selection_value(last_deselected_selection_);
}
bool Artwork::invert_selection()
{
    if (stroke_active()) return fail("Finish the current stroke before changing selection");
    if (!selection_) return true;
    try {
        if (selection_->tiled) {
            if (selection_->tiled->domain() != CanvasRegion{canvasOrigin(draft_),draft_.extent}) return fail("Selection no longer matches the canvas");
            auto inverted=selection_->tiled->inverted();if(!inverted)return fail(inverted.error);
            auto value=std::make_shared<SelectionValue>();value->tiled=std::make_shared<TiledMask>(std::move(*inverted));
            return change_selection_value(std::move(value));
        }
        if (draft_.canvasMode != CanvasMode::Finite || !selection_->dense || selection_->dense->extent != draft_.extent)
            return fail("Selection no longer matches the canvas");
        auto inverted = std::make_shared<RasterMask>(*selection_->dense);
        for (auto& alpha : inverted->alpha) alpha = 255 - alpha;
        return change_selection(std::move(inverted));
    } catch (const std::bad_alloc&) { return fail("Insufficient memory for selection"); }
}
std::uint8_t Artwork::selection_coverage(double x,double y) const noexcept
{
    if (!selection_) return 255;
    if (!std::isfinite(x) || !std::isfinite(y)) return 0;
    if (selection_->tiled) {
        if (x<std::numeric_limits<std::int32_t>::min() || y<std::numeric_limits<std::int32_t>::min() ||
            x>=double(std::numeric_limits<std::int32_t>::max())+1 || y>=double(std::numeric_limits<std::int32_t>::max())+1) return 0;
        return selection_->tiled->coverage(std::int32_t(std::floor(x)),std::int32_t(std::floor(y)));
    }
    if (!selection_->dense) return 0;
    const auto origin=canvasOrigin(draft_);x-=origin.x;y-=origin.y;
    if (x<0 || y<0 || x>=selection_->dense->extent.width || y>=selection_->dense->extent.height) return 0;
    return selection_->dense->alpha[std::size_t(y)*selection_->dense->extent.width+std::size_t(x)];
}
std::optional<CanvasRegion> Artwork::selection_bounds() const noexcept
{
    if (!selection_) return std::nullopt;
    if (selection_->tiled) return selection_->tiled->nonzeroBounds();
    if (!selection_->dense) return std::nullopt;
    const auto& mask=*selection_->dense;
    const int width=mask.extent.width,height=mask.extent.height;
    if (width<=0 || height<=0 || std::uint64_t(width)*height!=mask.alpha.size()) return std::nullopt;
    int left=width,top=height,right=0,bottom=0;
    for(int y=0;y<height;++y) for(int x=0;x<width;++x)
        if(mask.alpha[std::size_t(y)*width+x]) {left=std::min(left,x);top=std::min(top,y);right=std::max(right,x+1);bottom=std::max(bottom,y+1);}
    if(right<=left || bottom<=top) return std::nullopt;
    const auto origin=canvasOrigin(draft_);
    return CanvasRegion{{origin.x+left,origin.y+top},{right-left,bottom-top}};
}
std::uint8_t Artwork::stroke_chunk_coverage(double x,double y) const noexcept
{
    const auto& t=stroke_transform_;const double wx=t.m11*x+t.m21*y+t.translationX,wy=t.m12*x+t.m22*y+t.translationY;
    const auto origin=canvasOrigin(draft_);
    if(!std::isfinite(wx)||!std::isfinite(wy)||wx<origin.x||wy<origin.y||
       wx>=double(origin.x)+draft_.extent.width||wy>=double(origin.y)+draft_.extent.height)return 0;
    if (const auto* item = layer(draft_, selected_); item && layerProperties(*item).artboardId) {
        const auto* board = findArtboard(draft_, *layerProperties(*item).artboardId);
        if (!board || wx < board->region.origin.x || wy < board->region.origin.y ||
            wx >= double(board->region.origin.x) + board->region.extent.width ||
            wy >= double(board->region.origin.y) + board->region.extent.height) return 0;
    }
    return selection_coverage(wx,wy);
}

void Artwork::record_stroke_damage(DevicePixelRect bounds) noexcept
{
    if (bounds.width <= 0 || bounds.height <= 0) return;
    stroke_dirty_total_ = unionStrokeDamage(stroke_dirty_total_, bounds);
    stroke_dirty_pending_ = unionStrokeDamage(stroke_dirty_pending_, bounds);
    if (stroke_tiles_.empty() || !stroke_tile_columns_) return;
    const auto* pixels = raster_.pixels();
    const int width = pixels ? pixels->width : chunks_.isBound() ? draft_.extent.width : 0;
    const int height = pixels ? pixels->height : chunks_.isBound() ? draft_.extent.height : 0;
    const auto left = std::max<std::int64_t>(0, bounds.origin.x);
    const auto top = std::max<std::int64_t>(0, bounds.origin.y);
    const auto right = std::min<std::int64_t>(width, std::int64_t(bounds.origin.x) + bounds.width);
    const auto bottom = std::min<std::int64_t>(height, std::int64_t(bounds.origin.y) + bounds.height);
    if (right <= left || bottom <= top) return;
    constexpr int side = BitmapPreviewTileSide;
    for (auto y = top / side; y <= (bottom - 1) / side; ++y)
        for (auto x = left / side; x <= (right - 1) / side; ++x)
            stroke_tiles_[std::size_t(y) * stroke_tile_columns_ + std::size_t(x)] = 1;
}

void Artwork::collect_stroke_damage() noexcept
{
    if (raster_.isBound()) {
        record_stroke_damage(raster_.dirtyBounds());
        raster_.clearDirtyBounds();
    } else if (chunks_.isBound()) {
        record_stroke_damage(chunks_.dirtyBounds());
        chunks_.clearDirtyBounds();
    }
}

std::optional<StrokeDamage> Artwork::take_stroke_damage() noexcept
{
    const auto bounds = std::exchange(stroke_dirty_pending_, DevicePixelRect{});
    if (bounds.width <= 0 || bounds.height <= 0) return std::nullopt;
    // Smooth sampling reads adjacent source pixels; transform their expanded
    // rectangle instead of assuming that a layer is translated or unscaled.
    double padding = 1;
    if (layer_mask_selected()) {
        const auto* item = layer(draft_, selected_);
        if (item) padding += std::ceil(layerProperties(*item).appearance.rasterMask->featherRadius * 3);
    }
    const double left = double(bounds.origin.x) - padding, top = double(bounds.origin.y) - padding;
    const double right = double(bounds.origin.x) + bounds.width + padding;
    const double bottom = double(bounds.origin.y) + bounds.height + padding;
    const auto& t = stroke_transform_;
    const auto map = [&](double x, double y) {
        return Point{t.m11*x + t.m21*y + t.translationX,
                     t.m12*x + t.m22*y + t.translationY};
    };
    const std::array points{map(left,top), map(right,top), map(left,bottom), map(right,bottom)};
    StrokeDamage result{points[0].x, points[0].y, points[0].x, points[0].y};
    for (const auto& point : points) {
        if (!std::isfinite(point.x) || !std::isfinite(point.y)) {
            const auto infinity = std::numeric_limits<double>::infinity();
            return StrokeDamage{-infinity, -infinity, infinity, infinity};
        }
        result.left = std::min(result.left, point.x);
        result.top = std::min(result.top, point.y);
        result.right = std::max(result.right, point.x);
        result.bottom = std::max(result.bottom, point.y);
    }
    --result.left; --result.top; ++result.right; ++result.bottom;
    return result;
}

std::optional<SelectionPreview> Artwork::selection_preview(std::optional<CanvasRegion> document_region) const
{
    if (group_mask_stroke_) return std::nullopt;
    if (!selection_ && !stroke_asset_region_) return std::nullopt;
    std::optional<CanvasRegion> local_region;
    if (document_region) {
        if (const auto local = assetBoundsForCanvas(*document_region, stroke_transform_)) {
            // The compositor's smooth sampler can read beyond the nominal
            // document rectangle, including across a transformed tile edge.
            const auto left = std::max<std::int64_t>(-1000000000, std::int64_t(local->origin.x) - 2);
            const auto top = std::max<std::int64_t>(-1000000000, std::int64_t(local->origin.y) - 2);
            const auto right = std::min<std::int64_t>(1000000000, std::int64_t(local->origin.x) + local->extent.width + 2);
            const auto bottom = std::min<std::int64_t>(1000000000, std::int64_t(local->origin.y) + local->extent.height + 2);
            if (right > left && bottom > top)
                local_region = CanvasRegion{{int(left), int(top)}, {int(right-left), int(bottom-top)}};
        }
    }
    const auto restrict_to_requested = [&](std::int64_t& left, std::int64_t& top,
                                           std::int64_t& right, std::int64_t& bottom) {
        if (!local_region) return;
        left = std::max(left, std::int64_t(local_region->origin.x));
        top = std::max(top, std::int64_t(local_region->origin.y));
        right = std::min(right, std::int64_t(local_region->origin.x) + local_region->extent.width);
        bottom = std::min(bottom, std::int64_t(local_region->origin.y) + local_region->extent.height);
    };
    if((stroke_original_chunks_ || stroke_compact_) && chunks_.strokeActive()) {
        try {
            const auto* original=stroke_original_chunks_ ? &*stroke_original_chunks_ :
                (file_.document() ? findChunkedRasterAsset(*file_.document(),stroke_frame_history_ ? stroke_frame_history_->prior : chunks_.boundAssetId()) : nullptr);
            if(!original)return std::nullopt;
            const auto bounds=stroke_dirty_total_;const auto clip=stroke_asset_region_.value_or(CanvasRegion{canvasOrigin(draft_),draft_.extent});const int side=BitmapPreviewTileSide,size=draft_.infiniteCanvas.chunkSize;
            auto left=std::max<std::int64_t>(bounds.origin.x,clip.origin.x),top=std::max<std::int64_t>(bounds.origin.y,clip.origin.y);
            auto right=std::min(std::int64_t(bounds.origin.x)+bounds.width,std::int64_t(clip.origin.x)+clip.extent.width);
            auto bottom=std::min(std::int64_t(bounds.origin.y)+bounds.height,std::int64_t(clip.origin.y)+clip.extent.height);
            restrict_to_requested(left,top,right,bottom);
            SelectionPreview preview;preview.asset_id=chunks_.boundAssetId();
            if(right<=left||bottom<=top)return std::optional<SelectionPreview>(std::move(preview));
            const auto floorDiv=[](std::int64_t value,int divisor){return value>=0?value/divisor:(value-divisor+1)/divisor;};
            const auto x0=floorDiv(left,side),y0=floorDiv(top,side),x1=floorDiv(right-1,side),y1=floorDiv(bottom-1,side);
            const auto count=std::uint64_t(x1-x0+1)*std::uint64_t(y1-y0+1);if(count>1024)return std::nullopt;
            preview.pixels.reserve(std::size_t(count));std::vector<DevicePixelRect> regions;regions.reserve(std::size_t(count));
            for(auto ty=y0;ty<=y1;++ty)for(auto tx=x0;tx<=x1;++tx) {
                const auto px=tx*side,py=ty*side;auto before=makeRasterLayer(side,side,0),after=makeRasterLayer(side,side,0);
                RasterMask mask{{side,side},std::vector<std::uint8_t>(std::size_t(side)*side,0)};
                for(int dy=0;dy<side;++dy)for(int dx=0;dx<side;++dx) {
                    const auto x=px+dx,y=py+dy;if(x<clip.origin.x||y<clip.origin.y||x>=std::int64_t(clip.origin.x)+clip.extent.width||y>=std::int64_t(clip.origin.y)+clip.extent.height)continue;
                    const auto col=floorDiv(x,size),row=floorDiv(y,size);const auto* chunk=findRasterChunk(*original,std::int32_t(col),std::int32_t(row));
                    const auto index=std::size_t(dy)*side+dx;
                    if(chunk)before.pixels[index]=chunk->pixels.pixels[std::size_t(y-row*size)*size+std::size_t(x-col*size)];
                    const auto painted=chunks_.assetPixelAt(std::int32_t(x),std::int32_t(y));if(!painted)return std::nullopt;
                    after.pixels[index]=*painted;mask.alpha[index]=stroke_chunk_coverage(double(x)+.5,double(y)+.5);
                }
                auto result=blendRaster(before,after,mask);if(!result.ok())return std::nullopt;
                preview.pixels.push_back(std::move(result.pixels.pixels));regions.push_back({{int(px),int(py)},side,side});
            }
            preview.tiles.reserve(preview.pixels.size());for(std::size_t i=0;i<preview.pixels.size();++i)preview.tiles.push_back({regions[i],preview.pixels[i]});
            return std::optional<SelectionPreview>(std::move(preview));
        } catch(const std::bad_alloc&) {return std::nullopt;}
    }
    const RasterLayer* original = stroke_original_ ? &*stroke_original_ : nullptr;
    if (!original && stroke_raster_history_ && file_.document()) {
        if (const auto* asset = findRasterAsset(*file_.document(), raster_.boundAssetId())) original = &asset->pixels;
    }
    if (!original || !raster_.strokeActive() || !raster_.pixels()) return std::nullopt;
    try {
        const auto *painted = raster_.pixels();
        if (painted->width != original->width || painted->height != original->height) return std::nullopt;
        const auto bounds = stroke_dirty_total_;
        const int side = BitmapPreviewTileSide;
        auto left=std::max<std::int64_t>(0,bounds.origin.x), top=std::max<std::int64_t>(0,bounds.origin.y);
        auto right=std::min<std::int64_t>(painted->width,std::int64_t(bounds.origin.x)+bounds.width);
        auto bottom=std::min<std::int64_t>(painted->height,std::int64_t(bounds.origin.y)+bounds.height);
        restrict_to_requested(left,top,right,bottom);
        SelectionPreview preview; preview.asset_id = raster_.boundAssetId();
        if (right<=left || bottom<=top) return std::optional<SelectionPreview>(std::move(preview));
        const int x0=int((left/side)*side), y0=int((top/side)*side);
        const auto count = std::uint64_t((right-x0+side-1)/side)*std::uint64_t((bottom-y0+side-1)/side);
        if (count>1024) return std::nullopt;
        preview.pixels.reserve(static_cast<std::size_t>(count));
        std::vector<DevicePixelRect> regions; regions.reserve(static_cast<std::size_t>(count));
        const auto &t=stroke_transform_;
        for (int y=y0;y<bottom;y+=side) for (int x=x0;x<right;x+=side) {
            auto before=makeRasterLayer(side,side,0), after=makeRasterLayer(side,side,0);
            RasterMask selection{{side,side},std::vector<std::uint8_t>(side*side,0)};
            for(int dy=0;dy<side;++dy) for(int dx=0;dx<side;++dx) {
                const int ax=x+dx,ay=y+dy; if(ax>=painted->width || ay>=painted->height) continue;
                const auto tile=std::size_t(dy)*side+dx, source=std::size_t(ay)*painted->width+ax;
                before.pixels[tile]=original->pixels[source]; after.pixels[tile]=painted->pixels[source];
                const double wx=t.m11*(ax+.5)+t.m21*(ay+.5)+t.translationX;
                const double wy=t.m12*(ax+.5)+t.m22*(ay+.5)+t.translationY;
                selection.alpha[tile]=selection_coverage(wx,wy);
            }
            auto result=blendRaster(before,after,selection); if(!result.ok()) return std::nullopt;
            preview.pixels.push_back(std::move(result.pixels.pixels)); regions.push_back({{x,y},side,side});
        }
        preview.tiles.reserve(preview.pixels.size());
        for(std::size_t i=0;i<preview.pixels.size();++i) preview.tiles.push_back({regions[i],preview.pixels[i]});
        return std::optional<SelectionPreview>(std::move(preview));
    } catch(const std::bad_alloc&) { return std::nullopt; }
}

// Create a bounded, detached grayscale raster for the selected group mask.
// The group's retained transform maps coverage coordinates to document space;
// no projected child layer or persistent asset becomes an editing target.
bool Artwork::begin_group_mask_stroke(StrokePoint sample,BitmapBrush brush,FrameIndex frame,
                                      StrokeTaper taper,StrokeInputSample* profile,bool periodic)
{
    if (periodic) return fail("Pattern painting is unavailable for group masks");
    const auto* group=draft_.relations.groups.find(group_mask_edit_group_);
    if (!group || !group->mask || !group->mask->coverage) return fail("The group mask is unavailable");
    const auto locks=draft_.relations.locks.effectiveGroup(draft_,group->id);
    if (hasLayerLock(locks,LayerLock::Structure) || hasLayerLock(locks,LayerLock::Pixels) ||
        hasLayerLock(locks,LayerLock::Transparency)) return fail("The selected group is locked");
    auto parent=std::string_view(group->id);
    for (std::size_t depth=0;!parent.empty();++depth) {
        const auto* current=draft_.relations.groups.find(parent);
        if (!current || !current->visible || depth>=draft_.relations.groups.groups().size())
            return fail("The selected group is hidden or its hierarchy is invalid");
        parent=current->parentId;
    }
    if (frame>=draft_.timeline.frameCount) return fail("The current frame is outside the document timeline");
    const auto domain=group->mask->coverage->domain();
    if (domain.extent.width<=0 || domain.extent.height<=0 ||
        std::uint64_t(domain.extent.width)*domain.extent.height>std::min<std::uint64_t>(64ULL*1024*1024,history_budget_/4))
        return fail("The group mask exceeds the working or undo budget");
    if (selection_ && ((selection_->dense && (selection_->dense->extent!=draft_.extent || draft_.canvasMode!=CanvasMode::Finite)) ||
        (selection_->tiled && selection_->tiled->domain()!=CanvasRegion{canvasOrigin(draft_),draft_.extent})))
        return fail("Selection no longer matches the canvas");
    try {
        auto coverage=group->mask->coverage->materialize(domain);
        if (!coverage) return fail(coverage.error());
        auto state=std::make_unique<GroupMaskStroke>();state->before=*group->mask;
        state->domain=domain;state->group=group->id;
        auto pixels=makeRasterLayer(domain.extent.width,domain.extent.height,0);
        for (std::size_t i=0;i<pixels.pixels.size();++i) {
            const auto raw=std::uint32_t(coverage->alpha[i]);
            const auto value=state->before.inverted ? 255U-raw : raw;
            pixels.pixels[i]=0xff000000U|(value<<16)|(value<<8)|value;
        }
        state->scratch.assets.emplace_back(RasterAsset{"group-mask-scratch",std::move(pixels)});
        stroke_transform_=state->before.transform;
        stroke_transform_.translationX+=stroke_transform_.m11*domain.origin.x+stroke_transform_.m21*domain.origin.y;
        stroke_transform_.translationY+=stroke_transform_.m12*domain.origin.x+stroke_transform_.m22*domain.origin.y;
        const auto point=localPoint(sample.position,stroke_transform_);
        if (!point) return fail("Cannot paint through a degenerate group mask transform");
        sample.position=*point;
        if (brush.eraser) {
            brush.eraser=false;brush.argb=0xffffffffU;
            if (brush.engineState) brush.engineState->rasterizer.blendMode=RasterBlendMode::SourceOver;
        }
        stroke_sample_all_layers_=false;stroke_tiles_.clear();stroke_tile_columns_=0;
        stroke_raster_history_=false;stroke_original_.reset();stroke_original_chunks_.reset();
        stroke_asset_region_.reset();stroke_frame_history_.reset();stroke_compact_=false;stroke_frame_copy_=false;
        raster_.unbind();chunks_.unbind();group_mask_stroke_=std::move(state);
        if (!raster_.bind(group_mask_stroke_->scratch,"group-mask-scratch") ||
            !raster_.setExternalStrokeHistory(true) || !raster_.setBrush(brush)) {
            const auto reason=raster_.lastError();cancel();return fail(reason);
        }
        raster_.clearDirtyBounds();
        if (!raster_.beginProjectedStroke()) {const auto reason=raster_.lastError();cancel();return fail(reason);}
        auto brush_state=raster_.currentStrokeBrushState();
        if (!brush_state) {cancel();return fail("Unable to initialize the active brush");}
        streaming_brush_=std::make_shared<StreamingBrush>(std::move(*brush_state),taper.start,taper.end,
                                                          taper.minimum,taper.strength);
        if (!update_stream_input(sample,false,profile)) {const auto reason=error_;cancel();return fail(reason);}
        legacy_stroke_time_=sample.time;return true;
    } catch (const std::bad_alloc&) {
        cancel();return fail("Insufficient memory to edit the group mask");
    }
}

// Replace only affected tiles in a fresh immutable mask. The scratch is in
// effective grayscale even for inverted masks; this conversion retains the
// original inversion, outside-domain behavior and document-space selection.
bool Artwork::update_group_mask_preview()
{
    if (!group_mask_stroke_ || !raster_.pixels()) return fail("The group mask stroke is unavailable");
    const auto& state=*group_mask_stroke_;const auto& image=*raster_.pixels();
    const auto bounds=stroke_dirty_total_;
    const auto left=std::max<std::int64_t>(0,bounds.origin.x),top=std::max<std::int64_t>(0,bounds.origin.y);
    const auto right=std::min<std::int64_t>(image.width,std::int64_t(bounds.origin.x)+bounds.width);
    const auto bottom=std::min<std::int64_t>(image.height,std::int64_t(bounds.origin.y)+bounds.height);
    if (right<=left || bottom<=top) return true;
    if (std::uint64_t(right-left)*(bottom-top)>16ULL*1024*1024)
        return fail("The group mask stroke exceeds the patch budget");
    try {
        TiledMaskPatch patch{{int(std::int64_t(state.domain.origin.x)+left),int(std::int64_t(state.domain.origin.y)+top)},
            {{int(right-left),int(bottom-top)},std::vector<std::uint8_t>(std::size_t(right-left)*std::size_t(bottom-top))}};
        for (auto y=top;y<bottom;++y) for (auto x=left;x<right;++x) {
            const auto pixel=image.pixels[std::size_t(y)*image.width+std::size_t(x)];
            const auto a=double(pixel>>24),r=double((pixel>>16)&255U),g=double((pixel>>8)&255U),b=double(pixel&255U);
            const auto painted=std::clamp(int(std::lround(a*(.2126*r+.7152*g+.0722*b)/255.)),0,255);
            const auto raw=state.before.coverage->coverage(int(std::int64_t(state.domain.origin.x)+x),
                                                           int(std::int64_t(state.domain.origin.y)+y));
            const int original=state.before.inverted ? 255-int(raw) : int(raw);
            const auto& t=stroke_transform_;
            const auto selected=selection_coverage(t.m11*(x+.5)+t.m21*(y+.5)+t.translationX,
                                                   t.m12*(x+.5)+t.m22*(y+.5)+t.translationY);
            const int effective=(original*(255-int(selected))+painted*int(selected)+127)/255;
            patch.pixels.alpha[std::size_t(y-top)*std::size_t(right-left)+std::size_t(x-left)]=
                std::uint8_t(state.before.inverted ? 255-effective : effective);
        }
        TiledMaskLimits limits;limits.maximumDenseBytes=std::min(limits.maximumDenseBytes,history_budget_);
        auto coverage=state.before.coverage->patched(std::span<const TiledMaskPatch>(&patch,1),limits);
        if (!coverage || coverage->storage_bytes()>history_budget_) return fail(coverage ? "Group mask exceeds the undo budget" : coverage.error);
        auto mask=state.before;mask.coverage=std::make_shared<const TiledMask>(std::move(coverage.mask));
        if (!draft_.relations.groups.setMask(state.group,std::move(mask))) return fail("Cannot preview the group mask");
        return true;
    } catch (const std::bad_alloc&) {return fail("Insufficient memory to preview the group mask");}
}

bool Artwork::end_group_mask_stroke(StrokePoint sample,StrokeInputSample* profile)
{
    if (!group_mask_stroke_ || !raster_.strokeActive()) return fail("No group mask stroke is active");
    const auto point=localPoint(sample.position,stroke_transform_);
    if (!point) {cancel();return fail("Cannot paint through a degenerate group mask transform");}
    sample.position=*point;
    if (!update_stream_input(sample,true,profile)) {const auto reason=error_;cancel();return fail(reason);}
    if (!raster_.endProjectedStroke()) {const auto reason=raster_.lastError();cancel();return fail(reason);}
    collect_stroke_damage();
    const auto group=group_mask_stroke_->group;
    const auto* changed=draft_.relations.groups.find(group);
    const bool unchanged=changed && changed->mask && changed->mask->coverage &&
        changed->mask->coverage->equivalent(*group_mask_stroke_->before.coverage);
    raster_.unbind();streaming_brush_.reset();group_mask_stroke_.reset();
    if (unchanged) {restore_draft();bind();error_.clear();return true;}
    return commit(selected_,std::nullopt,{DocumentChangeKind::properties,group});
}

bool Artwork::begin(DocumentPoint point, double pressure, BitmapBrush brush, FrameIndex frame)
{
    legacy_stroke_time_ = 1.0 / 120.0;
    StrokePoint sample; sample.position = point; sample.pressure = pressure; sample.time = legacy_stroke_time_;
    return begin_input(sample, std::move(brush), frame);
}
bool Artwork::begin_input(StrokePoint sample, BitmapBrush brush, FrameIndex frame, StrokeTaper taper,
                          StrokeInputSample* profile, bool sample_all_layers, bool periodic)
{
    if (profile) *profile = {};
    if (!file_.isOpen()) return fail("The working file is unavailable; reopen it to resolve the external change");
    auto point = sample.position;
    if (stroke_active())
        cancel();
    stroke_period_.reset();
    stroke_reference_tiles_.clear();
    stroke_sample_all_layers_ = sample_all_layers;
    stroke_reference_failed_ = false;
    stroke_reference_frame_ = frame;
    stroke_dirty_total_ = {};
    stroke_dirty_pending_ = {};
    const auto unit = [](double value) { return std::isfinite(value) && value >= 0 && value <= 1; };
    if (!unit(taper.start) || !unit(taper.end) || !unit(taper.minimum) || !unit(taper.strength))
        return fail("Invalid brush taper settings");
    if (frame >= draft_.timeline.frameCount)
        return fail("The current frame is outside the document timeline");
    // A selected group projects to a child for display. Only its explicitly
    // selected group mask is paintable; a group row alone is not a paint target.
    if (group_mask_selected()) return begin_group_mask_stroke(sample,std::move(brush),frame,taper,profile,periodic);
    if (selected_nodes_include_group()) return fail("Select a layer before painting");
    const auto* selected = layer(draft_, selected_);
    if (!selected) return fail("Select a bitmap layer before painting");
    auto sampled = sampleLayerAt(draft_, *selected, frame);
#if CONGREGATION_LAYER_SLICE_API
    // A transparent source-video frame remains paintable. Obtain the same
    // transform and inherited visibility using a detached hold-last sample;
    // the actual frame map is never changed by this preflight.
    if (!sampled.visible && !layer_mask_selected()) {
        if (const auto* video=std::get_if<VideoLayer>(selected);
            video && !resolveVideoFrameAt(draft_,*video,frame)) {
            auto probe=*video;probe.playback.frameMap.clear();probe.playback.endBehavior=VideoEndBehavior::Hold;
            sampled=sampleLayerAt(draft_,iiSharedCanvas::Layer{std::move(probe)},frame);
        }
    }
#endif
    if (!sampled.visible) return fail("The selected layer is not visible on this frame");
#if CONGREGATION_LAYER_SLICE_API
    if (!layer_mask_selected()) {
        const auto* source=resolveAssetAt(draft_,*selected,frame);
        const auto* raster=source ? std::get_if<RasterAsset>(source) : nullptr;
        if (raster && raster->scene3D) return fail("Rasterize the 3D layer before painting its preview");
#if defined(IISHAREDCANVAS_TEXT_LAYER_API)
        if (raster && raster->textSource) return fail("Rasterize the text layer before painting its preview");
#endif
    }
#endif
    // Keep the exact displayed transform stable for every point in the stroke.
    stroke_transform_ = sampled.transform;
    const bool mask_target = layer_mask_selected();
    if (mask_target) {
        const auto& properties = layerProperties(*selected);
        const auto& mask = *properties.appearance.rasterMask;
        stroke_transform_ = mask.linkedToLayer ? compose_mask_transform(sampled.transform, mask.transform) : mask.transform;
        if (!mask.linkedToLayer && properties.artboardId) {
            const auto* board = findArtboard(draft_, *properties.artboardId);
            if (!board) return fail("The mask's canvas no longer exists");
            if (board->geometry) stroke_transform_=compose_mask_transform(board->geometry->transform,stroke_transform_);
            else {
                stroke_transform_.translationX += board->region.origin.x;
                stroke_transform_.translationY += board->region.origin.y;
            }
        }
        // Erasing a mask restores visibility instead of erasing layer content.
        if (brush.eraser) {
            brush.eraser = false;
            brush.argb = 0xffffffffU;
            if (brush.engineState) brush.engineState->rasterizer.blendMode = RasterBlendMode::SourceOver;
        }
        stroke_sample_all_layers_ = false;
    }
    const auto converted = localPoint(point, stroke_transform_);
    if (!converted) return fail("Cannot paint through a degenerate layer transform");
    point = *converted;
    sample.position = point;

    stroke_tiles_.clear();
    stroke_tile_columns_ = 0;
    stroke_raster_history_ = false;
    stroke_frame_history_.reset();
    stroke_compact_ = false;
    stroke_original_.reset(); stroke_original_chunks_.reset(); stroke_asset_region_.reset(); stroke_compact_ = false;
    stroke_frame_copy_ = false;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    stroke_native_source_.clear();
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
    stroke_native_mask_source_.clear();
    stroke_native_mask_alpha_=false;
#endif
#endif
    stroke_selection_ = selected_;
    const auto rollback = [&](std::string error)
    {
        raster_.cancelStroke();
        chunks_.cancelStroke();
        restore_draft();

        stroke_tiles_.clear(); stroke_tile_columns_ = 0;
        stroke_original_.reset(); stroke_original_chunks_.reset(); stroke_asset_region_.reset(); stroke_compact_ = false;
        stroke_raster_history_ = false;
        streaming_brush_.reset();
        stroke_period_.reset();
        stroke_reference_tiles_.clear(); stroke_sample_all_layers_ = false;
        stroke_frame_history_.reset();
        stroke_frame_copy_ = false;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        stroke_native_source_.clear();
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
        stroke_native_mask_source_.clear();
        stroke_native_mask_alpha_=false;
#endif
#endif
        bind();
        return fail(std::move(error));
    };
    if (selection_ && ((selection_->dense && (selection_->dense->extent != draft_.extent || draft_.canvasMode != CanvasMode::Finite)) ||
        (selection_->tiled && selection_->tiled->domain() != CanvasRegion{canvasOrigin(draft_),draft_.extent})))
        return fail("Selection no longer matches the canvas");
    try {
        if (mask_target) {
            // Detach shared masks and normalize alpha masks inside the stroke;
            // undo must restore both the old reference and its original channel.
            auto appearance = layerProperties(*selected).appearance;
            const auto prior_id = appearance.rasterMask->assetId;
            const auto* original = findRasterAsset(draft_, prior_id);
            if (!original) return rollback("The layer mask asset is unavailable");
            const bool shared = assetReferences(draft_, prior_id).size() > 1;
            const bool alpha_channel = appearance.rasterMask->channel == MaskChannel::Alpha;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API) && defined(IISHAREDCANVAS_NATIVE_MASK_API)
            const bool nativeMask=bool(original->nativeMask);
            if (nativeMask) {stroke_native_mask_source_=prior_id;stroke_native_mask_alpha_=alpha_channel;}
#else
            const bool nativeMask=false;
#endif
            const bool detach = shared || alpha_channel || nativeMask;
            if (detach) {
                if (original->pixels.pixels.size() > history_budget_ / sizeof(std::uint32_t))
                    return rollback("Mask editing exceeds the undo budget");
                auto pixels = original->pixels;
                if (alpha_channel) {
                    // Opaque gray with the old alpha value has identical mask
                    // coverage while allowing the ordinary color brush to edit it.
                    for (auto& pixel : pixels.pixels) {
                        const auto value = pixel >> 24;
                        pixel = 0xff000000U | (value << 16) | (value << 8) | value;
                    }
                    appearance.rasterMask->channel = MaskChannel::Luminance;
                } else if (nativeMask) {
                    // Paint the luminance channel as an opaque gray surface.
                    // Its independent alpha is restored from the committed
                    // mask when the native samples are published.
                    for (auto& pixel:pixels.pixels) pixel|=0xff000000U;
                }
                const auto replacement = uuid();
                DocumentEditor editor(draft_);
                if (!editor.insertRasterAsset(replacement, pixels).ok()) return rollback(editor.lastResult().message);
                appearance.rasterMask->assetId = replacement;
                if (!editor.setLayerAppearance(selected_, std::move(appearance)).ok()) return rollback(editor.lastResult().message);
                if (assetReferences(draft_, prior_id).empty() && !editor.removeAsset(prior_id).ok())
                    return rollback(editor.lastResult().message);
                stroke_original_ = std::move(pixels);
                stroke_frame_copy_ = true;
            }
            if (!bind()) return rollback("Cannot bind the layer mask");
            constexpr auto minimum_tile_history = std::size_t(BitmapPreviewTileSide) * BitmapPreviewTileSide *
                                                  2 * sizeof(std::uint32_t);
            stroke_raster_history_ = !detach && history_budget_ >= minimum_tile_history;
            if (selection_ && stroke_raster_history_) {
                const auto columns = (std::size_t(raster_.width()) + BitmapPreviewTileSide - 1) / BitmapPreviewTileSide;
                const auto rows = (std::size_t(raster_.height()) + BitmapPreviewTileSide - 1) / BitmapPreviewTileSide;
                if (rows && columns > stroke_tiles_.max_size() / rows)
                    return rollback("Stroke tile index exceeds the supported size");
                stroke_tiles_.assign(columns * rows, 0);
                stroke_tile_columns_ = columns;
            } else if (selection_ && !stroke_original_) {
                stroke_original_ = *raster_.pixels();
            }
        } else {
#if CONGREGATION_LAYER_SLICE_API
        if (const auto* video=std::get_if<VideoLayer>(selected)) {
            if (draft_.canvasMode!=CanvasMode::Finite ||
                draft_.relations.locks.effective(draft_,selected_)!=LayerLock::None)
                return rollback("Unlock a finite video layer before painting a frame");
            const auto* source=std::get_if<StaticSource>(&video->source);
            const auto* original=source ? findVideoAsset(draft_,source->assetId) : nullptr;
            if (!original || original->frames.empty()) return rollback("The source video is unavailable");
            const auto* framePixels=resolveVideoFrameAt(draft_,*video,frame);
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            const auto* originalOverride=videoFrameOverrideAt(draft_,*video,frame);
            const bool nativeVideo=originalOverride && bool(originalOverride->nativeColor);
            if (nativeVideo) {
                if (!draft_.colorEncoding) return rollback("The native video frame has no color encoding");
                stroke_native_source_=originalOverride->id;
            }
#endif
            const auto width=original->frames.front().width,height=original->frames.front().height;
            if (width<=0 || height<=0 || std::uint64_t(width)*height>history_budget_/sizeof(std::uint32_t))
                return rollback("The video frame exceeds the undo budget");
            stroke_original_=framePixels ? *framePixels : makeRasterLayer(width,height,0);
            DocumentEditor editor(draft_);
            std::string replacement;
            if (!replace_video_frame_bitmap(editor,frame,*stroke_original_,replacement)) return rollback(error_);
#if defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            if (nativeVideo) {
                auto* staged=findRasterAsset(draft_,replacement);
                if (!staged) return rollback("The native video stroke target is unavailable");
                staged->nativeColor.reset();
            }
#endif
            raster_.unbind();chunks_.unbind();
            if (!raster_.bind(draft_,replacement)) return rollback("Cannot bind the edited video frame");
            stroke_frame_copy_=true;
        } else
#endif
        {
        const auto* resolved = resolveAssetAt(draft_, *selected, frame);
        const auto* bitmap = resolved ? std::get_if<RasterAsset>(resolved) : nullptr;
        const auto* chunked = resolved ? std::get_if<ChunkedRasterAsset>(resolved) : nullptr;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        const bool nativeBitmap=bitmap && bool(bitmap->nativeColor);
        if (nativeBitmap) {
            if (!draft_.colorEncoding) return rollback("The native raster has no color encoding");
            stroke_native_source_=bitmap->id;
        }
#else
        const bool nativeBitmap=false;
#endif
        const bool dynamic = std::holds_alternative<DynamicBitmapLayer>(*selected);
        const auto range = layerProperties(*selected).frameRange;
        const bool spans_frames = draft_.timeline.frameCount > 1 &&
            !(range && range->firstFrame == frame && range->lastFrame == frame);
        const bool shared = (bitmap && assetReferences(draft_, bitmap->id).size() > 1) ||
                            (chunked && assetReferences(draft_, chunked->id).size() > 1);
        const bool copy_frame = dynamic || spans_frames || shared;
        constexpr auto minimum_tile_history = std::size_t(BitmapPreviewTileSide) * BitmapPreviewTileSide *
                                              2 * sizeof(std::uint32_t);
        stroke_raster_history_ = bitmap && draft_.canvasMode == CanvasMode::Finite &&
                                 !nativeBitmap && !copy_frame && history_budget_ >= minimum_tile_history;
        // Without the bounded tile journal the fallback has to retain the
        // existing raster. Reject before starting when that snapshot alone
        // cannot fit the caller's undo budget.
        if (bitmap && !stroke_raster_history_ &&
            bitmap->pixels.pixels.size() > history_budget_ / sizeof(std::uint32_t))
            return rollback("Raster stroke exceeds the undo budget");
        if (nativeBitmap) stroke_original_=bitmap->pixels;
        const auto& transform = stroke_transform_;
        const bool identity = transform.m11 == 1 && transform.m12 == 0 && transform.m21 == 0 &&
                              transform.m22 == 1 && transform.translationX == 0 && transform.translationY == 0;
        const auto origin = canvasOrigin(draft_);
        const bool owned = bool(layerProperties(*selected).artboardId);
        const auto* owning_board = owned ? findArtboard(draft_, *layerProperties(*selected).artboardId) : nullptr;
        const bool board_local = owning_board && transform.m11 == 1 && transform.m12 == 0 &&
            transform.m21 == 0 && transform.m22 == 1 &&
            transform.translationX == owning_board->region.origin.x &&
            transform.translationY == owning_board->region.origin.y;
        // Infinite chunked documents use the same bounded tile journal; their
        // coordinates can be negative and the journal owns canvas growth.
        // Finite documents retain the existing origin/transform constraints.
        const bool finite_compact = draft_.canvasMode == CanvasMode::Finite &&
            (identity || board_local || copy_frame) && origin.x == 0 && origin.y == 0;
        stroke_compact_ = chunked && (finite_compact || draft_.canvasMode == CanvasMode::Infinite) &&
                          history_budget_ >= minimum_tile_history;
        const bool indexedRaster = stroke_raster_history_ && selection_;
        // This dense index is keyed from (0,0), so it cannot represent
        // negative or growing infinite-canvas tile coordinates.
        const bool indexedChunk = stroke_compact_ && selection_ && !copy_frame &&
                                  draft_.canvasMode == CanvasMode::Finite;
        if (indexedRaster || indexedChunk) {
            const auto width = indexedRaster ? bitmap->pixels.width : draft_.extent.width;
            const auto height = indexedRaster ? bitmap->pixels.height : draft_.extent.height;
            const auto columns = (std::size_t(width) + BitmapPreviewTileSide - 1) / BitmapPreviewTileSide;
            const auto rows = (std::size_t(height) + BitmapPreviewTileSide - 1) / BitmapPreviewTileSide;
            if (rows && columns > stroke_tiles_.max_size() / rows)
                return rollback("Stroke tile index exceeds the supported size");
            stroke_tiles_.assign(columns * rows, 0);
            stroke_tile_columns_ = columns;
        }
        if (chunked) {
            const auto& t=stroke_transform_;
            const bool transformed=t.m11!=1 || t.m12!=0 || t.m21!=0 || t.m22!=1 || t.translationX!=0 || t.translationY!=0;
            if(transformed || owned) {
                auto region = CanvasRegion{canvasOrigin(draft_), draft_.extent};
                if (owned) {
                    const auto* board = findArtboard(draft_, *layerProperties(*selected).artboardId);
                    if (!board) return rollback("The selected canvas no longer exists");
                    const auto clipped = intersectCanvasRegions(region, board->region);
                    if (!clipped) return rollback("The selected canvas lies outside the workspace");
                    region = *clipped;
                }
                stroke_asset_region_=assetBoundsForCanvas(region,t);
                if(!stroke_asset_region_)return rollback("Transformed stroke exceeds the supported asset coordinate range");
            }
            if(selection_ || copy_frame || transformed) {
                const auto size=draft_.infiniteCanvas.chunkSize;
                if(size<=0 || std::uint64_t(size)*size>4ULL*1024*1024)return rollback("Chunk size exceeds the stroke budget");
            }
        }
        if (copy_frame) {
            DocumentEditor editor(draft_);
            std::optional<FrameSourceHistory> sourceBefore;
            std::string priorAsset;
            if(stroke_compact_) {
                sourceBefore=capture_frame_source(draft_,selected_);
                if(!sourceBefore || !chunked)return rollback("Compact frame source is unavailable");
                priorAsset=chunked->id;
            }
            std::string asset_id;
            if (chunked) {
                auto content = *chunked;
                if (!replace_frame_chunked(editor, frame, std::move(content), asset_id)) return rollback(error_);
                if(stroke_compact_) {
                    auto sourceAfter=capture_frame_source(draft_,selected_);
                    if(!sourceAfter)return rollback("Compact frame source is unavailable");
                    stroke_frame_history_=ChunkFrameHistory{selected_,std::move(priorAsset),asset_id,std::move(*sourceBefore),std::move(*sourceAfter)};
                }
                raster_.unbind(); chunks_.unbind();
                if (!chunks_.bind(draft_, asset_id)) return rollback("Cannot bind the current frame chunks");
            } else {
                if (!bitmap || draft_.canvasMode != CanvasMode::Finite)
                    return fail("Frame editing currently requires a finite bitmap layer");
                if (!stroke_original_) stroke_original_ = bitmap->pixels;
                if (!replace_frame_bitmap(editor, frame, *stroke_original_, asset_id)) return rollback(error_);
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
                if (nativeBitmap) {
                    auto* staged=findRasterAsset(draft_,asset_id);
                    if (!staged) return rollback("The native stroke target is unavailable");
                    staged->nativeColor.reset();
                }
#endif
                raster_.unbind(); chunks_.unbind();
                if (!raster_.bind(draft_, asset_id)) return rollback("Cannot bind the current frame bitmap");
            }
            stroke_frame_copy_ = true;
        } else {
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
            if (nativeBitmap) {
                auto* mutableRaster=findRasterAsset(draft_,stroke_native_source_);
                if (!mutableRaster) return rollback("The native stroke target is unavailable");
                mutableRaster->nativeColor.reset();
            }
#endif
            if (!bind()) return rollback("Select a bitmap layer before painting");
        }
        if (selection_ || (chunked && copy_frame) || stroke_asset_region_) {
            if (chunks_.isBound()) {
                const auto* original=findChunkedRasterAsset(draft_,chunks_.boundAssetId());
                if (!original) return rollback("Chunk stroke target is unavailable");
                if (!stroke_compact_) stroke_original_chunks_ = *original;
            } else {
                if (draft_.canvasMode != CanvasMode::Finite || !raster_.isBound() || !raster_.pixels())
                    return rollback("Selection and tapered painting currently require a finite bitmap layer");
                if (!stroke_raster_history_) {
                    if (!stroke_original_) stroke_original_ = *raster_.pixels();
                }
            }
        }
        }
        }
    } catch (const std::bad_alloc&) { return rollback("Insufficient memory for stroke snapshot"); }
    if (periodic) {
        const auto& t=stroke_transform_;
        const auto origin=canvasOrigin(draft_);
        if (draft_.canvasMode!=CanvasMode::Finite || !draft_.artboards.empty() || mask_target ||
            origin.x!=0 || origin.y!=0 || t.m11!=1 || t.m12!=0 || t.m21!=0 || t.m22!=1 ||
            t.translationX!=0 || t.translationY!=0 || stroke_asset_region_ ||
            draft_.extent.width<=0 || draft_.extent.height<=0 ||
            (raster_.isBound() && (raster_.width()!=draft_.extent.width || raster_.height()!=draft_.extent.height)))
            return rollback("Pattern painting requires an untransformed full-canvas raster layer");
        stroke_period_=DevicePixelRect{{0,0},draft_.extent.width,draft_.extent.height};
    }
    if (!mask_target && !stroke_asset_region_ && !stroke_compact_ && !grow(point, std::ceil(brush.size / 2) + 2))
        return rollback(error_);
    if (stroke_compact_ && draft_.canvasMode == CanvasMode::Infinite && !selection_ &&
        !stroke_asset_region_ && chunks_.isBound() && !chunks_.setStrokeCanvasGrowth(true))
        return rollback(chunks_.lastError());
    if (raster_.isBound())
    {
        // Non-structural finite strokes retain only changed tiles.
        const bool configured = stroke_raster_history_ ? raster_.setDeferredStrokeHistory(true)
                                                       : raster_.setExternalStrokeHistory(true);
        if (!configured)
            return rollback(raster_.lastError());
        if (!raster_.setBrush(brush))
            return rollback(raster_.lastError());
        raster_.clearDirtyBounds();
        if (!raster_.beginProjectedStroke()) return rollback(raster_.lastError());
    }
    else {
        const bool bounded = draft_.canvasMode == CanvasMode::Finite || selection_ || stroke_asset_region_;
        if (bounded) {
            // Compact documents use the editor's tile history on release;
            // ordinary documents use Artwork's snapshot instead.
            const bool configured = stroke_compact_ ? chunks_.setDeferredStrokeHistory(true)
                                                   : chunks_.setExternalStrokeHistory(true);
            if (!configured) return rollback(chunks_.lastError());
        }
        if (!chunks_.setBrush(brush)) return rollback(chunks_.lastError());
        chunks_.clearDirtyBounds();
        if (bounded) {
            if (!chunks_.beginProjectedStroke(stroke_asset_region_)) return rollback(chunks_.lastError());
        } else {
            // Compatibility for pre-existing unbounded documents: their
            // growth editor is separate from the finite canvas workflow.
            if (!chunks_.beginStrokeInput(sample)) return rollback(chunks_.lastError());
            collect_stroke_damage();
            legacy_stroke_time_ = sample.time;
            return true;
        }
    }
    try {
        auto state = raster_.isBound() ? raster_.currentStrokeBrushState() : chunks_.currentStrokeBrushState();
        if (!state) return rollback("Unable to initialize the active brush");
        streaming_brush_ = std::make_shared<StreamingBrush>(std::move(*state), taper.start, taper.end,
                                                            taper.minimum, taper.strength);
        if (!update_stream_input(sample, false, profile)) return rollback(error_);
    } catch (const std::bad_alloc&) { return rollback("Insufficient memory for stroke input"); }
    legacy_stroke_time_ = sample.time;
    return true;
}

bool Artwork::update_stream_input(StrokePoint sample, bool finish, StrokeInputSample* profile)
{
    if (!streaming_brush_) return fail("No streaming brush is active");
    DevicePixelRect clip{};
    if (raster_.isBound()) clip = {{0, 0}, raster_.width(), raster_.height()};
    else {
        const auto region = stroke_asset_region_.value_or(CanvasRegion{canvasOrigin(draft_), draft_.extent});
        clip = {{region.origin.x, region.origin.y}, region.extent.width, region.extent.height};
    }
    // The sampler receives coordinates relative to its advertised extent.
    // A broad finite virtual extent permits mixer/material reads in repeated
    // copies; the callback folds them into the actual canvas before access.
    constexpr int virtual_origin=-1000000000, virtual_extent=2000000000;
    const auto source_origin=stroke_period_ ? DevicePixelPoint{virtual_origin,virtual_origin} : clip.origin;
    struct Source { Artwork* artwork; DevicePixelPoint origin; std::optional<DevicePixelRect> period; };
    const Source context{this, source_origin, stroke_period_};
    const RasterSourceSampler source{&context, [](const void* value, DevicePixelPoint point) {
        const auto& source = *static_cast<const Source*>(value);
        point.x += source.origin.x; point.y += source.origin.y;
        if (source.period) {
            point.x=periodic_pixel(point.x,source.period->origin.x,source.period->width);
            point.y=periodic_pixel(point.y,source.period->origin.y,source.period->height);
        }
        auto& art = *source.artwork;
        if (art.stroke_sample_all_layers_) return art.stroke_reference_pixel(point);
        return art.raster_.isBound() ? art.raster_.strokeSourceAt(point.x, point.y).value_or(0) :
                                       art.chunks_.strokeSourceAt(point.x, point.y).value_or(0);
    }, source_origin, stroke_period_ ? virtual_extent : clip.width, stroke_period_ ? virtual_extent : clip.height};
    using Clock = std::chrono::steady_clock;
    const auto elapsed = [](Clock::time_point start) {
        return std::uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count());
    };
    const auto projection_started = profile ? Clock::now() : Clock::time_point{};
    auto pixels = streaming_brush_->append(sample, finish, source, clip, profile != nullptr, stroke_period_);
    if (stroke_reference_failed_) return fail("Cannot render the mixer brush reference");
    if (profile) {
        profile->captured = true;
        profile->projection_us = elapsed(projection_started);
        if (pixels) {
            profile->projected_dabs = pixels->projected_dabs;
            profile->projected_samples = pixels->stable.size() + pixels->transient.size();
        }
    }
    if (!pixels) return fail(pixels.error());
    if (pixels->unchanged) return true;
    const auto tiles_started = profile ? Clock::now() : Clock::time_point{};
    const bool accepted = raster_.isBound() ? raster_.updateProjectedStroke(pixels->stable, pixels->transient) :
                                              chunks_.updateProjectedStroke(pixels->stable, pixels->transient);
    if (profile) profile->tile_update_us = elapsed(tiles_started);
    if (!accepted) return fail(raster_.isBound() ? raster_.lastError() : chunks_.lastError());
    collect_stroke_damage();
    if (group_mask_stroke_ && !update_group_mask_preview()) return false;
    return true;
}

std::uint32_t Artwork::stroke_reference_pixel(DevicePixelPoint local)
{
    if (!file_.document()) { stroke_reference_failed_ = true; return 0; }
    const auto& t = stroke_transform_;
    const double x = t.m11*(local.x+.5) + t.m21*(local.y+.5) + t.translationX;
    const double y = t.m12*(local.x+.5) + t.m22*(local.y+.5) + t.translationY;
    const auto& document = *file_.document();
    const auto origin = canvasOrigin(document);
    if (!std::isfinite(x) || !std::isfinite(y) || x < origin.x || y < origin.y ||
        x >= double(origin.x)+document.extent.width || y >= double(origin.y)+document.extent.height)
        return 0;
    const int dx = int(std::floor(x))-origin.x, dy = int(std::floor(y))-origin.y;
    constexpr int side = 64;
    const auto key = std::pair{dx/side,dy/side};
    auto found = stroke_reference_tiles_.find(key);
    if (found == stroke_reference_tiles_.end()) {
        CanvasRegion region{{origin.x+key.first*side,origin.y+key.second*side},
                            {std::min(side,document.extent.width-key.first*side),
                             std::min(side,document.extent.height-key.second*side)}};
        auto rendered = renderFrameRegion(document,stroke_reference_frame_,region,region.extent);
        if (!rendered.ok()) { stroke_reference_failed_ = true; return 0; }
        if (stroke_reference_tiles_.size() >= 256) stroke_reference_tiles_.erase(stroke_reference_tiles_.begin());
        found = stroke_reference_tiles_.emplace(key,StrokeReferenceTile{region,std::move(rendered.pixels)}).first;
    }
    const auto& tile = found->second;
    const auto ix = int(std::floor(x))-tile.region.origin.x, iy = int(std::floor(y))-tile.region.origin.y;
    return tile.pixels.pixels[std::size_t(iy)*tile.pixels.width+ix];
}

bool Artwork::extend(DocumentPoint point, double pressure)
{
    StrokePoint sample; sample.position = point; sample.pressure = pressure; sample.time = (legacy_stroke_time_ += 1.0 / 120.0);
    return extend_input(sample);
}
bool Artwork::extend_input(StrokePoint sample, StrokeInputSample* profile)
{
    if (profile) *profile = {};
    auto point = sample.position;
    if (!stroke_active())
        return fail("No stroke is active");
    const auto converted = localPoint(point, stroke_transform_);
    if (!converted)
        return reject_stroke("Cannot paint through a degenerate layer transform");
    point = *converted;
    if (!layer_mask_selected() && !group_mask_stroke_ && !stroke_asset_region_ && !stroke_compact_ && !grow(point,
              std::ceil(chunks_.isBound() ? chunks_.brush().size / 2 : raster_.brush().size / 2) +
                  2))
        return reject_stroke(error_);
    sample.position = point;
    if (streaming_brush_) {
        if (!update_stream_input(sample, false, profile)) return reject_stroke(error_);
    } else {
        if (!chunks_.continueStrokeInput(sample)) return reject_stroke(chunks_.lastError());
        collect_stroke_damage();
    }
    legacy_stroke_time_ = sample.time;
    return true;
}
bool Artwork::end(DocumentPoint point, double pressure)
{
    StrokePoint sample; sample.position = point; sample.pressure = pressure; sample.time = (legacy_stroke_time_ += 1.0 / 120.0);
    return end_input(sample);
}
bool Artwork::end_input(StrokePoint sample, StrokeInputSample* profile)
{
    if (profile) *profile = {};
    if (group_mask_stroke_) return end_group_mask_stroke(sample,profile);
    auto point = sample.position;
    if (!stroke_active())
        return fail("No stroke is active");
    const auto converted = localPoint(point, stroke_transform_);
    if (!converted)
    {
        cancel();
        return fail("Cannot paint through a degenerate layer transform");
    }
    point = *converted;
    if (!layer_mask_selected() && !group_mask_stroke_ && !stroke_asset_region_ && !stroke_compact_ && !grow(point,
              std::ceil(chunks_.isBound() ? chunks_.brush().size / 2 : raster_.brush().size / 2) +
                  2))
    {
        cancel();
        return false;
    }
    sample.position = point;
    bool result;
    if (streaming_brush_) {
        if (!update_stream_input(sample, true, profile)) return reject_stroke(error_);
        result = raster_.isBound() ? raster_.endProjectedStroke() : chunks_.endProjectedStroke();
    } else result = chunks_.endStrokeInput(sample);
    if (!result)
        return reject_stroke(raster_.isBound() ? raster_.lastError() : chunks_.lastError());
    streaming_brush_.reset();
    stroke_period_.reset();
    stroke_reference_tiles_.clear(); stroke_sample_all_layers_ = false;
    collect_stroke_damage();
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    const auto nativeSource=std::exchange(stroke_native_source_,std::string{});
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
    const auto nativeMaskSource=std::exchange(stroke_native_mask_source_,std::string{});
    const auto nativeMaskAlpha=std::exchange(stroke_native_mask_alpha_,false);
#endif
#endif
    if (stroke_raster_history_) {
        stroke_raster_history_ = false;
        if (selection_)
            return finish_masked_raster_stroke();
        if (!raster_.canUndo()) {
            // The deferred journal established that no pixel changed. Restore
            // only metadata; copying the entire raster here would make even
            // a transparent click scale with document size.
            draft_.authorship = file_.document()->authorship;
            draft_.formatVersion = file_.document()->formatVersion;

            bind(); error_.clear();
            return true;
        }
        try {
            return commit_raster_stroke_history(std::make_shared<BitmapEditor>(raster_),
                                                std::move(stroke_selection_));
        } catch (const std::bad_alloc&) {
            return reject_stroke("Insufficient memory for raster stroke history");
        }
    }
    if (selection_ || stroke_asset_region_)
        stroke_dirty_pending_ = unionStrokeDamage(stroke_dirty_pending_, stroke_dirty_total_);
    if (stroke_compact_ && draft_.canvasMode == CanvasMode::Finite && !selection_ &&
        !stroke_asset_region_ && !stroke_frame_history_) {
        stroke_compact_ = false;
        if (!chunks_.canUndo()) {
            draft_.authorship = file_.document()->authorship;
            draft_.formatVersion = file_.document()->formatVersion;
            bind(); error_.clear(); return true;
        }
        try {
            const bool committed = commit_compact_chunk_history(std::make_shared<ChunkedBitmapEditor>(chunks_),
                std::move(stroke_selection_), std::nullopt, std::nullopt, std::nullopt,
                stroke_reference_frame_);
            if (!committed)
                stroke_dirty_pending_ = unionStrokeDamage(stroke_dirty_pending_, stroke_dirty_total_);
            return committed;
        } catch (const std::bad_alloc&) {
            return reject_stroke("Insufficient memory for chunk stroke history");
        }
    }
    if (stroke_compact_) return finish_compact_chunk_stroke();
    if (stroke_frame_copy_ && !selection_ && stroke_original_) {
        const auto* asset = findRasterAsset(draft_, raster_.boundAssetId());
        if (!asset) return reject_stroke("Frame stroke target changed");
        if (asset->pixels.pixels == stroke_original_->pixels) {
            restore_draft(); stroke_original_.reset(); stroke_original_chunks_.reset(); stroke_asset_region_.reset(); stroke_compact_ = false;
         stroke_frame_copy_ = false; bind(); error_.clear(); return true;
        }
    }
    if (!selection_ && stroke_original_chunks_ && stroke_frame_copy_) {
        const auto* asset = findChunkedRasterAsset(draft_, chunks_.boundAssetId());
        if (!asset || asset->id != stroke_original_chunks_->id) return reject_stroke("Chunk stroke target changed");
        bool changed = asset->chunks.size() != stroke_original_chunks_->chunks.size();
        if (!changed) for (const auto& original : stroke_original_chunks_->chunks) {
            const auto* current = findRasterChunk(*asset, original.column, original.row);
            if (!current || current->pixels.width != original.pixels.width || current->pixels.height != original.pixels.height ||
                current->pixels.pixels != original.pixels.pixels) { changed = true; break; }
        }
        if (!changed) {
            restore_draft(); stroke_original_.reset(); stroke_original_chunks_.reset(); stroke_asset_region_.reset(); stroke_compact_ = false;
         stroke_frame_copy_ = false; bind(); error_.clear(); return true;
        }
    }
    stroke_frame_copy_ = false;
    if ((selection_ || stroke_asset_region_) && stroke_original_chunks_) {
        try {
            auto* asset=findChunkedRasterAsset(draft_,chunks_.boundAssetId());
            if (!asset || asset->id!=stroke_original_chunks_->id)
                throw std::runtime_error("Selected chunk stroke target changed");
            const auto size=draft_.infiniteCanvas.chunkSize;
            bool changed=false;
            for (const auto& original : stroke_original_chunks_->chunks)
                if (!findRasterChunk(*asset,original.column,original.row))
                    throw std::runtime_error("Selected chunk disappeared during the stroke");
            for (auto it=asset->chunks.begin(); it!=asset->chunks.end();) {
                const auto* original=findRasterChunk(*stroke_original_chunks_,it->column,it->row);
                auto before=original ? original->pixels : makeRasterLayer(size,size,0);
                if (it->pixels.width!=size || it->pixels.height!=size || before.width!=size || before.height!=size)
                    throw std::runtime_error("Invalid selected chunk dimensions");
                if (it->pixels.pixels==before.pixels) {
                    if (!original) it=asset->chunks.erase(it); else ++it;
                    continue;
                }
                RasterMask local{{size,size},std::vector<std::uint8_t>(std::size_t(size)*size)};
                const double ox=double(it->column)*size,oy=double(it->row)*size;
                for(int y=0;y<size;++y) for(int x=0;x<size;++x)
                    local.alpha[std::size_t(y)*size+x]=stroke_chunk_coverage(ox+x+.5,oy+y+.5);
                auto blended=blendRaster(before,it->pixels,local);
                if(!blended.ok()) throw std::runtime_error(blended.error);
                const bool different=blended.pixels.pixels!=before.pixels;
                changed|=different;
                if (!original && !different) it=asset->chunks.erase(it);
                else { it->pixels=std::move(blended.pixels); ++it; }
            }
            if (!changed) {
                restore_draft();stroke_original_.reset(); stroke_original_chunks_.reset(); stroke_asset_region_.reset(); stroke_compact_ = false;
            bind();error_.clear();return true;
            }
        } catch (const std::exception& e) {
            auto message=std::string(e.what());restore_draft();stroke_original_.reset(); stroke_original_chunks_.reset(); stroke_asset_region_.reset(); stroke_compact_ = false;
        bind();return fail(std::move(message));
        }
    }
    if (selection_ && stroke_original_) {
        try {
            auto* asset = findRasterAsset(draft_, raster_.boundAssetId());
            if (!asset || asset->pixels.width != stroke_original_->width || asset->pixels.height != stroke_original_->height)
                throw std::runtime_error("Selection stroke target changed");
            RasterMask local{{asset->pixels.width,asset->pixels.height}, std::vector<std::uint8_t>(asset->pixels.pixels.size(),0)};
            const auto &t=stroke_transform_;
            for(int y=0;y<local.extent.height;++y) for(int x=0;x<local.extent.width;++x) {
                const double wx=t.m11*(x+.5)+t.m21*(y+.5)+t.translationX;
                const double wy=t.m12*(x+.5)+t.m22*(y+.5)+t.translationY;
                local.alpha[std::size_t(y)*local.extent.width+x]=selection_coverage(wx,wy);
            }
            auto blended=blendRaster(*stroke_original_,asset->pixels,local);
            if(!blended.ok()) throw std::runtime_error(blended.error);
            if (blended.pixels.pixels == stroke_original_->pixels) {
                restore_draft();
                stroke_original_.reset(); stroke_original_chunks_.reset(); stroke_asset_region_.reset(); stroke_compact_ = false;

                bind();
                error_.clear();
                return true;
            }
            asset->pixels=std::move(blended.pixels);
        } catch(const std::exception &e) {
            auto message=std::string(e.what()); restore_draft(); stroke_original_.reset(); stroke_original_chunks_.reset(); stroke_asset_region_.reset(); stroke_compact_ = false;  bind(); return fail(std::move(message));
        }
    }
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    if (!nativeSource.empty()) {
        auto* target=raster_.isBound() ? findRasterAsset(draft_,raster_.boundAssetId()) : nullptr;
        const auto* original=file_.document() ? findRasterAsset(*file_.document(),nativeSource) : nullptr;
        if (!target || !original || !draft_.colorEncoding)
            return reject_stroke("The native color stroke source changed");
        if (target->pixels.pixels==original->pixels.pixels) {
            restore_draft();stroke_original_.reset();stroke_original_chunks_.reset();stroke_asset_region_.reset();
            stroke_compact_=false;bind();error_.clear();return true;
        }
        auto prepared=prepare_native_preview_edit(*draft_.colorEncoding,*original,target->id,target->pixels,history_budget_);
        if (!prepared) return reject_stroke(prepared.error());
        target->pixels=std::move(prepared->pixels);
        target->nativeColor=std::move(prepared->nativeColor);
    }
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
    if (!nativeMaskSource.empty()) {
        auto* target=raster_.isBound() ? findRasterAsset(draft_,raster_.boundAssetId()) : nullptr;
        const auto* original=file_.document() ? findRasterAsset(*file_.document(),nativeMaskSource) : nullptr;
        if (!target || !original || !original->nativeMask)
            return reject_stroke("The native mask stroke source changed");
        auto prepared=nativeMaskAlpha ? prepare_native_mask_alpha_edit(*original,target->id,target->pixels,history_budget_) :
                                        prepare_native_mask_preview_edit(*original,target->id,target->pixels,history_budget_);
        if (!prepared) return reject_stroke(prepared.error());
        target->pixels=std::move(prepared->pixels);target->nativeMask=std::move(prepared->nativeMask);
        if (nativeMaskAlpha) {
            const auto* owner=findLayer(draft_,selected_);
            if (!owner || !layerProperties(*owner).appearance.rasterMask)
                return reject_stroke("The native alpha-mask owner changed");
            auto appearance=layerProperties(*owner).appearance;
            appearance.rasterMask->channel=MaskChannel::Alpha;
            DocumentEditor editor(draft_);
            if (!editor.setLayerAppearance(selected_,std::move(appearance)).ok())
                return reject_stroke(editor.lastResult().message);
        }
    }
#endif
#endif
    stroke_original_.reset(); stroke_original_chunks_.reset(); stroke_asset_region_.reset(); stroke_compact_ = false;
    auto change = pixel_change(selected_, stroke_reference_frame_);
    if (raster_.isBound() && (layer_mask_selected() ||
        (layer(draft_,selected_) && std::holds_alternative<VideoLayer>(*layer(draft_,selected_)))))
        change.asset = raster_.boundAssetId();
    return commit(std::move(stroke_selection_), std::nullopt, std::move(change));
}
bool Artwork::finish_masked_raster_stroke()
{
    const auto rollback = [&](std::string reason) {
        // Preview frames may have consumed the incremental damage already.
        // A failed publication restores the committed document, so invalidate the
        // entire stroke rather than leaving earlier preview tiles on screen.
        stroke_dirty_pending_ = unionStrokeDamage(stroke_dirty_pending_, stroke_dirty_total_);
        restore_draft();
        stroke_tiles_.clear(); stroke_tile_columns_ = 0;
        bind();
        return fail(std::move(reason));
    };
    try {
        const auto assetId = raster_.boundAssetId();
        const auto* originalAsset = file_.document() ? findRasterAsset(*file_.document(), assetId) : nullptr;
        const auto* painted = raster_.pixels();
        if (!originalAsset || !painted || painted->width != originalAsset->pixels.width ||
            painted->height != originalAsset->pixels.height)
            return rollback("Masked stroke target changed");
        const auto& original = originalAsset->pixels;
        std::vector<RasterLayer> storage;
        std::vector<DevicePixelRect> regions;
        const auto append = [&](DevicePixelRect region, std::span<const std::uint32_t> values) {
            if (region.origin.x < 0 || region.origin.y < 0 || region.width <= 0 || region.height <= 0 ||
                std::int64_t(region.origin.x) + region.width > original.width ||
                std::int64_t(region.origin.y) + region.height > original.height ||
                values.size() != std::size_t(region.width) * region.height)
                throw std::runtime_error("Invalid masked stroke tile");
            auto before = makeRasterLayer(region.width, region.height, 0);
            auto after = makeRasterLayer(region.width, region.height, 0);
            for (int y = 0; y < region.height; ++y) {
                const auto offset = std::size_t(y) * region.width;
                const auto source = std::size_t(y + region.origin.y) * original.width + region.origin.x;
                std::copy_n(original.pixels.begin() + source, region.width, before.pixels.begin() + offset);
                std::copy_n(values.begin() + offset, region.width, after.pixels.begin() + offset);
            }
            if (selection_) {
                RasterMask mask{{region.width, region.height},
                                std::vector<std::uint8_t>(std::size_t(region.width) * region.height)};
                const auto& t = stroke_transform_;
                for (int y = 0; y < region.height; ++y) for (int x = 0; x < region.width; ++x) {
                    const double ax = region.origin.x + x + .5, ay = region.origin.y + y + .5;
                    mask.alpha[std::size_t(y) * region.width + x] = selection_coverage(
                        t.m11 * ax + t.m21 * ay + t.translationX,
                        t.m12 * ax + t.m22 * ay + t.translationY);
                }
                auto blended = blendRaster(before, after, mask);
                if (!blended.ok()) throw std::runtime_error(blended.error);
                after = std::move(blended.pixels);
            }
            if (before.pixels != after.pixels) {
                regions.push_back(region);
                storage.push_back(std::move(after));
            }
        };
        constexpr int side = BitmapPreviewTileSide;
        for (std::size_t index = 0; index < stroke_tiles_.size(); ++index) {
            if (!stroke_tiles_[index]) continue;
            const int x = int(index % stroke_tile_columns_) * side;
            const int y = int(index / stroke_tile_columns_) * side;
            const int width = std::min(side, painted->width - x);
            const int height = std::min(side, painted->height - y);
            std::vector<std::uint32_t> pixels(std::size_t(width) * height);
            for (int row = 0; row < height; ++row)
                std::copy_n(painted->pixels.begin() + std::size_t(y + row) * painted->width + x,
                            width, pixels.begin() + std::size_t(row) * width);
            append({{x, y}, width, height}, pixels);
        }
        stroke_dirty_pending_ = unionStrokeDamage(stroke_dirty_pending_, stroke_dirty_total_);
        if (raster_.canUndo() && !raster_.undo()) return rollback(raster_.lastError());
        raster_.unbind();
        draft_.authorship = file_.document()->authorship;
        draft_.formatVersion = file_.document()->formatVersion;
        if (!raster_.bind(draft_, assetId)) return rollback("Cannot rebind masked stroke target");
        stroke_tiles_.clear(); stroke_tile_columns_ = 0;
        if (storage.empty()) { bind(); error_.clear(); return true; }
        std::vector<BitmapPatch> patches; patches.reserve(storage.size());
        for (std::size_t index = 0; index < storage.size(); ++index)
            patches.push_back({regions[index], storage[index].pixels});
        if (!raster_.replacePatches(patches)) return rollback(raster_.lastError());
        return commit_raster_stroke_history(std::make_shared<BitmapEditor>(raster_),
                                            std::move(stroke_selection_));
    } catch (const std::exception& error) {
        return rollback(error.what());
    }
}

bool Artwork::finish_compact_chunk_stroke()
{
    auto frameHistory=std::move(stroke_frame_history_);stroke_frame_history_.reset();
    const auto rollback=[&](std::string reason) {
        restore_draft();stroke_tiles_.clear();stroke_tile_columns_=0;
        stroke_compact_=false;stroke_asset_region_.reset();bind();
        return fail(std::move(reason));
    };
    try {
        const auto assetId=chunks_.boundAssetId();
        const auto* original=file_.document()?findChunkedRasterAsset(*file_.document(),frameHistory ? frameHistory->prior : assetId):nullptr;
        if(!original)return rollback("Compact stroke source is unavailable");
        const CanvasRegion initialCanvas{canvasOrigin(*file_.document()),file_.document()->extent};
        const CanvasRegion finalCanvas{canvasOrigin(draft_),draft_.extent};
        const auto unchanged=[&]() {
            if(!stroke_tiles_.empty() && !frameHistory && initialCanvas==finalCanvas) {
                if(chunks_.canUndo() && !chunks_.undo())return rollback(chunks_.lastError());
                draft_.authorship=file_.document()->authorship;
                draft_.formatVersion=file_.document()->formatVersion;
            } else restore_draft();
        stroke_tiles_.clear();stroke_tile_columns_=0;
            stroke_compact_=false;stroke_asset_region_.reset();bind();error_.clear();return true;
        };
        const auto dirty=unionStrokeDamage(stroke_dirty_total_,chunks_.dirtyBounds());const auto clip=stroke_asset_region_.value_or(CanvasRegion{canvasOrigin(draft_),draft_.extent});
        auto local=std::optional<CanvasRegion>(clip);
        if(selection_) {
            const auto selected=selection_->tiled ? selection_->tiled->nonzeroBounds() :
                    std::optional<CanvasRegion>(CanvasRegion{canvasOrigin(draft_),draft_.extent});
            if(!selected) return unchanged();
            local=assetBoundsForCanvas(*selected,stroke_transform_);
            if(!local)return rollback("Selection exceeds the supported asset coordinate range");
        }
        const auto left=std::max({std::int64_t(dirty.origin.x),std::int64_t(clip.origin.x),std::int64_t(local->origin.x)});
        const auto top=std::max({std::int64_t(dirty.origin.y),std::int64_t(clip.origin.y),std::int64_t(local->origin.y)});
        const auto right=std::min({std::int64_t(dirty.origin.x)+dirty.width,std::int64_t(clip.origin.x)+clip.extent.width,std::int64_t(local->origin.x)+local->extent.width});
        const auto bottom=std::min({std::int64_t(dirty.origin.y)+dirty.height,std::int64_t(clip.origin.y)+clip.extent.height,std::int64_t(local->origin.y)+local->extent.height});
        if(right<=left || bottom<=top) return unchanged();
        const int side=BitmapPreviewTileSide,size=draft_.infiniteCanvas.chunkSize;
        const auto div=[](std::int64_t value,int divisor){return value>=0?value/divisor:(value-divisor+1)/divisor;};
        const auto x0=div(left,side),y0=div(top,side),x1=div(right-1,side),y1=div(bottom-1,side);
        const bool indexed=!stroke_tiles_.empty() && stroke_tile_columns_>0;
        const auto inBounds=[&](std::size_t index) {
            const auto tx=std::int64_t(index%stroke_tile_columns_),ty=std::int64_t(index/stroke_tile_columns_);
            return stroke_tiles_[index] && tx>=x0 && tx<=x1 && ty>=y0 && ty<=y1;
        };
        std::uint64_t count=0;
        if(indexed) {
            for(std::size_t index=0;index<stroke_tiles_.size();++index)if(inBounds(index))++count;
        } else count=std::uint64_t(x1-x0+1)*std::uint64_t(y1-y0+1);
        if((!indexed && count>1024) || count>history_budget_/(std::uint64_t(side)*side*8))
            return rollback("Compact stroke exceeds the tile or history budget");
        std::vector<std::vector<std::uint32_t>> storage;std::vector<DevicePixelRect> regions;
        storage.reserve(std::size_t(count));regions.reserve(std::size_t(count));
        std::string tileError;
        const auto appendTile=[&](std::int64_t tx,std::int64_t ty) {
            const auto lx=std::max<std::int64_t>(tx*side,clip.origin.x),ly=std::max<std::int64_t>(ty*side,clip.origin.y);
            const auto rx=std::min<std::int64_t>((tx+1)*side,std::int64_t(clip.origin.x)+clip.extent.width);
            const auto by=std::min<std::int64_t>((ty+1)*side,std::int64_t(clip.origin.y)+clip.extent.height);
            const int w=int(rx-lx),h=int(by-ly);auto before=makeRasterLayer(w,h,0),after=makeRasterLayer(w,h,0);
            RasterMask mask{{w,h},std::vector<std::uint8_t>(std::size_t(w)*h,0)};
            for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
                const auto ax=lx+x,ay=ly+y,col=div(ax,size),row=div(ay,size);const auto index=std::size_t(y)*w+x;
                const auto key=std::pair{std::int32_t(row),std::int32_t(col)};
                const auto it=std::lower_bound(original->chunks.begin(),original->chunks.end(),key,[](const auto& chunk,const auto& value){return std::pair{chunk.row,chunk.column}<value;});
                if(it!=original->chunks.end()&&it->row==row&&it->column==col)before.pixels[index]=it->pixels.pixels[std::size_t(ay-row*size)*size+std::size_t(ax-col*size)];
                const auto painted=chunks_.assetPixelAt(std::int32_t(ax),std::int32_t(ay));
                if(!painted) {tileError="Compact stroke exceeds the asset coordinate range";return false;}
                after.pixels[index]=*painted;mask.alpha[index]=stroke_chunk_coverage(double(ax)+.5,double(ay)+.5);
            }
            auto blended=blendRaster(before,after,mask);if(!blended.ok()) {tileError=blended.error;return false;}
            if(blended.pixels.pixels!=before.pixels) {storage.push_back(std::move(blended.pixels.pixels));regions.push_back({{int(lx),int(ly)},w,h});}
            return true;
        };
        if(indexed) {
            for(std::size_t index=0;index<stroke_tiles_.size();++index)if(inBounds(index) &&
                !appendTile(std::int64_t(index%stroke_tile_columns_),std::int64_t(index/stroke_tile_columns_)))
                return rollback(std::move(tileError));
        } else {
            for(auto ty=y0;ty<=y1;++ty)for(auto tx=x0;tx<=x1;++tx)
                if(!appendTile(tx,ty))return rollback(std::move(tileError));
        }
        if(storage.empty()) return unchanged();
        if(!chunks_.undo())return rollback("Masked stroke undo: "+chunks_.lastError());
        draft_.infiniteCanvas.origin=finalCanvas.origin;draft_.extent=finalCanvas.extent;
        chunks_.unbind();if(!chunks_.bind(draft_,assetId))return rollback("Cannot rebind compact chunk target");
        std::vector<BitmapPatch> patches;patches.reserve(storage.size());
        for(std::size_t i=0;i<storage.size();++i)patches.push_back({regions[i],storage[i]});
        if(!chunks_.replaceAssetPatches(patches))return rollback(chunks_.lastError());
        auto journal=std::make_shared<ChunkedBitmapEditor>(chunks_);
        const auto beforeCanvas=initialCanvas==finalCanvas ? std::optional<CanvasRegion>{} : std::optional(initialCanvas);
        const auto afterCanvas=initialCanvas==finalCanvas ? std::optional<CanvasRegion>{} : std::optional(finalCanvas);
    stroke_tiles_.clear();stroke_tile_columns_=0;
        stroke_compact_=false;stroke_asset_region_.reset();
        const bool committed = commit_compact_chunk_history(std::move(journal), stroke_selection_,
                                                            beforeCanvas, afterCanvas, std::move(frameHistory),
                                                            stroke_reference_frame_);
        if (!committed)
            stroke_dirty_pending_ = unionStrokeDamage(stroke_dirty_pending_, stroke_dirty_total_);
        return committed;
    } catch(const std::bad_alloc&) {return rollback("Insufficient memory for compact stroke history");}
}

bool Artwork::commit_raster_stroke_history(std::shared_ptr<BitmapEditor> journal, std::string beforeSelection)
{
    std::optional<CanvasRegion> region;
    if (stroke_dirty_total_.width > 0 && stroke_dirty_total_.height > 0)
        region = CanvasRegion{{stroke_dirty_total_.origin.x, stroke_dirty_total_.origin.y},
                              {stroke_dirty_total_.width, stroke_dirty_total_.height}};
    const bool committed = commit_raster_pixel_history(std::move(journal), std::move(beforeSelection),
                                                       stroke_reference_frame_, region);
    if (!committed)
        stroke_dirty_pending_ = unionStrokeDamage(stroke_dirty_pending_, stroke_dirty_total_);
    return committed;
}

bool Artwork::commit_raster_pixel_history(std::shared_ptr<BitmapEditor> journal, std::string beforeSelection,
                                          FrameIndex frame, std::optional<CanvasRegion> region)
{
    const auto rollback = [&](std::string reason) {
        restore_draft();
        bind();
        return fail(std::move(reason));
    };
    DocumentChange event;
    bool pendingInserted = false;
    try {
        if (!journal || !journal->historyStatistics().retainedBytes)
            return rollback("Raster stroke has no valid history");
        History pending;
        pending.before_selection = std::move(beforeSelection);
        pending.after_selection = selected_;
        pending.change = {DocumentChangeKind::pixels, selected_, journal->boundAssetId(), frame};
        pending.change.region = region;
        pending.raster_editor = std::move(journal);
        if (draft_.authorship.dump() == file_.document()->authorship.dump()) recordDocumentChange(draft_);
        auto metadata = std::make_shared<BitmapHistoryMetadata>();
        metadata->before = file_.document()->authorship;
        metadata->before_version = file_.document()->formatVersion;
        metadata->after = draft_.authorship;
        metadata->after_version = draft_.formatVersion;
        metadata->authored_bytes = metadata->before.dump().size() + metadata->after.dump().size();
        pending.bitmap_metadata = std::move(metadata);
        const auto cost = pending.bytes();
        if (cost > history_budget_) return rollback("Raster stroke exceeds the undo budget");
        event = pending.change;
        if (!prepare_event(event, true)) return rollback(error_);
        undo_.push_back(std::move(pending));
        pendingInserted = true;
        bool saved = false;
        std::string failure;
        auto& entry = undo_.back();
        if (currentBitmapFormat(entry.bitmap_metadata->before_version) &&
            currentBitmapFormat(entry.bitmap_metadata->after_version)) {
            saved = entry.raster_editor->publishHistoryState(file_, BitmapHistoryState::Applied,
                entry.bitmap_metadata->before, entry.bitmap_metadata->before_version, file_.revision());
            if (!saved) failure = entry.raster_editor->lastError();
        } else {
            const auto result = file_.publishEdit(draft_, file_.revision());
            saved = result.ok() && result.changed;
            if (!saved) failure = result.ok() ? "Raster stroke did not change the document" : result.message;
        }
        if (!saved) {
            undo_.pop_back(); pendingInserted = false;
            return rollback(failure.empty() ? "Raster stroke could not be saved" : std::move(failure));
        }
        pendingInserted = false;
        for (const auto& entry : redo_) history_bytes_ -= entry.bytes();
        redo_.clear(); history_bytes_ += cost;
        while (history_bytes_ > history_budget_ || undo_.size() > HistoryCount) {
            history_bytes_ -= undo_.front().bytes(); undo_.pop_front();
        }
        try { bind(); } catch (const std::bad_alloc&) { raster_.unbind(); chunks_.unbind(); }
        error_.clear();
    } catch (const std::bad_alloc&) {
        if (pendingInserted) undo_.pop_back();
        return rollback("Insufficient memory for raster stroke history");
    }
    notify(event);
    return true;
}

bool Artwork::commit_compact_chunk_history(std::shared_ptr<ChunkedBitmapEditor> journal,
                                           std::string beforeSelection,
                                           std::optional<CanvasRegion> beforeCanvas,
                                           std::optional<CanvasRegion> afterCanvas,
                                           std::optional<ChunkFrameHistory> frame,
                                           FrameIndex target_frame)
{
    const auto rollback=[&](std::string reason){restore_draft();bind();return fail(std::move(reason));};
    DocumentChange event;
    bool pendingInserted=false;
    try {
        if(!journal || !journal->historyStatistics().retainedBytes || bool(beforeCanvas)!=bool(afterCanvas))
            return rollback("Compact edit has no valid history");
        History pending;pending.before_selection=std::move(beforeSelection);pending.after_selection=selected_;
        pending.change={DocumentChangeKind::pixels,selected_,journal->boundAssetId(),target_frame};
        pending.tile_editor=std::move(journal);pending.canvas_before=beforeCanvas;pending.canvas_after=afterCanvas;
        if(frame)pending.chunk_frame=std::make_shared<const ChunkFrameHistory>(std::move(*frame));
        if(draft_.authorship.dump()==file_.document()->authorship.dump())recordDocumentChange(draft_);
        auto metadata=std::make_shared<BitmapHistoryMetadata>();
        metadata->before=file_.document()->authorship;metadata->before_version=file_.document()->formatVersion;
        metadata->after=draft_.authorship;metadata->after_version=draft_.formatVersion;
        metadata->authored_bytes=metadata->before.dump().size()+metadata->after.dump().size();
        pending.bitmap_metadata=std::move(metadata);
        const auto cost=pending.bytes();if(cost>history_budget_)return rollback("Compact edit exceeds the undo budget");
        event = pending.change;
        if (!prepare_event(event, !pending.chunk_frame && !beforeCanvas && !afterCanvas)) return rollback(error_);
        undo_.push_back(std::move(pending));pendingInserted=true;
        auto& entry=undo_.back();
        bool saved=false;std::string failure;
        if(!entry.chunk_frame && !entry.canvas_before && !entry.canvas_after &&
           currentBitmapFormat(entry.bitmap_metadata->before_version) && currentBitmapFormat(entry.bitmap_metadata->after_version)) {
            saved=entry.tile_editor->publishHistoryState(file_,BitmapHistoryState::Applied,
                entry.bitmap_metadata->before,entry.bitmap_metadata->before_version,file_.revision());
            if(!saved)failure=entry.tile_editor->lastError();
        } else {
            const auto committed=file_.publishEdit(draft_, file_.revision());
            saved=committed.ok() && committed.changed;
            if(!saved)failure=committed.ok()?"Compact edit did not change the document":committed.message;
        }
        if(!saved) {undo_.pop_back();pendingInserted=false;return rollback(failure.empty()?"Compact edit could not be saved":std::move(failure));}
        pendingInserted=false;
        for(const auto& entry:redo_)history_bytes_-=entry.bytes();redo_.clear();history_bytes_+=cost;
        while(history_bytes_>history_budget_ || undo_.size()>HistoryCount){history_bytes_-=undo_.front().bytes();undo_.pop_front();}
        try {bind();} catch(const std::bad_alloc&) {raster_.unbind();chunks_.unbind();}
        error_.clear();
    } catch(const std::bad_alloc&) {if(pendingInserted)undo_.pop_back();return rollback("Insufficient memory for compact edit history");}
    notify(event);return true;
}

bool Artwork::reject_stroke(std::string reason)
{
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    stroke_native_source_.clear();
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
    stroke_native_mask_source_.clear();
    stroke_native_mask_alpha_=false;
#endif
#endif
    stroke_reference_tiles_.clear(); stroke_sample_all_layers_ = false;
    stroke_dirty_pending_ = unionStrokeDamage(stroke_dirty_pending_, stroke_dirty_total_);
    stroke_tiles_.clear(); stroke_tile_columns_ = 0;
    stroke_raster_history_ = false;
    stroke_frame_history_.reset();
    streaming_brush_.reset();
    stroke_frame_copy_ = false;
    if (stroke_active())
        cancel();
    else
    {
        stroke_original_.reset(); stroke_original_chunks_.reset(); stroke_asset_region_.reset(); stroke_compact_ = false;

        restore_draft();
        bind();
    }
    return fail(reason.empty() ? "Stroke was rejected" : std::move(reason));
}
void Artwork::cancel()
{
    stroke_period_.reset();
    stroke_reference_tiles_.clear(); stroke_sample_all_layers_ = false;
    if (group_mask_stroke_) {
        collect_stroke_damage();
        stroke_dirty_pending_=unionStrokeDamage(stroke_dirty_pending_,stroke_dirty_total_);
        raster_.cancelStroke();raster_.unbind();streaming_brush_.reset();
        group_mask_stroke_.reset();restore_draft();bind();return;
    }
    if (!stroke_active())
        return;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
    stroke_native_source_.clear();
#if defined(IISHAREDCANVAS_NATIVE_MASK_API)
    stroke_native_mask_source_.clear();
    stroke_native_mask_alpha_=false;
#endif
#endif
    const bool rasterOnly = stroke_raster_history_ && raster_.isBound();
    collect_stroke_damage();
    stroke_dirty_pending_ = unionStrokeDamage(stroke_dirty_pending_, stroke_dirty_total_);
    stroke_frame_history_.reset();
    raster_.cancelStroke();
    chunks_.cancelStroke();
    stroke_tiles_.clear(); stroke_tile_columns_ = 0;
    streaming_brush_.reset();
    stroke_frame_copy_ = false;
    stroke_raster_history_ = false;
    stroke_original_.reset(); stroke_original_chunks_.reset(); stroke_asset_region_.reset(); stroke_compact_ = false;
    if (rasterOnly && !raster_.strokeActive()) {
        draft_.authorship = file_.document()->authorship;
        draft_.formatVersion = file_.document()->formatVersion;
    } else {
        restore_draft();
    }

    bind();
}
bool Artwork::shape(std::string kind, Point from, Point to, std::uint32_t color, double width,
                    bool filled, PolygonOptions polygon, FrameIndex frame)
{
    return shape_impl(std::move(kind),from,to,color,width,filled,polygon,frame,std::nullopt);
}
bool Artwork::styled_shape(std::string kind, Point from, Point to, std::uint32_t color, ShapeStyle style, FrameIndex frame)
{
    if(kind!="rectangle" && kind!="ellipse")return fail("Styled shape requires a rectangle or ellipse");
    return shape_impl(std::move(kind),from,to,color,0,false,{},frame,style);
}
bool Artwork::shape_impl(std::string kind, Point from, Point to, std::uint32_t color, double width,
                         bool filled, PolygonOptions polygon, FrameIndex frame, std::optional<ShapeStyle> style)
{
    if (kind == "line")
        filled = false;
    if (!std::isfinite(from.x) || !std::isfinite(from.y) || !std::isfinite(to.x) ||
        !std::isfinite(to.y) || !std::isfinite(width) || width < 0)
        return fail("Invalid shape geometry");
    auto left = std::min(from.x, to.x), top = std::min(from.y, to.y),
         w = std::max(1., std::abs(to.x - from.x)), h = std::max(1., std::abs(to.y - from.y));
    if(kind=="polygon") {
        if(frame>=draft_.timeline.frameCount)return fail("The current frame is outside the document timeline");
        auto bounds=polygon_bounds(from,to,polygon);if(!bounds)return fail("Invalid polygon geometry or settings");
        left=bounds->left;top=bounds->top;w=bounds->width;h=bounds->height;
        const auto alpha=std::uint32_t(std::lround(double(color>>24)*polygon.opacity));color=(color&0xffffffU)|(alpha<<24);
        if(!alpha) {error_.clear();return true;}
    }
    if(style) {
        if(frame>=draft_.timeline.frameCount)return fail("The current frame is outside the document timeline");
        PolygonOptions geometry;geometry.from_center=style->from_center;geometry.regular=style->regular;
        geometry.fill=style->fill;geometry.outline=style->outline;geometry.stroke_width=style->stroke_width;geometry.opacity=style->opacity;
        auto bounds=polygon_bounds(from,to,geometry);if(!bounds)return fail("Invalid shape geometry or settings");
        left=bounds->left;top=bounds->top;w=bounds->width;h=bounds->height;
        if(!(color>>24) || style->opacity==0){error_.clear();return true;}
    }
    if (w > 32768 || h > 32768)
        return fail("Shape extent exceeds the document limit");
    const auto padding = style ? (style->outline ? std::ceil(style->stroke_width/2) : 0.) : kind=="polygon" ? (polygon.outline ? std::ceil(polygon.stroke_width/2) : 0.) : (filled ? 0. : std::ceil(width / 2));
    auto path = shape_path(kind, w, h, color, width, filled, polygon, style);
    if (kind == "line")
    {
        path.commands = {iiSharedCanvas::MoveTo{{from.x - left, from.y - top}}, iiSharedCanvas::LineTo{{to.x - left, to.y - top}}};
    }
    for (auto& command : path.commands)
        std::visit(
            [&](auto& item)
            {
                using T = std::decay_t<decltype(item)>;
                if constexpr (std::same_as<T, iiSharedCanvas::MoveTo> || std::same_as<T, iiSharedCanvas::LineTo>)
                {
                    item.point.x += padding;
                    item.point.y += padding;
                }
                else if constexpr (std::same_as<T, QuadraticTo>)
                {
                    item.control.x += padding;
                    item.control.y += padding;
                    item.end.x += padding;
                    item.end.y += padding;
                }
                else if constexpr (std::same_as<T, CubicTo>)
                {
                    item.control1.x += padding;
                    item.control1.y += padding;
                    item.control2.x += padding;
                    item.control2.y += padding;
                    item.end.x += padding;
                    item.end.y += padding;
                }
            },
            command);
    std::optional<RasterLayer> selectionPixels;
    auto origin = canvasOrigin(draft_);
    if (selection_) {
        try {
            const RasterMask* coverage = nullptr;
            std::optional<RasterMask> materialized;
            if (selection_->tiled) {
                if (selection_->tiled->domain() != CanvasRegion{origin, draft_.extent})
                    return fail("Selection no longer matches the canvas");
                const auto bounds = selection_->tiled->nonzeroBounds();
                if (!bounds) { error_.clear(); return true; }
                // Restrict the persistent mask to the shape's conservative pixel bounds.
                // A small shape must not materialize an inverted mask across an enormous canvas.
                const auto x0 = std::max(double(bounds->origin.x), std::floor(left - padding - 2));
                const auto y0 = std::max(double(bounds->origin.y), std::floor(top - padding - 2));
                const auto x1 = std::min(double(bounds->origin.x) + bounds->extent.width, std::ceil(left + w + padding + 2));
                const auto y1 = std::min(double(bounds->origin.y) + bounds->extent.height, std::ceil(top + h + padding + 2));
                if (x1 <= x0 || y1 <= y0) { error_.clear(); return true; }
                if (x0 < std::numeric_limits<int>::min() || x0 > std::numeric_limits<int>::max() ||
                    y0 < std::numeric_limits<int>::min() || y0 > std::numeric_limits<int>::max() ||
                    x1 - x0 > std::numeric_limits<int>::max() || y1 - y0 > std::numeric_limits<int>::max())
                    return fail("Selected shape exceeds the coordinate limit");
                const CanvasRegion region{{int(x0), int(y0)}, {int(x1 - x0), int(y1 - y0)}};
                const auto pixels = std::uint64_t(region.extent.width) * region.extent.height;
                if (pixels > 64ULL * 1024 * 1024 || pixels > history_budget_ / 8)
                    return fail("Selected shape exceeds the working or history budget");
                auto result = selection_->tiled->materialize(region);
                if (!result) return fail(result.error());
                materialized = std::move(*result);
                coverage = &*materialized;
                origin = region.origin;
            } else {
                if (!selection_->dense || draft_.canvasMode != CanvasMode::Finite || selection_->dense->extent != draft_.extent)
                    return fail("Selection no longer matches the canvas");
                coverage = selection_->dense.get();
            }
            if (std::none_of(coverage->alpha.begin(), coverage->alpha.end(),
                             [](std::uint8_t alpha) { return alpha != 0; })) { error_.clear(); return true; }
            selectionPixels = makeRasterLayer(coverage->extent.width, coverage->extent.height, 0);
            for (std::size_t i = 0; i < coverage->alpha.size(); ++i)
                selectionPixels->pixels[i] = (std::uint32_t(coverage->alpha[i]) << 24) | 0xffffffU;
        } catch (const std::bad_alloc&) { return fail("Insufficient memory for shape selection"); }
    }
    const auto asset = uuid(), key = uuid(), maskAsset = selectionPixels ? uuid() : std::string{};
    const auto* board = layer_artboard(draft_, selected_);
    return edit(
        [&](DocumentEditor& e)
        {
            if (selectionPixels && !e.insertRasterAsset(maskAsset, std::move(*selectionPixels)).ok())
                return false;
            if (!e.insertVectorAsset(
                      asset, {int(std::ceil(w + 2 * padding)), int(std::ceil(h + 2 * padding))},
                      {std::move(path)})
                     .ok())
                return false;
            LayerProperties p{key, kind};
            if(style)p.opacity=style->opacity;
            p.transform.translationX = left - padding;
            p.transform.translationY = top - padding;
            if(kind=="polygon" || style)p.frameRange=LayerFrameRange{frame,frame};
            if (selection_) {
                iiSharedCanvas::LayerMask mask;
                mask.assetId = maskAsset;
                mask.channel = MaskChannel::Alpha;
                mask.linkedToLayer = true;
                mask.outsideCoverage = 0;
                mask.transform.translationX = origin.x - p.transform.translationX;
                mask.transform.translationY = origin.y - p.transform.translationY;
                p.appearance.rasterMask = std::move(mask);
            }
            if (board) {
                p.artboardId = board->id;
                p.transform.translationX -= board->region.origin.x;
                p.transform.translationY -= board->region.origin.y;
            }
            if (!e.insertLayer(StaticVectorLayer{std::move(p), StaticSource{asset}}).ok())
                return false;
            selected_ = key;
            return true;
        });
}

bool Artwork::apply_raster_insertion(const RasterInsertion& record, bool forward)
{
    DocumentEditor editor(draft_);
    if(forward) {
        if(findAsset(draft_,record.asset_id) || layer(draft_,record.layer_id) ||
           record.asset_index>draft_.assets.size() || record.layer_index>draft_.layers.size())
            return fail("Inserted raster layer can no longer be restored");
        auto asset=std::visit([&](const auto& pixels) {
            using T=std::decay_t<decltype(pixels)>;
            if constexpr(std::is_same_v<T,::RasterLayer>) return editor.insertRasterAsset(record.asset_id,pixels,record.asset_index);
            else return editor.insertChunkedRasterAsset(pixels,record.asset_index);
        },record.pixels);
        if(!asset.ok())return fail(asset.message.empty()?"Cannot restore raster asset":asset.message);
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        if (record.native_color) {
            auto* inserted=findRasterAsset(draft_,record.asset_id);
            if (!inserted) return fail("The native raster insertion is unavailable");
            inserted->nativeColor=record.native_color;
        }
#endif
        LayerProperties properties{record.layer_id,record.name};
        properties.transform.translationX=record.origin.x;properties.transform.translationY=record.origin.y;
        if (record.artboard) {
            const auto* board = findArtboard(draft_, *record.artboard);
            if (!board) return fail("Canvas for inserted pixels no longer exists");
            properties.artboardId = board->id;
            properties.transform.translationX -= board->region.origin.x;
            properties.transform.translationY -= board->region.origin.y;
        }
        properties.frameRange=LayerFrameRange{record.frame,record.frame};properties.blendMode=record.blend;
        auto inserted=editor.insertLayer(StaticBitmapLayer{std::move(properties),StaticSource{record.asset_id}},record.layer_index);
        if(!inserted.ok())return fail(inserted.message.empty()?"Cannot restore raster layer":inserted.message);
    } else {
        const auto* item=layer(draft_,record.layer_id);
        const auto* source=item ? staticLayerSource(*item) : nullptr;
        if(!item || !std::holds_alternative<StaticBitmapLayer>(*item) || !source || source->assetId!=record.asset_id ||
           (std::holds_alternative<::RasterLayer>(record.pixels) ? !findRasterAsset(draft_,record.asset_id) : !findChunkedRasterAsset(draft_,record.asset_id)) || assetReferences(draft_,record.asset_id).size()!=1)
            return fail("Inserted raster layer has unexpected references");
        auto removed=editor.removeLayer(record.layer_id);
        if(!removed.ok())return fail(removed.message.empty()?"Cannot remove raster layer":removed.message);
        auto asset=editor.removeAsset(record.asset_id);
        if(!asset.ok())return fail(asset.message.empty()?"Cannot remove raster asset":asset.message);
    }
    return true;
}
bool Artwork::insert_raster_result(std::variant<::RasterLayer,ChunkedRasterAsset> pixels, std::string name, CanvasOrigin origin,
                                   FrameIndex frame, RasterBlendMode blend)
{
    if(!file_.isOpen())return fail("The working file is unavailable; reopen it to resolve the external change");
    if(stroke_active())return fail("Finish the current stroke before inserting a layer");
    DocumentChange event{DocumentChangeKind::structure};
    const auto previous=selected_;bool pendingInserted=false;
    const auto rollback=[&](std::string reason){restore_draft();selected_=previous;bind();return fail(std::move(reason));};
    try {
        auto assetId=uuid();if(auto* chunks=std::get_if<ChunkedRasterAsset>(&pixels))chunks->id=assetId;
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        std::shared_ptr<const NativeRasterColor> nativeColor;
        if (draft_.colorEncoding) {
            auto* raster=std::get_if<::RasterLayer>(&pixels);
            if (!raster) return fail("Tiled raster insertion needs native color channel support");
            auto prepared=prepare_native_color_source(*draft_.colorEncoding,assetId,std::move(*raster),history_budget_);
            if (!prepared) return fail(prepared.error());
            *raster=std::move(prepared->pixels);nativeColor=std::move(prepared->nativeColor);
        }
#endif
        const auto* board = layer_artboard(draft_, selected_);
        auto record=std::make_shared<RasterInsertion>(RasterInsertion{std::move(assetId),uuid(),std::move(name),std::move(pixels),origin,frame,blend,draft_.assets.size(),draft_.layers.size(),board ? std::optional<std::string>{board->id} : std::nullopt});
#if CONGREGATION_LAYER_SLICE_API && defined(IISHAREDCANVAS_NATIVE_COLOR_API)
        record->native_color=std::move(nativeColor);
#endif
        History pending;pending.before_selection=previous;pending.after_selection=record->layer_id;pending.raster_insertion=record;pending.change={DocumentChangeKind::structure};
        if(!apply_raster_insertion(*record,true)) {auto reason=error_;return rollback(reason);}
        selected_=record->layer_id;
        if(draft_.authorship.dump()==file_.document()->authorship.dump())recordDocumentChange(draft_);
        // An insertion changes document metadata as well as pixels. Preserve both
        // versions in the same compact, budgeted transaction so undo and redo
        // reproduce the exact published document instead of creating a new edit.
        auto metadata=std::make_shared<BitmapHistoryMetadata>();
        metadata->before=file_.document()->authorship;metadata->before_version=file_.document()->formatVersion;
        metadata->after=draft_.authorship;metadata->after_version=draft_.formatVersion;
        metadata->authored_bytes=metadata->before.dump().size()+metadata->after.dump().size();
        pending.bitmap_metadata=std::move(metadata);
        const auto cost=pending.bytes();if(cost>history_budget_)return rollback("Raster insertion exceeds the undo budget");
        if (!prepare_event(event)) return rollback(error_);
        undo_.push_back(std::move(pending));pendingInserted=true;
        const auto committed=file_.publishEdit(draft_, file_.revision());
        if(!committed.ok() || !committed.changed) {undo_.pop_back();pendingInserted=false;return rollback(committed.ok()?"Raster insertion did not change the document":committed.message);}
        pendingInserted=false;
        for(const auto& entry:redo_)history_bytes_-=entry.bytes();redo_.clear();history_bytes_+=cost;
        while(history_bytes_>history_budget_ || undo_.size()>HistoryCount){history_bytes_-=undo_.front().bytes();undo_.pop_front();}
        try {bind();} catch(const std::bad_alloc&) {raster_.unbind();chunks_.unbind();}
        error_.clear();
    } catch(const std::bad_alloc&) {if(pendingInserted)undo_.pop_back();return rollback("Insufficient memory for raster insertion history");}
    notify(event);return true;
}

bool Artwork::sparse_gradient(GradientDefinition definition, FrameIndex frame, RasterBlendMode blend)
{
    // Finite canvas regions use a zero origin and 256px chunks. Enumerated
    // 64px selection tiles align with chunk boundaries, so no empty span is materialized.
    if(!selection_ || !selection_->tiled || draft_.canvasMode!=CanvasMode::Finite || canvasOrigin(draft_)!=CanvasOrigin{})
        return fail("Sparse gradient requires a finite tiled selection");
    auto regions=selection_->tiled->nonzeroRegions(65536);
    if(!regions)return fail(regions.error());
    SparseRasterBuilder builder(history_budget_);
    for(const auto& region:*regions) {
        auto coverage=selection_->tiled->materialize(region);if(!coverage)return fail(coverage.error());
        auto local=definition;local.start.x-=region.origin.x;local.start.y-=region.origin.y;
        local.end.x-=region.origin.x;local.end.y-=region.origin.y;
        auto rendered=gradientRaster(region.extent,local);if(!rendered.ok())return fail(rendered.error);
        auto masked=maskRaster(rendered.pixels,*coverage);if(!masked.ok())return fail(masked.error);
        if(!builder.add(region,masked.pixels))return fail(builder.error());
    }
    if(builder.empty()){error_.clear();return true;}
    auto result=builder.take();
    return insert_raster_result(std::move(result),"Gradient",{},frame,blend);
}

bool Artwork::gradient(GradientDefinition definition, FrameIndex frame, RasterBlendMode blend)
{
    if (!file_.isOpen()) return fail("The working file is unavailable; reopen it to resolve the external change");
    if (stroke_active()) return fail("Finish the current stroke before applying a gradient");
    if (frame >= draft_.timeline.frameCount) return fail("The current frame is outside the document timeline");
    const auto origin=canvasOrigin(draft_);
    CanvasRegion region{origin,draft_.extent};
    std::optional<RasterMask> boundedMask;
    const RasterMask* mask=nullptr;
    try {
        if (selection_ && selection_->tiled) {
            if (selection_->tiled->domain()!=region) return fail("Selection no longer matches the canvas");
            auto bounds=selection_->tiled->nonzeroBounds();
            if (!bounds) { error_.clear(); return true; }
            region=*bounds;
            const auto pixels=std::uint64_t(region.extent.width)*region.extent.height;
            if (pixels>64ULL*1024*1024 || pixels>history_budget_/8)
                return sparse_gradient(std::move(definition),frame,blend);
            auto materialized=selection_->tiled->materialize(region);
            if (!materialized) return fail(materialized.error());
            boundedMask=std::move(*materialized);mask=&*boundedMask;
        } else {
            if (draft_.canvasMode == CanvasMode::Infinite) {
                if (selection_) return fail("Selection no longer matches the canvas");
                const auto pixels=std::uint64_t(region.extent.width)*region.extent.height;
                if (pixels>64ULL*1024*1024 || pixels>history_budget_/8)
                    return fail("Allocated gradient exceeds the working or history budget");
            }
            if (selection_) {
                if (!selection_->dense || selection_->dense->extent!=draft_.extent) return fail("Selection no longer matches the canvas");
                mask=selection_->dense.get();
            }
        }
        definition.start.x-=region.origin.x;definition.start.y-=region.origin.y;
        definition.end.x-=region.origin.x;definition.end.y-=region.origin.y;
        auto result=gradientRaster(region.extent,definition);
        if (!result.ok()) return fail(result.error);
        if (mask) {
            auto masked=maskRaster(result.pixels,*mask);
            if (!masked.ok()) return fail(masked.error);
            result.pixels=std::move(masked.pixels);
        }
        if (std::none_of(result.pixels.pixels.begin(),result.pixels.pixels.end(),
                         [](std::uint32_t pixel){return (pixel>>24)!=0;})) {error_.clear();return true;}
        return insert_raster_result(std::move(result.pixels),"Gradient",region.origin,frame,blend);
    } catch(const std::bad_alloc&) {return fail("Insufficient memory for gradient");}
}

bool Artwork::fill(std::uint32_t color)
{
    return shape("rectangle", {0, 0}, {double(draft_.extent.width), double(draft_.extent.height)},
                 color, 0, true);
}
bool Artwork::sparse_fill(const TiledMask& flood,std::uint32_t color,FrameIndex frame)
{
    if(draft_.canvasMode!=CanvasMode::Finite || canvasOrigin(draft_)!=CanvasOrigin{})return fail("Sparse fill requires a finite canvas");
    auto floodRegions=flood.nonzeroRegions(65536);
    std::optional<std::vector<CanvasRegion>> selectedRegions;
    if(selection_ && selection_->tiled) {
        auto candidate=selection_->tiled->nonzeroRegions(65536);
        if(candidate)selectedRegions=std::move(*candidate);
    }
    if(!floodRegions && !selectedRegions)return fail(floodRegions.error());
    const auto& regions=selectedRegions && (!floodRegions || selectedRegions->size()<floodRegions->size()) ? *selectedRegions : *floodRegions;
    SparseRasterBuilder builder(history_budget_);std::uint64_t visited=0;
    for(const auto& region:regions) {
        visited+=std::uint64_t(region.extent.width)*region.extent.height;
        if(visited>64ULL*1024*1024)return fail("Sparse fill exceeds the working budget");
        auto pixels=makeRasterLayer(region.extent.width,region.extent.height,0);
        for(int y=0;y<region.extent.height;++y)for(int x=0;x<region.extent.width;++x) {
            const int px=region.origin.x+x,py=region.origin.y+y;
            const auto selected=selection_ ? unsigned(selection_coverage(double(px)+.5,double(py)+.5)) : 255U;
            const auto alpha=(unsigned(color>>24)*selected*unsigned(flood.coverage(px,py))+32512)/65025;
            pixels.pixels[std::size_t(y)*region.extent.width+x]=alpha?(color&0xffffffU)|(alpha<<24):0;
        }
        if(!builder.add(region,pixels))return fail(builder.error());
    }
    if(builder.empty()){error_.clear();return true;}
    return insert_raster_result(builder.take(),"Fill",{},frame,RasterBlendMode::SourceOver);
}

bool Artwork::fill_tiled_new_layer(Point point,std::uint32_t color,FrameIndex frame,FloodOptions options)
{
    try {
        TiledMask flood;if(!tiled_wand_mask(point,frame,options.tolerance,options.contiguous,options.antialias,options.current_layer,flood))return false;
        auto bounds=flood.nonzeroBounds();if(!bounds){error_.clear();return true;}
        if(selection_) {
            auto selectedBounds=selection_bounds();if(!selectedBounds){error_.clear();return true;}
            bounds=intersectCanvasRegions(*bounds,*selectedBounds);
            if(!bounds){error_.clear();return true;}
        }
        const auto area=std::uint64_t(bounds->extent.width)*bounds->extent.height;
        if(area>64ULL*1024*1024 || area>history_budget_/8)return sparse_fill(flood,color,frame);
        auto flooded=flood.materialize(*bounds);if(!flooded)return fail(flooded.error());
        auto pixels=makeRasterLayer(bounds->extent.width,bounds->extent.height,0);
        for(std::size_t i=0;i<pixels.pixels.size();++i) {
            const auto x=bounds->origin.x+int(i%std::size_t(bounds->extent.width));
            const auto y=bounds->origin.y+int(i/std::size_t(bounds->extent.width));
            const auto coverage=selection_ ? unsigned(selection_coverage(double(x)+.5,double(y)+.5)) : 255U;
            const auto alpha=(unsigned(color>>24)*coverage*unsigned(flooded->alpha[i])+32512)/65025;
            pixels.pixels[i]=alpha ? (color&0xffffffU)|(alpha<<24) : 0;
        }
        if(std::none_of(pixels.pixels.begin(),pixels.pixels.end(),[](std::uint32_t p){return (p>>24)!=0;})) {error_.clear();return true;}
        return insert_raster_result(std::move(pixels),"Fill",bounds->origin,frame,RasterBlendMode::SourceOver);
    } catch(const std::bad_alloc&) {return fail("Insufficient memory for tiled fill");}
}
bool Artwork::fill_tiled_chunks(Point point,std::uint32_t color,FrameIndex frame,FloodOptions options,
                                const ChunkedRasterAsset& asset,const AffineTransform& transform)
{
    const auto* selected=layer(draft_,selected_);
    if(!selected ||
       (!std::holds_alternative<StaticBitmapLayer>(*selected) && !std::holds_alternative<DynamicBitmapLayer>(*selected)))
        return fail("Direct chunk fill requires a bitmap layer");
    const auto range=layerProperties(*selected).frameRange;
    const bool isolated=draft_.timeline.frameCount==1 || (range && range->firstFrame==frame && range->lastFrame==frame);
    const bool copy_frame=std::holds_alternative<DynamicBitmapLayer>(*selected) || !isolated || assetReferences(draft_,asset.id).size()>1;
    try {
        TiledMask flood;if(!tiled_wand_mask(point,frame,options.tolerance,options.contiguous,options.antialias,options.current_layer,flood))return false;
        auto bounds=flood.nonzeroBounds();if(!bounds){error_.clear();return true;}
        if(selection_) {
            auto selectedBounds=selection_bounds();if(!selectedBounds){error_.clear();return true;}
            bounds=intersectCanvasRegions(*bounds,*selectedBounds);
            if(!bounds){error_.clear();return true;}
        }
        const double worldLeft=bounds->origin.x,worldTop=bounds->origin.y;
        const double worldRight=worldLeft+bounds->extent.width,worldBottom=worldTop+bounds->extent.height;
        const std::array corners{localPoint({worldLeft,worldTop},transform),localPoint({worldRight,worldTop},transform),
                                 localPoint({worldLeft,worldBottom},transform),localPoint({worldRight,worldBottom},transform)};
        double localLeft=std::numeric_limits<double>::infinity(),localTop=localLeft,localRight=-localLeft,localBottom=-localLeft;
        for(const auto& corner:corners) {
            if(!corner)return fail("Cannot fill through a degenerate layer transform");
            localLeft=std::min(localLeft,corner->x);localTop=std::min(localTop,corner->y);
            localRight=std::max(localRight,corner->x);localBottom=std::max(localBottom,corner->y);
        }
        localLeft=std::floor(localLeft);localTop=std::floor(localTop);localRight=std::ceil(localRight);localBottom=std::ceil(localBottom);
        if(localLeft < -1000000000. || localTop < -1000000000. || localRight > 1000000000. || localBottom > 1000000000. ||
           localRight<=localLeft || localBottom<=localTop)return fail("Transformed fill exceeds the asset coordinate range");
        const CanvasRegion local{{int(localLeft),int(localTop)},{int(localRight-localLeft),int(localBottom-localTop)}};
        const auto area=std::uint64_t(local.extent.width)*local.extent.height;
        std::vector<CanvasRegion> regions;
        if(area>64ULL*1024*1024 || area>history_budget_/8) {
            if(draft_.canvasMode!=CanvasMode::Finite || transform.m11!=1 || transform.m12!=0 || transform.m21!=0 || transform.m22!=1 || transform.translationX!=0 || transform.translationY!=0)
                return fail("Direct chunk fill exceeds the working or history budget");
            auto flooded=flood.nonzeroRegions(65536);std::optional<std::vector<CanvasRegion>> selectedRegions;
            if(selection_ && selection_->tiled) {auto candidate=selection_->tiled->nonzeroRegions(65536);if(candidate)selectedRegions=std::move(*candidate);}
            if(!flooded && !selectedRegions)return fail(flooded.error());
            regions=selectedRegions && (!flooded || selectedRegions->size()<flooded->size()) ? std::move(*selectedRegions) : std::move(*flooded);
        } else regions.push_back(local);
        std::optional<ChunkFrameHistory> frameHistory;
        raster_.unbind();chunks_.unbind();
        if(!chunks_.bind(draft_,asset.id))return fail("Cannot bind the chunk fill target");
        std::vector<::RasterLayer> buffers;std::vector<CanvasRegion> changedRegions;
        std::uint64_t visited=0,stored=0;
        for(const auto& part:regions) {
            visited+=std::uint64_t(part.extent.width)*part.extent.height;
            if(visited>64ULL*1024*1024){bind();return fail("Direct chunk fill exceeds the working budget");}
            auto pixels=makeRasterLayer(part.extent.width,part.extent.height,0);bool changed=false;
            for(int y=0;y<part.extent.height;++y)for(int x=0;x<part.extent.width;++x) {
                const int ax=part.origin.x+x,ay=part.origin.y+y;const auto old=chunks_.assetPixelAt(ax,ay);
                if(!old){bind();return fail("Chunk fill lies outside the supported asset coordinate range");}
                auto& destination=pixels.pixels[std::size_t(y)*part.extent.width+x];destination=*old;
                const double wx=transform.m11*(ax+.5)+transform.m21*(ay+.5)+transform.translationX;
                const double wy=transform.m12*(ax+.5)+transform.m22*(ay+.5)+transform.translationY;
                if(!std::isfinite(wx)||!std::isfinite(wy)||wx<worldLeft||wy<worldTop||wx>=worldRight||wy>=worldBottom)continue;
                const auto coverage=unsigned(flood.coverage(int(std::floor(wx)),int(std::floor(wy))))*selection_coverage(wx,wy);
                const auto alpha=(unsigned(color>>24)*coverage+32512)/65025;if(!alpha)continue;
                const auto oldAlpha=*old>>24;if(options.preserve_alpha && !oldAlpha)continue;
                const auto ink=(color&0xffffffU)|(alpha<<24);
                auto result=compositeRasterPixel(ink,options.preserve_alpha ? *old|0xff000000U : *old,RasterBlendMode::SourceOver);
                if(options.preserve_alpha)result=(oldAlpha<<24)|(result&0xffffffU);
                if(result!=*old){destination=result;changed=true;}
            }
            if(changed) {
                stored+=std::uint64_t(part.extent.width)*part.extent.height;
                if(stored>history_budget_/8){bind();return fail("Direct chunk fill exceeds the history budget");}
                changedRegions.push_back(part);buffers.push_back(std::move(pixels));
            }
        }
        if(buffers.empty()){bind();error_.clear();return true;}
        if(copy_frame) {
            auto content=asset;DocumentEditor editor(draft_);std::string replacement;
            auto sourceBefore = capture_frame_source(draft_, selected_);
            if (!sourceBefore) { bind(); return fail("Compact frame source is unavailable"); }
            const auto prior=content.id;
            if(!replace_frame_chunked(editor,frame,std::move(content),replacement)) {auto reason=error_;restore_draft();bind();return fail(reason);}
            auto sourceAfter = capture_frame_source(draft_, selected_);
            if (!sourceAfter) { restore_draft(); bind(); return fail("Compact frame source is unavailable"); }
            frameHistory = ChunkFrameHistory{selected_, prior, replacement, std::move(*sourceBefore), std::move(*sourceAfter)};
            chunks_.unbind();
            if(!chunks_.bind(draft_,replacement)) {restore_draft();bind();return fail("Cannot bind the copied chunk frame");}
        }
        std::vector<BitmapPatch> patches;patches.reserve(buffers.size());
        for(std::size_t i=0;i<buffers.size();++i)patches.push_back({{{changedRegions[i].origin.x,changedRegions[i].origin.y},changedRegions[i].extent.width,changedRegions[i].extent.height},buffers[i].pixels});
        if(!chunks_.replaceAssetPatches(patches)) {auto reason=chunks_.lastError();restore_draft();bind();return fail(reason);}
        return commit_compact_chunk_history(std::make_shared<ChunkedBitmapEditor>(chunks_), selected_,
            std::nullopt, std::nullopt, std::move(frameHistory), frame);
    } catch(const std::bad_alloc&) {restore_draft();bind();return fail("Insufficient memory for chunk fill");}
}
bool Artwork::fill_tiled_selection(Point point, std::uint32_t color, FrameIndex frame, FloodOptions options)
{
    if (stroke_active()) return fail("Finish the current stroke before filling");
    if (selection_ && ((selection_->tiled && selection_->tiled->domain()!=CanvasRegion{canvasOrigin(draft_),draft_.extent}) ||
                       (selection_->dense && selection_->dense->extent!=draft_.extent) ||
                       (!selection_->tiled && !selection_->dense)))
        return fail("Selection no longer matches the canvas");
    if (frame>=draft_.timeline.frameCount) return fail("The current frame is outside the document timeline");
    if (!std::isfinite(options.tolerance) || options.tolerance<0 || options.tolerance>1) return fail("Invalid fill tolerance");
    const auto origin=canvasOrigin(draft_);
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || point.x<origin.x || point.y<origin.y ||
        point.x>=double(origin.x)+draft_.extent.width || point.y>=double(origin.y)+draft_.extent.height)
        return fail("Choose a point inside the canvas");
    if (!(color>>24)) {error_.clear();return true;}
    if (!options.target_current) return fill_tiled_new_layer(point,color,frame,options);
    const auto* selected=layer(draft_,selected_);
    if (!selected || (!std::holds_alternative<StaticBitmapLayer>(*selected) && !std::holds_alternative<DynamicBitmapLayer>(*selected)))
        return fail("Select a bitmap layer to fill directly");
    const auto sample=sampleLayerAt(draft_,*selected,frame);
    if (!sample.visible) return fail("The selected bitmap layer is not visible on this frame");
    if (!localPoint({0,0},sample.transform)) return fail("Cannot fill through a degenerate layer transform");
    const auto* resolved=resolveAssetAt(draft_,*selected,frame);
    if (!layerProperties(*selected).appearance.filters.empty()) return fail("Tiled selection fill does not yet support layer filters");
    if(const auto* chunks=resolved ? std::get_if<ChunkedRasterAsset>(resolved) : nullptr)
        return fill_tiled_chunks(point,color,frame,options,*chunks,sample.transform);
    const auto* asset=resolved ? std::get_if<RasterAsset>(resolved) : nullptr;
    if (!asset) return fail("The current frame has no editable bitmap");
    const auto& original=asset->pixels;
    if (original.width<=0 || original.height<=0 || std::uint64_t(original.width)*original.height>64ULL*1024*1024)
        return fail("Direct fill exceeds the 64 megapixel working budget");
    try {
        const auto& t=sample.transform;TiledMask flood;
        if(!tiled_wand_mask(point,frame,options.tolerance,options.contiguous,options.antialias,options.current_layer,flood))return false;
        auto pixels=original;bool changed=false;
        for(int y=0;y<pixels.height;++y)for(int x=0;x<pixels.width;++x) {
            const double wx=t.m11*(x+.5)+t.m21*(y+.5)+t.translationX,wy=t.m12*(x+.5)+t.m22*(y+.5)+t.translationY;
            if(!std::isfinite(wx)||!std::isfinite(wy)||wx<origin.x||wy<origin.y||
                wx>=double(origin.x)+draft_.extent.width||wy>=double(origin.y)+draft_.extent.height)continue;
            const auto coverage=unsigned(flood.coverage(int(std::floor(wx)),int(std::floor(wy))))*selection_coverage(wx,wy);
            const auto alpha=(unsigned(color>>24)*coverage+32512)/65025;if(!alpha)continue;
            auto& destination=pixels.pixels[std::size_t(y)*pixels.width+x];const auto old=destination,oldAlpha=old>>24;
            if(options.preserve_alpha && !oldAlpha)continue;
            const auto ink=(color&0xffffffU)|(alpha<<24);
            auto result=compositeRasterPixel(ink,options.preserve_alpha ? old|0xff000000U : old,RasterBlendMode::SourceOver);
            if(options.preserve_alpha)result=(oldAlpha<<24)|(result&0xffffffU);
            if(result!=old){destination=result;changed=true;}
        }
        if(!changed){error_.clear();return true;}
        return edit([&](DocumentEditor& editor){std::string replacement;return replace_frame_bitmap(editor,frame,std::move(pixels),replacement);}, {DocumentChangeKind::pixels, selected_, {}, frame});
    } catch(const std::bad_alloc&) {return fail("Insufficient memory for tiled fill");}
}
bool Artwork::fill_at(Point point, std::uint32_t color, FrameIndex frame, FloodOptions options)
{
    if (!file_.isOpen()) return fail("The working file is unavailable; reopen it to resolve the external change");
    const auto* target=layer(draft_,selected_);
    const auto* targetAsset=target && frame<draft_.timeline.frameCount ? resolveAssetAt(draft_,*target,frame) : nullptr;
    const bool chunkTarget=options.target_current && targetAsset && std::holds_alternative<ChunkedRasterAsset>(*targetAsset);
    if (chunkTarget || tiled_selection_handle() || draft_.canvasMode==CanvasMode::Infinite ||
        std::uint64_t(draft_.extent.width)*draft_.extent.height>64ULL*1024*1024)
        return fill_tiled_selection(point,color,frame,options);
    if (stroke_active()) return fail("Finish the current stroke before filling");
    if (draft_.canvasMode != CanvasMode::Finite) return fail("Flood fill currently requires a finite canvas");
    if (selection_ && selection_->dense->extent != draft_.extent) return fail("Selection no longer matches the canvas");
    if (frame >= draft_.timeline.frameCount) return fail("The current frame is outside the document timeline");
    const auto origin = canvasOrigin(draft_);
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || point.x < origin.x || point.y < origin.y ||
        point.x >= origin.x + draft_.extent.width || point.y >= origin.y + draft_.extent.height)
        return fail("Choose a point inside the canvas");
    if (std::uint64_t(draft_.extent.width) * draft_.extent.height > 64ULL * 1024 * 1024)
        return fail("Flood fill exceeds the 64 megapixel working budget");
    try {
        RasterLayer reference;
        if (!reference_pixels(frame, options.current_layer, reference)) return false;
        auto mask = selectionWand(reference, {int(std::floor(point.x-origin.x)), int(std::floor(point.y-origin.y))},
                                  options.tolerance, options.contiguous);
        if (!mask.ok()) return fail(mask.error);
        if (options.antialias) {
            auto softened = antialiasBinaryMask(mask.mask);
            if (!softened.ok()) return fail(softened.error);
            mask = std::move(softened);
        }
        if (options.target_current) {
            const auto* selected = layer(draft_, selected_);
            if (!selected || (!std::holds_alternative<StaticBitmapLayer>(*selected) &&
                              !std::holds_alternative<DynamicBitmapLayer>(*selected)))
                return fail("Select a bitmap layer to fill directly");
            const auto sample = sampleLayerAt(draft_, *selected, frame);
            if (!sample.visible) return fail("The selected bitmap layer is not visible on this frame");
            if (!localPoint({0, 0}, sample.transform)) return fail("Cannot fill through a degenerate layer transform");
            const auto* resolved = resolveAssetAt(draft_, *selected, frame);
            const auto* asset = resolved ? std::get_if<RasterAsset>(resolved) : nullptr;
            if (!asset) return fail("The current frame has no editable bitmap");
            if (std::uint64_t(asset->pixels.width) * asset->pixels.height > 64ULL * 1024 * 1024)
                return fail("Direct fill exceeds the 64 megapixel working budget");
            auto pixels = asset->pixels;
            bool changed = false;
            for (int y=0; y<pixels.height; ++y) for (int x=0; x<pixels.width; ++x) {
                const auto& t = sample.transform;
                const double wx=t.m11*(x+.5)+t.m21*(y+.5)+t.translationX-origin.x;
                const double wy=t.m12*(x+.5)+t.m22*(y+.5)+t.translationY-origin.y;
                if (!std::isfinite(wx) || !std::isfinite(wy) || wx<0 || wy<0 || wx>=draft_.extent.width || wy>=draft_.extent.height) continue;
                const auto world = std::size_t(wy)*draft_.extent.width + std::size_t(wx);
                const auto coverage = unsigned(mask.mask.alpha[world]) * (selection_ ? selection_->dense->alpha[world] : 255U);
                const auto alpha = (unsigned(color >> 24) * coverage + 32512) / 65025;
                if (!alpha) continue;
                auto& destination = pixels.pixels[std::size_t(y)*pixels.width+x];
                const auto old = destination, oldAlpha = old >> 24;
                if (options.preserve_alpha && !oldAlpha) continue;
                const auto ink = (color & 0xffffffU) | (alpha << 24);
                auto result = compositeRasterPixel(ink, options.preserve_alpha ? old | 0xff000000U : old, RasterBlendMode::SourceOver);
                if (options.preserve_alpha) result = (oldAlpha << 24) | (result & 0xffffffU);
                if (result != old) { destination = result; changed = true; }
            }
            if (!changed) return true;
            return edit([&](DocumentEditor& editor) {
                std::string replacement;
                if (!replace_frame_bitmap(editor, frame, std::move(pixels), replacement)) return false;
                return true;
            }, {DocumentChangeKind::pixels, selected_, {}, frame});
        }
        auto pixels = makeRasterLayer(draft_.extent.width, draft_.extent.height, 0);
        for (std::size_t i = 0; i < pixels.pixels.size(); ++i) {
            const auto alpha = selection_ ?
                (unsigned(color >> 24) * mask.mask.alpha[i] * selection_->dense->alpha[i] + 32512) / 65025 :
                unsigned(color >> 24) * mask.mask.alpha[i] / 255;
            pixels.pixels[i] = alpha ? (color & 0xffffffU) | (alpha << 24) : 0;
        }
        if (std::none_of(pixels.pixels.begin(), pixels.pixels.end(), [](std::uint32_t p) { return (p >> 24) != 0; })) return true;
        const auto asset = uuid(), key = uuid();
        const auto* board = layer_artboard(draft_, selected_);
        return edit([&](DocumentEditor& editor) {
            if (!editor.insertRasterAsset(asset, std::move(pixels)).ok()) return false;
            LayerProperties properties{key, "Fill"};
            properties.transform.translationX = origin.x; properties.transform.translationY = origin.y;
            if (board) {
                properties.artboardId = board->id;
                properties.transform.translationX -= board->region.origin.x;
                properties.transform.translationY -= board->region.origin.y;
            }
            properties.frameRange = LayerFrameRange{frame, frame};
            if (!editor.insertLayer(StaticBitmapLayer{std::move(properties), StaticSource{asset}}).ok()) return false;
            selected_ = key; return true;
        });
    } catch (const std::bad_alloc&) { return fail("Insufficient memory for flood fill"); }
}
bool Artwork::apply_history(bool forward)
{
    if (!file_.isOpen())
        return fail("The working file is unavailable; reopen it to resolve the external change");
    cancel();
    auto& source = forward ? redo_ : undo_;
    auto& destination = forward ? undo_ : redo_;
    if (source.empty())
        return false;
    auto& entry = source.back();
    auto change = entry.change;
    if (entry.layer_property) {
        bool pending = false;
        try {
            if (!entry.bitmap_metadata || !file_.document()) return fail("Layer history metadata is unavailable");
            const auto& record = *entry.layer_property;
            const auto& metadata = *entry.bitmap_metadata;
            auto* item = findLayer(draft_, record.id);
            const auto* saved = findLayer(*file_.document(), record.id);
            if (!item || !saved) return fail("Layer history target is unavailable");
            const auto& expectedValue = forward ? record.before : record.after;
            if (!LayerChange::same(record.field, LayerChange::read(draft_, *item, record.field), expectedValue) ||
                !LayerChange::same(record.field, LayerChange::read(*file_.document(), *saved, record.field), expectedValue))
                return fail("Layer history no longer matches the document");
            const auto& expectedAuthor = forward ? metadata.before : metadata.after;
            const auto expectedVersion = forward ? metadata.before_version : metadata.after_version;
            if (draft_.authorship.dump() != expectedAuthor.dump() ||
                draft_.formatVersion.major != expectedVersion.major || draft_.formatVersion.minor != expectedVersion.minor)
                return fail("Layer history metadata no longer matches the document");

            auto target = forward ? entry.after_selection : entry.before_selection;
            LayerPropertyGuard rollback(draft_, *item, record.field);
            DocumentEditor editor(draft_);
            const auto edited = record.apply(editor, forward);
            if (!edited.ok() || !edited.changed)
                return fail(edited.message.empty() ? "Layer history was rejected" : edited.message);
            draft_.authorship = forward ? metadata.after : metadata.before;
            draft_.formatVersion = forward ? metadata.after_version : metadata.before_version;
            if (!prepare_event(change)) return false;
            destination.push_back(entry); pending = true;
            const auto result = file_.publishLayerProperties(draft_, record.id, expectedAuthor,
                                                              expectedVersion, file_.revision());
            if (!result.ok() || !result.changed) {
                destination.pop_back(); pending = false;
                return fail(result.ok() ? "Layer history did not change the document" : result.message);
            }
            rollback.commit(); pending = false;
            selected_ = std::move(target); source.pop_back(); error_.clear();
        } catch (const std::bad_alloc&) {
            if (pending) destination.pop_back();
            return fail("Insufficient memory for layer history");
        } catch (const std::exception& exception) {
            if (pending) destination.pop_back();
            return fail(exception.what());
        }
        notify(change);
        return true;
    }
    if (entry.empty_layer_insertion) {
        bool pendingInserted = false;
        const auto rollback = [&](std::string reason) {
            restore_draft(); bind(); return fail(std::move(reason));
        };
        try {
            if (!entry.bitmap_metadata) return rollback("Layer history metadata is unavailable");
            if (!apply_empty_layer_insertion(*entry.empty_layer_insertion, forward)) {
                auto reason = error_; return rollback(std::move(reason));
            }
            auto target = forward ? entry.after_selection : entry.before_selection;
            draft_.authorship = forward ? entry.bitmap_metadata->after : entry.bitmap_metadata->before;
            draft_.formatVersion = forward ? entry.bitmap_metadata->after_version : entry.bitmap_metadata->before_version;
            if (!prepare_event(change)) return rollback(error_);
            destination.push_back(entry); pendingInserted = true;
            const auto committed = file_.publishEdit(draft_, file_.revision());
            if (!committed.ok() || !committed.changed) {
                destination.pop_back(); pendingInserted = false;
                return rollback(committed.ok() ? "Layer history did not change the document" : committed.message);
            }
            pendingInserted = false; selected_ = std::move(target); source.pop_back();
            try { bind(); } catch (const std::bad_alloc&) { raster_.unbind(); chunks_.unbind(); }
            error_.clear();
        } catch (const std::bad_alloc&) {
            if (pendingInserted) destination.pop_back();
            return rollback("Insufficient memory for layer history");
        }
        notify(change);
        return true;
    }
    if (entry.canvas_insertion) {
        bool pendingInserted = false;
        const auto rollback = [&](std::string reason) {
            restore_draft(); bind(); return fail(std::move(reason));
        };
        try {
            if (!entry.bitmap_metadata) return rollback("Canvas history metadata is unavailable");
            if (!apply_canvas_insertion(*entry.canvas_insertion, forward)) {
                auto reason = error_; return rollback(std::move(reason));
            }
            auto target = forward ? entry.after_selection : entry.before_selection;
            auto mask = forward ? entry.mask_after : entry.mask_before;
            draft_.authorship = forward ? entry.bitmap_metadata->after : entry.bitmap_metadata->before;
            draft_.formatVersion = forward ? entry.bitmap_metadata->after_version : entry.bitmap_metadata->before_version;
            if (!prepare_event(change)) return rollback(error_);
            destination.push_back(entry); pendingInserted = true;
            const auto committed = file_.publishEdit(draft_, file_.revision());
            if (!committed.ok() || !committed.changed) {
                destination.pop_back(); pendingInserted = false;
                return rollback(committed.ok() ? "Canvas history did not change the document" : committed.message);
            }
            pendingInserted = false;
            selected_ = std::move(target);
            if (entry.mask_change) selection_ = std::move(mask);
            source.pop_back();
            try { bind(); } catch (const std::bad_alloc&) { raster_.unbind(); chunks_.unbind(); }
            error_.clear();
        } catch (const std::bad_alloc&) {
            if (pendingInserted) destination.pop_back();
            return rollback("Insufficient memory for canvas history");
        }
        notify(change);
        return true;
    }
    if (entry.raster_editor) {
        bool pendingInserted = false;
        const auto rollback = [&](std::string reason) {
            restore_draft();
            bind();
            return fail(std::move(reason));
        };
        try {
            if (!entry.bitmap_metadata) return rollback("Raster history metadata is unavailable");
            auto trial = std::make_shared<BitmapEditor>(*entry.raster_editor);
            if (!(forward ? trial->redo() : trial->undo())) return rollback(trial->lastError());
            auto target = forward ? entry.after_selection : entry.before_selection;
            draft_.authorship = forward ? entry.bitmap_metadata->after : entry.bitmap_metadata->before;
            draft_.formatVersion = forward ? entry.bitmap_metadata->after_version : entry.bitmap_metadata->before_version;
            History next = entry;
            next.raster_editor = std::move(trial);
            if (!prepare_event(change, true)) return rollback(error_);
            destination.push_back(std::move(next)); pendingInserted = true;
            bool saved = false;
            std::string failure;
            auto& pending = destination.back();
            const auto& expected = forward ? pending.bitmap_metadata->before : pending.bitmap_metadata->after;
            const auto version = forward ? pending.bitmap_metadata->before_version : pending.bitmap_metadata->after_version;
            if (currentBitmapFormat(pending.bitmap_metadata->before_version) &&
                currentBitmapFormat(pending.bitmap_metadata->after_version)) {
                saved = pending.raster_editor->publishHistoryState(file_,
                    forward ? BitmapHistoryState::Applied : BitmapHistoryState::Undone,
                    expected, version, file_.revision());
                if (!saved) failure = pending.raster_editor->lastError();
            } else {
                const auto result = file_.publishEdit(draft_, file_.revision());
                saved = result.ok() && result.changed;
                if (!saved) failure = result.ok() ? "Raster history did not change the document" : result.message;
            }
            if (!saved) {
                destination.pop_back(); pendingInserted = false;
                return rollback(failure.empty() ? "Raster history could not be saved" : std::move(failure));
            }
            pendingInserted = false;
            selected_ = std::move(target); source.pop_back();
            try { bind(); } catch (const std::bad_alloc&) { raster_.unbind(); chunks_.unbind(); }
            error_.clear();
        } catch (const std::bad_alloc&) {
            if (pendingInserted) destination.pop_back();
            return rollback("Insufficient memory for raster history");
        }
        notify(change);
        return true;
    }
    if (entry.raster_insertion) {
        bool pendingInserted=false;
        try {
            if(!entry.bitmap_metadata)return fail("Raster insertion history metadata is unavailable");
            if(!apply_raster_insertion(*entry.raster_insertion,forward)) {
                auto reason=error_;restore_draft();bind();return fail(std::move(reason));
            }
            auto target=forward?entry.after_selection:entry.before_selection;
            draft_.authorship=forward?entry.bitmap_metadata->after:entry.bitmap_metadata->before;
            draft_.formatVersion=forward?entry.bitmap_metadata->after_version:entry.bitmap_metadata->before_version;
            if (!prepare_event(change)) { auto reason = error_; restore_draft(); bind(); return fail(std::move(reason)); }
            destination.push_back(entry);pendingInserted=true;
            const auto committed=file_.publishEdit(draft_, file_.revision());
            if(!committed.ok() || !committed.changed) {destination.pop_back();pendingInserted=false;restore_draft();bind();return fail(committed.ok()?"Raster insertion history did not change the document":committed.message);}
            pendingInserted=false;selected_=std::move(target);source.pop_back();
            try {bind();} catch(const std::bad_alloc&) {raster_.unbind();chunks_.unbind();}
            error_.clear();
        } catch(const std::bad_alloc&) {if(pendingInserted)destination.pop_back();restore_draft();bind();return fail("Insufficient memory for raster insertion history");}
        notify(change);return true;
    }
    if (entry.tile_editor) {
        bool pendingInserted=false;
        try {
            if(!entry.bitmap_metadata)return fail("Compact history metadata is unavailable");
            auto trial=std::make_shared<ChunkedBitmapEditor>(*entry.tile_editor);
            const auto setCanvas=[&](CanvasRegion region){draft_.infiniteCanvas.origin=region.origin;draft_.extent=region.extent;};
            const auto failFrame=[&](std::string reason) {restore_draft();bind();return fail(std::move(reason));};
            if(forward && entry.canvas_after)setCanvas(*entry.canvas_after);
            if(forward && entry.chunk_frame) {
                const auto& frame=*entry.chunk_frame;
                const auto* source=findChunkedRasterAsset(draft_,frame.prior);
                if(!source || findAsset(draft_,frame.replacement))return failFrame("Compact frame redo source is unavailable");
                auto copy=*source;copy.id=frame.replacement;DocumentEditor editor(draft_);
                auto inserted=editor.insertChunkedRasterAsset(std::move(copy));
                if(!inserted.ok())return failFrame(inserted.message);
                if(!restore_frame_source(frame.layer,frame.after)) {auto reason=error_;return failFrame(reason);}
                if(assetReferences(draft_,frame.prior).empty()) {
                    auto removed=editor.removeAsset(frame.prior);if(!removed.ok())return failFrame(removed.message);
                }
            }
            if (!(forward ? trial->redo() : trial->undo())) return failFrame(trial->lastError());
            if(!forward && entry.chunk_frame) {
                const auto& frame=*entry.chunk_frame;
                if(!findAsset(draft_,frame.prior)) {
                    const auto* source=findChunkedRasterAsset(draft_,frame.replacement);
                    if(!source)return failFrame("Compact frame undo source is unavailable");
                    auto copy=*source;copy.id=frame.prior;DocumentEditor editor(draft_);
                    auto inserted=editor.insertChunkedRasterAsset(std::move(copy));
                    if(!inserted.ok())return failFrame(inserted.message);
                }
                if(!restore_frame_source(frame.layer,frame.before)) {auto reason=error_;return failFrame(reason);}
                if(!assetReferences(draft_,frame.replacement).empty())return failFrame("Compact frame asset has unexpected references");
                DocumentEditor editor(draft_);auto removed=editor.removeAsset(frame.replacement);
                if(!removed.ok())return failFrame(removed.message);
            }
            if(forward && entry.canvas_after)setCanvas(*entry.canvas_after);
            if(!forward && entry.canvas_before)setCanvas(*entry.canvas_before);
            auto target=forward?entry.after_selection:entry.before_selection;
            draft_.authorship=forward?entry.bitmap_metadata->after:entry.bitmap_metadata->before;
            draft_.formatVersion=forward?entry.bitmap_metadata->after_version:entry.bitmap_metadata->before_version;
            if (!prepare_event(change, !entry.chunk_frame && !entry.canvas_before && !entry.canvas_after)) return failFrame(error_);
            History next=entry;next.tile_editor=std::move(trial);destination.push_back(std::move(next));pendingInserted=true;
            auto& pending=destination.back();bool saved=false;std::string failure;
            if(!pending.chunk_frame && !pending.canvas_before && !pending.canvas_after &&
               currentBitmapFormat(pending.bitmap_metadata->before_version) && currentBitmapFormat(pending.bitmap_metadata->after_version)) {
                const auto& expected=forward?pending.bitmap_metadata->before:pending.bitmap_metadata->after;
                const auto version=forward?pending.bitmap_metadata->before_version:pending.bitmap_metadata->after_version;
                saved=pending.tile_editor->publishHistoryState(file_,forward?BitmapHistoryState::Applied:BitmapHistoryState::Undone,
                    expected,version,file_.revision());
                if(!saved)failure=pending.tile_editor->lastError();
            } else {
                const auto committed=file_.publishEdit(draft_, file_.revision());
                saved=committed.ok() && committed.changed;
                if(!saved)failure=committed.ok()?"Compact history did not change the document":committed.message;
            }
            if(!saved) {destination.pop_back();pendingInserted=false;restore_draft();bind();return fail(failure.empty()?"Compact history could not be saved":std::move(failure));}
            pendingInserted=false;selected_=std::move(target);source.pop_back();
            try { bind(); } catch(const std::bad_alloc&) { raster_.unbind();chunks_.unbind(); }
            error_.clear();
        } catch(const std::bad_alloc&) {if(pendingInserted)destination.pop_back();restore_draft();bind();return fail("Insufficient memory for compact history");}
        notify(change);return true;
    }
    if (entry.mask_change && entry.before.empty() && entry.after.empty()) {
        auto target = forward ? entry.mask_after : entry.mask_before;
        destination.push_back(std::move(entry)); source.pop_back();
        selection_ = std::move(target); error_.clear(); notify_selection(); return true;
    }
    auto update = change;
    auto bytes = std::make_shared<const std::vector<std::uint8_t>>(forward ? entry.after : entry.before);
    const auto previous_mask = selection_;
    const auto target = forward ? entry.after_selection : entry.before_selection;
    const auto mask = entry.mask_change ? (forward ? entry.mask_after : entry.mask_before) : previous_mask;
    destination.push_back(entry);
    std::string error;
    const auto applied = applyIiscEdit(draft_, *bytes, {}, [&](const Document&) {
        if (!prepare_event(update, bytes, true)) { error = error_; return false; }
        const auto saved = file_.publishEdit(draft_, file_.revision());
        if (!saved.ok()) error = saved.message;
        return saved.ok() && saved.changed;
    });
    if (applied.code != IiscErrorCode::None) {
        destination.pop_back();
        return fail(error.empty() ? applied.message : std::move(error));
    }
    source.pop_back();
    selected_ = target;
    selection_ = mask;
    bind();
    error_.clear();
    notify(update);
    return true;
}
bool Artwork::history_purge_ready() const
{
    return file_.isOpen() && !stroke_active();
}

// Release only this session's history branches. The caller serializes access;
// a stroke is rejected before any effect, and no document or file is written.
bool Artwork::purge_histories()
{
    if (!file_.isOpen()) return fail("The working file is unavailable");
    if (stroke_active()) return fail("Finish the current stroke before purging histories");
    if (undo_.empty() && redo_.empty()) { error_.clear(); return true; }
    undo_.clear();
    redo_.clear();
    history_bytes_ = 0;
    toggle_next_redo_ = false;
    ++history_generation_;
    error_.clear();
    return true;
}
bool Artwork::undo()
{
    const auto previous = toggle_next_redo_;
    toggle_next_redo_ = true;
    if (apply_history(false)) return true;
    toggle_next_redo_ = previous;
    return false;
}
bool Artwork::redo()
{
    const auto previous = toggle_next_redo_;
    toggle_next_redo_ = false;
    if (apply_history(true)) return true;
    toggle_next_redo_ = previous;
    return false;
}
bool Artwork::toggle_last_state()
{
    if (toggle_next_redo_ && can_redo()) return redo();
    if (can_undo()) return undo();
    return fail("No history state is available to toggle");
}
std::string Artwork::snapshot() const
{
#if defined(IISHAREDCANVAS_LAST_ACKNOWLEDGED_DOCUMENT_API)
    const auto* committed = file_.lastAcknowledgedDocument();
#else
    const auto* committed = file_.document();
#endif
    if (!committed) return {};
    auto encoded = encodeIisc(*committed);
    return encoded.ok() ? std::string(reinterpret_cast<const char*>(encoded.bytes.data()),
                                      encoded.bytes.size())
                        : std::string{};
}
bool Artwork::receive(std::string_view bytes)
{
    if (stroke_active()) return fail("Finish the current stroke before joining a canvas session");
    auto decoded = decodeIisc({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
    if (!decoded.ok())
        return fail("The initial shared document is invalid");
    if (decoded.document.canvasMode == CanvasMode::Infinite)
        return fail("Infinite canvas documents are no longer supported");
    if (!file_.isOpen()) {
        // A previously opened but invalidated file is not a fresh receiver.
        if (!recovery_.empty())
            return fail("The working file is unavailable; reopen it to resolve the external change");
        return replace(std::move(decoded.document));
    }
    const auto* before = file_.document();
    if (!before) return fail("The working file is unavailable");
    try {
        auto edit = encodeIiscEdit(*before, decoded.document);
        if (!edit.ok()) return fail(edit.error.message);
        IiscEditImpact impact;
        if (const auto error = describeIiscEdit(edit.bytes, impact); error.code != IiscErrorCode::None)
            return fail(error.message);
        if (!impact.changed && before->formatVersion.major == decoded.document.formatVersion.major &&
            before->formatVersion.minor == decoded.document.formatVersion.minor) {
            error_.clear();
            return true;
        }
        // A checkpoint starting a session with no retained local history owns
        // a new working file. Once history exists, publish into the current
        // file so a lock or failed commit cannot discard local edits.
        if (undo_.empty() && redo_.empty()) return replace(std::move(decoded.document));
        return receive_edit({reinterpret_cast<const char*>(edit.bytes.data()), edit.bytes.size()});
    } catch (const std::bad_alloc&) {
        return fail("Insufficient memory for the shared document");
    }
}
bool Artwork::receive_edit(std::string_view bytes)
{
    if (stroke_active()) return fail("Finish the current stroke before receiving an edit");
    if (!file_.document()) return fail("The working file is unavailable");
    auto payload = std::make_shared<const std::vector<std::uint8_t>>(bytes.begin(), bytes.end());
    DocumentChange change{DocumentChangeKind::structure};
    std::string failure;
    std::string nextSelection;
    std::size_t cost = 0;
    bool staged = false;
    const auto result = applyIiscEdit(draft_, *payload, {}, [&](const Document&) {
        if (draft_.canvasMode != CanvasMode::Finite) { failure = "Unsupported canvas mode"; return false; }
        if (!prepare_event(change, payload)) { failure = error_; return false; }
        const auto& scope = *change.impact;
        if (!change.geometry && !change.timing && scope.layers.empty() && scope.audioTracks.empty() &&
            scope.assets.empty() && scope.pixels.size() == 1) {
            change.kind = DocumentChangeKind::pixels;
            change.asset = scope.pixels.front().asset;
        } else if (change.timing && scope.layers.empty() && scope.assets.empty() && scope.pixels.empty() &&
                   scope.audioTracks.empty() && !change.geometry) change.kind = DocumentChangeKind::frames;
        auto inverse = encodeIiscEdit(draft_, *file_.document());
        if (!inverse.ok()) { failure = inverse.error.message; return false; }
        nextSelection = findLayer(draft_, selected_) || findAudioTrack(draft_, selected_) ? selected_ :
            (draft_.layers.empty() ? "" : layerProperties(draft_.layers.back()).id);
        History entry{std::move(inverse.bytes), *payload, selected_, nextSelection};
        entry.change = {change.kind, change.layer, change.asset, change.frame};
        if (selection_ && (canvasRegion(*file_.document()) != canvasRegion(draft_))) {
            entry.mask_change = true;
            entry.mask_before = selection_;
        }
        cost = entry.bytes();
        if (cost > history_budget_) { failure = "Shared edit exceeds the undo budget"; return false; }
        undo_.push_back(std::move(entry));
        staged = true;
        const auto saved = file_.publishEdit(draft_, file_.revision());
        if (!saved.ok()) failure = saved.message;
        return saved.ok() && saved.changed;
    });
    if (result.code != IiscErrorCode::None) {
        if (staged) undo_.pop_back();
        return fail(failure.empty() ? result.message : std::move(failure));
    }
    if (undo_.back().mask_change) selection_.reset();
    retain_history(cost);
    selected_ = std::move(nextSelection);
    bind();
    error_.clear();
    notify(change);
    return true;
}

bool Artwork::publish_script_result(Document next,std::vector<std::string> ids,std::string active,bool layer_mask,
    std::shared_ptr<const RasterMask> dense,std::shared_ptr<const TiledMask> tiled,
    std::uint64_t expected_revision,std::uint64_t expected_generation)
{
    return publish_script_result(std::move(next),std::move(ids),std::move(active),layer_mask,
        std::move(dense),std::move(tiled),expected_revision,expected_generation,{},{});
}

bool Artwork::publish_script_result(Document next,std::vector<std::string> ids,std::string active,bool layer_mask,
    std::shared_ptr<const RasterMask> dense,std::shared_ptr<const TiledMask> tiled,
    std::uint64_t expected_revision,std::uint64_t expected_generation,
    std::vector<std::string> nodes,std::string active_node)
{
    if (!file_.isOpen() || stroke_active() || revision()!=expected_revision || history_generation()!=expected_generation)
        return fail("The document or selection changed while the script was running");
    if (next.canvasMode!=CanvasMode::Finite || (dense && tiled)) return fail("Invalid script document selection");
    try {
        std::set<std::string> requested;
        for (const auto& id:ids) if (id.empty() || !requested.insert(id).second || !findLayer(next,id))
            return fail("The script returned an invalid layer selection");
        if ((ids.empty() && !active.empty()) || (!ids.empty() && !requested.contains(active)))
            return fail("The script returned an invalid active layer");
        if (layer_mask) {
            const auto* layer=findLayer(next,active);
            const auto* mask=layer && layerProperties(*layer).appearance.rasterMask ?
                &*layerProperties(*layer).appearance.rasterMask : nullptr;
            if (ids.size()!=1 || !mask || !findRasterAsset(next,mask->assetId))
                return fail("The script returned an invalid layer mask target");
        }
        const bool use_tiled=selection_uses_tiled_storage(next.canvasMode,next.extent);
        if (dense && (use_tiled || dense->extent!=next.extent || next.extent.width<=0 || next.extent.height<=0 ||
            std::uint64_t(next.extent.width)*std::uint64_t(next.extent.height)!=dense->alpha.size()))
            return fail("The script selection no longer matches the canvas");
        if (tiled && (!use_tiled || tiled->domain()!=canvasRegion(next)))
            return fail("The script selection no longer matches the tiled canvas");
        std::vector<std::string> ordered;ordered.reserve(ids.size());
        for (const auto& layer:next.layers) if (requested.contains(layerProperties(layer).id))
            ordered.push_back(layerProperties(layer).id);
        std::vector<std::string> node_projection;
        std::string node_layer_anchor;
        if (!nodes.empty()) {
            const auto& tree=next.relations.groups;
            std::unordered_set<std::string_view> selectedNodes;
            for (const auto& id:nodes)
                if (id.empty() || !selectedNodes.insert(id).second || (!findLayer(next,id) && !tree.find(id)))
                    return fail("The script returned invalid layer rows");
            if (!selectedNodes.contains(active_node)) return fail("The script returned an invalid active row");
            for (const auto& id:nodes) {
                const auto* group=tree.find(id);
                auto parent=group ? std::string_view(group->parentId) : tree.groupOf(id);
                for (std::size_t depth=0;!parent.empty();++depth) {
                    const auto* ancestor=tree.find(parent);
                    if (!ancestor || depth>=tree.groups().size() || selectedNodes.contains(parent))
                        return fail("The script returned overlapping or invalid layer rows");
                    parent=ancestor->parentId;
                }
            }
            for (const auto& layer:next.layers) {
                const auto& id=layerProperties(layer).id;
                bool included=selectedNodes.contains(id);
                auto parent=tree.groupOf(id);
                for (std::size_t depth=0;!included && !parent.empty();++depth) {
                    const auto* ancestor=tree.find(parent);
                    if (!ancestor || depth>=tree.groups().size()) return fail("The script returned an invalid group hierarchy");
                    included=selectedNodes.contains(parent);parent=ancestor->parentId;
                }
                if (included) node_projection.push_back(id);
            }
            if (node_projection!=ordered) return fail("The script's layer rows do not match their projection");
            std::string expectedActive;
            if (findLayer(next,active_node)) expectedActive=active_node;
            else for (const auto& id:node_projection)
                if (tree.descendsFrom(tree.groupOf(id),active_node)) {expectedActive=id;break;}
            if (expectedActive.empty() && !node_projection.empty()) expectedActive=node_projection.back();
            if (expectedActive!=active || (layer_mask && (nodes.size()!=1 || nodes.front()!=active)))
                return fail("The script's active row does not match its layer target");
            node_layer_anchor=active;
        } else if (!active_node.empty()) return fail("The script returned an active row without a selection");
        auto anchor=active;auto mask_target=layer_mask ? active : std::string{};
        std::shared_ptr<const SelectionValue> new_selection;
        if (dense || tiled) new_selection=std::make_shared<SelectionValue>(SelectionValue{std::move(dense),std::move(tiled)});
        auto delta=encodeIiscEdit(draft_,next);
        if (!delta.ok()) return fail(delta.error.message);
        IiscEditImpact impact;
        if (const auto error=describeIiscEdit(delta.bytes,impact);error.code!=IiscErrorCode::None) return fail(error.message);
        if (!impact.changed) {
            if (!change_selection_value(new_selection)) return false;
            const bool changed=selected_!=active || selected_layers()!=ordered || mask_edit_layer_!=mask_target ||
                selected_layer_nodes()!=nodes || active_layer_node()!=active_node;
            selected_.swap(active);mask_edit_layer_.swap(mask_target);
            if (ordered.size()>1) {multi_selected_layers_.swap(ordered);multi_selection_anchor_.swap(anchor);}
            else {multi_selected_layers_.clear();multi_selection_anchor_.clear();}
            selected_layer_nodes_.swap(nodes);selected_node_projection_.swap(node_projection);
            selected_node_active_.swap(active_node);selected_node_layer_anchor_.swap(node_layer_anchor);
            (void)bind();error_.clear();if (changed) notify_selection();return true;
        }
        auto before=selected_;draft_=std::move(next);selected_=std::move(active);
        if (!commit(std::move(before),SelectionTransition{selection_,std::move(new_selection)},
                    {DocumentChangeKind::structure},true)) return false;
        mask_edit_layer_.swap(mask_target);
        if (ordered.size()>1) {multi_selected_layers_.swap(ordered);multi_selection_anchor_.swap(anchor);}
        else {multi_selected_layers_.clear();multi_selection_anchor_.clear();}
        selected_layer_nodes_.swap(nodes);selected_node_projection_.swap(node_projection);
        selected_node_active_.swap(active_node);selected_node_layer_anchor_.swap(node_layer_anchor);
        (void)bind();notify_selection();if (selection_ && pixel_selection_applied) pixel_selection_applied();
        return true;
    } catch (const std::bad_alloc&) {
        restore_draft();bind();return fail("Insufficient memory to publish the script result");
    } catch (const std::exception& error) {
        restore_draft();bind();return fail(error.what());
    }
}
} // namespace congregation::native
