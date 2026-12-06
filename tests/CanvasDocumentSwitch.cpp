#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <Shared/EditorLayout.h>
#include <iiFileProvider>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
bool near(double a, double b) { return std::abs(a - b) < 0.001; }
}

int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory required");
    iiFileProvider::native::TemporaryDirectory directory(std::filesystem::path{argv[1]});
    check(directory.isValid(), "cannot create canvas resources");
    Artwork first(directory.path()), second(directory.path());
    check(first.create(32, 16) && second.create(16, 40) && first.add_layer("First edit") &&
          second.add_layer("Second edit"), "cannot prepare independent canvas owners");
    const auto first_bytes = first.snapshot(), second_bytes = second.snapshot();
    CanvasView view(first);
    view.resize({0, 0, 400, 300});
    view.fit();
    check(view.begin_quick_mask(), "cannot prepare a pending quick mask");
    check(!view.switch_document(second) && view.quick_mask_active(),
          "switching discarded an uncommitted quick mask");
    check(view.commit_quick_mask(), "cannot finish the quick mask");

    view.tool = "crop";
    auto viewport = view.viewport();
    auto send = [&](ii::gui::WidgetInputKind kind, double x, double y) {
        const auto result = view.input({.kind=kind, .x=viewport.x+x*viewport.scale,
                                       .y=viewport.y+y*viewport.scale});
        check(bool(result), "cannot deliver canvas input");
    };
    send(ii::gui::WidgetInputKind::pointer_down, 2, 2);
    send(ii::gui::WidgetInputKind::pointer_move, 12, 10);
    send(ii::gui::WidgetInputKind::pointer_up, 12, 10);
    check(view.crop_active() && !view.switch_document(second), "switching discarded a pending crop");
    view.cancel_interaction();

    check(view.switch_document(second), "cannot switch to the second document");
    const auto expected = congregation::native::editor::fit(400, 300, 16, 40);
    check(near(view.viewport().scale, expected.scale) && near(view.viewport().x, expected.x) &&
          near(view.viewport().y, expected.y), "the new document inherited stale viewport geometry");
    check(first.snapshot() == first_bytes && second.snapshot() == second_bytes && first.can_undo() && second.can_undo(),
          "switching changed document content or history");
    check(view.switch_document(first), "cannot return to the first document");
    const auto original = congregation::native::editor::fit(400, 300, 32, 16);
    check(near(view.viewport().scale, original.scale), "returning did not fit the first document");
    std::cout << "CANVAS_DOCUMENT_SWITCH_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
