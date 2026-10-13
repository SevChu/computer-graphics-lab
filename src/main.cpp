#include "graphics/types.hpp"
#include "graphics/rasterize_line.hpp"
#include "graphics/rasterize_arc.hpp"
#include "graphics/rasterize_stroke.hpp"
#include "graphics/arc_segment.hpp"
#include "graphics/arc_by_endpoints.hpp"
#include "graphics/canvas.hpp"
#include "graphics/polygon.hpp"
#include "graphics/scan_convert_polygon.hpp"
#include "graphics/clip_line.hpp"
#include "interaction/line_tool.hpp"
#include "interaction/arc_tool.hpp"
#include "interaction/arc3_tool.hpp"
#include "interaction/polygon_tool.hpp"
#include "console_encoding.hpp"
#include "canvas_window.hpp"
#include "graphics/scanline_fill.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;
enum class DrawMode { Line, Arc, Arc3, Polygon, Fill };

bool parsePolygon(const std::string& input, graphics::Polygon& polygon) {
    std::istringstream stream(input);
    std::vector<graphics::Point> vertices;
    while (stream >> std::ws, !stream.eof()) {
        graphics::Point point;
        if (!(stream >> point.x >> point.y)) return false;
        vertices.push_back(point);
        if (vertices.size() > graphics::kMaxPolygonVertices + 1) return false;
    }
    // Console input may explicitly repeat the closing vertex.
    if (vertices.size() > 1 && vertices.front().x == vertices.back().x
        && vertices.front().y == vertices.back().y) vertices.pop_back();
    polygon.vertices = std::move(vertices);
    return true;
}

bool parseLine(const std::string& input, graphics::LineSegment& line) {
    std::istringstream stream(input);
    graphics::LineSegment candidate;
    if (!(stream >> candidate.start.x >> candidate.start.y
                 >> candidate.end.x >> candidate.end.y)) return false;
    stream >> std::ws;
    if (!stream.eof()) return false;
    line = candidate;
    return true;
}

bool parseArc(const std::string& input, graphics::ArcSegment& arc) {
    std::istringstream stream(input);
    graphics::Point center;
    int radius = 0;
    double startDeg = 0.0, endDeg = 0.0;
    if (!(stream >> center.x >> center.y >> radius >> startDeg >> endDeg)) return false;
    stream >> std::ws;
    if (!stream.eof() || radius <= 0
        || !std::isfinite(startDeg) || !std::isfinite(endDeg)) return false;

    graphics::ArcSegment candidate;
    candidate.center        = center;
    candidate.radius        = radius;
    candidate.startAngleRad = std::fmod(startDeg, 360.0) * (kPi / 180.0);
    candidate.endAngleRad   = std::fmod(endDeg, 360.0) * (kPi / 180.0);
    arc = candidate;
    return true;
}

// a2 x1 y1 x2 y2 r side：两点 + 半径 + 圆心侧（挑战问题）
bool parseArcByEndpoints(const std::string& input, graphics::ArcByEndpoints& arc) {
    std::istringstream stream(input);
    double radius = 0.0;
    int side = 1;
    if (!(stream >> arc.start.x >> arc.start.y >> arc.end.x >> arc.end.y
                 >> radius >> side)) return false;
    stream >> std::ws;
    if (!stream.eof()) return false;

    arc.radius = radius;
    arc.side = side;
    return true;
}

// a3 x1 y1 x2 y2 x3 y3：三点圆弧，弧从起点经第三点走向终点（挑战问题）
bool parseArcThroughThree(const std::string& input,
                          graphics::ArcThroughThreePoints& arc) {
    std::istringstream stream(input);
    if (!(stream >> arc.start.x >> arc.start.y
                 >> arc.end.x >> arc.end.y
                 >> arc.through.x >> arc.through.y)) return false;
    stream >> std::ws;
    return stream.eof();
}

// clip x1 y1 x2 y2 xMin yMin xMax yMax：矩形窗口裁剪（实验二任务3）
bool parseClipRect(const std::string& input, graphics::SegmentD& segment,
                   graphics::RectD& rect) {
    std::istringstream stream(input);
    if (!(stream >> segment.start.x >> segment.start.y
                 >> segment.end.x >> segment.end.y
                 >> rect.xMin >> rect.yMin >> rect.xMax >> rect.yMax)) return false;
    stream >> std::ws;
    return stream.eof();
}

// clipc x1 y1 x2 y2 vx1 vy1 vx2 vy2 ...：凸多边形窗口裁剪（挑战问题）
bool parseClipConvex(const std::string& input, graphics::SegmentD& segment,
                     std::vector<graphics::PointD>& window) {
    std::istringstream stream(input);
    if (!(stream >> segment.start.x >> segment.start.y
                 >> segment.end.x >> segment.end.y)) return false;
    while (stream >> std::ws, !stream.eof()) {
        graphics::PointD vertex;
        if (!(stream >> vertex.x >> vertex.y)) return false;
        window.push_back(vertex);
    }
    return !window.empty();
}

