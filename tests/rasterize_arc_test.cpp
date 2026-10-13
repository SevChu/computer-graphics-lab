#include "graphics/rasterize_arc.hpp"
#include "graphics/arc_segment.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;
int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

std::set<std::pair<int, int>> toSet(const std::vector<graphics::Point>& pixels) {
    std::set<std::pair<int, int>> s;
    for (const auto& p : pixels) s.emplace(p.x, p.y);
    return s;
}

// 判断所有像素是否都在半径为 r 的圆环附近。
void expectOnCircle(const std::vector<graphics::Point>& pixels,
                    int cx, int cy, int r,
                    const std::string& tag) {
    for (const auto& p : pixels) {
        const double dx = p.x - cx;
        const double dy = p.y - cy;
        const double dist = std::sqrt(dx * dx + dy * dy);
        expect(std::fabs(dist - r) < 2.0,
               tag + ": pixel (" + std::to_string(p.x) + ","
                   + std::to_string(p.y) + ") off circle, dist="
                   + std::to_string(dist));
    }
}

void testZeroRadius() {
    const auto pixels = graphics::rasterizeArc(graphics::Point{10, 20}, 0, 0.0, 1.0);
    expect(pixels.size() == 1, "radius=0 should produce exactly one pixel");
    if (!pixels.empty()) {
        expect(pixels[0].x == 10 && pixels[0].y == 20,
               "radius=0 pixel should be the center");
    }
}

void testNegativeRadius() {
    const auto pixels = graphics::rasterizeArc(graphics::Point{0, 0}, -5, 0.0, 1.0);
    expect(pixels.empty(), "negative radius should produce no pixels");
}

void testQuarterCircle() {
    // 屏幕坐标系下，0° 指向右，π/2 指向上方（y 减小）。
    const int cx = 100, cy = 100, r = 50;
    const auto pixels =
        graphics::rasterizeArc(graphics::Point{cx, cy}, r, 0.0, kPi / 2.0);
    expect(!pixels.empty(), "quarter circle should not be empty");

    for (const auto& p : pixels) {
        expect(p.x >= cx - 1, "quarter circle pixel should have x >= cx");
        expect(p.y <= cy + 1, "quarter circle pixel should have y <= cy");
    }
    expectOnCircle(pixels, cx, cy, r, "quarter circle");
}

void testHalfCircle() {
    const int cx = 0, cy = 0, r = 10;
    const auto pixels =
        graphics::rasterizeArc(graphics::Point{cx, cy}, r, 0.0, kPi);
    expect(!pixels.empty(), "half circle should not be empty");
    for (const auto& p : pixels) {
        expect(p.y <= 0, "half circle pixel should be in upper half (screen)");
    }
    expectOnCircle(pixels, cx, cy, r, "half circle");
}

void testLowerLeftArc() {
    // startAngle = π, endAngle = 3π/2 -> 屏幕左下象限 (x <= cx, y >= cy)
    const int cx = 0, cy = 0, r = 15;
    const auto pixels =
        graphics::rasterizeArc(graphics::Point{cx, cy}, r, kPi, 3.0 * kPi / 2.0);
    expect(!pixels.empty(), "lower-left arc should not be empty");
    for (const auto& p : pixels) {
        expect(p.x <= 0, "lower-left arc pixel should have x <= cx");
        expect(p.y >= 0, "lower-left arc pixel should have y >= cy");
    }
    expectOnCircle(pixels, cx, cy, r, "lower-left arc");
}

void testFullCircle() {
    // startAngle == endAngle -> 整圆
    const int cx = 200, cy = 200, r = 20;
    const auto pixels =
        graphics::rasterizeArc(graphics::Point{cx, cy}, r, 0.0, 0.0);
    expect(!pixels.empty(), "full circle should not be empty");

    const auto uniq = toSet(pixels);
    // 中线算法每八分圆约产生 r 个像素；去重后应落在 4r ~ 8r 之间。
    expect(uniq.size() >= static_cast<std::size_t>(4 * r),
           "full circle should have at least 4r distinct pixels");
    expect(uniq.size() <= static_cast<std::size_t>(8 * r + 8),
           "full circle should have at most 8r+8 distinct pixels");

    expectOnCircle(pixels, cx, cy, r, "full circle");
}

