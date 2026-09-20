#include "graphics/arc_by_endpoints.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using graphics::Point;
constexpr double kPi = 3.14159265358979323846;
int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

// 检查像素序列：相邻去重、端点贴合、像素落在以 (cx,cy) 为心、半径 r 的带内。
void expectArcShape(const std::vector<Point>& pixels,
                    double cx, double cy, double radius, double band,
                    const Point& expectedStart, const Point& expectedEnd,
                    const std::string& tag) {
    expect(!pixels.empty(), tag + ": arc should not be empty");
    if (pixels.empty()) return;

    for (std::size_t i = 1; i < pixels.size(); ++i) {
        expect(pixels[i].x != pixels[i - 1].x || pixels[i].y != pixels[i - 1].y,
               tag + ": adjacent pixels should be deduplicated");
    }
    // 端点：生成器首末点即两端点的舍入，应精确贴合。
    expect(pixels.front().x == expectedStart.x && pixels.front().y == expectedStart.y,
           tag + ": first pixel should be the start endpoint");
    expect(pixels.back().x == expectedEnd.x && pixels.back().y == expectedEnd.y,
           tag + ": last pixel should be the end endpoint");

    for (const auto& p : pixels) {
        const double d = std::hypot(p.x - cx, p.y - cy);
        expect(std::fabs(d - radius) <= band,
               tag + ": pixel off the arc band, dist=" + std::to_string(d));
    }
}

// 两点 + 半径：构造有整数解的几何验证。
// start=(0,0), end=(20,0), r=√(10²+10²)≈14.1421，圆心 (10,±10)。
void testTwoPointsRadiusExact() {
    const Point start{0, 0}, end{20, 0};
    const double radius = std::hypot(10.0, 10.0);

    graphics::ArcByEndpoints arc;
    arc.start = start;
    arc.end = end;
    arc.radius = radius;

    // side=+1：n=(-uy,ux)=(0,1)，圆心 = M + h·n = (10, +10)（屏幕下方）。
    arc.side = 1;
    const auto lower = graphics::rasterizeArc(arc);
    expectArcShape(lower, 10.0, 10.0, radius, 0.75, start, end,
                   "two-points side=+1");

    // 劣弧在圆心对侧凸出：像素应满足 y <= 0（上方弓形）。
    for (const auto& p : lower) {
        expect(p.y <= 0, "side=+1 minor arc should bulge to y <= 0");
    }

    // side=-1：圆心 (10, -10)，弧在下方弓形。
    arc.side = -1;
    const auto upper = graphics::rasterizeArc(arc);
    expectArcShape(upper, 10.0, -10.0, radius, 0.75, start, end,
                   "two-points side=-1");
    for (const auto& p : upper) {
        expect(p.y >= 0, "side=-1 minor arc should bulge to y >= 0");
    }

    // 两侧弧的并集像素数应显著大于单侧（不同弧，不重合）。
    std::set<std::pair<int, int>> a, b;
    for (const auto& p : lower) a.emplace(p.x, p.y);
    for (const auto& p : upper) b.emplace(p.x, p.y);
    std::size_t shared = 0;
    for (const auto& p : a) {
        if (b.count(p)) ++shared;
    }
    expect(shared <= 2, "the two side choices should produce mostly distinct arcs");
}

// 两点 + 半径：弦长等于直径时恰为半圆。
void testTwoPointsDiameter() {
    const Point start{-15, 0}, end{15, 0};
    graphics::ArcByEndpoints arc;
    arc.start = start;
    arc.end = end;
    arc.radius = 15.0;
    arc.side = 1;

    const auto pixels = graphics::rasterizeArc(arc);
    expectArcShape(pixels, 0.0, 0.0, 15.0, 0.75, start, end, "diameter semicircle");
    // 半圆像素量应与整圆同半径的中点算法同量级（±40%）。
    expect(pixels.size() >= 40 && pixels.size() <= 90,
           "semicircle pixel count should be a plausible half circle");
}

// 两点 + 半径：弦长大于直径时无解。
void testTwoPointsImpossible() {
    graphics::ArcByEndpoints arc;
    arc.start = {0, 0};
    arc.end = {30, 0};
    arc.radius = 10.0; // 直径 20 < 弦 30
    arc.side = 1;

    bool threw = false;
    try { (void)graphics::rasterizeArc(arc); }
    catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "chord longer than diameter should be rejected");
}

// 三点圆弧：start=(1,0), end=(-1,0), through=(0,1)（屏幕下方）→ 下半圆。
void testThreePointsLowerSemicircle() {
    graphics::ArcThroughThreePoints arc;
    arc.start = {1, 0};
    arc.end = {-1, 0};
    arc.through = {0, 1};

    const auto pixels = graphics::rasterizeArc(arc);
    expectArcShape(pixels, 0.0, 0.0, 1.0, 1.0, arc.start, arc.end,
                   "three-points lower semicircle");
    for (const auto& p : pixels) {
        expect(p.y >= 0, "arc through (0,1) should stay in the lower half");
    }
}

