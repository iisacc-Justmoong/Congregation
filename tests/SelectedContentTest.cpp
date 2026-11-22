#include <Canvas/Artwork.h>
#include <Document/SelectedContent.h>
#include <Document/DocumentChange.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <stdexcept>
#include <string>

namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
}
int main(int argc, char** argv) {
    check(argc == 2, "Expected test resource directory");
    iiFileProvider::native::TemporaryDirectory temporary{std::filesystem::path(argv[1])};
    congregation::native::Artwork artwork(temporary.path());
    check(artwork.create(64, 64), "Cannot create document");
    const auto layer = artwork.selected();
    auto selected = congregation::native::describe_selected_content(artwork, 0);
    check(selected.layer_id == layer && !selected.asset_id.empty(), "Selected layer asset was not captured");
    bool visited = false;
    check(congregation::native::visit_selected_content(artwork, selected, [&](const auto& content) {
        visited = content.layer && content.asset && iiSharedCanvas::layerProperties(*content.layer).id == layer;
    }) && visited, "Selected asset was not resolved");
    check(artwork.set_selection(iiSharedCanvas::SelectionGeometry::Rectangle, {3, 4}, {10, 12}), "Cannot create pixel selection");
    auto region = congregation::native::describe_selected_content(artwork, 0);
    check(bool(region.dense_mask) || bool(region.tiled_mask), "Pixel selection mask was not retained");
    congregation::native::DocumentChange other_pixels{congregation::native::DocumentChangeKind::pixels, "another-layer", "another-asset"};
    check(congregation::native::selected_content_affected(region, other_pixels),
          "A selected region did not notice changes to another composited layer");
    check(!congregation::native::visit_selected_content(artwork, selected, [](const auto&) {}), "Stale selection was accepted");
    check(congregation::native::visit_selected_content(artwork, region, [&](const auto& content) {
        check(content.dense_mask == region.dense_mask && content.tiled_mask == region.tiled_mask, "Selection mask was copied");
    }), "Current selected region could not be consumed");
    check(artwork.clear_selection(), "Cannot clear selection");
    check(!congregation::native::visit_selected_content(artwork, region, [](const auto&) {}), "Cleared region remained valid");
    check(artwork.shape("rectangle", {2, 2}, {15, 12}, 0xff000000U, 1, true), "Cannot create shape");
    auto shape = congregation::native::describe_selected_content(artwork, 0);
    auto context = std::make_shared<congregation::native::SelectedContentContext>();
    context->set_resolver([&](const auto& value, const auto& visitor) {
        return congregation::native::visit_selected_content(artwork, value, visitor);
    });
    context->publish(shape);
    int consumers = 0;
    auto consume_shape = [&](const auto& value) {
        check(value.asset && std::holds_alternative<iiSharedCanvas::VectorAsset>(*value.asset),
              "Shape did not resolve to its vector asset");
        check(value.asset == iiSharedCanvas::findAsset(*value.document, shape.asset_id),
              "Consumer did not receive the document asset");
        ++consumers;
    };
    check(context->consume(consume_shape) && context->consume(consume_shape) && consumers == 2,
          "Both consumers must be able to use the selection");
    const auto selected_revision = context->current.revision();
    context->publish(shape);
    check(context->current.revision() == selected_revision, "Identical selection notified consumers");
    congregation::native::DocumentChange unrelated{congregation::native::DocumentChangeKind::pixels, "unrelated", "other"};
    check(!congregation::native::selected_content_affected(shape, unrelated), "Unrelated edit invalidated selection content");
    congregation::native::DocumentChange affected{congregation::native::DocumentChangeKind::pixels, shape.layer_id, shape.asset_id};
    check(congregation::native::selected_content_affected(shape, affected), "Selected pixels were not marked changed");
    auto impact = std::make_shared<iiSharedCanvas::IiscEditImpact>();
    impact->pixels.push_back({shape.asset_id, {}});
    congregation::native::DocumentChange remote{congregation::native::DocumentChangeKind::pixels};
    remote.impact = impact;
    check(congregation::native::selected_content_affected(shape, remote), "Selected remote raster patch was not marked changed");
    context->content_changed();
    check(context->content_revision.get() == 1 && context->current.revision() == selected_revision,
          "Content notification changed selection identity");

    check(!congregation::native::visit_selected_content(artwork, shape, [](const auto&) {}, 1),
          "Selection from a different document generation was accepted");
    auto pixels = ::makeRasterLayer(4, 4, 0xff123456U);
    check(artwork.import_pixels(std::move(pixels), "Image", 0, 0), "Cannot import image");
    auto image = congregation::native::describe_selected_content(artwork, 0);
    check(!congregation::native::visit_selected_content(artwork, shape, [](const auto&) {}), "Previously selected shape stayed current");
    check(congregation::native::visit_selected_content(artwork, image, [&](const auto& value) {
        check(value.asset && std::holds_alternative<iiSharedCanvas::RasterAsset>(*value.asset), "Image did not resolve to its raster asset");
    }), "Selected image could not be consumed");
}
