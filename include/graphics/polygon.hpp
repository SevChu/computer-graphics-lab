#pragma once

#include "graphics/types.hpp"
#include <cstddef>
#include <vector>

namespace graphics {

inline constexpr std::size_t kMaxPolygonVertices = 128;
inline constexpr std::size_t kMaxPolygonOutlinePixels = 100'000;

struct FillStyle {
    bool enabled = true;
    Color color{180, 210, 250};
};

// Ordered vertices, with an implicit last -> first edge. Do not repeat the
// first vertex at the end. A polygon is one object, not separate saved lines.
struct Polygon {
    std::vector<Point> vertices;
    StrokeStyle stroke{};
    FillStyle fill{};
};

// Accepts both convex and concave simple polygons. Nonadjacent edges may not
// cross or touch. Adjacent edges may share only their common endpoint.
// Forward collinear vertices are allowed; backtracking/overlap is rejected.
// closed=false validates an unfinished open chain (including 0, 1 or 2 points).
// Throws invalid_argument for invalid geometry, length_error for vertex limit.
void validatePolygonPath(const std::vector<Point>& vertices, bool closed = true);

// Reuses Bresenham for each edge. Closed output omits the duplicate final
// start pixel; pass closed=true to rasterizeStroke. Open output includes its
// final endpoint. Geometry is validated before generating any pixels.
// Throws length_error if an edge or the entire outline exceeds its limit.
std::vector<Point> rasterizePolygonPath(const std::vector<Point>& vertices,
                                        bool closed = true);

} // namespace graphics
