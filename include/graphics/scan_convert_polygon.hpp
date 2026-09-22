#pragma once

#include "graphics/types.hpp"
#include "graphics/scan_span.hpp"
#include <cstddef>
#include <vector>

namespace graphics {

inline constexpr std::size_t kMaxPolygonScanRows = 100'000;
inline constexpr std::size_t kMaxPolygonFillSpans = 1'000'000;
inline constexpr std::size_t kMaxPolygonFillPixels = 16'000'000;

// ET/AET scan conversion of a validated simple (convex or concave) polygon.
// Scan integer pixel centers, one horizontal row at a time, increasing y.
// Ignore horizontal edges; activate other edges for yMin <= y < yMax.
// Pair x intersections using even-odd parity; fill xLeft <= x < xRight,
// i.e. integer runs [ceil(xLeft), ceil(xRight)). No floating-point drift.
// Return nonempty spans in row/x order, restricted to bounds. The input
// geometry is never clamped/discarded merely because it is outside bounds.
// Window, Canvas, color, outline pixels and stroke style are not inputs.
// Throws invalid_argument for bad geometry/bounds, length_error for limits.
// Empty bounds produce no spans; reversed bounds are invalid.
std::vector<ScanSpan> scanConvertPolygon(const std::vector<Point>& vertices,
                                        RasterBounds bounds);

} // namespace graphics
