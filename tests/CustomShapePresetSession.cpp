#include <Application/CustomShapePresetSession.h>
#include <iiFileProvider>
#include <filesystem>
#include <stdexcept>
#include <utility>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace fs = std::filesystem;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
StoredCustomShapePreset fixture(std::string id, std::string name) {
    VectorPath path;
    path.commands = {MoveTo{{0, 0}}, iiSharedCanvas::LineTo{{10, 0}}, iiSharedCanvas::LineTo{{10, 10}}, ClosePath{}};
    path.fill = SolidPaint{0xff224466};
    return {std::move(id), std::move(name), {VectorAsset{"asset", {12, 12}, {std::move(path)}}, {}}};
}
} // namespace
int main(int argc, char** argv) {
    require(argc == 2, "A resource directory is required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    require(directory.isValid(), "Cannot allocate isolated shape storage");
    const auto path = directory.path() / "shapes.json";
    CustomShapePresetSessionState one{path}, two{path};
    auto load1 = execute_custom_shape_preset_session(one, {CustomShapePresetSessionOperation::load});
    auto load2 = execute_custom_shape_preset_session(two, {CustomShapePresetSessionOperation::load});
    require(load1 && load2 && one.loaded && two.loaded && one.generation == 1 && two.generation == 1 &&
            !fs::exists(path), "Loading an empty catalog changed storage");
    CustomShapePresetSessionRequest add{CustomShapePresetSessionOperation::define, one.generation, fixture("one", "Triangle")};
    const auto result = execute_custom_shape_preset_session(one, add);
    require(result && result->id == "one" && one.generation == 2 && one.entries.size() == 1 &&
            one.original && fs::is_regular_file(path), "Defining a shape did not publish its catalog");
    const auto original = iiFileProvider::native::File::read(path);
    add.entry = fixture("two", "Other");
    require(!execute_custom_shape_preset_session(one, add) && one.generation == 2 && one.entries.size() == 1 &&
            iiFileProvider::native::File::read(path) == original,
            "A stale generation changed the session or catalog");
    require(!execute_custom_shape_preset_session(two, add) && two.generation == 1 && two.entries.empty() &&
            iiFileProvider::native::File::read(path) == original,
            "An older session overwrote a newer catalog");
    const auto reload = execute_custom_shape_preset_session(two, {CustomShapePresetSessionOperation::load});
    require(reload && two.generation == 2 && two.entries.size() == 1 && two.entries[0].id == "one",
            "Reloading did not recover the committed vector preset");
    add.expected_generation = two.generation;
    const auto second = execute_custom_shape_preset_session(two, add);
    require(second && two.generation == 3 && two.entries.size() == 2 && one.entries.size() == 1,
            "Separate sessions did not retain independent snapshots");
}
