#include <Application/AppMenu.h>
#include <Application/BrushPresetStore.h>
#include <Application/CustomShapePresetStore.h>
#include <Application/PatternPresetStore.h>
#include <Application/PresetMigration.h>
#include <iiFileProvider>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace congregation::native;
namespace fs = std::filesystem;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

StoredBrushPreset brush(std::string id, std::string name) {
    BrushPreset preset;
    preset.name=std::move(name); preset.size=2; preset.tip.width=2; preset.tip.height=1;
    preset.tip.mask={std::byte{255},std::byte{64}};
    return {std::move(id),std::move(preset)};
}
StoredPatternPreset pattern(std::string id, std::string name) {
    auto tile=makeRasterLayer(2,1,0);
    tile.pixels={0xffff0000U,0x800040ffU};
    return {std::move(id),std::move(name),std::move(tile)};
}
StoredCustomShapePreset shape(std::string id, std::string name) {
    using namespace iiSharedCanvas;
    VectorPath path;
    path.commands={MoveTo{{0,0}},CubicTo{{1,2},{3,4},{5,6}},iiSharedCanvas::LineTo{{7,8}},ClosePath{}};
    path.fill=SolidPaint{0xff204060};
    VectorAsset asset{"geometry",{16,24},{std::move(path)}};
    AffineTransform transform; transform.translationX=9.5;
    return {std::move(id),std::move(name),{std::move(asset),transform}};
}
ii::gui::AppMenuItem* find(std::span<ii::gui::AppMenuItem> menu, std::string_view id) {
    for (auto& item : menu) {
        if (item.id==id) return &item;
        if (auto* child=find(item.children,id)) return child;
    }
    return nullptr;
}
}

