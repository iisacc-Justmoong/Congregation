#include <Account/LicensePresentation.h>
#include <Application/DocumentWorkspace.h>
#include <Generation/GenerationApply.h>
#include <Generation/GenerationJob.h>
#include <Generation/SocietyModelCatalog.h>
#include <Storage/SocietyFiles.h>
#include <iiFileProvider>

#include <algorithm>
#include <array>
#include <atomic>
#include <filesystem>
#include <stdexcept>
#include <string>

using namespace congregation::native;
using namespace ii::document;
namespace fs = std::filesystem;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
std::string json_path(const fs::path& path) {
    const auto value = path.u8string();
    std::string result;
    for (const auto raw : value) {
        const auto c = static_cast<unsigned char>(raw);
        if (c == '\\' || c == '"') result.push_back('\\');
        if (c < 32) throw std::runtime_error("Invalid fixture path");
        result.push_back(static_cast<char>(c));
    }
    return result;
}
}

int main(int argc, char** argv) {
    check(argc == 2, "A resource directory is required");
    iiFileProvider::native::TemporaryDirectory fixture(native_path(argv[1]));
    check(fixture.isValid(), "Cannot create offline fixture");
    // No Society package or registry exists yet. The app-owned working file
    // must remain editable and the explicitly chosen save must survive reopen.
    const auto local_recovery=fixture.path()/"local-recovery";
    const auto local_saved=fs::absolute(fixture.path()/"Explicit local canvas.iisc");
    std::string local_snapshot;
    {
        DocumentWorkspaceState workspace(local_recovery);
        auto artwork=std::make_unique<Artwork>(local_recovery);
        CanvasDefinition definition; definition.width=definition.pixel_width=32;
        definition.height=definition.pixel_height=32; definition.background="Transparent";
        check(artwork->create(definition), "Cannot create a canvas without Society");
        iiSharedCanvas::BitmapBrush brush; brush.size=4; brush.argb=0xff123456;
        check(artwork->begin({4,4},1,brush) && artwork->end({20,4},1),
              "Cannot edit the canvas while Society is unavailable");
        WorkspaceRequest adopt; adopt.operation=WorkspaceOperation::adopt; adopt.id="local";
        adopt.adopted_artwork=&artwork; adopt.adopted_dirty=true;
        auto state=execute_document_workspace(workspace,adopt);
        check(state.error.empty() && state.session.status==Status::ok && !artwork,
              "Cannot adopt the local working canvas");
        WorkspaceRequest sync; sync.operation=WorkspaceOperation::synchronize;
        state=execute_document_workspace(workspace,sync);
        WorkspaceRequest save; save.operation=WorkspaceOperation::save; save.id="local";
        save.path=local_saved; save.expected_revision=state.session.documents.front().revision;
        state=execute_document_workspace(workspace,save);
        auto* active=active_workspace_artwork(workspace);
        check(state.error.empty() && state.session.status==Status::completed && active,
              "Cannot save to the explicitly chosen local path");
        local_snapshot=active->snapshot();
    }
    {
        DocumentWorkspaceState workspace(local_recovery);
        WorkspaceRequest open; open.operation=WorkspaceOperation::open; open.id="reopened-local"; open.path=local_saved;
        auto state=execute_document_workspace(workspace,open);
        auto* active=active_workspace_artwork(workspace);
        check(state.error.empty() && active && active->snapshot()==local_snapshot,
              "Reopening the explicitly saved local canvas lost edits");
        check(active->add_layer("Offline edit"), "The reopened local canvas cannot be edited");
        WorkspaceRequest sync; sync.operation=WorkspaceOperation::synchronize;
        state=execute_document_workspace(workspace,sync);
        WorkspaceRequest save; save.operation=WorkspaceOperation::save; save.id="reopened-local";
        save.expected_revision=state.session.documents.front().revision;
        state=execute_document_workspace(workspace,save);
        check(state.error.empty() && state.session.status==Status::completed,
              "Cannot save further local edits without Society");
        local_snapshot=active->snapshot();
    }
    Artwork local_verified(local_recovery);
    check(local_verified.open(local_saved) && local_verified.snapshot()==local_snapshot,
          "The resaved local canvas does not contain the last edit");
    const auto container = fs::canonical(fixture.path()) / "Society.societycontainer";
    constexpr std::array<std::pair<const char*,const char*>,9> sections{{
        {"asset-library","Asset Library"},{"deleted","Deleted"},{"files","Files"},
        {"forked","Forked"},{"generation-history","Generation History"},{"models","Models"},
        {"photos","Photos"},{"published","Published"},{"thinking-space","Thinking Space"}}};
    std::string manifest=R"({"type":"SocietyDrive","schemaVersion":1,"displayName":"Society","identifier":"offline-fixture","sections":[)";
    for (const auto& [id,name] : sections) {
        fs::create_directories(container/name);
        if (manifest.back() != '[') manifest += ',';
        manifest += std::string(R"({"id":")")+id+R"(","name":")"+name+R"(","path":")"+name+R"("})";
    }
    manifest += "]}";
    iiFileProvider::native::File::write(container/".society-drive.json",manifest);
    const auto registry=fixture.path()/"storage.json";
    iiFileProvider::native::File::write(registry,std::string(R"({"schemaVersion":1,"containerId":"offline-fixture","path":")")+
        json_path(container)+R"("})");
    auto files=SocietyFiles::from_registry(registry);
    check(bool(files), "Cannot select local Society Files");
    const auto model=container/"Models"/"fixture.safetensors";
    iiFileProvider::native::File::write(model,"synthetic metadata");
    const auto selected=inspect_generation_model(container/"Models",model,[](const fs::path&) {
        return std::expected<GenerationModelTraits,std::string>(GenerationModelTraits{true,true,{}});
    });
    check(bool(selected) && resolve_generation_model(container/"Models",*selected).has_value(),
          "Cannot select an offline Society model");
    const auto offline=congregation::license_offline_transition({},false,false,false,"society_unavailable");
    check(offline.local && !offline.denied && congregation::license_local_edits_allowed(true,false,false,offline.local),
          "Offline work was blocked or treated as a grant");

    const auto saved=files->root()/"Offline canvas.iisc";
    std::string saved_snapshot;
    std::vector<std::uint32_t> original_paint;
    {
        DocumentWorkspaceState workspace(fixture.path()/"recovery");
        auto artwork=std::make_unique<Artwork>(fixture.path()/"recovery");
        CanvasDefinition definition; definition.width=definition.pixel_width=64;
        definition.height=definition.pixel_height=64; definition.background="Transparent";
        check(artwork->create_in_society(definition,*files) && artwork->timing(24,6),
              "Cannot create an offline Society canvas");
        iiSharedCanvas::BitmapBrush brush; brush.size=8; brush.argb=0xff123456;
        check(artwork->begin({8,8},1,brush) && artwork->end({40,8},1), "Cannot paint offline");
        const auto* layer=iiSharedCanvas::findLayer(artwork->document(),"paint-layer");
        const auto* asset=layer ? iiSharedCanvas::resolveAssetAt(artwork->document(),*layer,0) : nullptr;
        const auto* painted=asset ? std::get_if<iiSharedCanvas::RasterAsset>(asset) : nullptr;
        check(painted && std::ranges::any_of(painted->pixels.pixels,[](auto pixel) { return (pixel>>24)!=0; }),
              "The initial local stroke has no pixels");
        original_paint=painted->pixels.pixels;
        WorkspaceRequest adopt; adopt.operation=WorkspaceOperation::adopt; adopt.id="offline";
        adopt.adopted_artwork=&artwork; adopt.adopted_dirty=true;
        auto state=execute_document_workspace(workspace,adopt);
        check(state.error.empty() && state.session.status==Status::ok && !artwork, "Cannot adopt offline canvas");
        auto* active=active_workspace_artwork(workspace);
        check(active!=nullptr,"Offline document has no active owner");

        GenerationJobRequest request;
        request.model=model; request.prompt="fixture"; request.width=64; request.height=64;
        request.steps=2; request.seed=1; request.guidance=1; request.image_strength=.5f;
        request.maximum_output_bytes=4*1024*1024; request.fps=24; request.frames=3;
        std::atomic_bool cancelled{false};
        const GenerationJobBackend backend=[](const GenerationJobRequest& input,const std::atomic_bool&)
            -> std::expected<GenerationJobResult,std::string> {
            if (input.operation==GenerationOperation::inpaint)
                return GenerationJobResult{{GeneratedFrame{0,0,2,2,{0,0xff123456,0x80123456,0}}},0};
            const int count=input.operation==GenerationOperation::video ? input.frames : 1;
            GenerationJobResult result; result.fps=input.operation==GenerationOperation::video ? input.fps : 0;
            for(int i=0;i<count;++i) result.frames.push_back({0,0,input.width,input.height,
                std::vector<std::uint32_t>(std::size_t(input.width)*input.height,0xff008800U+std::uint32_t(i))});
            return result;
        };
        for (auto operation : {GenerationOperation::image,GenerationOperation::inpaint,GenerationOperation::video}) {
            request.operation=operation;
            if (operation==GenerationOperation::inpaint)
                request.source={2,2,std::vector<std::uint8_t>(16,255),{0,255,128,0}};
            auto output=execute_generation_job(request,backend,cancelled);
            check(output && apply_generation_result(*active,std::move(*output),0,0,0),
                  "Cannot apply an offline generation result");
        }
        const auto unchanged=active->snapshot();
        check(!apply_generation_result(*active,{},0,0,0) && active->snapshot()==unchanged,
              "An invalid generated result changed the local document");
        WorkspaceRequest sync; sync.operation=WorkspaceOperation::synchronize;
        state=execute_document_workspace(workspace,sync);
        check(state.error.empty() && state.session.documents.size()==1 && state.session.documents.front().dirty,
              "Local edits were not marked dirty");
        WorkspaceRequest save; save.operation=WorkspaceOperation::save; save.id="offline";
        save.path=*files->destination(saved); save.expected_revision=state.session.documents.front().revision;
        state=execute_document_workspace(workspace,save);
        check(state.error.empty() && state.session.status==Status::completed && !state.session.documents.front().dirty,
              "Offline save was not acknowledged");
        saved_snapshot=active->snapshot();
    }
    {
        DocumentWorkspaceState reopened(fixture.path()/"recovery");
        WorkspaceRequest open; open.operation=WorkspaceOperation::open; open.id="reopened"; open.path=saved;
        auto state=execute_document_workspace(reopened,open);
        auto* active=active_workspace_artwork(reopened);
        check(state.error.empty() && active && active->snapshot()==saved_snapshot,
              "Reopening lost the offline edits or generation results");
        const auto* layer=iiSharedCanvas::findLayer(active->document(),"paint-layer");
        const auto* asset=layer ? iiSharedCanvas::resolveAssetAt(active->document(),*layer,0) : nullptr;
        const auto* painted=asset ? std::get_if<iiSharedCanvas::RasterAsset>(asset) : nullptr;
        check(painted && painted->pixels.pixels==original_paint,
              "The original local paint was lost");
        check(active->add_layer("Edited after reopening"), "Reopened canvas was not editable");
        WorkspaceRequest sync; sync.operation=WorkspaceOperation::synchronize;
        state=execute_document_workspace(reopened,sync);
        WorkspaceRequest save; save.operation=WorkspaceOperation::save; save.id="reopened";
        save.expected_revision=state.session.documents.front().revision;
        state=execute_document_workspace(reopened,save);
        check(state.error.empty() && state.session.status==Status::completed, "Cannot resave the reopened canvas");
        saved_snapshot=active->snapshot();
    }
    Artwork verified(fixture.path()/"recovery");
    check(verified.open(saved) && verified.snapshot()==saved_snapshot, "Resaved offline edits did not persist");
}
