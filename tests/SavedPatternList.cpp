#include <Workspace/SavedPatternList.h>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace congregation::ui;
namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
} // namespace

int main() try {
    SavedPatternList model;
    SavedPatternChoice choice("first", "작업용", 7, model.select_request);
    choice.activate();
    check(model.select_request->get() == SavedPatternRequest{"first", 7, 1} && !choice.selected.get(),
          "A pattern row did not publish its identity and catalog generation");
    choice.activate();
    check(model.select_request->get() == SavedPatternRequest{"first", 7, 2},
          "Repeated pattern selection did not publish a new request");
    model.select_request->set({"first", 7, std::numeric_limits<std::uint64_t>::max()});
    choice.activate();
    check(model.select_request->get().sequence == std::numeric_limits<std::uint64_t>::max(),
          "A pattern selection sequence wrapped");
    SavedPatternChoice detached("missing", "Detached", 1, {});
    detached.activate();
    check(!model.has_selection.get() && model.selected_id.get().empty(),
          "A pattern row changed selection without the owner's orchestration");
    std::cout << "SAVED_PATTERN_LIST_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}