int main(int argc, char** argv) try {
    require(argc==2,"test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    require(directory.isValid(),"cannot create isolated migration fixture");
    const auto source=directory.path()/"previous", destination=directory.path()/"current";
    fs::create_directories(source); fs::create_directories(destination);
    BrushPresetStoreRequest old_brush{.operation=BrushPresetStoreOperation::write,
        .store=source/"brush-presets.json",
        .entries={brush("same-id","Old brush"),brush("old-name","Kept name"),brush("new","New brush")}};
    BrushPresetStoreRequest current_brush{.operation=BrushPresetStoreOperation::write,
        .store=destination/"brush-presets.json",
        .entries={brush("same-id","User brush"),brush("current-name","Kept name")}};
    PatternPresetStoreRequest old_pattern{.operation=PatternPresetStoreOperation::write,
        .store=source/"pattern-presets.json",.entries={pattern("pattern-old","Old pattern")}};
    CustomShapePresetStoreRequest old_shape{.operation=CustomShapePresetStoreOperation::write,
        .store=source/"shape-presets.json",.entries={shape("shape-old","Old shape")}};
    require(bool(execute_brush_preset_store(old_brush)) && bool(execute_brush_preset_store(current_brush)) &&
            bool(execute_pattern_preset_store(old_pattern)) && bool(execute_custom_shape_preset_store(old_shape)),
            "cannot prepare preset catalogs");
    const auto source_bytes=iiFileProvider::native::File::read(old_brush.store);
    auto migrated=execute_preset_migration({source,destination});
    require(migrated && migrated->publication_error.empty(),"migration did not complete");
    require(migrated->catalogs[0].source_entries==3 && migrated->catalogs[0].imported_entries==1 &&
            migrated->catalogs[0].skipped_entries==2 && migrated->catalogs[0].written &&
            migrated->catalogs[1].imported_entries==1 && migrated->catalogs[2].imported_entries==1,
            "migration counts or conflict handling are incorrect");
    auto actual_brush=execute_brush_preset_store({.store=current_brush.store});
    auto actual_pattern=execute_pattern_preset_store({.store=destination/"pattern-presets.json"});
    auto actual_shape=execute_custom_shape_preset_store({.store=destination/"shape-presets.json"});
    require(actual_brush && actual_brush->entries.size()==3 && actual_brush->entries[0].preset.name=="User brush" &&
            actual_brush->entries[2].id=="new" && actual_pattern && actual_pattern->entries.size()==1 &&
            actual_pattern->entries[0].tile.pixels==old_pattern.entries[0].tile.pixels && actual_shape &&
            actual_shape->entries.size()==1 && actual_shape->entries[0].shape.transform.translationX==9.5 &&
            iiFileProvider::native::File::read(old_brush.store)==source_bytes,
            "migration failed to preserve source or current data");
    const auto before_repeat=iiFileProvider::native::File::read(current_brush.store);
    migrated=execute_preset_migration({source,destination});
    require(migrated && migrated->publication_error.empty() && !migrated->catalogs[0].written &&
            migrated->catalogs[0].skipped_entries==3 && migrated->catalogs[1].skipped_entries==1 &&
            migrated->catalogs[2].skipped_entries==1 && iiFileProvider::native::File::read(current_brush.store)==before_repeat,
            "repeated migration replaced existing entries");
    const auto fresh=directory.path()/"new-current";
    auto fresh_result=execute_preset_migration({source,fresh});
    require(fresh_result && fresh_result->publication_error.empty() && fs::is_regular_file(fresh/"shape-presets.json"),
            "migration could not initialize a fresh destination directory");
    require(!execute_preset_migration({source,source}) && !execute_preset_migration({"relative",destination}),
            "an ambiguous or relative source was accepted");
    auto invalid_path=source.native();
    invalid_path.push_back(fs::path::value_type{});
    invalid_path += fs::path{"ignored"}.native();
    require(!execute_preset_migration({fs::path{invalid_path},destination}),
            "a source path containing an embedded NUL was accepted");
    auto invalid_destination=destination.native();
    invalid_destination.push_back(fs::path::value_type{});
    invalid_destination += fs::path{"ignored"}.native();
    require(!execute_preset_migration({source,fs::path{invalid_destination}}),
            "a destination path containing an embedded NUL was accepted");

    // A corrupt later catalog fails before any valid earlier catalog is written.
    const auto bad=directory.path()/"corrupt", untouched=directory.path()/"untouched";
    fs::create_directories(bad); fs::create_directories(untouched);
    old_brush.store=bad/"brush-presets.json";
    require(bool(execute_brush_preset_store(old_brush)),"cannot prepare corrupt-source fixture");
    iiFileProvider::native::File::write(bad/"shape-presets.json","{bad json");
    require(!execute_preset_migration({bad,untouched}) && !fs::exists(untouched/"brush-presets.json"),
            "a malformed later catalog caused a partial preflight write");

    const auto full=directory.path()/"full";
    fs::create_directories(full);
    PatternPresetStoreRequest full_patterns{.operation=PatternPresetStoreOperation::write,
                                           .store=full/"pattern-presets.json"};
    for (int i=0;i<128;++i)
        full_patterns.entries.push_back(pattern("existing-"+std::to_string(i),"Existing "+std::to_string(i)));
    require(bool(execute_pattern_preset_store(full_patterns)),"cannot prepare a full destination catalog");
    require(!execute_preset_migration({source,full}) && !fs::exists(full/"brush-presets.json"),
            "an over-capacity later catalog caused a partial preflight write");

    for (const auto backend : {ii::gui::HostBackend::cocoa,ii::gui::HostBackend::win32,
                               ii::gui::HostBackend::x11,ii::gui::HostBackend::wayland}) {
        auto invoked=congregation::ui::Action::quit;
        auto menu=application_menu([&](auto action){invoked=action;},backend);
        auto* command=find(menu,"migrate-presets");
        auto* manager=find(menu,"preset-manager");
        auto* transfer=find(menu,"export-import-presets");
        require(command && command->enabled && bool(command->triggered) && manager && !manager->enabled &&
                transfer && !transfer->enabled,"desktop preset menu availability is wrong");
        command->triggered();
        require(invoked==congregation::ui::Action::migrate_presets,"desktop preset menu dispatched the wrong action");
    }
    auto mobile=application_menu([](auto){},ii::gui::HostBackend::uikit);
    require(find(mobile,"migrate-presets") && !find(mobile,"migrate-presets")->enabled,
            "mobile host advertised desktop preset migration");
    std::cout << "PRESET_MIGRATION_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}
