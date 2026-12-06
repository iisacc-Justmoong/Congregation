#include <Canvas/Artwork.h>
#include <Canvas/CanvasView.h>
#include <Canvas/VideoDecoder.h>
#include <iiFileProvider>
#include <iiSharedCanvas>
#include <iiVisualCodec/VideoCodec.h>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
using namespace iiSharedCanvas;
namespace visual = ii::visual;

namespace {
void check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
void write(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    check(bool(file), "cannot write test media");
}
void drop(CanvasView& view, std::shared_ptr<ii::gui::ClipboardContent> content, double x, double y) {
    ii::gui::WidgetInput input;
    input.kind = ii::gui::WidgetInputKind::drop;
    input.x = x; input.y = y; input.content = std::move(content);
    const auto accepted = view.input(input);
    check(accepted && *accepted, "canvas rejected the drop event");
}
// Render one document pixel through the same compositor used by the canvas.
std::uint32_t rendered_pixel(const Artwork& artwork, FrameIndex frame, int x, int y) {
    const auto result = renderFrameRegion(artwork.document(), frame, {{x, y}, {1, 1}}, {1, 1});
    check(result.ok() && !result.pixels.pixels.empty(), "cannot render imported media");
    return result.pixels.pixels.front();
}
}

int main(int argc, char** argv) try {
    check(argc == 2, "test resource directory is required");
    iiFileProvider::native::TemporaryDirectory temporary(argv[1]);
    check(temporary.isValid(), "cannot create isolated media resources");

    std::array<std::uint8_t, 16 * 8 * 4> red{}, green{}, blue{};
    for (std::size_t i = 0; i < red.size(); i += 4) {
        red[i] = green[i + 1] = blue[i + 2] = 255;
        red[i + 3] = green[i + 3] = blue[i + 3] = 255;
    }
    const auto image = [](const auto& pixels) {
        return visual::image::ImageView{16, 8, visual::image::PixelFormat::rgba8, 0, pixels};
    };
    const auto png = visual::image::encode_png(image(red));
    check(bool(png), "cannot encode image fixture");
    const std::array frames{visual::video::FrameView{image(red), 0, 1},
                            visual::video::FrameView{image(green), 1, 1},
                            visual::video::FrameView{image(blue), 2, 1}};
    visual::video::EncodeOptions options; options.time_base = {1, 25};
    const auto movie = visual::video::encode(frames, options);
    check(bool(movie), movie ? "" : movie.error().message);
    auto quantized_options = options; quantized_options.time_base = {1, 30};
    const auto quantized = visual::video::encode(frames, quantized_options);
    check(bool(quantized), "cannot encode quantized-rate fixture");
    VideoDecoder decoder;
    const auto quantized_result = decodeVideoAsset(*quantized, decoder, "quantized");
    check(quantized_result.ok() && quantized_result.asset.frames.size() == 3 &&
          quantized_result.asset.frames[0].pixels[0] == 0xffff0000U &&
          quantized_result.asset.frames[1].pixels[0] == 0xff00ff00U &&
          quantized_result.asset.frames[2].pixels[0] == 0xff0000ffU,
          "timestamp quantization duplicated or skipped a constant-rate frame");
    const auto image_path = temporary.path() / "한글 image.PNG";
    const auto video_path = temporary.path() / "movie.MKV";
    const auto invalid_path = temporary.path() / "invalid.mp4";
    write(image_path, *png); write(video_path, *movie); write(invalid_path, {1, 2, 3});

    Artwork artwork(temporary.path());
    check(artwork.create(64, 64) && artwork.timing(24, 6), "cannot create canvas");
    CanvasView view(artwork);
    view.set_frame(2);
    std::vector<std::string> messages, errors;
    view.status = [&](std::string text) { messages.push_back(std::move(text)); };
    view.error = [&](std::string text) { errors.push_back(std::move(text)); };
    const auto initial = artwork.snapshot();
    const auto initial_layers = artwork.document().layers.size();
    auto content = std::make_shared<ii::gui::ClipboardContent>();
    content->files = {path_text(image_path), path_text(invalid_path), path_text(video_path)};
    content->image = *png; content->image_mime = "image/png";
    drop(view, content, 12, 15);
    check(artwork.document().layers.size() == initial_layers + 2,
          "mixed drop must import exactly the two valid files, without duplicating the image preview");
    check(messages.size() == 1 && messages.front().find("invalid.mp4") != std::string::npos,
          "a later successful import hid the invalid file error");
    check(errors.size() == 1 && errors.front().find("invalid.mp4") != std::string::npos,
          "the invalid file did not emit exactly one separate error notification");
    const auto& layers = artwork.document().layers;
    const auto& image_layer = layers[layers.size() - 2];
    const auto& video_layer = layers.back();
    check(std::holds_alternative<StaticBitmapLayer>(image_layer) &&
          layerProperties(image_layer).name == path_text(image_path.filename()), "image layer identity changed");
    const auto* video = std::get_if<VideoLayer>(&video_layer);
    check(video && layerProperties(video_layer).name == "movie.MKV", "video did not become a video layer");
    check(layerProperties(image_layer).transform.translationX == 12 &&
          layerProperties(image_layer).transform.translationY == 15 &&
          video->properties.transform.translationX == 12 && video->properties.transform.translationY == 15,
          "drop did not preserve the document position");
    check(video->properties.frameRange && video->properties.frameRange->firstFrame == 2 &&
          video->properties.frameRange->lastFrame == 4 && artwork.document().timeline.frameCount == 6,
          "video range or existing timeline changed incorrectly");
    const auto* asset = resolveAssetAt(artwork.document(), video_layer, 2);
    const auto* video_asset = asset ? std::get_if<VideoAsset>(asset) : nullptr;
    check(video_asset && video_asset->frames.size() == 3 &&
          video_asset->frames[0].pixels[0] == 0xffff0000U &&
          video_asset->frames[1].pixels[0] == 0xff00ff00U &&
          video_asset->frames[2].pixels[0] == 0xff0000ffU, "video pixels or frame ordering changed");
    check(rendered_pixel(artwork, 2, 13, 16) == 0xffff0000U &&
          rendered_pixel(artwork, 3, 13, 16) == 0xff00ff00U &&
          rendered_pixel(artwork, 4, 13, 16) == 0xff0000ffU,
          "imported video did not render its expected frames at the dropped position");
    const auto result = artwork.snapshot();
    check(artwork.undo() && artwork.document().layers.size() == initial_layers + 1 &&
          artwork.undo() && artwork.snapshot() == initial && artwork.redo() && artwork.redo() &&
          artwork.snapshot() == result, "file drops did not undo and redo independently");
    const auto saved = temporary.path() / "dropped.iisc";
    check(artwork.save(saved), "cannot save imported layers: " + artwork.error());
    Artwork reopened(temporary.path());
    check(reopened.open(saved) && reopened.snapshot() == result, "imported layers did not survive save and reopen");
    check(rendered_pixel(reopened, 3, 13, 16) == 0xff00ff00U,
          "saved video did not render its expected frame after reopening");

    const auto before_invalid = artwork.snapshot();
    auto bad = std::make_shared<ii::gui::ClipboardContent>(); bad->files = {path_text(invalid_path)};
    drop(view, bad, 5, 6);
    check(artwork.snapshot() == before_invalid, "invalid media changed the document");
    auto raw = std::make_shared<ii::gui::ClipboardContent>(); raw->image = *png; raw->image_mime = "image/png";
    drop(view, raw, 7, 8);
    check(artwork.document().layers.size() == initial_layers + 3 &&
          layerProperties(artwork.document().layers.back()).name == "Dropped image", "raw image drop regressed");

    Artwork short_timeline(temporary.path());
    check(short_timeline.create(32, 32), "cannot create short timeline fixture");
    CanvasView short_view(short_timeline);
    const auto short_before = short_timeline.snapshot();
    auto movie_only = std::make_shared<ii::gui::ClipboardContent>();
    movie_only->files = {path_text(video_path)};
    drop(short_view, movie_only, 3, 4);
    check(short_timeline.document().timeline.frameCount == 3 &&
          std::holds_alternative<VideoLayer>(short_timeline.document().layers.back()),
          "video did not extend a shorter timeline");
    const auto short_after = short_timeline.snapshot();
    check(short_timeline.undo() && short_timeline.snapshot() == short_before &&
          short_timeline.redo() && short_timeline.snapshot() == short_after,
          "timeline extension did not undo with the video layer");

    auto irregular_frames = frames; irregular_frames[2].pts = 3;
    const auto irregular = visual::video::encode(irregular_frames, options);
    check(bool(irregular), "cannot encode variable-timing video fixture");
    const auto irregular_path = temporary.path() / "variable.mkv";
    write(irregular_path, *irregular);
    Artwork variable(temporary.path());
    check(variable.create(32, 32), "cannot create variable-timing fixture");
    CanvasView variable_view(variable);
    std::string variable_warning;
    variable_view.status = [&](std::string message) { variable_warning = std::move(message); };
    auto variable_drop = std::make_shared<ii::gui::ClipboardContent>();
    variable_drop->files = {path_text(irregular_path)};
    drop(variable_view, variable_drop, 2, 2);
    const auto* variable_layer = std::get_if<VideoLayer>(&variable.document().layers.back());
    check(variable_layer, "variable-timing video was not imported");
    const auto* variable_asset = std::get_if<VideoAsset>(resolveAssetAt(variable.document(), *variable_layer, 0));
    check(variable_asset && variable_asset->frames.size() == 4 &&
          variable_asset->frames[0].pixels[0] == 0xffff0000U &&
          variable_asset->frames[1].pixels[0] == 0xff00ff00U &&
          variable_asset->frames[2].pixels[0] == 0xff00ff00U &&
          variable_asset->frames[3].pixels[0] == 0xff0000ffU,
          "variable-timing video did not preserve frame display intervals");
    check(variable_warning.find("constant frame rate") != std::string::npos,
          "variable-timing conversion was not reported");

    CanvasDefinition first; first.width = first.pixel_width = 32; first.height = first.pixel_height = 32;
    first.name = "First"; first.background = "White";
    CanvasDefinition second = first; second.name = "Second";
    Artwork boards(temporary.path());
    check(boards.create(first) && boards.add_canvas(second), "cannot create multi-canvas fixture");
    const auto board = boards.document().artboards.back();
    CanvasView board_view(boards);
    auto board_drop = std::make_shared<ii::gui::ClipboardContent>();
    board_drop->files = {path_text(image_path), path_text(video_path)};
    drop(board_view, board_drop, board.region.origin.x + 4, board.region.origin.y + 7);
    const auto& board_layers = boards.document().layers;
    for (std::size_t index = board_layers.size() - 2; index < board_layers.size(); ++index) {
        const auto& properties = layerProperties(board_layers[index]);
        check(properties.artboardId == std::optional<std::string>{board.id} &&
              properties.transform.translationX == 4 && properties.transform.translationY == 7,
              "dropped layer lost its canvas ownership or local position");
    }
    const auto board_before_gap = boards.snapshot();
    drop(board_view, board_drop, 40, 5);
    check(boards.snapshot() == board_before_gap, "dropping between canvases modified the document");
    std::vector<std::string> board_layer_ids;
    for (const auto& item : boards.document().layers)
        if (layerProperties(item).artboardId == std::optional<std::string>{board.id})
            board_layer_ids.push_back(layerProperties(item).id);
    for (const auto& id : board_layer_ids) check(boards.visible(id, false), "cannot hide canvas layers");
    const auto hidden_count = boards.document().layers.size();
    auto image_only = std::make_shared<ii::gui::ClipboardContent>();
    image_only->files = {path_text(image_path)};
    drop(board_view, image_only, board.region.origin.x + 3, board.region.origin.y + 6);
    check(boards.document().layers.size() == hidden_count + 1 &&
          layerProperties(boards.document().layers.back()).artboardId == std::optional<std::string>{board.id},
          "a canvas without visible paint layers rejected a media drop");

    Artwork masked(temporary.path());
    check(masked.create(32, 32), "cannot create quick mask fixture");
    CanvasView mask_view(masked);
    check(mask_view.begin_quick_mask(), "cannot start quick mask");
    const auto before_masked_drop = masked.snapshot();
    drop(mask_view, movie_only, 4, 4);
    check(masked.snapshot() == before_masked_drop && mask_view.quick_mask_active(),
          "a drop changed the document during quick mask editing");
    std::cout << "Canvas media drop contracts passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
