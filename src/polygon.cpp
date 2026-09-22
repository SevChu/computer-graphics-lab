#include "graphics/polygon.hpp"
#include "graphics/rasterize_line.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>

namespace graphics {
namespace {

static_assert(sizeof(int) <= 4, "Polygon predicates require at most 32-bit int coordinates.");

bool same(Point a, Point b) { return a.x == b.x && a.y == b.y; }

std::uint64_t magnitude(std::int64_t value) {
    return static_cast<std::uint64_t>(value < 0 ? -value : value);
}

// Exact sign of (b-a) x (c-a), including the entire 32-bit int range.
// Each product fits uint64_t, but their signed difference might not fit int64_t.
// Compare signed magnitudes instead of subtracting the products or using floats.
int orientation(Point a, Point b, Point c) {
    const auto bx = std::int64_t(b.x) - a.x, by = std::int64_t(b.y) - a.y;
    const auto cx = std::int64_t(c.x) - a.x, cy = std::int64_t(c.y) - a.y;
    const auto p = magnitude(bx) * magnitude(cy);
    const auto q = magnitude(by) * magnitude(cx);
    const int ps = p == 0 ? 0 : ((bx < 0) != (cy < 0) ? -1 : 1);
    const int qs = q == 0 ? 0 : ((by < 0) != (cx < 0) ? -1 : 1);
    if (ps != qs) return ps > qs ? 1 : -1;
    if (p == q) return 0;
    return (p > q ? 1 : -1) * ps;
}

bool onSegment(Point a, Point b, Point p) {
    return orientation(a, b, p) == 0
        && p.x >= std::min(a.x, b.x) && p.x <= std::max(a.x, b.x)
        && p.y >= std::min(a.y, b.y) && p.y <= std::max(a.y, b.y);
}

bool intersects(Point a, Point b, Point c, Point d) {
    const int abc = orientation(a, b, c), abd = orientation(a, b, d);
    const int cda = orientation(c, d, a), cdb = orientation(c, d, b);
    if (abc == 0 && onSegment(a, b, c)) return true;
    if (abd == 0 && onSegment(a, b, d)) return true;
    if (cda == 0 && onSegment(c, d, a)) return true;
    if (cdb == 0 && onSegment(c, d, b)) return true;
    return abc * abd < 0 && cda * cdb < 0;
}

} // namespace

void validatePolygonPath(const std::vector<Point>& v, bool closed) {
    if (v.size() > kMaxPolygonVertices)
        throw std::length_error("多边形最多允许128个顶点。");
    if (closed && v.size() < 3)
        throw std::invalid_argument("闭合多边形至少需要3个不同顶点。");
    for (std::size_t i = 0; i < v.size(); ++i)
        for (std::size_t j = i + 1; j < v.size(); ++j)
            if (same(v[i], v[j]))
                throw std::invalid_argument("顶点不能重复；闭合请按 Enter，无需再次输入起点。");

    if (closed) {
        bool noncollinear = false;
        for (std::size_t i = 2; i < v.size(); ++i)
            noncollinear = noncollinear || orientation(v[0], v[1], v[i]) != 0;
        if (!noncollinear)
            throw std::invalid_argument("所有顶点共线，不能形成有内部区域的多边形。");
    }
    const std::size_t edges = v.empty() ? 0 : (closed ? v.size() : v.size() - 1);
    for (std::size_t i = 0; i < edges; ++i) {
        for (std::size_t j = i + 1; j < edges; ++j) {
            const bool consecutive = j == i + 1;
            const bool seam = closed && i == 0 && j == edges - 1;
            if (consecutive || seam) {
                const Point a = consecutive ? v[i] : v[1];
                const Point shared = consecutive ? v[j] : v[0];
                const Point b = consecutive ? v[(j + 1) % v.size()] : v.back();
                if (onSegment(a, shared, b) || onSegment(shared, b, a))
                    throw std::invalid_argument("相邻边不能折返重叠。");
            } else if (intersects(v[i], v[(i + 1) % v.size()],
                                  v[j], v[(j + 1) % v.size()])) {
                throw std::invalid_argument("非相邻边不能相交、接触或重叠。");
            }
        }
    }
}

std::vector<Point> rasterizePolygonPath(const std::vector<Point>& v, bool closed) {
    validatePolygonPath(v, closed);
    if (v.empty()) return {};
    const std::size_t edges = closed ? v.size() : v.size() - 1;
    std::uint64_t count = closed ? 0 : 1;
    for (std::size_t i = 0; i < edges; ++i) {
        const Point a = v[i], b = v[(i + 1) % v.size()];
        const auto steps = std::max(magnitude(std::int64_t(b.x) - a.x),
                                    magnitude(std::int64_t(b.y) - a.y));
        if (steps + 1 > kMaxLinePixels)
            throw std::length_error("多边形的一条边超过直线像素数量上限。");
        count += steps;
        if (count > kMaxPolygonOutlinePixels)
            throw std::length_error("多边形轮廓超过100000个像素。");
    }
    std::vector<Point> result;
    result.reserve(static_cast<std::size_t>(count));
    for (std::size_t i = 0; i < edges; ++i) {
        const auto edge = rasterizeLine(v[i], v[(i + 1) % v.size()]);
        // The next edge supplies the common vertex exactly once.
        result.insert(result.end(), edge.begin(), edge.end() - 1);
    }
    if (!closed) result.push_back(v.back());
    return result;
}

} // namespace graphics
