#include "graphics/scanline_fill.hpp"

#include <stdexcept>
#include <vector>

namespace graphics {
namespace {
bool sameColor(Color a, Color b) {
    return a.red == b.red && a.green == b.green && a.blue == b.blue;
}
} // namespace

std::size_t scanlineFill(Canvas& canvas, Point seed, Color fill, FillConstraints constraints) {
    const int width = canvas.width(), height = canvas.height();
    if (constraints.boundary && (constraints.boundary->width() != width
        || constraints.boundary->height() != height))
        throw std::invalid_argument("填充边界尺寸与画布不一致。");
    if (seed.x < 0 || seed.y < 0 || seed.x >= width || seed.y >= height) return 0;
    const Color target = canvas.getPixel(seed);
    const auto index = [width](Point p) { return static_cast<std::size_t>(p.y) * width + p.x; };
    const auto blocked = [&](Point p) {
        return constraints.boundary && constraints.boundary->pixels()[index(p)] == 0;
    };
    if (blocked(seed) || sameColor(target, fill)) return 0;

    // Discover all scanline spans before writing: an open region never leaves
    // a partial fill behind. A separate visited map also preserves boundaries
    // when the fill color happens to match the visible outline color.
    std::vector<unsigned char> visited(canvas.pixels().size(), 0);
    const auto available = [&](Point p) {
        return !visited[index(p)] && !blocked(p) && sameColor(canvas.getPixel(p), target);
    };
    std::vector<Point> stack{seed};
    std::vector<ScanSpan> spans;
    while (!stack.empty()) {
        const Point pending = stack.back(); stack.pop_back();
        if (!available(pending)) continue;
        const int y = pending.y;
        int left = pending.x, right = pending.x;
        while (left > 0 && available({left - 1, y})) --left;
        while (right + 1 < width && available({right + 1, y})) ++right;
        if (constraints.enclosedOnly && (left == 0 || right == width - 1 || y == 0 || y == height - 1))
            throw std::invalid_argument("区域未闭合或与画布外部相通，请点击封闭区域内部。");
        spans.push_back({y, left, right + 1});
        for (int x = left; x <= right; ++x) visited[index({x, y})] = 1;
        for (int dy : {-1, 1}) {
            const int nextY = y + dy;
            if (nextY < 0 || nextY >= height) continue;
            int x = left;
            while (x <= right) {
                while (x <= right && !available({x, nextY})) ++x;
                if (x > right) break;
                stack.push_back({x, nextY});
                while (x <= right && available({x, nextY})) ++x;
            }
        }
    }
    std::size_t filled = 0;
    for (auto span : spans) filled += canvas.fillSpan(span, fill);
    return filled;
}
} // namespace graphics
