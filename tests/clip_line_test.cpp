#include "graphics/clip_line.hpp"
#include "../src/console_encoding.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <vector>

using graphics::PointD;
using graphics::SegmentD;
using graphics::RectD;

namespace {

void expect(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template <class Exception, class F>
void rejects(F action, const char* message) {
    try {
        action();
    } catch (const Exception&) {
        return;
    }
    throw std::runtime_error(message);
}

// 注意不能命名为 near：MinGW 的 windef.h 会把 near/far 定义为空宏。
bool nearEq(double a, double b) {
    return std::fabs(a - b) <= 1e-9 * std::max({1.0, std::fabs(a), std::fabs(b)});
}

// 暴力采样按固定步长扫参，端点误差上界约为步长乘以线段长度；
// 采样核对用该容差，精确断言仍用 nearEq/nearPoint。
bool nearLoose(double a, double b) {
    return std::fabs(a - b) <= 1e-4 * std::max({1.0, std::fabs(a), std::fabs(b)});
}

bool nearPoint(PointD a, PointD b) {
    return nearEq(a.x, b.x) && nearEq(a.y, b.y);
}

bool nearPointLoose(PointD a, PointD b) {
    return nearLoose(a.x, b.x) && nearLoose(a.y, b.y);
}

bool sameSegment(const std::optional<SegmentD>& segment, PointD a, PointD b) {
    return segment && nearPoint(segment->start, a) && nearPoint(segment->end, b);
}

// 独立实现的暴力采样核对：沿线段密集采样，用半平面约束判断可见区间。
// 只用于小坐标测试，验证两种裁剪实现与朴素定义一致。找不到可见
// 点时返回空，与裁剪结果的不可见语义对应。
std::optional<SegmentD> bruteClipRect(SegmentD s, RectD r) {
    double bestEnter = 1.0, bestLeave = -1.0;
    const double dx = s.end.x - s.start.x, dy = s.end.y - s.start.y;
    const int steps = 100000;
    for (int i = 0; i <= steps; ++i) {
        const double t = static_cast<double>(i) / steps;
        const double x = s.start.x + t * dx, y = s.start.y + t * dy;
        if (x >= r.xMin && x <= r.xMax && y >= r.yMin && y <= r.yMax) {
            bestEnter = std::min(bestEnter, t);
            bestLeave = std::max(bestLeave, t);
        }
    }
    if (bestLeave < bestEnter) return std::nullopt;
    return SegmentD{PointD{s.start.x + bestEnter * dx, s.start.y + bestEnter * dy},
                    PointD{s.start.x + bestLeave * dx, s.start.y + bestLeave * dy}};
}

bool insideConvex(PointD p, const std::vector<PointD>& w) {
    // 与 clip_line.cpp 相同的半平面定义，独立重写一遍做交叉验证。
    double doubleArea = 0.0;
    for (std::size_t i = 0; i < w.size(); ++i) {
        const auto a = w[i], b = w[(i + 1) % w.size()];
        doubleArea += a.x * b.y - b.x * a.y;
    }
    const bool ccw = doubleArea > 0.0;
    for (std::size_t i = 0; i < w.size(); ++i) {
        const auto a = w[i], b = w[(i + 1) % w.size()];
        const double ex = b.x - a.x, ey = b.y - a.y;
        const double nx = ccw ? -ey : ey, ny = ccw ? ex : -ex;
        if (nx * (p.x - a.x) + ny * (p.y - a.y) < -1e-12) return false;
    }
    return true;
}

std::optional<SegmentD> bruteClipConvex(SegmentD s, const std::vector<PointD>& w) {
    double bestEnter = 1.0, bestLeave = -1.0;
    const double dx = s.end.x - s.start.x, dy = s.end.y - s.start.y;
    const int steps = 100000;
    for (int i = 0; i <= steps; ++i) {
        const double t = static_cast<double>(i) / steps;
        const PointD p{s.start.x + t * dx, s.start.y + t * dy};
        if (insideConvex(p, w)) {
            bestEnter = std::min(bestEnter, t);
            bestLeave = std::max(bestLeave, t);
        }
    }
    if (bestLeave < bestEnter) return std::nullopt;
    return SegmentD{PointD{s.start.x + bestEnter * dx, s.start.y + bestEnter * dy},
                    PointD{s.start.x + bestLeave * dx, s.start.y + bestLeave * dy}};
}

const RectD kRect{2.0, 2.0, 8.0, 6.0};

void testCohenSutherland() {
    // 完全可见：原样返回（含端点在边界上）。
    expect(sameSegment(graphics::clipLineCohenSutherland({{3, 3}, {7, 5}}, kRect),
                       {3, 3}, {7, 5}), "inside segment unchanged");
    expect(sameSegment(graphics::clipLineCohenSutherland({{2, 2}, {8, 6}}, kRect),
                       {2, 2}, {8, 6}), "boundary endpoints kept");

    // 四个方向单边跨越。
    expect(sameSegment(graphics::clipLineCohenSutherland({{-2, 4}, {4, 4}}, kRect),
                       {2, 4}, {4, 4}), "cross left edge");
    expect(sameSegment(graphics::clipLineCohenSutherland({{10, 4}, {4, 4}}, kRect),
                       {8, 4}, {4, 4}), "cross right edge");
    expect(sameSegment(graphics::clipLineCohenSutherland({{4, -2}, {4, 4}}, kRect),
                       {4, 2}, {4, 4}), "cross top edge");
    expect(sameSegment(graphics::clipLineCohenSutherland({{4, 10}, {4, 4}}, kRect),
                       {4, 6}, {4, 4}), "cross bottom edge");

    // 两端都在外但穿过窗口。
    const auto diag = graphics::clipLineCohenSutherland({{-2, -2}, {10, 10}}, kRect);
    expect(sameSegment(diag, {2, 2}, {6, 6}), "diagonal through window");
    const auto anti = graphics::clipLineCohenSutherland({{-2, 10}, {10, -2}}, kRect);
    expect(sameSegment(anti, {2, 6}, {6, 2}), "antidiagonal through window");

    // 完全在外：同一侧（按位与拒绝）与绕角分离。
    expect(!graphics::clipLineCohenSutherland({{-5, 4}, {-1, 4}}, kRect),
           "left of window rejected");
    expect(!graphics::clipLineCohenSutherland({{-5, -5}, {0, 0}}, kRect),
           "corner-separated rejected");
    expect(!graphics::clipLineCohenSutherland({{4, 8}, {4, 12}}, kRect),
           "above window rejected");

    // 水平/竖直/同点退化情形。
    expect(sameSegment(graphics::clipLineCohenSutherland({{-2, 4}, {12, 4}}, kRect),
                       {2, 4}, {8, 4}), "horizontal across full width");
    expect(sameSegment(graphics::clipLineCohenSutherland({{5, -3}, {5, 12}}, kRect),
                       {5, 2}, {5, 6}), "vertical across full height");
    expect(sameSegment(graphics::clipLineCohenSutherland({{5, 4}, {5, 4}}, kRect),
                       {5, 4}, {5, 4}), "coincident endpoints inside kept");
    expect(!graphics::clipLineCohenSutherland({{0, 0}, {0, 0}}, kRect),
           "coincident endpoints outside rejected");

    // 零宽/零高窗口退化但合法。
    const RectD lineWindow{5.0, 2.0, 5.0, 6.0};
    expect(sameSegment(graphics::clipLineCohenSutherland({{5, 0}, {5, 10}}, lineWindow),
                       {5, 2}, {5, 6}), "zero-width window keeps vertical line");
    // 水平线穿过零宽窗口的唯一一列：交点落在边界上，按边界包含
    // 约定保留为同点线段，而不是拒绝。
    expect(sameSegment(graphics::clipLineCohenSutherland({{0, 4}, {10, 4}}, lineWindow),
                       {5, 4}, {5, 4}),
           "zero-width window keeps boundary touch as point");

    // 非法输入与不可见结果区分。
    rejects<std::invalid_argument>(
        [&] { graphics::clipLineCohenSutherland({{0, 0}, {1, 1}}, {8, 2, 2, 6}); },
        "reversed x window rejected as invalid");
    rejects<std::invalid_argument>(
        [&] { graphics::clipLineCohenSutherland({{0, 0}, {1, 1}}, {2, 6, 8, 2}); },
        "reversed y window rejected as invalid");
    rejects<std::invalid_argument>(
        [&] {
            graphics::clipLineCohenSutherland(
                {{0, 0}, {std::numeric_limits<double>::infinity(), 1}}, kRect);
        },
        "non-finite endpoint rejected as invalid");
    rejects<std::invalid_argument>(
        [&] {
            graphics::clipLineCohenSutherland(
                {{0, 0}, {1, 1}},
                {0, 0, std::numeric_limits<double>::quiet_NaN(), 1});
        },
        "non-finite window rejected as invalid");

    // 与暴力采样核对。
    const std::vector<SegmentD> cases{
        {{-2, -2}, {10, 10}}, {{-2, 10}, {10, -2}}, {{3, 3}, {7, 5}},
        {{0, 4}, {12, 4}},    {{4, 0}, {4, 9}},      {{1, 1}, {9, 7}},
        {{-3, 5}, {5, -3}},   {{2, 2}, {2, 6}},      {{8, 2}, {8, 6}},
    };
    for (const auto& c : cases) {
        const auto clipped = graphics::clipLineCohenSutherland(c, kRect);
        const auto brute = bruteClipRect(c, kRect);
        expect(clipped.has_value() == brute.has_value(),
               "visibility agrees with brute-force sampling");
        if (clipped && brute) {
            expect(nearPointLoose(clipped->start, brute->start)
                       && nearPointLoose(clipped->end, brute->end),
                   "endpoints agree with brute-force sampling");
        }
    }
}

void testConvexPolygon() {
    const std::vector<PointD> square{{2, 2}, {8, 2}, {8, 6}, {2, 6}};
    const std::vector<PointD> squareReversed{{2, 6}, {8, 6}, {8, 2}, {2, 2}};
    const std::vector<PointD> triangle{{0, 0}, {10, 0}, {0, 10}};

    // 与 Cohen-Sutherland 在相同正方形窗口上结果一致。
    const std::vector<SegmentD> cases{
        {{-2, -2}, {10, 10}}, {{-2, 10}, {10, -2}}, {{3, 3}, {7, 5}},
        {{0, 4}, {12, 4}},    {{4, 0}, {4, 9}},      {{1, 1}, {9, 7}},
        {{-3, 5}, {5, -3}},   {{2, 2}, {2, 6}},      {{8, 2}, {8, 6}},
        {{0, 0}, {0, 0}},     {{5, 4}, {5, 4}},
    };
    for (const auto& c : cases) {
        const auto rectResult = graphics::clipLineCohenSutherland(c, kRect);
        const auto polyResult = graphics::clipLineConvexPolygon(c, square);
        expect(rectResult.has_value() == polyResult.has_value(),
               "square window agrees on visibility");
        if (rectResult && polyResult) {
            expect(nearPoint(rectResult->start, polyResult->start)
                       && nearPoint(rectResult->end, polyResult->end),
                   "square window agrees on clipped endpoints");
        }
        // 反向绕序必须给出相同结果。
        const auto flipped = graphics::clipLineConvexPolygon(c, squareReversed);
        expect(flipped.has_value() == polyResult.has_value(),
               "reversed winding agrees on visibility");
        if (flipped && polyResult) {
            expect(nearPoint(flipped->start, polyResult->start)
                       && nearPoint(flipped->end, polyResult->end),
                   "reversed winding agrees on endpoints");
        }
    }

    // 三角形窗口的独立数值断言。
    expect(sameSegment(graphics::clipLineConvexPolygon({{-5, 5}, {5, 5}}, triangle),
                       {0, 5}, {5, 5}), "triangle clips at hypotenuse and leg");
    expect(sameSegment(graphics::clipLineConvexPolygon({{2, 2}, {20, 2}}, triangle),
                       {2, 2}, {8, 2}), "triangle clips right leg");
    expect(!graphics::clipLineConvexPolygon({{20, 20}, {30, 30}}, triangle),
           "far outside triangle rejected");
    expect(sameSegment(graphics::clipLineConvexPolygon({{1, 1}, {1, 1}}, triangle),
                       {1, 1}, {1, 1}), "coincident endpoints inside triangle");
    expect(!graphics::clipLineConvexPolygon({{20, 1}, {20, 1}}, triangle),
           "coincident endpoints outside triangle");

    // 与暴力采样核对三角形窗口。
    const std::vector<SegmentD> triCases{
        {{-5, -5}, {12, 12}}, {{-5, 8}, {8, -5}}, {{1, 1}, {9, 1}},
        {{0, 5}, {5, 0}},     {{-1, 3}, {3, -1}},
    };
    for (const auto& c : triCases) {
        const auto clipped = graphics::clipLineConvexPolygon(c, triangle);
        const auto brute = bruteClipConvex(c, triangle);
        expect(clipped.has_value() == brute.has_value(),
               "triangle visibility agrees with brute-force sampling");
        if (clipped && brute) {
            expect(nearPointLoose(clipped->start, brute->start)
                       && nearPointLoose(clipped->end, brute->end),
                   "triangle endpoints agree with brute-force sampling");
        }
    }

    // 退化与非法窗口。
    rejects<std::invalid_argument>(
        [&] { graphics::clipLineConvexPolygon({{0, 0}, {1, 1}}, {{0, 0}, {1, 1}}); },
        "two vertices rejected");
    rejects<std::invalid_argument>(
        [&] {
            graphics::clipLineConvexPolygon({{0, 0}, {1, 1}},
                                            {{0, 0}, {10, 0}, {5, 3}, {10, 6}, {0, 6}});
        },
        "concave window rejected");
    rejects<std::invalid_argument>(
        [&] {
            graphics::clipLineConvexPolygon({{0, 0}, {1, 1}},
                                            {{0, 0}, {0, 0}, {10, 0}, {0, 10}});
        },
        "repeated vertices rejected");
    rejects<std::invalid_argument>(
        [&] {
            graphics::clipLineConvexPolygon({{0, 0}, {1, 1}},
                                            {{0, 0}, {1, 1}, {2, 2}, {3, 3}});
        },
        "collinear vertices rejected");
    rejects<std::invalid_argument>(
        [&] {
            graphics::clipLineConvexPolygon(
                {{0, 0}, {std::numeric_limits<double>::quiet_NaN(), 1}}, triangle);
        },
        "non-finite segment rejected");
    rejects<std::invalid_argument>(
        [&] {
            std::vector<PointD> bad = triangle;
            bad[1].x = std::numeric_limits<double>::infinity();
            graphics::clipLineConvexPolygon({{0, 0}, {1, 1}}, bad);
        },
        "non-finite window rejected");

    // 允许相邻共线顶点的凸窗口（带"冗余"顶点的矩形）。
    const std::vector<PointD> collinearOk{{2, 2}, {5, 2}, {8, 2}, {8, 6}, {2, 6}};
    expect(sameSegment(graphics::clipLineConvexPolygon({{0, 4}, {12, 4}}, collinearOk),
                       {2, 4}, {8, 4}), "collinear window vertices allowed");
}


void testReviewRegressions() {
    const double base = 1e9;
    const auto fraction = graphics::clipLineCohenSutherland(
        {{base+0.125,base+0.25},{base+0.875,base+0.75}},
        {base+0.25,base,base+0.75,base+1});
    expect(fraction && fraction->start.x==base+0.25 && fraction->end.x==base+0.75
           && std::fabs(fraction->start.y-(base+1.0/3)) < 1e-7
           && std::fabs(fraction->end.y-(base+2.0/3)) < 1e-7,
           "large offsets must preserve fractional rectangular intersections");
    for (const double huge : {1e200, std::numeric_limits<double>::max()}) {
        expect(sameSegment(graphics::clipLineCohenSutherland(
                   {{-huge,-huge},{huge,huge}}, {0,0,100,100}), {0,0}, {100,100}),
               "finite huge diagonal must cross the window without overflow");
        expect(sameSegment(graphics::clipLineCohenSutherland(
                   {{huge,huge},{-huge,-huge}}, {0,0,100,100}), {100,100}, {0,0}),
               "huge diagonal must preserve reversed endpoint order");
    }
    for (const double offset : {1e9, -1e9}) {
        std::vector<PointD> square{{offset,offset},{offset+1,offset},
                                   {offset+1,offset+1},{offset,offset+1}};
        for (int winding=0; winding<2; ++winding) {
            const auto out=graphics::clipLineConvexPolygon(
                {{offset-1,offset+0.5},{offset+2,offset+0.5}},square);
            // Absolute/equality checks: a relative tolerance at 1e9 could
            // accidentally accept a collapsed one-unit segment.
            expect(out && out->start.x==offset && out->end.x==offset+1
                       && out->start.y==offset+0.5 && out->end.y==offset+0.5,
                   "translated unit square must retain area and distinct intersections");
            std::reverse(square.begin(),square.end());
        }
    }
    rejects<std::invalid_argument>([] {
        graphics::clipLineConvexPolygon({{0,0},{0,0}},
            {{0,3},{2,-3},{-3,1},{3,1},{-2,-3}});
    }, "self-intersecting star must be rejected");
    rejects<std::invalid_argument>([] {
        graphics::clipLineConvexPolygon({{1,1},{2,2}},
            {{0,0},{3,0},{3,3},{0,3},{0,0},{3,0},{3,3},{0,3}});
    }, "nonadjacent duplicates and multiple windings must be rejected");
    rejects<std::invalid_argument>([] {
        graphics::clipLineConvexPolygon({{1,1},{2,2}},
            {{0,0},{2,0},{1,0},{3,0},{3,3},{0,3}});
    }, "collinear backtracking must be rejected");
}

} // namespace

int main() {
    ConsoleEncoding encoding;
    try {
        testCohenSutherland();
        testConvexPolygon();
        testReviewRegressions();
        std::cout << "测试通过：Cohen-Sutherland 矩形裁剪、Cyrus-Beck 凸多边形裁剪；"
                  << "边界包含、水平/竖直/同点退化、非法输入与不可见区分、"
                  << "绕序一致性与暴力采样核对。\n";
    } catch (const std::exception& e) {
        std::cerr << "测试失败：" << e.what() << '\n';
        return 1;
    }
}
