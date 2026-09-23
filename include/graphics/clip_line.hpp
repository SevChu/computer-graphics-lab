#pragma once

#include <optional>
#include <vector>

namespace graphics {

// Floating-point geometry for the clipping tasks (lab 2 task 3).
// Canvas coordinates remain y-downward. Intersections are usually not
// integer-valued, so callers must convert to integer pixels only after
// clipping completes; rounding every intermediate step would drift.
struct PointD {
    double x = 0.0;
    double y = 0.0;
};

struct SegmentD {
    PointD start{};
    PointD end{};
};

// Axis-aligned clipping rectangle, xMin <= xMax and yMin <= yMax.
// Zero-width or zero-height windows are allowed and degenerate naturally.
struct RectD {
    double xMin = 0.0;
    double yMin = 0.0;
    double xMax = 0.0;
    double yMax = 0.0;
};

// Cohen-Sutherland clipping of a line segment against an axis-aligned
// rectangle. Region codes classify each endpoint (left/right/top/bottom);
// both codes zero accepts, a nonzero AND rejects, otherwise intersect the
// segment with one boundary and continue. Window boundaries count as
// inside (endpoints on the border are kept), horizontal/vertical segments
// and coincident endpoints are handled without division by zero.
// Uses extended precision internally and validates computed values before output.
// Returns nullopt when the segment is fully outside.
// Throws std::invalid_argument for non-finite coordinates or a reversed
// window (xMin > xMax or yMin > yMax) so illegal input is distinguishable
// from a fully-invisible result. Numerical overflow or failure to converge
// also throws invalid_argument instead of masquerading as invisibility.
std::optional<SegmentD> clipLineCohenSutherland(SegmentD segment, RectD rect);

// Challenge task: Cyrus-Beck clipping against an arbitrary convex polygon
// window. Each edge contributes an inward-facing half-plane constraint
// n . (P - V) >= 0; the surviving parameter interval is the intersection
// of all edge intervals with [0, 1]. Works with either winding order;
// adjacent collinear vertices are allowed, coincident ones are not.
// Same boundary/visibility semantics as the rectangle variant.
// Throws std::invalid_argument for non-finite coordinates, fewer than 3
// vertices, repeated vertices, or a degenerate/non-convex/self-intersecting
// window. Numerical overflow also throws invalid_argument.
std::optional<SegmentD> clipLineConvexPolygon(SegmentD segment,
                                              const std::vector<PointD>& window);

} // namespace graphics
