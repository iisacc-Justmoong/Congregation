#include <Application/SemanticModelResources.h>
#include <iiFileProvider>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace congregation::native;
namespace fs = std::filesystem;
namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
// This fixture removes only the directory it exclusively created within the
// caller-supplied test workspace. It never writes the real model resources.
struct Scratch final {
    fs::path path;
    explicit Scratch(const fs::path& parent) : path(parent / "semantic-model-fixture") {
        if (!fs::create_directory(path)) throw std::runtime_error("The model test workspace is occupied");
    }
    ~Scratch() { std::error_code ignored; fs::remove_all(path, ignored); }
};
} // namespace

int main(int argc, char** argv) try {
    check(argc == 3, "Expected explicit model and isolated test directories");
    const fs::path root = argv[1];
    constexpr std::size_t maximum_model_bytes = 16U * 1024U * 1024U;
    const auto bytes = iiFileProvider::native::File::read(root / "models.json", 64U * 1024U);
    auto parsed = parse_semantic_model_manifest(bytes, root);
    check(parsed && parsed->subject.input_blob == "in0" && parsed->subject.output_blob == "out0" &&
              parsed->subject.width == 320 && parsed->sky.input_blob == "input.1" &&
              parsed->sky.output_blob == "1959" && parsed->sky.width == 384 && parsed->threads == 1,
          "The explicit model metadata did not survive parsing");
    auto loaded = load_semantic_model_resources(root, maximum_model_bytes);
    check(loaded && loaded->subject.weights == root / "subject.bin" && loaded->sky.weights == root / "sky.bin",
          "The verified local model files could not be loaded");
    check(!load_semantic_model_resources({}, maximum_model_bytes) &&
              !load_semantic_model_resources("relative", maximum_model_bytes) &&
              !load_semantic_model_resources(root / "missing", maximum_model_bytes) &&
              !load_semantic_model_resources(root, 1),
          "Missing, implicit or over-budget model resources were accepted");
    auto escaped = bytes;
    const auto name = escaped.find("subject.param");
    check(name != std::string::npos, "The model fixture lacks its graph name");
    escaped.replace(name, std::string("subject.param").size(), "../subject.param");
    check(!parse_semantic_model_manifest(escaped, root) && !parse_semantic_model_manifest("{}", root),
          "An escaping resource or incomplete manifest was accepted");
    Scratch scratch{fs::path(argv[2])};
    for (const auto* name : {"models.json", "subject.param", "subject.bin", "sky.param", "sky.bin"})
        fs::copy_file(root / name, scratch.path / name);
    auto graph = iiFileProvider::native::File::read(scratch.path / "subject.param", 64U * 1024U);
    check(!graph.empty(), "The synthetic graph fixture is empty");
    graph[0] = graph[0] == '0' ? '1' : '0';
    iiFileProvider::native::File::write(scratch.path / "subject.param", graph);
    check(!load_semantic_model_resources(scratch.path, maximum_model_bytes),
          "Corrupted model contents passed their declared identity check");
    std::cout << "SEMANTIC_MODEL_RESOURCES_OK\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
