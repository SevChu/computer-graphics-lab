#include "graphics/rasterize_line.hpp"
#include "../src/console_encoding.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

using graphics::Point;
using Wide = std::int64_t;

namespace {

bool same(Point a, Point b) {
    return a.x == b.x && a.y == b.y;
}

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void verify(Point start, Point end) {
    const auto pixels = graphics::rasterizeLine(start, end);
    const auto backwards = graphics::rasterizeLine(end, start);
    const Wide dx = std::abs(Wide(end.x) - start.x);
    const Wide dy = std::abs(Wide(end.y) - start.y);
    require(pixels.size() == static_cast<std::size_t>(std::max(dx, dy) + 1), "pixel count");
    require(same(pixels.front(), start) && same(pixels.back(), end), "endpoints");
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        require(same(pixels[i], backwards[pixels.size() - 1 - i]), "reversal symmetry");
        if (i > 0) {
            const Wide stepX = std::abs(Wide(pixels[i].x) - pixels[i - 1].x);
            const Wide stepY = std::abs(Wide(pixels[i].y) - pixels[i - 1].y);
            require(std::max(stepX, stepY) == 1, "continuity and no duplicate neighbors");
        }
    }

    // Independent oracle: evaluate the exact rational line equation at each
    // major-axis coordinate and round displacement, with halves rounded up.
    // No Bresenham decision recurrence is used here.
    if (dx == 0 && dy == 0) return;
    const bool steep = dy > dx;
    const auto major = [steep](Point p) -> Wide { return steep ? p.y : p.x; };
    const auto minor = [steep](Point p) -> Wide { return steep ? p.x : p.y; };
    const Point first = major(start) < major(end) ? start : end;
    const Point last = major(start) < major(end) ? end : start;
    const Wide span = major(last) - major(first);
    const Wide minorSpan = std::abs(minor(last) - minor(first));
    const Wide sign = minor(last) >= minor(first) ? 1 : -1;
    for (Point p : pixels) {
        const Wide offset = major(p) - major(first);
        const Wide rounded = (2 * offset * minorSpan + span) / (2 * span);
        require(minor(p) == minor(first) + sign * rounded, "nearest pixel and tie convention");
    }
}

void requireTooLong(Point start, Point end) {
    try {
        (void)graphics::rasterizeLine(start, end);
    } catch (const std::length_error&) {
        return;
    }
    throw std::runtime_error("expected pixel-limit rejection");
}

} // namespace

int main() {
    ConsoleEncoding consoleEncoding;
    try {
        std::size_t cases = 0;
        for (int x0 = -4; x0 <= 4; ++x0)
            for (int y0 = -4; y0 <= 4; ++y0)
                for (int x1 = -4; x1 <= 4; ++x1)
                    for (int y1 = -4; y1 <= 4; ++y1) {
                        verify({x0, y0}, {x1, y1});
                        ++cases;
                    }

        const int lo = std::numeric_limits<int>::min();
        const int hi = std::numeric_limits<int>::max();
        verify({hi - 8, hi - 3}, {hi, hi});
        verify({hi, hi}, {hi - 3, hi - 8});
        verify({lo, lo}, {lo + 8, lo + 3});
        verify({lo + 3, lo + 8}, {lo, lo});
        verify({hi, lo}, {hi - 4, lo + 8});
        verify({lo, hi}, {lo, hi});

        const auto example = graphics::rasterizeLine({2, 3}, {10, 6});
        const Point expected[] = {{2,3},{3,3},{4,4},{5,4},{6,5},{7,5},{8,5},{9,6},{10,6}};
        require(example.size() == 9, "example length");
        for (std::size_t i = 0; i < example.size(); ++i)
            require(same(example[i], expected[i]), "worked example");

        const int limit = static_cast<int>(graphics::kMaxLinePixels);
        verify({0, 0}, {limit - 1, 37});
        requireTooLong({0, 0}, {limit, 0});
        requireTooLong({0, 0}, {0, -limit});
        requireTooLong({lo, 0}, {hi, 0});
        requireTooLong({0, hi}, {0, lo});
        std::cout << "测试通过：" << cases
                  << " 组端点组合，以及整数边界、讲解示例和像素数量限制。\n";
    } catch (const std::exception& error) {
        std::cerr << "测试失败，检查项：" << error.what() << '\n';
        return 1;
    }
}
