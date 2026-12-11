#include <Generation/GenerationJob.h>
#include <algorithm>
#include <atomic>
#include <stdexcept>

using namespace congregation::native;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
GenerationJobRequest request(GenerationOperation operation) {
    GenerationJobRequest value;
    value.operation = operation;
    value.model = std::filesystem::absolute("fixture/Models/checkpoint.safetensors").lexically_normal();
    value.prompt = "A forest";
    value.negative_prompt = "blur";
    value.width = 64; value.height = 64; value.steps = 20;
    value.frames = 3; value.fps = 24; value.seed = 12;
    value.guidance = 3; value.image_strength = .65f;
    value.maximum_output_bytes = 1024 * 1024;
    return value;
}
}
int main() {
    require(generation_duration_frames(0.375,24) == 9 && generation_duration_frames(5,24) == 120,
            "Video duration was not converted to frames");
    require(!generation_duration_frames(0.01,24) && !generation_duration_frames(5.01,24) &&
            !generation_duration_frames(9999,24), "Invalid video duration was accepted");
    std::atomic_bool cancelled{false};
    auto image = request(GenerationOperation::image);
    int calls = 0;
    const GenerationJobBackend backend = [&](const auto& input, const auto&) -> std::expected<GenerationJobResult,std::string> {
        ++calls;
        require(input.model == image.model && input.prompt == "A forest" && input.negative_prompt == "blur",
                "Generation input was not forwarded");
        const int count = input.operation == GenerationOperation::video ? input.frames : 1;
        GenerationJobResult result;
        result.fps = input.operation == GenerationOperation::video ? input.fps : 0;
        for (int i=0; i<count; ++i) result.frames.push_back({0,0,input.width,input.height,
            std::vector<std::uint32_t>(std::size_t(input.width)*input.height,0xff123456)});
        return result;
    };
    require(bool(execute_generation_job(image, backend, cancelled)) && calls == 1, "Image generation failed");
    auto video = request(GenerationOperation::video);
    auto movie = execute_generation_job(video, backend, cancelled);
    require(movie && movie->frames.size() == 3 && movie->fps == 24, "Video frames or rate were lost");
    image.width = 65;
    require(!execute_generation_job(image, backend, cancelled) && calls == 2, "Invalid dimensions reached backend");
    image = request(GenerationOperation::image);
    cancelled = true;
    require(!execute_generation_job(image, backend, cancelled) && calls == 2, "Cancelled job reached backend");
    cancelled = false;
    auto inpaint = request(GenerationOperation::inpaint);
    inpaint.source = {2,2,std::vector<std::uint8_t>(16,255),{0,255,128,0}};
    const GenerationJobBackend paint = [](const auto&, const auto&) -> std::expected<GenerationJobResult,std::string> {
        return GenerationJobResult{{GeneratedFrame{0,0,2,2,{0,0xff123456,0x80123456,0}}},0};
    };
    require(bool(execute_generation_job(inpaint, paint, cancelled)), "Valid masked patch was rejected");
    const GenerationJobBackend outside = [](const auto&, const auto&) -> std::expected<GenerationJobResult,std::string> {
        return GenerationJobResult{{GeneratedFrame{0,0,2,2,{0xff123456,0xff123456,0x80123456,0}}},0};
    };
    require(!execute_generation_job(inpaint, outside, cancelled), "Pixels outside the selection were accepted");
    inpaint.source.selection.assign(4,0);
    require(!execute_generation_job(inpaint, paint, cancelled), "An empty selection was accepted");
    auto large = request(GenerationOperation::video); large.maximum_output_bytes = 100;
    require(!execute_generation_job(large, backend, cancelled), "Video exceeding the output budget was accepted");
    auto invalid_seed = request(GenerationOperation::image); invalid_seed.seed = -2;
    require(!execute_generation_job(invalid_seed, backend, cancelled), "An invalid seed reached the engine");
    const GenerationJobBackend partial = [](const auto&, const auto&) -> std::expected<GenerationJobResult,std::string> {
        return GenerationJobResult{{GeneratedFrame{0,0,64,64,{1}}},0};
    };
    require(!execute_generation_job(image, partial, cancelled), "A partial backend output was accepted");
    return 0;
}
