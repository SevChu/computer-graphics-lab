#pragma once

#include "graphics/types.hpp"

#include <cstddef>
#include <vector>

namespace graphics {

// A resource limit for this teaching program, not a canvas coordinate limit.
inline constexpr std::size_t kMaxLinePixels = 100'000;

// Rasterize a one-pixel-wide solid line, including both endpoints.
// Pixels follow the caller's start-to-end order. Reversing the endpoints
// reverses exactly the same sequence. Coincident endpoints yield one pixel.
// Throws std::length_error before allocation if kMaxLinePixels is exceeded.
// No input, display, color, clipping, or window-library dependencies.
std::vector<Point> rasterizeLine(Point start, Point end);

} // namespace graphics
