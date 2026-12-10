#pragma once
#include <cstddef>
namespace congregation::native {
// One bounded page plus both navigation commands, regardless of catalog size.
inline constexpr std::size_t measurement_scale_page_size=4;
inline constexpr std::size_t measurement_scale_dynamic_capacity=measurement_scale_page_size+2;
}
