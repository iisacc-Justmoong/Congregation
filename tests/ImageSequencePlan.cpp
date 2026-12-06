#include <Document/ImageSequencePlan.h>
#include <filesystem>
#include <stdexcept>
#include <vector>
using namespace congregation::native;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
}
// This detached selection test performs no I/O and owns every candidate path.
int main() {
    namespace fs = std::filesystem;
    const std::vector<fs::path> input{"set/frame10.PNG", "set/frame2.png", "set/frame01.png", "set/frame1.png"};
    const auto selected=plan_video_import_selection(input);
    check(selected && selected->kind==VideoImportSelectionKind::images,
          "A valid image sequence was rejected");
    check(selected->paths==std::vector<fs::path>{"set/frame1.png","set/frame01.png","set/frame2.png","set/frame10.PNG"},
          "Numeric frame ordering or zero tie-breaking differs");
    check(input.front()==fs::path{"set/frame10.PNG"},"Planning changed caller-owned paths");
    const auto video=plan_video_import_selection({"set/movie.MOV"});
    check(video && video->kind==VideoImportSelectionKind::video && video->paths.size()==1,
          "A single video was not recognized");
    check(!plan_video_import_selection({}),"An empty selection was accepted");
    check(!plan_video_import_selection({"set/movie.mov","set/frame1.png"}),"Mixed video and image input was accepted");
    check(!plan_video_import_selection({"set/one.mov","set/two.mov"}),"Multiple videos were accepted");
    check(!plan_video_import_selection({"set/frame.png","set/./frame.png"}),"Duplicate normalized paths were accepted");
    check(!plan_video_import_selection({"set/frame.png.exe"}),"An unsupported extension was accepted");
    std::vector<fs::path> too_many;
    for (int n=0;n<257;++n) too_many.emplace_back("set/frame"+std::to_string(n)+".png");
    check(!plan_video_import_selection(std::move(too_many)),"An oversized selection was accepted");
}
