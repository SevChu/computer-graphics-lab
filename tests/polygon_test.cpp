#include "graphics/polygon.hpp"
#include "interaction/polygon_tool.hpp"
#include "../src/console_encoding.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using graphics::Point;

namespace {
void expect(bool value, const char* what) {
    if (!value) throw std::runtime_error(what);
}
bool same(Point a, Point b) { return a.x == b.x && a.y == b.y; }

template<class Exception, class Action>
void rejects(Action action, const char* what) {
    try { action(); } catch (const Exception&) { return; }
    throw std::runtime_error(what);
}

void validBothDirections(std::vector<Point> v) {
    graphics::validatePolygonPath(v);
    std::reverse(v.begin(), v.end());
    graphics::validatePolygonPath(v);
}

void invalidBothDirections(std::vector<Point> v) {
    rejects<std::invalid_argument>([&] { graphics::validatePolygonPath(v); }, "invalid polygon accepted");
    std::reverse(v.begin(), v.end());
    rejects<std::invalid_argument>([&] { graphics::validatePolygonPath(v); }, "reversed invalid polygon accepted");
}
} // namespace

int main() {
    ConsoleEncoding encoding;
    try {
        validBothDirections({{0,0},{8,0},{8,6},{0,6}});
        validBothDirections({{0,0},{8,0},{8,6},{4,3},{0,6}}); // concave
        validBothDirections({{0,0},{4,0},{8,0},{8,6},{0,6}}); // straight continuation
        validBothDirections({{-10,-10},{-2,-10},{-6,-4}});
        invalidBothDirections({});
        invalidBothDirections({{0,0}});
        invalidBothDirections({{0,0},{3,0}});
        invalidBothDirections({{0,0},{3,0},{6,0}});
        invalidBothDirections({{0,0},{6,0},{6,6},{0,0}}); // repeated first
        invalidBothDirections({{0,0},{6,0},{6,0},{0,6}});
        invalidBothDirections({{0,0},{6,6},{0,6},{6,0}}); // bow tie
        invalidBothDirections({{0,0},{6,0},{6,6},{3,0},{0,6}}); // vertex touches edge
        invalidBothDirections({{0,0},{6,0},{2,0},{2,6}}); // adjacent overlap
        validBothDirections({{0,0},{6,0},{6,6},{-2,0}}); // straight continuation at seam
        invalidBothDirections({{0,0},{6,0},{6,6},{2,0}}); // overlap at closing seam
        invalidBothDirections({{0,0},{8,0},{8,8},{2,8},{2,0},{6,0},{6,-2},{0,-2}});

        const std::vector<Point> closingCross = {{0,0},{6,0},{6,6},{8,6},{8,2}};
        graphics::validatePolygonPath(closingCross, false);
        invalidBothDirections(closingCross);

        const int lo = std::numeric_limits<int>::min(), hi = std::numeric_limits<int>::max();
        validBothDirections({{lo,lo},{hi,lo},{hi,hi},{lo,hi}});
        invalidBothDirections({{lo,lo},{hi,hi},{lo,hi},{hi,lo}});
        // Cross product is exactly -1 despite two nearly 2^64 products.
        validBothDirections({{lo,lo},{hi,hi-1},{hi-1,hi-2}});

        const std::vector<Point> rectangle = {{10,10},{14,10},{14,13},{10,13}};
        const auto outline = graphics::rasterizePolygonPath(rectangle);
        expect(outline.size() == 14, "rectangle perimeter count");
        expect(same(outline.front(), rectangle.front()), "outline starts at first vertex");
        expect(!same(outline.front(), outline.back()), "no duplicate closing start pixel");
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const auto a = outline[i], b = outline[(i+1) % outline.size()];
            const auto dx = std::abs(std::int64_t(a.x) - b.x);
            const auto dy = std::abs(std::int64_t(a.y) - b.y);
            expect(std::max(dx,dy) == 1, "closed outline is pixel-continuous");
            expect(a.x == 10 || a.x == 14 || a.y == 10 || a.y == 13, "outline must not fill interior");
        }
        for (auto p : rectangle)
            expect(std::count_if(outline.begin(), outline.end(), [p](Point q) { return same(p,q); }) == 1,
                   "shared vertex appears once");
        const auto open = graphics::rasterizePolygonPath(rectangle, false);
        expect(open.size() == 12 && same(open.back(), rectangle.back()), "open chain includes final endpoint");
        expect(graphics::rasterizePolygonPath({}, false).empty(), "empty preview");
        expect(graphics::rasterizePolygonPath({{2,3}}, false).size() == 1, "single-point preview");
        const auto nearLimit = graphics::rasterizePolygonPath({{hi-4,hi-3},{hi,hi-3},{hi,hi},{hi-4,hi}});
        expect(nearLimit.size() == 14, "short outline at integer boundary");
        expect(graphics::rasterizePolygonPath({{0,0},{49999,0},{49999,1},{0,1}}).size() == 100000,
               "exact total outline limit");
        rejects<std::length_error>([] { graphics::rasterizePolygonPath({{0,0},{50000,0},{50000,1},{0,1}}); },
                                   "total perimeter limit");
        rejects<std::length_error>([] { graphics::rasterizePolygonPath({{0,0},{100000,0},{100000,1},{0,1}}); },
                                   "single edge limit");

        interaction::PolygonTool tool;
        tool.click({0,0}); tool.click({6,0});
        rejects<std::invalid_argument>([&] { tool.finish(); }, "too few vertices to finish");
        expect(tool.vertices().size() == 2, "failed finish preserves draft");
        rejects<std::invalid_argument>([&] { tool.click({2,0}); }, "incremental adjacent overlap");
        expect(tool.vertices().size() == 2, "failed click preserves draft");
        tool.click({6,6}); tool.click({8,6}); tool.click({8,2});
        rejects<std::invalid_argument>([&] { tool.finish(); }, "closing edge must be checked");
        expect(tool.vertices().size() == 5, "failed closure preserves all points");
        tool.undo(); tool.undo(); tool.click({0,6});
        expect(tool.finish().vertices.size() == 4 && tool.vertices().size() == 4,
               "finish returns geometry without consuming before application commit");
        rejects<std::invalid_argument>([&] { tool.click({6,-2}); }, "incremental crossing");
        tool.cancel(); tool.undo();
        expect(tool.vertices().empty(), "cancel and empty undo");
        for (std::size_t i = 0; i < graphics::kMaxPolygonVertices; ++i)
            tool.click({static_cast<int>(i),0});
        rejects<std::length_error>([&] { tool.click({128,0}); }, "vertex limit");
        expect(tool.vertices().size() == graphics::kMaxPolygonVertices, "vertex overflow preserves draft");
        std::cout << "测试通过：凹凸多边形、相交/接触/重叠、闭合边、整数极值、轮廓连续性和选点恢复。\n";
    } catch (const std::exception& e) {
        std::cerr << "测试失败：" << e.what() << '\n';
        return 1;
    }
}
