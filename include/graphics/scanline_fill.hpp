#pragma once

#include "graphics/canvas.hpp"
#include "graphics/types.hpp"

#include <cstddef>

namespace graphics {

// 扫描线种子填充（4-连通区域填充）。
// 从 seed 出发，把与 seed 原色相同、四连通相连的像素区域改为 fill 颜色。
// seed 越界或种子颜色等于填充色时返回 0，不修改画布。
// 返回被改写的像素数。
std::size_t scanlineFill(Canvas& canvas, Point seed, Color fill);

} // namespace graphics