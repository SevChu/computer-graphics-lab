#include "graphics/rasterize_line.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <stdexcept>

namespace graphics {

std::vector<Point> rasterizeLine(Point start, Point end) {
    // Difference and doubled error calculations must be wider than Point's int.
    static_assert(std::numeric_limits<int>::digits <= 31,
                  "This implementation requires an int of at most 32 bits.");
    using Wide = std::int64_t;
    Wide x0 = start.x;
    Wide y0 = start.y;
    Wide x1 = end.x;
    Wide y1 = end.y;

    // 1. A steep line becomes a shallow line by exchanging the two axes.
    const bool steep = std::abs(y1 - y0) > std::abs(x1 - x0);
    if (steep) {
        std::swap(x0, y0);
        std::swap(x1, y1);
    }

    // 2. Canonical left-to-right computation makes tie choices independent
    //    of which endpoint the user supplied first.
    const bool reversed = x0 > x1;
    if (reversed) {
        std::swap(x0, x1);
        std::swap(y0, y1);
    }

    const Wide dx = x1 - x0;
    const Wide dy = std::abs(y1 - y0);
    const Wide count = dx + 1;
    if (count > static_cast<Wide>(kMaxLinePixels)) {
        throw std::length_error("Line exceeds the pixel generation limit.");
    }

    std::vector<Point> pixels;
    pixels.reserve(static_cast<std::size_t>(count));

    // 3. Same error rule for rising and falling lines; only the y step differs.
    const Wide yStep = y1 > y0 ? 1 : (y1 < y0 ? -1 : 0);
    Wide y = y0;
    Wide decision = 2 * dy - dx;
    for (Wide x = x0; x <= x1; ++x) {
        // 4. Undo the axis swap while emitting pixels in original coordinates.
        const Point pixel = steep
            ? Point{static_cast<int>(y), static_cast<int>(x)}
            : Point{static_cast<int>(x), static_cast<int>(y)};
        pixels.push_back(pixel);

        if (x == x1) {
            break; // Includes the coincident-endpoint case; no extra step.
        }
        // Tie convention: decision == 0 advances in the canonical y direction.
        if (decision >= 0) {
            y += yStep;
            decision += 2 * (dy - dx);
        } else {
            decision += 2 * dy;
        }
    }

    // Preserve the caller's requested traversal order without changing pixels.
    if (reversed) {
        std::reverse(pixels.begin(), pixels.end());
    }
    return pixels;
}

} // namespace graphics