void testNoDuplicatePixels() {
    const int cx = 300, cy = 300, r = 40;
    const auto pixels =
        graphics::rasterizeArc(graphics::Point{cx, cy}, r, 0.0, 0.0);
    const auto uniq = toSet(pixels);
    expect(uniq.size() == pixels.size(),
           "no duplicate pixels should be emitted for a full circle");
}

void testArcSegmentOverload() {
    graphics::ArcSegment arc;
    arc.center        = graphics::Point{50, 50};
    arc.radius        = 10;
    arc.startAngleRad = 0.0;
    arc.endAngleRad   = kPi / 2.0;

    const auto pixels = graphics::rasterizeArc(arc);
    expect(!pixels.empty(), "ArcSegment overload should produce pixels");
    expectOnCircle(pixels, arc.center.x, arc.center.y, arc.radius,
                   "ArcSegment overload");
}

void testTraversalFromStartAngle() {
    // 像素按角度自起始角沿逆时针排序：第一个点应靠近起始方向。
    const int cx = 0, cy = 0, r = 30;
    const auto pixels =
        graphics::rasterizeArc(graphics::Point{cx, cy}, r, 0.0, kPi / 2.0);
    expect(!pixels.empty(), "traversal test requires non-empty arc");

    if (!pixels.empty()) {
        const auto& first = pixels.front();
        const auto& last  = pixels.back();
        // 起始角 0° 附近：像素 (r, 0)；终止角 90° 附近：像素 (0, -r)。
        // 屏幕 y 向下，因此 first.y(≈0) 应大于等于 last.y(≈-r)。
        expect(first.y >= last.y,
               "first pixel should be near angle 0 (larger y than the last)");
        expect(first.x >= last.x,
               "first pixel should be near angle 0 (larger x than the last)");
    }
}

void testArcBoundaryRegressions() {
    const auto circle = graphics::rasterizeArc({0, 0}, 10, kPi / 2, kPi / 2);
    expect(!circle.empty() && circle.front().x == 0 && circle.front().y == -10,
           "full circle traversal must start at requested angle");
    const auto wrapped = graphics::rasterizeArc({0, 0}, 10, -kPi / 2, 3 * kPi / 2);
    expect(toSet(circle) == toSet(wrapped), "equivalent wrapped angles must produce full circle");
    const int hi = std::numeric_limits<int>::max();
    const auto translated = graphics::rasterizeArc({hi - 10, hi - 10}, 10, 0, 0);
    expect(translated.size() == circle.size(), "valid arc near int limit must work");
    bool threw = false;
    try { (void)graphics::rasterizeArc({hi, 0}, 10, 0, 0); }
    catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "arc coordinate overflow must be rejected");
    threw = false;
    try { (void)graphics::rasterizeArc({0, 0}, 10, std::numeric_limits<double>::infinity(), 0); }
    catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "nonfinite arc angles must be rejected");
    threw = false;
    try { (void)graphics::rasterizeArc({0, 0}, graphics::kMaxArcRadius + 1, 0, 0); }
    catch (const std::length_error&) { threw = true; }
    expect(threw, "oversized midpoint radius must be rejected");
}

} // namespace

int main() {
    const auto tiny = graphics::rasterizeArc({100,100}, 1, std::atan2(1.0,1.0), std::atan2(2.0,1.0));
    expect(!tiny.empty(), "valid subpixel sweep must still display a pixel");
    testZeroRadius();
    testNegativeRadius();
    testQuarterCircle();
    testHalfCircle();
    testLowerLeftArc();
    testFullCircle();
    testNoDuplicatePixels();
    testArcSegmentOverload();
    testTraversalFromStartAngle();
    testArcBoundaryRegressions();

    if (g_failures == 0) {
        std::cout << "All rasterize_arc tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " rasterize_arc test(s) failed.\n";
    return 1;
}