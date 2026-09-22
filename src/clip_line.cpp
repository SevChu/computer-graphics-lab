#include "graphics/clip_line.hpp"

#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

namespace graphics {
namespace {

constexpr int kLeft   = 1; // x < xMin
constexpr int kRight  = 2; // x > xMax
constexpr int kTop    = 4; // y < yMin
constexpr int kBottom = 8; // y > yMax

bool finite(PointD point) {
    return std::isfinite(point.x) && std::isfinite(point.y);
}

int regionCode(PointD point, const RectD& rect) {
    int code = 0;
    if (point.x < rect.xMin) code |= kLeft;
    if (point.x > rect.xMax) code |= kRight;
    if (point.y < rect.yMin) code |= kTop;
    if (point.y > rect.yMax) code |= kBottom;
    return code;
}

[[noreturn]] void reject(std::string message) {
    throw std::invalid_argument(std::move(message));
}

void validateSegment(SegmentD segment, const char* what) {
    if (!finite(segment.start) || !finite(segment.end)) {
        reject(std::string(what) + "坐标包含非有限值。");
    }
}

} // namespace

std::optional<SegmentD> clipLineCohenSutherland(SegmentD segment, RectD rect) {
    if (!std::isfinite(rect.xMin) || !std::isfinite(rect.yMin)
        || !std::isfinite(rect.xMax) || !std::isfinite(rect.yMax)) {
        reject("裁剪窗口坐标包含非有限值。");
    }
    if (rect.xMin > rect.xMax || rect.yMin > rect.yMax) {
        reject("裁剪窗口的左边界不能大于右边界，上边界不能大于下边界。");
    }
    validateSegment(segment, "线段");

    PointD a = segment.start;
    PointD b = segment.end;
    int codeA = regionCode(a, rect);
    int codeB = regionCode(b, rect);

    for (;;) {
        if ((codeA | codeB) == 0) {
            // Both endpoints inside (possibly on the boundary): accept.
            return SegmentD{a, b};
        }
        if ((codeA & codeB) != 0) {
            // Both endpoints share an outside region: reject outright.
            return std::nullopt;
        }

        // Clip the endpoint that lies outside; the boundary chosen is one
        // the endpoint has crossed. A bit set implies the coordinate used
        // in the intersection formula differs from the boundary value, so
        // the divisor is never zero here.
        const int code = codeA != 0 ? codeA : codeB;
        PointD clipped{};
        if (code & kTop) {
            clipped.y = rect.yMin;
            clipped.x = a.x + (b.x - a.x) * (rect.yMin - a.y) / (b.y - a.y);
        } else if (code & kBottom) {
            clipped.y = rect.yMax;
            clipped.x = a.x + (b.x - a.x) * (rect.yMax - a.y) / (b.y - a.y);
        } else if (code & kRight) {
            clipped.x = rect.xMax;
            clipped.y = a.y + (b.y - a.y) * (rect.xMax - a.x) / (b.x - a.x);
        } else { // kLeft
            clipped.x = rect.xMin;
            clipped.y = a.y + (b.y - a.y) * (rect.xMin - a.x) / (b.x - a.x);
        }

        if (code == codeA) {
            a = clipped;
            codeA = regionCode(a, rect);
        } else {
            b = clipped;
            codeB = regionCode(b, rect);
        }
    }
}

std::optional<SegmentD> clipLineConvexPolygon(SegmentD segment,
                                              const std::vector<PointD>& window) {
    if (window.size() < 3) {
        reject("凸多边形窗口至少需要 3 个顶点。");
    }
    for (const auto vertex : window) {
        if (!finite(vertex)) reject("凸多边形窗口坐标包含非有限值。");
    }
    validateSegment(segment, "线段");

    // Signed double area decides the winding order, which decides the
    // inward normal direction for every edge at once.
    double doubleArea = 0.0;
    for (std::size_t i = 0; i < window.size(); ++i) {
        const auto p = window[i];
        const auto q = window[(i + 1) % window.size()];
        doubleArea += p.x * q.y - q.x * p.y;
    }
    if (doubleArea == 0.0) {
        reject("凸多边形窗口退化（顶点共线或重合）。");
    }
    // In this y-downward canvas coordinate system a positive signed area
    // is the visual clockwise order; the inward normal is (-ey, ex).
    // A negative signed area flips every normal to (ey, -ex).
    const bool ccwMath = doubleArea > 0.0;

    // Convexity and repeated-vertex checks. Adjacent collinear edges are
    // accepted; any sign change in consecutive edge crosses is concave.
    int turnSign = 0;
    for (std::size_t i = 0; i < window.size(); ++i) {
        const auto prev = window[i];
        const auto curr = window[(i + 1) % window.size()];
        const auto next = window[(i + 2) % window.size()];
        const double ex1 = curr.x - prev.x, ey1 = curr.y - prev.y;
        const double ex2 = next.x - curr.x, ey2 = next.y - curr.y;
        if (ex1 == 0.0 && ey1 == 0.0) {
            reject("凸多边形窗口存在相邻重复顶点。");
        }
        const double cross = ex1 * ey2 - ey1 * ex2;
        if (cross != 0.0) {
            const int sign = cross > 0.0 ? 1 : -1;
            if (turnSign == 0) {
                turnSign = sign;
            } else if (sign != turnSign) {
                reject("裁剪窗口必须是凸多边形。");
            }
        }
    }
    if (turnSign == 0) {
        reject("凸多边形窗口退化（顶点共线）。");
    }

    // Cyrus-Beck: keep the parameter interval t in [tEnter, tLeave] that
    // satisfies every edge half-plane n . (P(t) - V) >= 0, where the
    // inward normal n makes the polygon interior the non-negative side.
    double tEnter = 0.0;
    double tLeave = 1.0;
    const double dx = segment.end.x - segment.start.x;
    const double dy = segment.end.y - segment.start.y;
    for (std::size_t i = 0; i < window.size(); ++i) {
        const auto vertex = window[i];
        const auto next = window[(i + 1) % window.size()];
        const double ex = next.x - vertex.x, ey = next.y - vertex.y;
        const double nx = ccwMath ? -ey : ey;
        const double ny = ccwMath ? ex : -ex;
        const double denom = nx * dx + ny * dy;
        const double numer = nx * (segment.start.x - vertex.x)
                           + ny * (segment.start.y - vertex.y);
        if (denom == 0.0) {
            // Parallel to this edge: inside (numer >= 0) or fully outside.
            if (numer < 0.0) return std::nullopt;
            continue;
        }
        const double t = -numer / denom;
        if (denom > 0.0) {
            // f goes from negative to non-negative: entering, lower bound.
            if (t > tEnter) tEnter = t;
        } else {
            // f goes from non-negative to negative: leaving, upper bound.
            if (t < tLeave) tLeave = t;
        }
        if (tEnter > tLeave) return std::nullopt;
    }

    SegmentD result;
    result.start.x = segment.start.x + tEnter * dx;
    result.start.y = segment.start.y + tEnter * dy;
    result.end.x   = segment.start.x + tLeave * dx;
    result.end.y   = segment.start.y + tLeave * dy;
    return result;
}

} // namespace graphics
