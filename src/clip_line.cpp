#include "graphics/clip_line.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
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

// Use extended precision where available (80-bit on MinGW / Intel macOS).
// Apple Silicon long double has the same range as double, so large rectangle
// intersections also use exact power-of-two scaling below.
struct WidePoint { long double x, y; };

long double checked(long double value) {
    if (!std::isfinite(value)) throw std::invalid_argument("裁剪数值超出计算范围。");
    return value;
}

// Compensate the rounding of each product before subtracting. This avoids
// losing small intersections when both endpoint coordinates have a large offset.
long double cross(long double ax, long double ay, long double bx, long double by) {
    const auto p = checked(ax * by), q = checked(bx * ay);
    return checked((p - q) + (std::fma(ax, by, -p) - std::fma(bx, ay, -q)));
}

PointD narrow(WidePoint point) {
    constexpr long double limit = std::numeric_limits<double>::max();
    if (!std::isfinite(point.x) || !std::isfinite(point.y)
        || point.x < -limit || point.x > limit || point.y < -limit || point.y > limit)
        throw std::invalid_argument("裁剪结果超出浮点坐标范围。");
    PointD result{static_cast<double>(point.x), static_cast<double>(point.y)};
    if (!finite(result)) throw std::invalid_argument("裁剪结果不是有限坐标。");
    return result;
}

int regionCode(WidePoint point, const RectD& rect) {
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

    WidePoint a{segment.start.x, segment.start.y};
    WidePoint b{segment.end.x, segment.end.y};
    int codeA = regionCode(a, rect);
    int codeB = regionCode(b, rect);

    for (int iteration = 0; iteration < 16; ++iteration) {
        if ((codeA | codeB) == 0) {
            // Both endpoints inside (possibly on the boundary): accept.
            return SegmentD{narrow(a), narrow(b)};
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
        WidePoint clipped{};
        // Use the line determinant form. Adding a tiny offset to a huge
        // endpoint can erase the boundary coordinate, especially in reverse.
        const auto magnitude = std::max({std::fabs(a.x), std::fabs(a.y),
            std::fabs(b.x), std::fabs(b.y), std::fabs(static_cast<long double>(rect.xMin)),
            std::fabs(static_cast<long double>(rect.xMax)),
            std::fabs(static_cast<long double>(rect.yMin)),
            std::fabs(static_cast<long double>(rect.yMax))});
        const int shift = magnitude == 0 ? 0 : std::max(0, std::ilogb(magnitude)
            - (std::numeric_limits<long double>::max_exponent / 2 - 4));
        const WidePoint scaledA{std::scalbn(a.x, -shift), std::scalbn(a.y, -shift)};
        const WidePoint scaledB{std::scalbn(b.x, -shift), std::scalbn(b.y, -shift)};
        const auto dx = scaledB.x - scaledA.x, dy = scaledB.y - scaledA.y;
        const auto determinant = cross(scaledA.x, scaledA.y, scaledB.x, scaledB.y);
        const auto atY = [&](long double y) {
            return std::scalbn((determinant + dx * std::scalbn(y, -shift)) / dy, shift);
        };
        const auto atX = [&](long double x) {
            return std::scalbn((dy * std::scalbn(x, -shift) - determinant) / dx, shift);
        };
        if (code & kTop) {
            clipped.y = rect.yMin;
            clipped.x = atY(rect.yMin);
        } else if (code & kBottom) {
            clipped.y = rect.yMax;
            clipped.x = atY(rect.yMax);
        } else if (code & kRight) {
            clipped.x = rect.xMax;
            clipped.y = atX(rect.xMax);
        } else { // kLeft
            clipped.x = rect.xMin;
            clipped.y = atX(rect.xMin);
        }

        checked(clipped.x); checked(clipped.y);
        if (code == codeA) {
            a = clipped;
            codeA = regionCode(a, rect);
        } else {
            b = clipped;
            codeB = regionCode(b, rect);
        }
    }
    reject("裁剪交点无法稳定收敛。");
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

    // Translate to the first vertex before taking cross products. This
    // preserves small areas at large offsets instead of subtracting x*y terms.
    const WidePoint origin{window[0].x, window[0].y};
    std::vector<WidePoint> local;
    local.reserve(window.size());
    for (std::size_t i = 0; i < window.size(); ++i) {
        for (std::size_t j = 0; j < i; ++j) {
            if (window[i].x == window[j].x && window[i].y == window[j].y)
                reject("凸多边形窗口存在重复顶点。");
        }
        local.push_back({window[i].x - origin.x, window[i].y - origin.y});
    }
    long double doubleArea = 0;
    for (std::size_t i = 0; i < local.size(); ++i) {
        const auto p = local[i], q = local[(i + 1) % local.size()];
        doubleArea = checked(doubleArea + checked(p.x * q.y - q.x * p.y));
    }
    if (doubleArea == 0) reject("凸多边形窗口退化（顶点共线或重合）。");
    const bool ccwMath = doubleArea > 0;

    // Every edge must support the entire convex window on its inward side.
    // Local turn signs alone incorrectly admit stars and multiple windings.
    for (std::size_t i = 0; i < local.size(); ++i) {
        const auto a = local[i], b = local[(i + 1) % local.size()];
        for (const auto p : local) {
            const auto cross = checked((b.x-a.x)*(p.y-a.y) - (b.y-a.y)*(p.x-a.x));
            if (ccwMath ? cross < 0 : cross > 0)
                reject("裁剪窗口必须是无自交的凸多边形。");
        }
    }

    // Cyrus-Beck: keep the parameter interval t in [tEnter, tLeave] that
    // satisfies every edge half-plane n . (P(t) - V) >= 0, where the
    // inward normal n makes the polygon interior the non-negative side.
    long double tEnter = 0.0;
    long double tLeave = 1.0;
    const long double dx = static_cast<long double>(segment.end.x) - segment.start.x;
    const long double dy = static_cast<long double>(segment.end.y) - segment.start.y;
    for (std::size_t i = 0; i < window.size(); ++i) {
        const WidePoint vertex{window[i].x, window[i].y};
        const WidePoint next{window[(i + 1) % window.size()].x, window[(i + 1) % window.size()].y};
        const long double ex = next.x - vertex.x, ey = next.y - vertex.y;
        const long double nx = ccwMath ? -ey : ey;
        const long double ny = ccwMath ? ex : -ex;
        const long double denom = checked(nx * dx + ny * dy);
        const long double numer = checked(nx * (segment.start.x - vertex.x)
                           + ny * (segment.start.y - vertex.y));
        if (denom == 0.0) {
            // Parallel to this edge: inside (numer >= 0) or fully outside.
            if (numer < 0.0) return std::nullopt;
            continue;
        }
        const long double t = checked(-numer / denom);
        if (denom > 0.0) {
            // f goes from negative to non-negative: entering, lower bound.
            if (t > tEnter) tEnter = t;
        } else {
            // f goes from non-negative to negative: leaving, upper bound.
            if (t < tLeave) tLeave = t;
        }
        if (tEnter > tLeave) return std::nullopt;
    }

    return SegmentD{
        narrow({segment.start.x + tEnter * dx, segment.start.y + tEnter * dy}),
        narrow({segment.start.x + tLeave * dx, segment.start.y + tLeave * dy})};
}

} // namespace graphics
