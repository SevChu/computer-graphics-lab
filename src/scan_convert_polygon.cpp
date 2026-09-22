#include "graphics/scan_convert_polygon.hpp"
#include "graphics/polygon.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>

namespace graphics {
namespace {

// x = whole + remainder/denominator, with 0 <= remainder < denominator.
// The integer quotient/remainder is an exact representation of x, rather
// than repeatedly adding a rounded floating-point inverse slope.
struct ActiveEdge {
    int startY;
    int endY;
    std::int64_t whole;
    std::uint64_t remainder;
    std::uint64_t denominator;
    std::int64_t stepWhole;
    std::uint64_t stepRemainder;

    void nextRow() {
        whole += stepWhole;
        remainder += stepRemainder;
        if (remainder >= denominator) {
            remainder -= denominator;
            ++whole;
        }
    }
    std::int64_t ceilingX() const { return whole + (remainder != 0); }
};

ActiveEdge makeEdge(Point low, Point high, int startY, int endY) {
    const auto dx = std::int64_t(high.x) - low.x;
    const auto dy = static_cast<std::uint64_t>(std::int64_t(high.y) - low.y);
    const auto offset = static_cast<std::uint64_t>(std::int64_t(startY) - low.y);
    const auto absDx = static_cast<std::uint64_t>(dx < 0 ? -dx : dx);

    // Both factors are at most UINT32_MAX; multiplication fits uint64_t.
    // Initialize directly at the first visible scanline, even for huge
    // polygons: never walk through billions of off-screen rows first.
    const auto product = absDx * offset;
    auto whole = std::int64_t(low.x);
    auto rem = product % dy;
    if (dx >= 0) {
        whole += static_cast<std::int64_t>(product / dy);
    } else {
        whole -= static_cast<std::int64_t>(product / dy) + (rem != 0);
        if (rem != 0) rem = dy - rem;
    }

    // Floor division also makes negative inverse slopes increment correctly.
    auto stepWhole = dx / static_cast<std::int64_t>(dy);
    auto stepRem = dx % static_cast<std::int64_t>(dy);
    if (stepRem < 0) { --stepWhole; stepRem += static_cast<std::int64_t>(dy); }
    return {startY, endY, whole, rem, dy, stepWhole, static_cast<std::uint64_t>(stepRem)};
}

bool leftOf(const ActiveEdge& a, const ActiveEdge& b) {
    if (a.whole != b.whole) return a.whole < b.whole;
    // Products fit uint64_t because dy <= UINT32_MAX and rem < dy.
    return a.remainder * b.denominator < b.remainder * a.denominator;
}

} // namespace

std::vector<ScanSpan> scanConvertPolygon(const std::vector<Point>& vertices,
                                        RasterBounds bounds) {
    validatePolygonPath(vertices);
    if (bounds.xBegin > bounds.xEnd || bounds.yBegin > bounds.yEnd)
        throw std::invalid_argument("扫描输出范围的起点不能大于终点。");
    if (bounds.xBegin == bounds.xEnd || bounds.yBegin == bounds.yEnd) return {};

    // ET: each edge is scheduled for the row at which it first becomes active.
    std::vector<ActiveEdge> edgeTable;
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        Point low = vertices[i], high = vertices[(i + 1) % vertices.size()];
        if (low.y == high.y) continue; // horizontal edges do not change parity
        if (low.y > high.y) std::swap(low, high);
        const int startY = std::max(low.y, bounds.yBegin);
        const int endY = std::min(high.y, bounds.yEnd);
        if (startY < endY) edgeTable.push_back(makeEdge(low, high, startY, endY));
    }
    if (edgeTable.empty()) return {};
    std::sort(edgeTable.begin(), edgeTable.end(), [](const ActiveEdge& a, const ActiveEdge& b) {
        return a.startY < b.startY;
    });
    const int firstY = edgeTable.front().startY;
    int endY = firstY;
    for (const auto& edge : edgeTable) endY = std::max(endY, edge.endY);
    if (std::int64_t(endY) - firstY > static_cast<std::int64_t>(kMaxPolygonScanRows))
        throw std::length_error("多边形扫描行数超过100000行。");

    std::vector<ScanSpan> spans;
    std::vector<ActiveEdge> active;
    active.reserve(edgeTable.size());
    std::size_t nextEdge = 0, filledPixels = 0;
    for (int y = firstY; y < endY; ++y) {
        // AET: remove expired edges, add new edges, then order intersections.
        active.erase(std::remove_if(active.begin(), active.end(), [y](const ActiveEdge& edge) {
            return edge.endY <= y;
        }), active.end());
        while (nextEdge < edgeTable.size() && edgeTable[nextEdge].startY == y)
            active.push_back(edgeTable[nextEdge++]);
        std::sort(active.begin(), active.end(), leftOf);
        if (active.size() % 2 != 0)
            throw std::logic_error("扫描线交点数异常，不能完成多边形填充。");

        for (std::size_t i = 0; i < active.size(); i += 2) {
            const auto begin = std::max<std::int64_t>(bounds.xBegin, active[i].ceilingX());
            const auto end = std::min<std::int64_t>(bounds.xEnd, active[i + 1].ceilingX());
            if (begin >= end) continue;
            const auto count = static_cast<std::uint64_t>(end - begin);
            if (count > kMaxPolygonFillPixels - filledPixels || spans.size() == kMaxPolygonFillSpans)
                throw std::length_error("多边形填充像素或区间数量超过上限。");
            filledPixels += static_cast<std::size_t>(count);
            spans.push_back({y, static_cast<int>(begin), static_cast<int>(end)});
        }
        for (auto& edge : active) edge.nextRow();
    }
    return spans;
}

} // namespace graphics
