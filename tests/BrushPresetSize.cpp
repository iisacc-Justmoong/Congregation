#include <Tools/ToolSettings.h>
#include <iiSharedCanvas>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace congregation::native;
int main() try {
    // A Photoshop-sized captured tip must remain usable at its native size;
    // the tool's authoritative value and produced paint brush must agree.
    ToolSettings settings;
    if (ToolSettings::spec(ToolParameter::size).maximum < 2500 ||
        !settings.set(ToolParameter::size, 2500) || settings.value(ToolParameter::size) != 2500 ||
        settings.brush("brush").size != 2500 ||
        std::abs(settings.normalized(ToolParameter::size) - 1.) > 1e-10)
        throw std::runtime_error("A 2500-pixel sampled brush is clipped by the tool size limit");
    if (!settings.set_normalized(ToolParameter::size, .7) ||
        settings.value(ToolParameter::size) != 128 ||
        std::abs(settings.normalized(ToolParameter::size) - .7) > 1e-10 ||
        !settings.set_normalized(ToolParameter::size, 1.) ||
        settings.value(ToolParameter::size) != 2500)
        throw std::runtime_error("The extended brush slider lost its old positions or upper endpoint");
    if (!settings.set_normalized(ToolParameter::size, .85) ||
        std::abs(settings.normalized(ToolParameter::size) - .85) > .001)
        throw std::runtime_error("The extended brush slider is not invertible");
    std::cout << "BRUSH_PRESET_SIZE_OK\n"; return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n'; return 1;
}