// 三点圆弧：第三点决定走向。同一对端点，上第三点走上弧，下第三点走下弧。
void testThreePointsSideSelection() {
    graphics::ArcThroughThreePoints arc;
    arc.start = {10, 0};
    arc.end = {-10, 0};

    arc.through = {0, -10}; // 上方
    const auto upper = graphics::rasterizeArc(arc);
    expectArcShape(upper, 0.0, 0.0, 10.0, 0.75, arc.start, arc.end,
                   "three-points upper arc");
    for (const auto& p : upper) {
        expect(p.y <= 0, "through point above should route the arc upward");
    }

    arc.through = {0, 10}; // 下方
    const auto lower = graphics::rasterizeArc(arc);
    for (const auto& p : lower) {
        expect(p.y >= 0, "through point below should route the arc downward");
    }
}

// 三点圆弧：start == end 时过两点有无数个圆，不能唯一确定，必须拒绝。
void testThreePointsCoincidentEndpoints() {
    graphics::ArcThroughThreePoints arc;
    arc.start = {10, 0};
    arc.end = {10, 0};
    arc.through = {0, 10};
    bool threw = false;
    try { (void)graphics::rasterizeArc(arc); }
    catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "coincident start/end with three-point input should be rejected");
}

// 三点共线、点重合、非法半径：拒绝。
void testThreePointsInvalid() {
    bool threw = false;

    graphics::ArcThroughThreePoints collinear;
    collinear.start = {0, 0};
    collinear.end = {10, 0};
    collinear.through = {20, 0};
    try { (void)graphics::rasterizeArc(collinear); }
    catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "collinear three points should be rejected");

    threw = false;
    graphics::ArcThroughThreePoints duplicate;
    duplicate.start = {5, 5};
    duplicate.end = {5, 5};
    duplicate.through = {9, 9};
    try { (void)graphics::rasterizeArc(duplicate); }
    catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "coincident arc points should be rejected");

    threw = false;
    graphics::ArcByEndpoints badRadius;
    badRadius.start = {0, 0};
    badRadius.end = {10, 0};
    badRadius.radius = 0.0;
    badRadius.side = 1;
    try { (void)graphics::rasterizeArc(badRadius); }
    catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "non-positive radius should be rejected");

    threw = false;
    badRadius.radius = 50.0;
    badRadius.side = 0;
    try { (void)graphics::rasterizeArc(badRadius); }
    catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "side other than ±1 should be rejected");
}

// 覆盖数量上限：极大半径应在生成前拒绝。
void testPixelLimit() {
    graphics::ArcByEndpoints arc;
    arc.start = {0, 0};
    arc.end = {1, 0};
    arc.radius = double(graphics::kMaxEndpointArcRadius);
    arc.side = 1;

    const auto pixels = graphics::rasterizeArc(arc);
    expect(pixels.size() <= graphics::kMaxEndpointArcPixels,
           "generated arc should respect the pixel limit");

    arc.radius = double(graphics::kMaxEndpointArcRadius) * 10.0;
    bool threw = false;
    try { (void)graphics::rasterizeArc(arc); }
    catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "radius above the limit should be rejected");
}

void testEndpointRegressions() {
    graphics::ArcByEndpoints duplicate;
    duplicate.start = duplicate.end = {10, 10};
    duplicate.radius = 10;
    bool threw = false;
    try { (void)graphics::rasterizeArc(duplicate); }
    catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "coincident endpoints cannot determine a circle center");

    graphics::ArcThroughThreePoints arc;
    arc.start = {10, 0}; arc.end = {-10, 0}; arc.through = {0, -10};
    const auto small = graphics::rasterizeArc(arc);
    constexpr int shift = 2'000'000'000;
    arc.start = {shift + 10, shift}; arc.end = {shift - 10, shift};
    arc.through = {shift, shift - 10};
    const auto big = graphics::rasterizeArc(arc);
    expect(big.size() == small.size(), "three-point arc must be translation invariant");
    for (std::size_t i = 0; i < big.size() && i < small.size(); ++i)
        expect(big[i].x - shift == small[i].x && big[i].y - shift == small[i].y,
               "large coordinate arc must preserve shape and endpoints");

    graphics::ArcByEndpoints overflow;
    const int hi = std::numeric_limits<int>::max();
    overflow.start = {hi, -10}; overflow.end = {hi, 10};
    overflow.radius = 10; overflow.side = 1;
    threw = false;
    try { (void)graphics::rasterizeArc(overflow); }
    catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "endpoint arc beyond int coordinates must be rejected");
}

} // namespace

int main() {
    testTwoPointsRadiusExact();
    testTwoPointsDiameter();
    testTwoPointsImpossible();
    testThreePointsLowerSemicircle();
    testThreePointsSideSelection();
    testThreePointsCoincidentEndpoints();
    testThreePointsInvalid();
    testPixelLimit();
    testEndpointRegressions();

    if (g_failures == 0) {
        std::cout << "All arc_by_endpoints tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " arc_by_endpoints test(s) failed.\n";
    return 1;
}
