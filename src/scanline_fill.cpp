#include "graphics/scanline_fill.hpp"

#include <vector>

namespace graphics {
namespace {

bool sameColor(Color a, Color b) {
    return a.red == b.red && a.green == b.green && a.blue == b.blue;
}

} // namespace

std::size_t scanlineFill(Canvas& canvas, Point seed, Color fill) {
    const int width = canvas.width();
    const int height = canvas.height();
    if (seed.x < 0 || seed.y < 0 || seed.x >= width || seed.y >= height) return 0;

    const Color target = canvas.getPixel(seed);
    if (sameColor(target, fill)) return 0;

    // 显式栈保存“某一行上尚未填充的一个种子像素”；避免递归深度问题。
    std::vector<Point> stack;
    stack.push_back(seed);

    std::size_t filled = 0;
    while (!stack.empty()) {
        const Point pending = stack.back();
        stack.pop_back();
        const int y = pending.y;

        // 该种子可能已被同行的另一个种子覆盖，先检查。
        if (!sameColor(canvas.getPixel(pending), target)) continue;

        // 在该行内向左、右扩展，直到越界或不再是目标色。
        int xl = pending.x;
        while (xl > 0 && sameColor(canvas.getPixel(Point{xl - 1, y}), target)) --xl;
        int xr = pending.x;
        while (xr + 1 < width && sameColor(canvas.getPixel(Point{xr + 1, y}), target)) ++xr;

        // 填充这段扫描线。
        for (int x = xl; x <= xr; ++x) {
            canvas.setPixel(Point{x, y}, fill);
            ++filled;
        }

        // 检查上、下两行，只在与当前区间相接的连续段压入一个种子。
        for (int dy = -1; dy <= 1; dy += 2) {
            const int ny = y + dy;
            if (ny < 0 || ny >= height) continue;
            int i = xl;
            while (i <= xr) {
                while (i <= xr && !sameColor(canvas.getPixel(Point{i, ny}), target)) ++i;
                if (i > xr) break;
                stack.push_back(Point{i, ny});
                while (i <= xr && sameColor(canvas.getPixel(Point{i, ny}), target)) ++i;
            }
        }
    }

    return filled;
}

} // namespace graphics