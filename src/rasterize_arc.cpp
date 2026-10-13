#include "graphics/rasterize_arc.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace graphics {
namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;
constexpr double kEps   = 1e-9;

double normalize(double angle) {
    double a = std::fmod(angle, kTwoPi);
    if (a < 0.0) a += kTwoPi;
    return a;
}

} // namespace

std::vector<Point> rasterizeArc(Point center, int radius,
                                double startAngleRad, double endAngleRad) {
    std::vector<Point> pixels;
    if (radius < 0) return pixels;
    if (radius > kMaxArcRadius) {
        // 在生成任何像素之前拒绝，避免为截取一小段而生成海量对称点。
        throw std::length_error("Arc radius exceeds the pixel generation limit.");
    }

    if (!std::isfinite(startAngleRad) || !std::isfinite(endAngleRad)) {
        throw std::invalid_argument("圆弧角度必须是有限数值。");
    }

    if (radius == 0) {
        pixels.push_back(center);
        return pixels;
    }

    const double s = normalize(startAngleRad);
    double e       = normalize(endAngleRad);
    const bool fullCircle = std::fabs(std::remainder(s - e, kTwoPi)) < kEps;
    if (!fullCircle) {
        while (e <= s) e += kTwoPi;
    }

    auto angleOf = [&](std::int64_t x, std::int64_t y) {
        return std::atan2(-double(y - center.y), double(x - center.x));
    };
    auto inRange = [&](double angle) {
        if (fullCircle) return true;
        double a = normalize(angle);
        while (a < s) a += kTwoPi;
        return a <= e + kEps;
    };
    auto emit = [&](std::int64_t x, std::int64_t y) {
        if (!inRange(angleOf(x, y))) return;
        if (x < std::numeric_limits<int>::min() || x > std::numeric_limits<int>::max()
            || y < std::numeric_limits<int>::min() || y > std::numeric_limits<int>::max()) {
            throw std::invalid_argument("圆弧像素超出整数坐标范围。");
        }
        pixels.push_back(Point{static_cast<int>(x), static_cast<int>(y)});
    };

    // 中点圆算法（八对称），再按角度过滤。
    std::int64_t x = radius;
    std::int64_t y = 0;
    int err = 1 - radius;
    while (x >= y) {
        emit(center.x + x, center.y + y);
        emit(center.x + y, center.y + x);
        emit(center.x - y, center.y + x);
        emit(center.x - x, center.y + y);
        emit(center.x - x, center.y - y);
        emit(center.x - y, center.y - x);
        emit(center.x + y, center.y - x);
        emit(center.x + x, center.y - y);
        ++y;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            --x;
            err += 2 * (y - x) + 1;
        }
    }

    // A nonzero sweep can fall between all midpoint-circle samples. Render
    // its nearest start pixel instead of silently saving an invisible arc.
    if (pixels.empty() && !fullCircle) {
        const auto px = std::int64_t(center.x) + std::llround(radius * std::cos(s));
        const auto py = std::int64_t(center.y) - std::llround(radius * std::sin(s));
        if (px < std::numeric_limits<int>::min() || px > std::numeric_limits<int>::max()
            || py < std::numeric_limits<int>::min() || py > std::numeric_limits<int>::max())
            throw std::invalid_argument("圆弧像素超出整数坐标范围。");
        pixels.push_back({static_cast<int>(px), static_cast<int>(py)});
    }

    // 去重（八个对称点在某些位置会重复）。
    std::sort(pixels.begin(), pixels.end(),
              [](const Point& a, const Point& b) {
                  return a.x != b.x ? a.x < b.x : a.y < b.y;
              });
    pixels.erase(std::unique(pixels.begin(), pixels.end(),
                             [](const Point& a, const Point& b) {
                                 return a.x == b.x && a.y == b.y;
                             }),
                 pixels.end());

    // 沿圆弧方向排序，从起始角度开始。
    std::sort(pixels.begin(), pixels.end(),
              [&](const Point& a, const Point& b) {
                  return normalize(angleOf(a.x, a.y) - s)
                       < normalize(angleOf(b.x, b.y) - s);
              });

    return pixels;
}

std::vector<Point> rasterizeArc(const ArcSegment& arc) {
    return rasterizeArc(arc.center, arc.radius,
                        arc.startAngleRad, arc.endAngleRad);
}

} // namespace graphics