// 裁剪后的浮点端点转回整数像素；false 表示超出整数范围。
bool toPixel(graphics::PointD point, graphics::Point& pixel) {
    const double roundedX = std::round(point.x);
    const double roundedY = std::round(point.y);
    constexpr double kMin = static_cast<double>(std::numeric_limits<int>::min());
    constexpr double kMax = static_cast<double>(std::numeric_limits<int>::max());
    if (!std::isfinite(roundedX) || !std::isfinite(roundedY)
        || roundedX < kMin || roundedX > kMax
        || roundedY < kMin || roundedY > kMax) return false;
    pixel = {static_cast<int>(roundedX), static_cast<int>(roundedY)};
    return true;
}

// w n：设置线宽（1..kMaxStrokeWidth）
bool parseWidth(const std::string& input, int& width) {
    std::istringstream stream(input);
    int value = 0;
    if (!(stream >> value)) return false;
    stream >> std::ws;
    if (!stream.eof()) return false;
    width = value;
    return true;
}

// rgb r g b：设置颜色分量（0..255）
bool parseColor(const std::string& input, graphics::Color& color) {
    std::istringstream stream(input);
    int r = 0, g = 0, b = 0;
    if (!(stream >> r >> g >> b)) return false;
    stream >> std::ws;
    if (!stream.eof() || r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255) {
        return false;
    }
    color = graphics::Color{static_cast<std::uint8_t>(r),
                            static_cast<std::uint8_t>(g),
                            static_cast<std::uint8_t>(b)};
    return true;
}

bool isFullCircle(double startRad, double endRad) {
    const double s = std::fmod(startRad, 2.0 * kPi);
    const double e = std::fmod(endRad, 2.0 * kPi);
    return std::fabs(std::remainder(s - e, 2.0 * kPi)) < 1e-9;
}

} // namespace

