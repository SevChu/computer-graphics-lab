#include "graphics/scan_convert_polygon.hpp"
#include "graphics/polygon.hpp"
#include "../src/console_encoding.hpp"

#include <algorithm>
#include <iostream>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

using graphics::Point;
using graphics::RasterBounds;
using Pixels = std::set<std::pair<int,int>>;

namespace {
void expect(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
template<class Exception, class F>
void rejects(F action, const char* message) {
    try { action(); } catch (const Exception&) { return; }
    throw std::runtime_error(message);
}

Pixels expand(const std::vector<graphics::ScanSpan>& spans, RasterBounds b) {
    Pixels result;
    int previousY = b.yBegin, previousEnd = b.xBegin;
    for (const auto s : spans) {
        expect(s.y >= b.yBegin && s.y < b.yEnd && s.xBegin >= b.xBegin
               && s.xEnd <= b.xEnd && s.xBegin < s.xEnd, "spans must be nonempty and bounded");
        expect(s.y >= previousY && (s.y != previousY || s.xBegin >= previousEnd),
               "spans must be sorted and nonoverlapping");
        previousY = s.y; previousEnd = s.xEnd;
        for (int x = s.xBegin; x < s.xEnd; ++x)
            expect(result.insert({x,s.y}).second, "pixel must be covered once");
    }
    return result;
}

// Independent point-in-polygon ray casting for small coordinates: evaluate
// each pixel against every edge directly, without ET/AET or scanline stepping.
bool rayInside(const std::vector<Point>& v, int x, int y) {
    bool inside = false;
    for (std::size_t i = 0; i < v.size(); ++i) {
        const Point a = v[i], b = v[(i + 1) % v.size()];
        if ((a.y > y) == (b.y > y)) continue;
        const long double at = a.x + (static_cast<long double>(y) - a.y)
            * (static_cast<long double>(b.x) - a.x) / (static_cast<long double>(b.y) - a.y);
        if (at > x) inside = !inside;
    }
    return inside;
}

void verify(const std::vector<Point>& v, RasterBounds bounds = {-5,-5,16,16}) {
    const auto actual = expand(graphics::scanConvertPolygon(v, bounds), bounds);
    Pixels expected;
    for (int y = bounds.yBegin; y < bounds.yEnd; ++y)
        for (int x = bounds.xBegin; x < bounds.xEnd; ++x)
            if (rayInside(v,x,y)) expected.insert({x,y});
    expect(actual == expected, "scan conversion differs from independent pixel classification");
    auto reversed = v;
    std::reverse(reversed.begin(), reversed.end());
    expect(expand(graphics::scanConvertPolygon(reversed, bounds), bounds) == actual,
           "reversing vertex order must preserve fill");
    std::rotate(reversed.begin(), reversed.begin()+1, reversed.end());
    expect(expand(graphics::scanConvertPolygon(reversed, bounds), bounds) == actual,
           "changing starting vertex must preserve fill");
}
} // namespace

int main() {
    ConsoleEncoding encoding;
    try {
        const RasterBounds bounds{-5,-5,16,16};
        const std::vector<Point> rect{{2,2},{8,2},{8,6},{2,6}};
        const auto r = graphics::scanConvertPolygon(rect,bounds);
        expect(r.size() == 4 && r.front().y == 2 && r.back().y == 5, "top included, bottom excluded");
        for (auto span : r) expect(span.xBegin == 2 && span.xEnd == 8, "left included, right excluded");
        verify(rect);
        verify({{2,2},{5,2},{8,2},{8,6},{5,6},{2,6}}); // collinear split edges
        verify({{1,1},{11,4},{4,12}}); // positive and negative fractional slopes
        verify({{-4,-3},{9,-1},{6,9},{-2,5}});
        verify({{5,0},{10,5},{5,10},{0,5}}); // local extrema and shared vertices
        const std::vector<Point> u{{0,0},{10,0},{10,10},{7,10},{7,3},{3,3},{3,10},{0,10}};
        verify(u);
        const auto us = graphics::scanConvertPolygon(u,bounds);
        std::vector<graphics::ScanSpan> row;
        for (auto span : us) if (span.y == 5) row.push_back(span);
        expect(row.size() == 2 && row[0].xBegin == 0 && row[0].xEnd == 3
               && row[1].xBegin == 7 && row[1].xEnd == 10, "concave row must preserve middle gap");
        verify({{0,0},{10,0},{10,8},{8,8},{6,4},{4,8},{2,4},{0,8}});
        verify({{-100,-100},{100,-100},{100,100},{-100,100}}, {0,0,8,6});
        verify({{-20,-20},{-10,-20},{-10,-10},{-20,-10}}, {0,0,8,6});
        verify({{-10,-10},{20,4},{-10,20}}, {0,0,8,6});
        verify({{0,0},{8,3},{0,6}}, {2,2,6,5}); // clipped starts keep intersection phase

        std::vector<Point> grid;
        for (int y=-2; y<=2; ++y) for (int x=-2; x<=2; ++x) grid.push_back({x,y});
        std::size_t triangleCases = 0;
        for (std::size_t a=0; a<grid.size(); ++a)
            for (std::size_t b=a+1; b<grid.size(); ++b)
                for (std::size_t c=b+1; c<grid.size(); ++c) {
                    const auto p=grid[a], q=grid[b], t=grid[c];
                    if ((q.x-p.x)*(t.y-p.y) == (q.y-p.y)*(t.x-p.x)) continue;
                    verify({p,q,t}, {-3,-3,4,4});
                    ++triangleCases;
                }

        const int lo=std::numeric_limits<int>::min(), hi=std::numeric_limits<int>::max();
        const RasterBounds small{0,0,8,6};
        expect(expand(graphics::scanConvertPolygon({{lo,lo},{hi,lo},{hi,hi},{lo,hi}},small),small).size() == 48,
               "huge enclosing polygon must start directly at visible rows");
        const RasterBounds extreme{hi-4,hi-4,hi,hi};
        const auto giantTriangle = graphics::scanConvertPolygon({{lo,lo},{hi,hi-1},{hi,hi}},extreme);
        expect(giantTriangle.size() == 4, "huge fractional edge near integer maximum");
        for (auto s : giantTriangle) expect(s.xBegin == s.y && s.xEnd == s.y+1, "exact rational intersection");
        const RasterBounds nearMin{lo,lo,lo+4,lo+4};
        expect(expand(graphics::scanConvertPolygon({{lo,lo},{lo+4,lo},{lo+4,lo+4},{lo,lo+4}},nearMin),nearMin).size()==16,
               "integer minimum coordinates");
        expect(graphics::scanConvertPolygon(rect,{0,0,0,10}).empty(), "empty raster bounds");
        rejects<std::invalid_argument>([&] { graphics::scanConvertPolygon(rect,{10,0,0,10}); }, "reversed bounds");
        rejects<std::invalid_argument>([&] { graphics::scanConvertPolygon({{0,0},{6,6},{0,6},{6,0}},small); }, "self intersection");
        rejects<std::invalid_argument>([&] { graphics::scanConvertPolygon({{0,0},{1,1},{2,2}},small); }, "degenerate polygon");

        const std::vector<Point> tall{{0,0},{1,0},{1,100001},{0,100001}};
        expect(graphics::scanConvertPolygon(tall,{0,0,1,100000}).size()==100000, "exact row limit");
        rejects<std::length_error>([&] { graphics::scanConvertPolygon(tall,{0,0,1,100001}); }, "scan row limit");
        const std::vector<Point> large{{0,0},{4001,0},{4001,4000},{0,4000}};
        expect(graphics::scanConvertPolygon(large,{0,0,4000,4000}).size()==4000, "exact filled-pixel limit");
        rejects<std::length_error>([&] { graphics::scanConvertPolygon(large,{0,0,4001,4000}); }, "filled-pixel limit");
        std::vector<Point> comb{{0,0},{63,0},{63,50000}};
        for (int x=62; x>=2; x-=2) {
            comb.push_back({x,50000}); comb.push_back({x,1});
            comb.push_back({x-1,1}); comb.push_back({x-1,50000});
        }
        comb.push_back({0,50000});
        graphics::validatePolygonPath(comb); // exactly 128 valid vertices
        // 32 narrow spans per row: exceeds span count before pixel/row limits.
        rejects<std::length_error>([&] { graphics::scanConvertPolygon(comb,{0,0,63,50000}); }, "span resource limit");
        std::cout << "测试通过：水平扫描线、凹多边形分段、顶点与水平边、画布边界、精确交点、资源上限；"
                  << triangleCases << " 个三角形与独立逐像素判定一致。\n";
    } catch (const std::exception& e) {
        std::cerr << "测试失败：" << e.what() << '\n';
        return 1;
    }
}
