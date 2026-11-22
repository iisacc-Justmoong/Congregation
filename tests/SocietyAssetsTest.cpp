#include <Assets/SocietyAssets.h>
#include <Assets/AssetDirectory.h>
#include <Assets/AssetTree.h>
#include <Assets/AssetSources.h>
#include <Assets/AssetLibraryState.h>
#include <chrono>
#include <fstream>
#include <stdexcept>

int main(int argc, char** argv) {
    if (argc != 2) throw std::runtime_error("fixture directory required");
    namespace fs = std::filesystem;
    const fs::path fixture = fs::path(argv[1]) / ("society-assets-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); } } cleanup{fixture};
    const auto container = fixture / "container";
    fs::create_directories(container / "Asset Library/nested");
    const auto put = [](const fs::path& path, const std::string& text) { std::ofstream f(path); f << text; if (!f) throw std::runtime_error("Cannot write fixture"); };
    put(container / ".society-drive.json", R"({"identifier":"fixture","sections":[{"id":"asset-library","path":"Asset Library"}]})");
    put(container / "Asset Library/image.png", "fixture");
    put(container / "Asset Library/nested/brush.dat", "fixture");
    fs::create_directories(container / "Asset Library/empty");
    using ii::core::Value;
    const auto registry = [&](const char* id) {
        return ii::network::wire::json(Value(Value::Object{{"schemaVersion", Value(1)}, {"containerId", Value(id)}, {"path", Value(container.string())}}));
    };
    auto valid = registry("fixture"), invalid = registry("wrong");
    if (valid.empty() || invalid.empty()) throw std::runtime_error("Cannot create registry fixture");
    put(fixture / "storage.json", valid);
    put(fixture / "invalid.json", invalid);
    put(fixture / "malformed.json", "{invalid JSON");
    const auto parsed = congregation::native::read_society_json(fixture / "storage.json");
    if (!parsed || ii::network::wire::text(ii::network::wire::field(*parsed, "containerId")) != "fixture")
        throw std::runtime_error("Society registry codec did not preserve the Core value");
    if (congregation::native::read_society_json(fixture / "malformed.json"))
        throw std::runtime_error("Malformed Society registry was accepted");
    auto loaded = congregation::native::society_assets(fixture / "storage.json");
    if (!loaded.error.empty() || loaded.files.size() != 2 || loaded.files[0].filename() != "image.png" || loaded.files[1].filename() != "brush.dat")
        throw std::runtime_error("Society asset listing failed: " + loaded.error +
                                 "; file count=" + std::to_string(loaded.files.size()));
    auto root_only = congregation::native::society_assets(fixture / "storage.json", {}, false);
    if (!root_only.error.empty() || root_only.root != container / "Asset Library" || !root_only.files.empty())
        throw std::runtime_error("Root resolution unexpectedly enumerated asset descendants");
    fs::create_directories(container / "Asset Library/.hidden");
    put(container / "Asset Library/.hidden/secret.png", "fixture");
    auto root = congregation::native::asset_directory(container / "Asset Library");
    if (!root.error.empty() || root.entries.size() != 3 || !root.entries[0].directory ||
        root.entries[0].path.filename() != "empty" || !root.entries[1].directory ||
        root.entries[1].path.filename() != "nested" || root.entries[2].directory ||
        root.entries[2].path.filename() != "image.png")
        throw std::runtime_error("Directory listing did not preserve empty folders or ordering");
    auto nested = congregation::native::asset_directory(container / "Asset Library/nested");
    if (!nested.error.empty() || nested.entries.size() != 1 || nested.entries[0].path.filename() != "brush.dat")
        throw std::runtime_error("Nested directory listing failed");
    congregation::native::AssetTree tree;
    tree.set_root(container / "Asset Library");
    auto rows = tree.rows();
    if (rows.size() != 3 || rows[1].name != "nested" || rows[1].expanded)
        throw std::runtime_error("Asset tree did not start with collapsed folders");
    if (!tree.toggle(container / "Asset Library/nested"))
        throw std::runtime_error("Asset folder did not open");
    rows = tree.rows();
    if (rows.size() != 4 || rows[2].name != "brush.dat" || rows[2].depth != 1)
        throw std::runtime_error("Asset tree did not expose only the expanded children");
    tree.set_root(container / "Asset Library");
    if (!tree.rows()[1].expanded)
        throw std::runtime_error("Revisiting the same storage root lost folder state");
    put(container / "Asset Library/nested/new.png", "fixture");
    tree.refresh();
    if (tree.rows().size() != 5)
        throw std::runtime_error("Refreshing an open folder did not expose new children");
    if (tree.toggle(container / "missing") || tree.toggle(container / "Asset Library/image.png"))
        throw std::runtime_error("Asset tree accepted an unknown path or a file");
    if (!tree.toggle(container / "Asset Library/nested") || tree.rows().size() != 3)
        throw std::runtime_error("Asset folder did not close");
    put(container / "Asset Library/nested/while-closed.png", "fixture");
    if (!tree.toggle(container / "Asset Library/nested") || tree.rows().size() != 6)
        throw std::runtime_error("Reopening an asset folder did not refresh its contents");
    const auto bundled = fixture / "bundle";
    const auto installed = fixture / "sdk";
    const auto bundled_templates = bundled / "iiActorObject/templates";
    const auto installed_templates = installed / "share/iiActorObject/templates";
    fs::create_directories(bundled_templates / "MakeHuman");
    fs::create_directories(installed_templates / "MakeHumanFace");
    if (congregation::native::actor_template_location({}, bundled, installed).root != bundled_templates ||
        congregation::native::actor_template_location({}, fixture / "missing-bundle", installed).root != installed_templates)
        throw std::runtime_error("Actor templates did not resolve bundled and installed resources");
    if (congregation::native::actor_template_location(fixture / "missing-override", bundled, installed).error.empty())
        throw std::runtime_error("Invalid explicit actor template root was silently ignored");
    congregation::native::AssetSources sources;
    sources.tree(congregation::native::AssetSource::society).set_root(container / "Asset Library");
    sources.tree(congregation::native::AssetSource::actor).set_root(bundled_templates);
    if (!sources.tree(congregation::native::AssetSource::society).toggle(container / "Asset Library/nested") ||
        sources.tree(congregation::native::AssetSource::actor).rows().front().name != "MakeHuman" ||
        !sources.tree(congregation::native::AssetSource::society).rows()[1].expanded)
        throw std::runtime_error("Switching sources lost independent folder state");
    auto library = std::make_shared<congregation::native::AssetLibraryState>();
    library->set_actor_location({bundled_templates, {}});
    library->set_society_location({container / "Asset Library", {}});
    library->select_source(0);
    const auto& actor_rows = library->rows.get();
    if (actor_rows.size() != 3 || actor_rows[0]->display != "iiActorObject" ||
        actor_rows[1]->display != "▾ NSCharacter" || actor_rows[2]->display != "    ▸ MakeHuman")
        throw std::runtime_error("Actor library did not expose the designed namespace and real folders");
    actor_rows[1]->activate();
    if (library->rows.get().size() != 2) throw std::runtime_error("Actor namespace did not collapse");
    library->select_source(1);
    const auto& society_rows = library->rows.get();
    if (society_rows.size() != 3 || society_rows[1]->label != "nested")
        throw std::runtime_error("Society library source did not show its directory rows");
    society_rows[1]->activate();
    if (library->rows.get().size() != 6) throw std::runtime_error("Society directory did not expand");
    library->remember_scroll(123);
    library->select_source(0);
    if (library->rows.get().size() != 2) throw std::runtime_error("Actor namespace state was lost on source change");
    library->remember_scroll(45);
    library->select_source(1);
    if (library->rows.get().size() != 6) throw std::runtime_error("Society folder state was lost on source change");
    if (library->remembered_scroll() != 123) throw std::runtime_error("Society viewport was not retained independently");
    library->select_source(0);
    if (library->remembered_scroll() != 45) throw std::runtime_error("Actor viewport was not retained independently");
    library->select_source(1);
    if (congregation::native::asset_directory(container / "Asset Library/empty").entries.size() != 0 ||
        congregation::native::asset_directory(container / "missing").error.empty())
        throw std::runtime_error("Empty and inaccessible folders were confused");
    if (congregation::native::society_assets(fixture / "invalid.json").error.empty())
        throw std::runtime_error("Mismatched Society identity accepted");
    if (congregation::native::society_assets(fixture / "missing.json").error.empty())
        throw std::runtime_error("Missing Society registry accepted");
}
