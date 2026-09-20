#include "graphics/rasterize_stroke.hpp"
#include "graphics/rasterize_line.hpp"
#include "graphics/rasterize_arc.hpp"

#include <algorithm>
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
int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

std::set<std::pair<int, int>> toSet(const std::vector<Point>& pixels) {
    std::set<std::pair<int, int>> s;
    for (const auto& p : pixels) s.emplace(p.x, p.y);
    return s;
}

// 宽度1实线必须逐点直通（与第1题行为完全一致）。
void testUnitSolidPassThrough() {
    const Point start{3, 7}, end{40, 19};
    const auto centerline = graphics::rasterizeLine(start, end);
    const graphics::StrokeStyle unit{};

    const auto same = graphics::rasterizeStroke(centerline, unit);
    expect(same.size() == centerline.size(), "unit solid should preserve size");
    for (std::size_t i = 0; i < same.size(); ++i) {
        expect(same[i].x == centerline[i].x && same[i].y == centerline[i].y,
               "unit solid should preserve order and every pixel");
    }

    const auto open = graphics::rasterizeStroke(centerline, unit, false);
    const auto closed = graphics::rasterizeStroke(centerline, unit, true);
    expect(open.size() == closed.size(), "unit solid should ignore the closed flag");
    for (std::size_t i = 0; i < open.size() && i < closed.size(); ++i) {
        expect(open[i].x == closed[i].x && open[i].y == closed[i].y,
               "unit solid closed flag should not change any pixel");
    }
}

// 水平虚线：实段有像素，空段无像素，节奏沿路径重复。
void testDashedHorizontal() {
    const Point start{0, 0}, end{99, 0};
    const auto centerline = graphics::rasterizeLine(start, end);
    graphics::StrokeStyle dashed{};
    dashed.lineStyle = graphics::LineStyle::Dashed;

    const auto shown = graphics::rasterizeStroke(centerline, dashed);
    expect(!shown.empty(), "dashed horizontal should show pixels");
    // 前 kDefaultDashOn 个像素必须是实段。
    for (int x = 0; x < 6; ++x) {
        expect(std::binary_search(shown.begin(), shown.end(), Point{x, 0},
                                  [](const Point& a, const Point& b) {
                                      return a.x != b.x ? a.x < b.x : a.y < b.y;
                                  }),
               "first dash-on run should cover x = 0..5");
    }
    // 空段 6..9 必须缺席。
    for (int x = 6; x < 10; ++x) {
        expect(std::none_of(shown.begin(), shown.end(),
                            [x](const Point& p) { return p.x == x && p.y == 0; }),
               "dash-off gap should omit x = 6..9");
    }
    // 第二周期从 x=10 恢复。
    expect(std::any_of(shown.begin(), shown.end(),
                       [](const Point& p) { return p.x == 10 && p.y == 0; }),
           "second dash-on run should resume at x = 10");
}

// 虚线节奏按累计距离计算：水平、45°、陡直三种线的实段长度应接近。
void testDashRhythmIsDistanceBased() {
    const std::vector<std::pair<Point, Point>> cases = {
        {{0, 0}, {119, 0}},   // 水平
        {{0, 0}, {84, 84}},   // 45°
        {{0, 0}, {0, 119}},   // 竖直
    };
    for (const auto& [start, end] : cases) {
        const auto centerline = graphics::rasterizeLine(start, end);
        graphics::StrokeStyle dashed{};
        dashed.lineStyle = graphics::LineStyle::Dashed;
        const auto shown = graphics::rasterizeStroke(centerline, dashed);

        // 第一实段累计长度应约等于 kDefaultDashOn（容差 ±1.5 像素）。
        double firstRun = 0.0;
        for (std::size_t i = 1; i < shown.size(); ++i) {
            const double dx = double(shown[i].x) - shown[i - 1].x;
            const double dy = double(shown[i].y) - shown[i - 1].y;
            const double step = std::hypot(dx, dy);
            if (step > 1.5) break; // 空段断点
            firstRun += step;
        }
        expect(std::fabs(firstRun - graphics::kDefaultDashOn) < 1.5,
               "dash-on run length should be slope-independent (distance based)");
    }
}

// 水平/竖直线宽：每列/每行的覆盖厚度恰为 width。
void testWidthAxisAligned() {
    graphics::StrokeStyle wide{};
    wide.width = 3;
    const auto horizontal = graphics::rasterizeLine({0, 10}, {59, 10});
    const auto coverage = graphics::rasterizeStroke(horizontal, wide);
    for (int x = 0; x <= 59; ++x) {
        int count = 0;
        for (const auto& p : coverage) {
            if (p.x == x) ++count;
        }
        expect(count == 3, "width-3 horizontal line should cover 3 pixels per column");
    }

    wide.width = 4;
    const auto vertical = graphics::rasterizeLine({7, 0}, {7, 49});
    const auto coverageV = graphics::rasterizeStroke(vertical, wide);
    for (int y = 0; y <= 49; ++y) {
        int count = 0;
        for (const auto& p : coverageV) {
            if (p.y == y) ++count;
        }
        expect(count == 4, "width-4 vertical line should cover 4 pixels per row");
    }
}