int main() {
    ConsoleEncoding consoleEncoding;

    std::vector<graphics::LineSegment> lines;
    std::vector<graphics::ArcSegment>  arcs;
    std::vector<graphics::ArcByEndpoints>       arcsByEndpoints;
    std::vector<graphics::ArcThroughThreePoints> arcsThroughThree;
    std::vector<graphics::Polygon> polygons;
    // Zero-area clipping windows are lines/points, not invalid Polygon objects.
    std::vector<graphics::LineSegment> degenerateClipWindows;
    graphics::Canvas canvas(800, 600);
    std::optional<graphics::Canvas> polygonPreview;
    interaction::LineTool lineTool;
    interaction::ArcTool  arcTool;
    interaction::Arc3Tool arc3Tool;
    interaction::PolygonTool polygonTool;
    graphics::StrokeStyle currentStyle;
    graphics::FillStyle currentFill;
    DrawMode mode = DrawMode::Line;

    std::cout << "计算机图形学实验：直线 / 圆弧 / 多边形扫描线填充\n"
              << "直线模式键盘输入：起点 x、起点 y、终点 x、终点 y。\n"
              << "圆弧模式键盘输入：圆心 x、圆心 y、半径、起始角(度)、终止角(度)。\n"
              << "  角度按屏幕逆时针：0° 右，90° 上，180° 左，-90° 下。\n"
              << "  起始角 = 终止角（或相差 360°）时绘制整圆。\n"
              << "三点圆弧模式：用鼠标依次点击起点、终点、弧上一点。\n"
              << "多边形：选择左侧工具，左键逐点输入，Enter闭合，Backspace撤回一点。\n"
              << "  键盘 poly x1 y1 x2 y2 x3 y3 ... 直接提交多边形。\n"
              << "  poly 切换多边形工具；done 完成鼠标选点；undo 撤回一点。\n"
              << "  支持凹、凸简单多边形，默认浅蓝填充；轮廓使用当前颜色、线型和线宽。\n"
              << "  fill on|off 开关多边形填充；\nfillrgb r g b 设置填充色，rgb 设置轮廓色。\n"
              <<"\n"
              << "挑战问题（任意模式可输入）：\n"
              << "  a2 x1 y1 x2 y2 r side  两点+半径画弧，side=±1 选圆心侧\n"
              << "  a3 x1 y1 x2 y2 x3 y3  三点画弧，弧从起点经第三点走向终点\n"
              << "实验二任务3（任意模式可输入）：\n"
              << "  clip x1 y1 x2 y2 xMin yMin xMax yMax  Cohen-Sutherland 矩形窗口裁剪\n"
              << "  clipc x1 y1 x2 y2 vx1 vy1 vx2 vy2 ...  凸多边形窗口裁剪（挑战问题）\n"
              << "  窗口轮廓以灰色虚线绘制；可见部分按当前颜色、线型和线宽绘制。\n"
              << "样式命令：w n 设置线宽，ls solid|dash 设置线型，rgb r g b 设置颜色。\n"
              << "点击左侧工具直接选择模式；输入 m 仍可循环切换。\n"
              << "输入 c 清空，输入 q 退出。\n"
              << "鼠标：直线两次点击；圆弧三次点击（圆心→起点→终点）；\n"
              << "      三点圆弧三次点击（起点→终点→弧上一点）。\n";

    const auto cancelTools = [&] {
        lineTool.cancel(); arcTool.cancel(); arc3Tool.cancel(); polygonTool.cancel();
        polygonPreview.reset();
    };

    // Preview is separate from committed pixels. Cancellation never erases
    // previous drawings, including shapes underneath the temporary polyline.
    const auto refreshPolygonPreview = [&] {
        if (polygonTool.vertices().empty()) { polygonPreview.reset(); return; }
        auto preview = canvas;
        const auto pixels = graphics::rasterizePolygonPath(polygonTool.vertices(), false);
        for (auto point : pixels) preview.setPixel(point, {50, 110, 220});
        for (const auto point : polygonTool.vertices()) {
            for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) {
                const auto x = std::int64_t(point.x) + dx, y = std::int64_t(point.y) + dy;
                if (x >= 0 && x < preview.width() && y >= 0 && y < preview.height())
                    preview.setPixel({static_cast<int>(x), static_cast<int>(y)}, {50, 110, 220});
            }
        }
        polygonPreview = std::move(preview);
    };

    const auto submitPolygon = [&](const graphics::Polygon& polygon) {
        try {
            const auto centerline = graphics::rasterizePolygonPath(polygon.vertices);
            const auto coverage = graphics::rasterizeStroke(centerline, polygon.stroke, true);
            const auto spans = polygon.fill.enabled
                ? graphics::scanConvertPolygon(polygon.vertices, {0, 0, canvas.width(), canvas.height()})
                : std::vector<graphics::ScanSpan>{};
            // Validate/generate everything before committing any geometry/pixels.
            polygons.push_back(polygon);
            std::size_t filled = 0;
            for (const auto span : spans) filled += canvas.fillSpan(span, polygon.fill.color);
            // Outline goes last, so the fill never paints over the stroke.
            for (auto point : coverage) canvas.setPixel(point, polygon.stroke.color);
            std::cout << "已保存第 " << polygons.size() << " 个多边形，"
                      << polygon.vertices.size() << " 个顶点，轮廓覆盖 "
                      << coverage.size() << " 个像素；";
            if (polygon.fill.enabled) {
                std::cout << "扫描线填充 " << filled << " 个像素，"
                          << spans.size() << " 个水平区间。\n";
            } else {
                std::cout << "仅绘制轮廓。\n";
            }
            return true;
        } catch (const std::invalid_argument& error) {
            std::cout << "多边形无效：" << error.what() << " 本次未保存。\n";
        } catch (const std::length_error& error) {
            std::cout << "多边形超过限制：" << error.what() << " 本次未保存。\n";
        }
        return false;
    };

    const auto finishPolygon = [&] {
        if (mode != DrawMode::Polygon) return;
        try {
            if (submitPolygon(polygonTool.finish(currentStyle, currentFill))) {
                polygonTool.cancel(); polygonPreview.reset();
            }
        } catch (const std::invalid_argument& error) {
            std::cout << "无法闭合：" << error.what() << " 已保留选点，可继续选点或撤回。\n";
        }
    };

    const auto undoPolygonPoint = [&] {
        if (mode != DrawMode::Polygon) return;
        polygonTool.undo();
        refreshPolygonPreview();
        std::cout << "多边形当前有 " << polygonTool.vertices().size() << " 个待选顶点。\n";
    };

    // 中心线 → 线型/线宽覆盖 → 画布；返回覆盖像素数，失败返回 nullopt。
    const auto drawCoverage = [&](const std::vector<graphics::Point>& centerline,
                                  const graphics::StrokeStyle& stroke,
                                  bool closed,
                                  const char* what) -> std::optional<std::size_t> {
        std::vector<graphics::Point> coverage;
        try {
            coverage = graphics::rasterizeStroke(centerline, stroke, closed);
        } catch (const std::length_error&) {
            std::cout << what << "的覆盖像素超过上限；本条图形未保存。\n";
            return std::nullopt;
        } catch (const std::invalid_argument&) {
            std::cout << what << "扩宽后超出整数坐标范围；本条图形未保存。\n";
            return std::nullopt;
        }
        for (const auto pixel : coverage) canvas.setPixel(pixel, stroke.color);
        return coverage.size();
    };

    const auto submitLine = [&](const graphics::LineSegment& line) {
        std::vector<graphics::Point> centerline;
        try {
            centerline = graphics::rasterizeLine(line.start, line.end);
        } catch (const std::length_error&) {
            std::cout << "线段过长；本条线段未保存。\n";
            return false;
        }
        const auto coverageCount = drawCoverage(centerline, line.stroke, false, "线段");
        if (!coverageCount) return false;
        lines.push_back(line);
        std::cout << "已保存第 " << lines.size() << " 条线段，线宽 "
                  << line.stroke.width << "，覆盖 " << *coverageCount << " 个像素。\n";
        return true;
    };

    const auto submitArc = [&](const graphics::ArcSegment& arc) {
        std::vector<graphics::Point> centerline;
        try {
            centerline = graphics::rasterizeArc(arc.center, arc.radius,
                                                arc.startAngleRad, arc.endAngleRad);
        } catch (const std::length_error&) {
            std::cout << "圆弧半径过大；本条圆弧未保存。\n";
            return false;
        } catch (const std::invalid_argument&) {
            std::cout << "圆弧参数无效或超出整数坐标范围；本条圆弧未保存。\n";
            return false;
        }
        const bool closed = isFullCircle(arc.startAngleRad, arc.endAngleRad);
        const auto coverageCount = drawCoverage(centerline, arc.stroke, closed, "圆弧");
        if (!coverageCount) return false;
        arcs.push_back(arc);
        std::cout << "已保存第 " << arcs.size() << " 条圆弧，半径 "
                  << arc.radius << "，中心线 " << centerline.size()
                  << " 个像素，覆盖 " << *coverageCount << " 个像素。\n";
        return true;
    };

    const auto submitArcByEndpoints = [&](const graphics::ArcByEndpoints& arc) {
        std::vector<graphics::Point> centerline;
        try {
            centerline = graphics::rasterizeArc(arc);
        } catch (const std::invalid_argument& error) {
            std::cout << "两点圆弧无解：" << error.what() << '\n';
            return false;
        } catch (const std::length_error&) {
            std::cout << "两点圆弧超过像素上限；本条圆弧未保存。\n";
            return false;
        }
        const auto coverageCount = drawCoverage(centerline, arc.stroke, false, "圆弧");
        if (!coverageCount) return false;
        arcsByEndpoints.push_back(arc);
        std::cout << "已保存第 " << arcsByEndpoints.size()
                  << " 条两点圆弧，覆盖 " << *coverageCount << " 个像素。\n";
        return true;
    };

    const auto submitArcThroughThree = [&](const graphics::ArcThroughThreePoints& arc) {
        std::vector<graphics::Point> centerline;
        try {
            centerline = graphics::rasterizeArc(arc);
        } catch (const std::invalid_argument& error) {
            std::cout << "三点圆弧无解：" << error.what() << '\n';
            return false;
        } catch (const std::length_error&) {
            std::cout << "三点圆弧超过像素上限；本条圆弧未保存。\n";
            return false;
        }
        const auto coverageCount = drawCoverage(centerline, arc.stroke, false, "圆弧");
        if (!coverageCount) return false;
        arcsThroughThree.push_back(arc);
        std::cout << "已保存第 " << arcsThroughThree.size()
                  << " 条三点圆弧，覆盖 " << *coverageCount << " 个像素。\n";
        return true;
    };

    // 裁剪演示：窗口轮廓（灰色虚线、无填充）+ 裁剪后线段（当前样式）。
    // 浮点裁剪结果先取整为像素端点，再交给 Bresenham 与线宽线型模块。
    const auto submitClipDemo = [&](const std::optional<graphics::SegmentD>& clipped,
                                    const std::vector<graphics::Point>& windowPixels,
                                    const char* algorithm) {
        try {
            // Rounding a narrow floating-point window may also collapse edges.
            std::vector<graphics::Point> vertices;
            for (const auto p : windowPixels) {
                if (vertices.empty() || p.x != vertices.back().x || p.y != vertices.back().y)
                    vertices.push_back(p);
            }
            if (vertices.size() > 1 && vertices.front().x == vertices.back().x
                && vertices.front().y == vertices.back().y) vertices.pop_back();
            if (vertices.empty()) throw std::invalid_argument("裁剪窗口没有可显示的顶点。");
            const graphics::StrokeStyle windowStyle{{150,150,150}, 1, graphics::LineStyle::Dashed};
            const bool degenerate = vertices.size() <= 2;
            graphics::Polygon windowPolygon;
            windowPolygon.vertices = vertices;
            windowPolygon.stroke = windowStyle;
            windowPolygon.fill.enabled = false;
            const graphics::LineSegment windowLine{vertices.front(), vertices.back(), windowStyle};
            const auto outline = degenerate
                ? graphics::rasterizeLine(windowLine.start, windowLine.end)
                : graphics::rasterizePolygonPath(vertices);
            const auto windowCoverage = graphics::rasterizeStroke(outline, windowStyle, !degenerate);
            graphics::LineSegment visible;
            std::vector<graphics::Point> lineCoverage;
            if (clipped) {
                if (!toPixel(clipped->start, visible.start) || !toPixel(clipped->end, visible.end))
                    throw std::invalid_argument("裁剪结果超出整数坐标范围。");
                visible.stroke = currentStyle;
                lineCoverage = graphics::rasterizeStroke(
                    graphics::rasterizeLine(visible.start, visible.end), visible.stroke);
            }

            // Finish all validation, rasterization and allocations before writing
            // any pixels or changing saved object counts. A failed line leaves no frame.
            if (degenerate) degenerateClipWindows.reserve(degenerateClipWindows.size() + 1);
            else polygons.reserve(polygons.size() + 1);
            if (clipped) lines.reserve(lines.size() + 1);
            if (degenerate) degenerateClipWindows.push_back(windowLine);
            else polygons.push_back(std::move(windowPolygon));
            if (clipped) lines.push_back(visible);
            for (const auto p : windowCoverage) canvas.setPixel(p, windowStyle.color);
            for (const auto p : lineCoverage) canvas.setPixel(p, currentStyle.color);
            if (degenerate) {
                std::cout << "已保存退化裁剪窗口（线段或点），覆盖 " << windowCoverage.size() << " 个像素。\n";
            } else {
                std::cout << "已保存第 " << polygons.size() << " 个多边形（裁剪窗口），轮廓覆盖 "
                          << windowCoverage.size() << " 个像素。\n";
            }
            if (clipped) {
                std::cout << "已保存第 " << lines.size() << " 条线段，线宽 " << currentStyle.width
                          << "，覆盖 " << lineCoverage.size() << " 个像素。\n";
            } else {
                std::cout << algorithm << "：线段完全位于裁剪窗口之外，仅绘制窗口轮廓。\n";
            }
            cancelTools();
            return true;
        } catch (const std::invalid_argument& error) {
            std::cout << "裁剪绘制无效：" << error.what() << " 本次未保存。\n";
        } catch (const std::length_error& error) {
            std::cout << "裁剪绘制超过限制：" << error.what() << " 本次未保存。\n";
        }
        return false;
    };

    const auto selectMode = [&](DrawMode selected) {
        if (selected == mode) return; // 重选当前工具不丢失已选起点。
        mode = selected;
        cancelTools();
        std::cout << "已切换到"
          << (mode == DrawMode::Line ? "直线"
              : mode == DrawMode::Arc ? "圆心角圆弧"
              : mode == DrawMode::Arc3 ? "三点圆弧"
              : mode == DrawMode::Polygon ? "多边形"
              : "区域填充")
          << "模式。\n";
    };

    const auto handleInput = [&](const std::string& input) {
        if (input == "q" || input == "Q") return false;
        if (input == "m" || input == "M") {
           selectMode(mode == DrawMode::Line ? DrawMode::Arc
         : mode == DrawMode::Arc ? DrawMode::Arc3
         : mode == DrawMode::Arc3 ? DrawMode::Polygon
         : mode == DrawMode::Polygon ? DrawMode::Fill
                                     : DrawMode::Line);
            return true;
        }
        if (input == "c" || input == "C") {
            lines.clear(); arcs.clear();
            arcsByEndpoints.clear(); arcsThroughThree.clear();
            polygons.clear();
            degenerateClipWindows.clear();
            canvas.clear();
            cancelTools();
            std::cout << "已清空画布和图形数据。\n";
            return true;
        }

        if (input == "poly") { selectMode(DrawMode::Polygon); return true; }
        if ((input.empty() || input == "done") && mode == DrawMode::Polygon) {
            finishPolygon(); return true;
        }
        if (input == "undo" && mode == DrawMode::Polygon) {
            undoPolygonPoint(); return true;
        }
        if (input.rfind("poly ", 0) == 0) {
            graphics::Polygon polygon;
            if (!parsePolygon(input.substr(5), polygon)) {
                std::cout << "输入无效：poly 后需要成对的整数顶点坐标，最多128个顶点。\n";
            } else {
                polygon.stroke = currentStyle;
                polygon.fill = currentFill;
                if (submitPolygon(polygon)) cancelTools();
            }
            return true;
        }
        if (input.rfind("flood ", 0) == 0) {
            std::istringstream stream(input.substr(6));
            graphics::Point seed;
            if (!(stream >> seed.x >> seed.y)) {
                std::cout << "输入无效：flood 需要 x y 两个整数。\n";
            } else {
                stream >> std::ws;
                if (!stream.eof()) {
                    std::cout << "输入无效：flood 只接受 x y 两个整数。\n";
                } else {
                    const std::size_t filled =
                        graphics::scanlineFill(canvas, seed, currentFill.color);
                    std::cout << "扫描线种子填充已改写 " << filled << " 个像素。\n";
                }
            }
            return true;
        }

        // Fill configuration is independent of stroke configuration.
        if (input.rfind("fill ", 0) == 0) {
            const auto value = input.substr(5);
            if (value == "on" || value == "off") {
                currentFill.enabled = value == "on";
                std::cout << (currentFill.enabled ? "已开启多边形填充。\n" : "已关闭多边形填充。\n");
            } else {
                std::cout << "输入无效：fill 只能指定 on 或 off。\n";
            }
            return true;
        }
        if (input.rfind("fillrgb ", 0) == 0) {
            graphics::Color color;
            if (parseColor(input.substr(8), color)) {
                currentFill.color = color;
                std::cout << "填充颜色已设置为 (" << int(color.red) << ", "
                          << int(color.green) << ", " << int(color.blue) << ")。\n";
            } else {
                std::cout << "输入无效：填充颜色需为三个 0..255 的整数。\n";
            }
            return true;
        }

        // ---- 样式命令（任意模式可用）----
        if (input.rfind("w ", 0) == 0) {
            int width = 0;
            if (!parseWidth(input.substr(2), width) || width < 1
                || width > graphics::kMaxStrokeWidth) {
                std::cout << "输入无效：线宽需为 1.." << graphics::kMaxStrokeWidth
                          << " 的整数。\n";
            } else {
                currentStyle.width = width;
                std::cout << "线宽已设置为 " << width << "。\n";
            }
            return true;
        }
        if (input.rfind("ls ", 0) == 0) {
            const std::string value = input.substr(3);
            if (value == "solid") {
                currentStyle.lineStyle = graphics::LineStyle::Solid;
                std::cout << "线型已设置为实线。\n";
            } else if (value == "dash") {
                currentStyle.lineStyle = graphics::LineStyle::Dashed;
                std::cout << "线型已设置为虚线。\n";
            } else {
                std::cout << "输入无效：线型只能是 solid 或 dash。\n";
            }
            return true;
        }
        if (input.rfind("rgb ", 0) == 0) {
            graphics::Color color;
            if (!parseColor(input.substr(4), color)) {
                std::cout << "输入无效：颜色需为三个 0..255 的整数。\n";
            } else {
                currentStyle.color = color;
                std::cout << "颜色已设置为 (" << int(color.red) << ", "
                          << int(color.green) << ", " << int(color.blue) << ")。\n";
            }
            return true;
        }

        // ---- 挑战问题：端点指定的圆弧段 ----
        if (input.rfind("a2 ", 0) == 0) {
            graphics::ArcByEndpoints arc;
            if (!parseArcByEndpoints(input.substr(3), arc)) {
                std::cout << "输入无效：a2 需要 x1 y1 x2 y2 半径 side(±1)。\n";
            } else {
                arc.stroke = currentStyle;
                if (submitArcByEndpoints(arc)) {
                    cancelTools();
                }
            }
            return true;
        }
        if (input.rfind("a3 ", 0) == 0) {
            graphics::ArcThroughThreePoints arc;
            if (!parseArcThroughThree(input.substr(3), arc)) {
                std::cout << "输入无效：a3 需要 x1 y1 x2 y2 x3 y3。\n";
            } else {
                arc.stroke = currentStyle;
                if (submitArcThroughThree(arc)) {
                    cancelTools();
                }
            }
            return true;
        }

        // ---- 实验二任务3：Cohen-Sutherland 矩形窗口裁剪 ----
        if (input.rfind("clip ", 0) == 0) {
            graphics::SegmentD segment;
            graphics::RectD rect;
            if (!parseClipRect(input.substr(5), segment, rect)) {
                std::cout << "输入无效：clip 需要 x1 y1 x2 y2 xMin yMin xMax yMax。\n";
                return true;
            }
            try {
                const auto clipped = graphics::clipLineCohenSutherland(segment, rect);
                graphics::Point tl, tr, br, bl;
                const bool windowFits = toPixel({rect.xMin, rect.yMin}, tl)
                    && toPixel({rect.xMax, rect.yMin}, tr)
                    && toPixel({rect.xMax, rect.yMax}, br)
                    && toPixel({rect.xMin, rect.yMax}, bl);
                if (!windowFits) {
                    std::cout << "裁剪窗口超出整数坐标范围；本次未保存。\n";
                } else {
                    submitClipDemo(clipped, {tl, tr, br, bl}, "Cohen-Sutherland 裁剪");
                }
            } catch (const std::invalid_argument& error) {
                std::cout << "裁剪输入无效：" << error.what() << " 本次未保存。\n";
            }
            return true;
        }

        // ---- 挑战问题：任意凸多边形窗口裁剪 ----
        if (input.rfind("clipc ", 0) == 0) {
            graphics::SegmentD segment;
            std::vector<graphics::PointD> window;
            if (!parseClipConvex(input.substr(6), segment, window)) {
                std::cout << "输入无效：clipc 需要 x1 y1 x2 y2 及至少 3 个窗口顶点坐标。\n";
                return true;
            }
            try {
                const auto clipped = graphics::clipLineConvexPolygon(segment, window);
                std::vector<graphics::Point> windowPixels;
                bool windowFits = true;
                for (const auto vertex : window) {
                    graphics::Point pixel;
                    if (!toPixel(vertex, pixel)) { windowFits = false; break; }
                    windowPixels.push_back(pixel);
                }
                if (!windowFits) {
                    std::cout << "裁剪窗口超出整数坐标范围；本次未保存。\n";
                } else {
                    submitClipDemo(clipped, windowPixels, "凸多边形窗口裁剪");
                }
            } catch (const std::invalid_argument& error) {
                std::cout << "裁剪输入无效：" << error.what() << " 本次未保存。\n";
            }
            return true;
        }

        if (mode == DrawMode::Line) {
            graphics::LineSegment line;
            if (!parseLine(input, line)) {
                std::cout << "输入无效：直线模式需要 4 个整数（x1 y1 x2 y2）。\n";
            } else {
                line.stroke = currentStyle;
                if (submitLine(line)) { lineTool.cancel(); }
            }
        } else if (mode == DrawMode::Arc) {
            graphics::ArcSegment arc;
            if (!parseArc(input, arc)) {
                std::cout << "输入无效：圆弧模式需要 x y 半径 起始角度和终点角度。\n";
            } else {
                arc.stroke = currentStyle;
                if (submitArc(arc)) { arcTool.cancel(); }
            }
        } else if (mode == DrawMode::Arc3) {
            std::cout << "三点圆弧模式请用鼠标依次点击起点、终点、弧上一点；"
                         "键盘请输入 a3 x1 y1 x2 y2 x3 y3。\n";
        } else if (mode == DrawMode::Fill) {
            std::cout << "区域填充模式：左键点击要填充的区域；"
                        "键盘请输入 flood x y。\n";
        }else {
            std::cout << "多边形模式：左键逐点输入，Enter或done闭合，Backspace或undo撤回；"
                         "键盘请输入 poly x1 y1 x2 y2 x3 y3 ...。\n";
        }
        return true;
    };

    try {
        std::cout << "> " << std::flush;
        platform::WindowCallbacks callbacks;
        callbacks.onInput = [&](const std::string& input) {
            const bool keepRunning = handleInput(input);
            refreshPolygonPreview();
            if (keepRunning) std::cout << "> " << std::flush;
            return keepRunning;
        };

        callbacks.onCanvasClick = [&](graphics::Point point) {
            std::cout << '\n';
            if (mode == DrawMode::Line) {
                const auto line = lineTool.click(point);
                if (line) {
                    graphics::LineSegment styled = *line;
                    styled.stroke = currentStyle;
                    submitLine(styled);
                } else {
                    std::cout << "已选择起点，请选择终点；右键取消。\n";
                }
            } else if (mode == DrawMode::Arc) {
                const auto arc = arcTool.click(point);
                if (arc) {
                    graphics::ArcSegment styled = *arc;
                    styled.stroke = currentStyle;
                    submitArc(styled);
                } else if (arcTool.state() == interaction::ArcTool::State::HaveCenter) {
                    std::cout << "已选择圆心，请选择圆弧起点。\n";
                } else if (arcTool.state() == interaction::ArcTool::State::HaveStart) {
                    std::cout << "已选择圆弧起点，请选择圆弧终点。\n";
                } else {
                    std::cout << "选点无效：圆弧起点和终点方向不能与圆心重合，请重新选点。\n";
                }
            } else if (mode == DrawMode::Arc3) {
                const auto arc = arc3Tool.click(point);
                if (arc) {
                    graphics::ArcThroughThreePoints styled = *arc;
                    styled.stroke = currentStyle;
                    submitArcThroughThree(styled);
                } else if (arc3Tool.state() == interaction::Arc3Tool::State::HaveStart) {
                    std::cout << "已选择圆弧起点，请选择圆弧终点。\n";
                } else if (arc3Tool.state() == interaction::Arc3Tool::State::HaveEnd) {
                    std::cout << "已选择终点，请点击圆弧要经过的一点。\n";
                }
            }  else if (mode == DrawMode::Fill) {
                    const std::size_t filled =
                        graphics::scanlineFill(canvas, point, currentFill.color);
                    if (filled == 0) {
                        std::cout << "填充无效：起点越界，或该点颜色与填充色相同。\n";
                    } else {
                        std::cout << "扫描线种子填充已改写 " << filled << " 个像素。\n";
                    }
                }else {
                try {
                    auto candidate = polygonTool;
                    candidate.click(point);
                    (void)graphics::rasterizePolygonPath(candidate.vertices(), false);
                    polygonTool = std::move(candidate);
                    refreshPolygonPreview();
                    std::cout << "已选择第 " << polygonTool.vertices().size()
                              << " 个顶点；Enter闭合，Backspace撤回，右键或Esc取消。\n";
                } catch (const std::invalid_argument& error) {
                    std::cout << "选点无效：" << error.what() << " 已保留之前的顶点。\n";
                } catch (const std::length_error& error) {
                    std::cout << "选点超过限制：" << error.what() << " 已保留之前的顶点。\n";
                }
            }
            std::cout << "> " << std::flush;
        };

        callbacks.onCancel = [&] {
            cancelTools();
            std::cout << "\n已取消当前选点。\n> " << std::flush;
        };

        callbacks.onFinish = [&] { finishPolygon(); std::cout << "> " << std::flush; };
        callbacks.onUndoPoint = [&] { undoPolygonPoint(); std::cout << "> " << std::flush; };
        callbacks.displayCanvas = [&]() -> const graphics::Canvas& {
            return polygonPreview ? *polygonPreview : canvas;
        };

        callbacks.title = [&] {
            if (mode == DrawMode::Polygon) {
                return std::wstring(L"图形学实验二｜多边形模式｜已选 ")
                    + std::to_wstring(polygonTool.vertices().size())
                    + (currentFill.enabled ? L" 点｜填充开启｜" : L" 点｜仅轮廓｜")
                    + L"Enter闭合，Backspace撤回";
            }
            if (mode == DrawMode::Fill) {
                return std::wstring(L"图形学实验二｜区域填充｜左键点击要填充的区域");
            }
            if (mode == DrawMode::Line) {
                if (lineTool.start()) {
                    const auto start = *lineTool.start();
                    return std::wstring(L"图形学实验一｜直线模式｜起点 (")
                        + std::to_wstring(start.x) + L", " + std::to_wstring(start.y)
                        + L")，请选择终点";
                }
                return std::wstring(L"图形学实验一｜直线模式｜左键选择起点");
            }
            if (mode == DrawMode::Arc) {
                switch (arcTool.state()) {
                case interaction::ArcTool::State::Idle:
                    return std::wstring(L"图形学实验一｜圆弧模式｜左键选择圆心");
                case interaction::ArcTool::State::HaveCenter:
                    return std::wstring(L"图形学实验一｜圆弧模式｜请选择圆弧起点");
                case interaction::ArcTool::State::HaveStart:
                    return std::wstring(L"图形学实验一｜圆弧模式｜请选择圆弧终点");
                }
            }

            switch (arc3Tool.state()) {
            case interaction::Arc3Tool::State::Idle:
                return std::wstring(L"图形学实验一｜三点圆弧模式｜左键选择起点");
            case interaction::Arc3Tool::State::HaveStart:
                return std::wstring(L"图形学实验一｜三点圆弧模式｜请选择终点");
            case interaction::Arc3Tool::State::HaveEnd:
                return std::wstring(L"图形学实验一｜三点圆弧模式｜请点击弧上一点");
            }
            return std::wstring(L"图形学实验一");
        };

        callbacks.tools = {
            {static_cast<int>(DrawMode::Line), L"直线", L"依次点击起点、终点。"},
            {static_cast<int>(DrawMode::Arc), L"圆心角圆弧", L"依次点击圆心、起点、终点方向。"},
            {static_cast<int>(DrawMode::Arc3), L"三点圆弧", L"依次点击起点、终点、弧上一点。"},
            {static_cast<int>(DrawMode::Polygon), L"多边形", L"左键选点，回车闭合\n退格撤回，Esc取消\n填充设置见控制台"},
            {static_cast<int>(DrawMode::Fill), L"区域填充",
 L"左键点击目标区域，\n按当前填充色做 4-连通扫描线填充。\n可用 fillrgb r g b 修改填充色。"},
        };
        callbacks.selectedTool = [&] { return static_cast<int>(mode); };
        callbacks.onToolSelected = [&](int id) {
            if (id < static_cast<int>(DrawMode::Line) || id > static_cast<int>(DrawMode::Fill)) return;
            selectMode(static_cast<DrawMode>(id));
            std::cout << "> " << std::flush;
        };

        platform::runCanvasWindow(canvas, std::move(callbacks));
    } catch (const std::exception& error) {
        std::cerr << "程序运行失败：" << error.what() << '\n';
        return 1;
    }

    std::cout << "退出时共有 " << lines.size() << " 条线段、"
              << arcs.size() + arcsByEndpoints.size() + arcsThroughThree.size()
              << " 条圆弧、" << polygons.size() << " 个多边形。\n";
    if (!degenerateClipWindows.empty())
        std::cout << "另有 " << degenerateClipWindows.size() << " 个退化裁剪窗口。\n";
}