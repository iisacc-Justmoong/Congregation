#include <Application/CustomShapePresetStore.h>
#include <iiFileProvider>
#include <filesystem>
#include <stdexcept>
#include <variant>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace fs = std::filesystem;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
StoredCustomShapePreset shape(std::string id, std::string name) {
    VectorPath path;
    path.commands = {MoveTo{{0, 0}}, CubicTo{{1, 2}, {3, 4}, {5, 6}}, iiSharedCanvas::LineTo{{7, 8}}, ClosePath{}};
    path.fill = SolidPaint{0xff204060};
    VectorAsset vector{"geometry", {16, 24}, {std::move(path)}};
    AffineTransform transform;
    transform.translationX = 9.5;
    transform.translationY = -3;
    return {std::move(id), std::move(name), {std::move(vector), transform}};
}
} // namespace
int main(int argc, char** argv) {
    require(argc == 2, "A test resource directory is required");
    iiFileProvider::native::TemporaryDirectory directory(fs::path{argv[1]});
    require(directory.isValid(), "Cannot allocate isolated shape storage");
    const auto path = directory.path() / "shapes.json";
    CustomShapePresetStoreRequest request;
    request.store = path;
    auto result = execute_custom_shape_preset_store(request);
    require(result && result->entries.empty() && !result->original && !fs::exists(path),
            "Reading a missing catalog created storage");
    request.operation = CustomShapePresetStoreOperation::write;
    request.entries.push_back(shape("one", "나의 곡선"));
    result = execute_custom_shape_preset_store(request);
    require(result && result->original && fs::is_regular_file(path), "Cannot create the catalog");
    const auto original = *result->original;
    request.operation = CustomShapePresetStoreOperation::read;
    result = execute_custom_shape_preset_store(request);
    require(result && result->original == original && result->entries.size() == 1 &&
            result->entries[0].id == "one" && result->entries[0].name == "나의 곡선" &&
            result->entries[0].shape.asset.viewport.width == 16 &&
            result->entries[0].shape.transform.translationX == 9.5 &&
            std::get<CubicTo>(result->entries[0].shape.asset.paths[0].commands[1]).control2.y == 4,
            "A reopened preset lost its identity, transform, or vector controls");
    auto compound = shape("compound", "Compound");
    compound.shape.asset.paths.push_back(compound.shape.asset.paths.front());
    ShapeExpression expression;
    expression.nodes = {{ShapeExpressionKind::Path, 0}, {ShapeExpressionKind::Path, 1},
                        {ShapeExpressionKind::Subtract, 0, 1}};
    expression.root = 2;
    compound.shape.asset.shape = expression;
    CustomShapePresetStoreRequest other;
    other.store = directory.path() / "compound.json";
    other.operation = CustomShapePresetStoreOperation::write;
    other.entries.push_back(std::move(compound));
    require(bool(execute_custom_shape_preset_store(other)), "A compound preset was not stored");
    other.operation = CustomShapePresetStoreOperation::read;
    auto compound_result = execute_custom_shape_preset_store(other);
    require(compound_result && compound_result->entries.size() == 1 &&
            compound_result->entries[0].shape.asset.shape &&
            compound_result->entries[0].shape.asset.shape->nodes.size() == 3 &&
            compound_result->entries[0].shape.asset.shape->nodes[2].kind == ShapeExpressionKind::Subtract,
            "A reopened preset lost its compound geometry");
    request.operation = CustomShapePresetStoreOperation::write;
    require(!execute_custom_shape_preset_store(request) && iiFileProvider::native::File::read(path) == original,
            "A second exclusive creation overwrote the catalog");
    request.original = original;
    request.entries.push_back(shape("two", "나의 곡선"));
    require(!execute_custom_shape_preset_store(request) && iiFileProvider::native::File::read(path) == original,
            "A duplicate name replaced the catalog");
    request.entries.back() = shape("one", "Other");
    require(!execute_custom_shape_preset_store(request), "A duplicate identity was accepted");
    request.entries.pop_back();
    request.entries[0].shape.asset.paths[0].commands.pop_back();
    require(!execute_custom_shape_preset_store(request) && iiFileProvider::native::File::read(path) == original,
            "An open shape replaced a valid catalog");
    request.entries[0] = shape("one", "나의 곡선");
    const std::string newer = "{\"version\":2,\"entries\":[]}";
    iiFileProvider::native::File::write(path, newer);
    require(!execute_custom_shape_preset_store(request) && iiFileProvider::native::File::read(path) == newer,
            "A stale writer replaced newer data");
    request.operation = CustomShapePresetStoreOperation::read;
    require(!execute_custom_shape_preset_store(request), "An unsupported catalog version was accepted");
    iiFileProvider::native::File::write(path, "{bad json");
    require(!execute_custom_shape_preset_store(request) && iiFileProvider::native::File::read(path) == "{bad json",
            "A corrupt catalog was accepted or changed");
    const std::string bad_payload = "{\"version\":1,\"entries\":[{\"id\":\"bad\",\"name\":\"Bad\",\"iisc\":\"zz\"}]}";
    iiFileProvider::native::File::write(path, bad_payload);
    require(!execute_custom_shape_preset_store(request) && iiFileProvider::native::File::read(path) == bad_payload,
            "An invalid payload was accepted or changed");
    iiFileProvider::native::File::write(path, original);
    const auto link = directory.path() / "link.json";
    std::error_code error;
    fs::create_symlink(path, link, error);
    if (!error) {
        request.store = link;
        require(!execute_custom_shape_preset_store(request), "A symlinked catalog was read");
        request.operation = CustomShapePresetStoreOperation::write;
        require(!execute_custom_shape_preset_store(request) && fs::is_symlink(fs::symlink_status(link)) &&
                iiFileProvider::native::File::read(path) == original,
                "A symlinked catalog changed its target");
    }
    request.store = "relative.json"; request.operation = CustomShapePresetStoreOperation::read;
    require(!execute_custom_shape_preset_store(request), "A relative catalog was accepted");
}