// 45° 线线宽：覆盖像素到中心线的距离应不超过 width/2 + 0.75。
void testWidthDiagonalThickness() {
    graphics::StrokeStyle wide{};
    wide.width = 5;
    const auto diagonal = graphics::rasterizeLine({0, 0}, {79, 79});
    const auto coverage = graphics::rasterizeStroke(diagonal, wide);
    expect(!coverage.empty(), "diagonal coverage should not be empty");

    const double limit = wide.width / 2.0 + 0.75;
    for (const auto& p : coverage) {
        // 中心线 x=y：点到直线的距离 = |x-y|/sqrt(2)。
        const double dist = std::fabs(double(p.x) - p.y) / std::sqrt(2.0);
        expect(dist <= limit,
               "diagonal width-5 coverage should stay near the centerline");
    }
    // 覆盖集合不应明显大于中心线规模×width。
    expect(coverage.size() <= diagonal.size() * 5,
           "diagonal coverage should be bounded by centerline*width");
}

// 闭合整圆 + 线宽：无异常，像素均在半径带附近，接缝不重复计算崩溃。
void testClosedCircleWidth() {
    graphics::StrokeStyle wide{};
    wide.width = 3;
    const auto circle = graphics::rasterizeArc({100, 100}, 40, 0.0, 0.0);
    const auto coverage = graphics::rasterizeStroke(circle, wide, true);
    expect(coverage.size() >= circle.size(),
           "wide circle coverage should cover at least the centerline");
    const auto uniq = toSet(coverage);
    expect(uniq.size() == coverage.size(), "coverage should be deduplicated");
    for (const auto& p : coverage) {
        const double d = std::hypot(p.x - 100.0, p.y - 100.0);
        expect(std::fabs(d - 40.0) <= 3.0,
               "width-3 circle pixels should stay within 3 px of radius 40");
    }
}

// 虚线 + 线宽组合：空段处不应留下任何像素。
void testDashedWideCombination() {
    graphics::StrokeStyle style{};
    style.lineStyle = graphics::LineStyle::Dashed;
    style.width = 5;
    const auto horizontal = graphics::rasterizeLine({0, 0}, {119, 0});
    const auto coverage = graphics::rasterizeStroke(horizontal, style);
    for (int x = 6; x < 10; ++x) {
        expect(std::none_of(coverage.begin(), coverage.end(),
                            [x](const Point& p) { return p.x == x; }),
               "wide dash must leave the gap completely empty");
    }
    // 实段处应有宽度覆盖。
    int atX0 = 0;
    for (const auto& p : coverage) {
        if (p.x == 0) ++atX0;
    }
    expect(atX0 == 5, "wide dash-on run should be 5 pixels thick at x = 0");
}

// 输入校验与资源限制。
void testValidationAndLimits() {
    const auto line = graphics::rasterizeLine({0, 0}, {9, 0});
    graphics::StrokeStyle bad{};

    bad.width = 0;
    bool threw = false;
    try { (void)graphics::rasterizeStroke(line, bad); }
    catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "width 0 should be rejected");

    bad.width = graphics::kMaxStrokeWidth + 1;
    threw = false;
    try { (void)graphics::rasterizeStroke(line, bad); }
    catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "width above kMaxStrokeWidth should be rejected");

    bad.width = graphics::kMaxStrokeWidth;
    const std::vector<Point> tooWide(
        graphics::kMaxStrokePixels / graphics::kMaxStrokeWidth + 1, Point{0, 0});
    threw = false;
    try { (void)graphics::rasterizeStroke(tooWide, bad); }
    catch (const std::length_error&) { threw = true; }
    expect(threw, "wide expansion should reject oversized coverage");
}

void testContinuousEvenWidthsAndPoints() {
    for (int width : {2, 4, 5}) {
        graphics::StrokeStyle style{};
        style.width = width;
        const auto horizontal = graphics::rasterizeStroke(
            graphics::rasterizeLine({0, 10}, {20, 10}), style);
        const auto points = toSet(horizontal);
        const int low = 10 + static_cast<int>(std::floor(-(width - 1) / 2.0 + 0.5));
        for (int y = low; y < low + width; ++y)
            expect(points.count({10, y}) == 1, "even width must fill consecutive rows");
        expect(points.size() == std::size_t(21 * width), "axis width must be exact");
        const auto point = graphics::rasterizeStroke({{10, 10}}, style);
        expect(point.size() == std::size_t(width * width), "degenerate line must remain visible");
    }
    graphics::StrokeStyle style{};
    style.width = 5;
    for (int sign : {-1, 1}) {
        const auto path = graphics::rasterizeLine({0, 0}, {50, sign * 50});
        const auto pixels = toSet(graphics::rasterizeStroke(path, style));
        for (int offset = -2; offset <= 2; ++offset)
            expect(pixels.count({25, sign * 25 + offset}) == 1,
                   "diagonal band must not have alternating empty rows");
        auto reversed = path;
        std::reverse(reversed.begin(), reversed.end());
        expect(pixels == toSet(graphics::rasterizeStroke(reversed, style)),
               "reversed solid stroke must cover the same pixels");
    }
    bool threw = false;
    try { (void)graphics::rasterizeStroke({{std::numeric_limits<int>::max(), 0}}, style); }
    catch (const std::invalid_argument&) { threw = true; }
    expect(threw, "stroke must reject overflowing coordinates");
}

} // namespace

int main() {
    testUnitSolidPassThrough();
    testDashedHorizontal();
    testDashRhythmIsDistanceBased();
    testWidthAxisAligned();
    testWidthDiagonalThickness();
    testClosedCircleWidth();
    testDashedWideCombination();
    testValidationAndLimits();
    testContinuousEvenWidthsAndPoints();

    if (g_failures == 0) {
        std::cout << "All rasterize_stroke tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " rasterize_stroke test(s) failed.\n";
    return 1;
}
