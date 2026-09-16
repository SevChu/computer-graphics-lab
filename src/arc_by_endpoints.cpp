#include "graphics/arc_by_endpoints.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace graphics {
namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;
constexpr double kEps = 1e-9;

double normalizeAngle(double angle) {
    double a = std::fmod(angle, kTwoPi);
    if (a < 0.0) a += kTwoPi;
    return a;
}

// 屏幕坐标下的角度约定与 rasterize_arc.cpp 一致：
// angle = atan2(-(y - cy), x - cx)，增大方向为视觉逆时针。
double angleOf(double cx, double cy, double x, double y) {
    return std::atan2(-(y - cy), x - cx);
}

// 以浮点圆心沿角度均匀步进光栅化圆弧。
// startAngle + sweep 为行进范围；sweep 可正（逆时针）可负（顺时针），
// 绝对值不超过 2π。步长取 0.5 像素弧长，保证相邻步不留空隙。
std::vector<Point> rasterizeArcFloatCenter(double cx, double cy, double radius,
                                           double startAngle, double sweep) {
    const double arcLength = std::fabs(sweep) * radius;
    const std::size_t steps = std::max<std::size_t>(
        1, static_cast<std::size_t>(std::ceil(arcLength / 0.5)));
    if (steps + 1 > kMaxEndpointArcPixels) {
        throw std::length_error("Arc exceeds the pixel generation limit.");
    }

    std::vector<Point> pixels;
    pixels.reserve(steps + 1);
    for (std::size_t i = 0; i <= steps; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(steps);
        const double angle = startAngle + sweep * t;
        const int x = static_cast<int>(std::lround(cx + radius * std::cos(angle)));
        const int y = static_cast<int>(std::lround(cy - radius * std::sin(angle)));
        if (pixels.empty() || pixels.back().x != x || pixels.back().y != y) {
            pixels.push_back(Point{x, y});
        }
    }
    return pixels;
}

} // namespace

std::vector<Point> rasterizeArc(const ArcByEndpoints& arc) {
    if (!(arc.radius > 0.0) || !std::isfinite(arc.radius)
        || arc.radius > kMaxEndpointArcRadius) {
        throw std::invalid_argument("Arc radius must be within 1..kMaxEndpointArcRadius.");
    }
    if (arc.side != 1 && arc.side != -1) {
        throw std::invalid_argument("Arc side must be +1 or -1.");
    }

    const double dx = double(arc.end.x) - arc.start.x;
    const double dy = double(arc.end.y) - arc.start.y;
    const double chord = std::hypot(dx, dy);

    if (chord < 1.0) {
        // 两端点在像素级重合：约定绘制整圆，圆心即该点。
        return rasterizeArcFloatCenter(double(arc.start.x), double(arc.start.y),
                                       arc.radius, 0.0, kTwoPi);
    }
    if (chord > 2.0 * arc.radius + kEps) {
        throw std::invalid_argument("Chord is longer than the diameter: no such arc.");
    }

    // 圆心位于弦的垂直平分线上：C = M ± h·n，
    // n = (-uy, ux) 为弦单位方向的左法向，h = sqrt(r^2 - (c/2)^2)。
    const double ux = dx / chord;
    const double uy = dy / chord;
    const double mx = (double(arc.start.x) + arc.end.x) / 2.0;
    const double my = (double(arc.start.y) + arc.end.y) / 2.0;
    const double half = chord / 2.0;
    const double height = std::sqrt(std::max(0.0, arc.radius * arc.radius - half * half));
    const double side = double(arc.side);
    const double cx = mx + side * height * (-uy);
    const double cy = my + side * height * ux;

    // 劣弧的圆心角为 2·asin(half/r)；圆心取 +n 侧时劣弧沿顺时针（负扫过角）。
    const double magnitude = 2.0 * std::asin(std::min(1.0, half / arc.radius));
    const double sweep = -side * magnitude;
    const double startAngle = angleOf(cx, cy, double(arc.start.x), double(arc.start.y));

    return rasterizeArcFloatCenter(cx, cy, arc.radius, startAngle, sweep);
}

std::vector<Point> rasterizeArc(const ArcThroughThreePoints& arc) {
    const double x1 = arc.start.x, y1 = arc.start.y;
    const double x2 = arc.end.x, y2 = arc.end.y;
    const double x3 = arc.through.x, y3 = arc.through.y;

    const double d12 = std::hypot(x2 - x1, y2 - y1);
    const double d13 = std::hypot(x3 - x1, y3 - y1);
    if (d12 < kEps || d13 < kEps) {
        throw std::invalid_argument("Arc points must be distinct.");
    }

    // 圆心 = 弦 1-2 与弦 1-3 的垂直平分线交点：
    //   (P2-P1)·C = (|P2|^2 - |P1|^2) / 2
    //   (P3-P1)·C = (|P3|^2 - |P1|^2) / 2
    const double a11 = x2 - x1, a12 = y2 - y1;
    const double a21 = x3 - x1, a22 = y3 - y1;
    const double det = a11 * a22 - a12 * a21;
    if (std::fabs(det) < kEps) {
        throw std::invalid_argument("Three arc points are collinear.");
    }
    const double b1 = (x2 * x2 + y2 * y2 - x1 * x1 - y1 * y1) / 2.0;
    const double b2 = (x3 * x3 + y3 * y3 - x1 * x1 - y1 * y1) / 2.0;
    const double cx = (b1 * a22 - a12 * b2) / det;
    const double cy = (a11 * b2 - b1 * a21) / det;

    const double radius = std::hypot(x1 - cx, y1 - cy);
    if (!(radius > 0.0) || radius > kMaxEndpointArcRadius) {
        throw std::invalid_argument("Arc radius out of supported range.");
    }

    // 从 start 到 end 有两条弧，选择经过 through 的那条。
    const double startAngle = angleOf(cx, cy, x1, y1);
    const double endAngle = angleOf(cx, cy, x2, y2);
    const double throughAngle = angleOf(cx, cy, x3, y3);
    // start != end 已由入口检查保证，圆心确定后两端点角度必然不同。
    double sweep = normalizeAngle(endAngle - startAngle);
    if (normalizeAngle(throughAngle - startAngle) > sweep + kEps) {
        sweep -= kTwoPi; // 第三点位于另一侧：改为顺时针弧。
    }

    return rasterizeArcFloatCenter(cx, cy, radius, startAngle, sweep);
}

} // namespace graphics
