#include "graphics/rasterize_arc.hpp"

#include <algorithm>
#include <cmath>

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

    if (radius == 0) {
        pixels.push_back(center);
        return pixels;
    }

    const double s = normalize(startAngleRad);
    double e       = normalize(endAngleRad);
    const bool fullCircle = std::fabs(s - e) < kEps;
    if (!fullCircle) {
        while (e <= s) e += kTwoPi;
    }

    auto angleOf = [&](int x, int y) {
        return std::atan2(-double(y - center.y), double(x - center.x));
    };
    auto inRange = [&](double angle) {
        if (fullCircle) return true;
        double a = normalize(angle);
        while (a < s) a += kTwoPi;
        return a <= e + kEps;
    };
    auto emit = [&](int x, int y) {
        if (inRange(angleOf(x, y))) pixels.push_back(Point{x, y});
    };

    // 中点圆算法（八对称），再按角度过滤。
    int x = radius;
    int y = 0;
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
    if (!fullCircle) {
        std::sort(pixels.begin(), pixels.end(),
                  [&](const Point& a, const Point& b) {
                      double da = normalize(angleOf(a.x, a.y) - s);
                      double db = normalize(angleOf(b.x, b.y) - s);
                      return da < db;
                  });
    } else {
        std::sort(pixels.begin(), pixels.end(),
                  [&](const Point& a, const Point& b) {
                      return normalize(angleOf(a.x, a.y))
                           < normalize(angleOf(b.x, b.y));
                  });
    }

    return pixels;
}

std::vector<Point> rasterizeArc(const ArcSegment& arc) {
    return rasterizeArc(arc.center, arc.radius,
                        arc.startAngleRad, arc.endAngleRad);
}

} // namespace graphics