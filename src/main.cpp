#include "graphics/types.hpp"
#include "graphics/scene.hpp"
#include "graphics/document.hpp"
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
#include "interaction/curve_editor.hpp"
#include "interaction/join_tool.hpp"
#include "graphics3d/camera3d.hpp"
#include "graphics3d/lighting3d.hpp"
#include "graphics3d/mesh3d.hpp"
#include "graphics3d/obj_loader.hpp"
#include "graphics3d/render3d.hpp"
#include "console_encoding.hpp"
#include "canvas_window.hpp"
#include "graphics/scanline_fill.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <type_traits>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;
enum class DrawMode { Line, Arc, Arc3, Polygon, Fill, ClipRect, ClipConvex, Select, Bezier, BSpline, Model3D };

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


} // namespace

int main() {
    ConsoleEncoding consoleEncoding;

    graphics::Document document(800, 600);
    auto& scene = document.scene();
    interaction::CurveEditor curves(document);
    interaction::JoinTool joining(document);
    const auto polygonCount = [&] {
        auto count = scene.count<graphics::Polygon>();
        for (const auto& object : scene.objects())
            if (const auto* w = std::get_if<graphics::ClipWindow>(&object.geometry)) count += w->vertices.size() > 2;
        return count;
    };
    const auto degenerateCount = [&] {
        std::size_t count = 0;
        for (const auto& object : scene.objects())
            if (const auto* w = std::get_if<graphics::ClipWindow>(&object.geometry)) count += w->vertices.size() <= 2;
        return count;
    };
    graphics::Canvas canvas(800, 600);
    graphics::Canvas fillBoundary(800, 600);
    graphics::Canvas canvas3d(800, 600);
    graphics3d::Mesh model3d;
    graphics3d::OrbitCamera camera3d;
    graphics3d::Material material3d;
    graphics3d::DirectionalLight light3d;
    graphics3d::RenderOptions renderOptions3d;
    graphics3d::RenderStats3D renderStats3d;
    bool view3d = false;
    bool has3dModel = false;
    bool orbiting3d = false;
    std::optional<graphics::Point> orbitPoint;
    std::string modelPath;
    const auto render3d = [&] {
        if (!has3dModel) {
            canvas3d.clear(renderOptions3d.background);
            renderStats3d = {};
            return;
        }
        try {
            renderStats3d = graphics3d::renderMesh(model3d, camera3d, material3d, light3d,
                                                   canvas3d, renderOptions3d);
        } catch (const std::exception& error) {
            canvas3d.clear(renderOptions3d.background);
            renderStats3d = {};
            std::cout << "三维渲染失败：" << error.what() << '\n';
        }
    };
    const auto modelTitle = [&]() -> std::wstring {
        if (modelPath.empty()) return L"未加载模型";
        return std::filesystem::u8path(modelPath).filename().wstring();
    };
    const auto redraw = [&] { scene.render(canvas, fillBoundary); };
    std::optional<graphics::Canvas> draftPreview;
    interaction::LineTool lineTool;
    interaction::ArcTool  arcTool;
    std::wstring arcMessage;
    interaction::Arc3Tool arc3Tool;
    interaction::PolygonTool polygonTool;
    std::vector<graphics::Point> clipPoints; // Clipping window vertices only.
    std::vector<graphics::Point> clipGuide;
    std::optional<graphics::Point> hoverPoint;
    std::wstring clipMessage;
    bool translationActive = false;
    std::optional<graphics::PointD> translationReference;
    std::vector<graphics::ObjectId> translationIds;
    std::wstring translationError;
    bool scaleActive = false;
    double scaleFactorX = 1, scaleFactorY = 1;
    std::vector<graphics::ObjectId> scaleIds;
    std::wstring scaleError;
    bool rotateActive = false;
    double rotateDegrees = 0;
    std::vector<graphics::ObjectId> rotateIds;
    std::wstring rotateError;

    const auto transforming = [&] {return translationActive||scaleActive||rotateActive||joining.active;};

    auto& currentStyle = document.stroke();
    auto& currentFill = document.fill();
    DrawMode mode = DrawMode::Line;

    std::cout << "曲线：bezier / bspline；point x y，degree n，done / undo / cancel；直接创建 bezier 坐标对... / bspline 次数 坐标对...；curveinfo ID，setcp ID 编号 x y，delcp ID 编号，setdegree ID 次数，controls on|off。\n";
    std::cout << "三维光照（实验五）：model <OBJ 路径>；shading lambert|phong；light x y z；camera reset 或 camera yaw pitch distance；material r g b [高光指数]；render；saveppm <路径>；2d/back 返回二维。\n";
    std::cout << "场景命令：objects 查看对象，select / select ID... 选择，unselect 取消选择，redraw 重绘，restore 恢复原图。\n";
    std::cout << "平移：顶部 变换 → 平移；translate dx dy 输入位移，translate-to 使用重心，translate-to custom 自定义参考点。\n";
    std::cout << "放缩：顶部 变换 → 放缩；scale sx sy 以重心放缩，scale sx sy x y 以任意参考点放缩。\n";
    std::cout << "拼接：顶部 变换 → 轮廓点拼接；join 启动鼠标流程，join 源ID x y 目标ID x y 精确指定。\n";
    std::cout << "旋转：顶部 变换 → 旋转；rotate angle 绕重心旋转，rotate angle x y 绕任意参考点旋转，单位为度，逆时针为正。\n";
    std::cout << "计算机图形学实验：直线 / 圆弧 / 多边形扫描线填充\n"
              << "直线模式键盘输入：起点 x、起点 y、终点 x、终点 y。\n"
              << "圆弧模式键盘输入：圆心 x、圆心 y、半径、起始角(度)、终止角(度)。\n"
              << "  角度按屏幕逆时针：0° 右，90° 上，180° 左，-90° 下。\n"
              << "  起始角 = 终止角（或相差 360°）时绘制整圆。\n"
              << "三点圆弧模式：用鼠标依次点击起点、终点、弧上一点。\n"
              << "多边形：选择左侧工具，左键逐点输入，Enter闭合，Backspace撤回一点。\n"
              << "  键盘 poly x1 y1 x2 y2 x3 y3 ... 直接提交多边形。\n"
              << "  poly 切换多边形工具；done 完成鼠标选点；undo 撤回一点。\n"
              << "  支持凹、凸简单多边形，默认只画轮廓；轮廓使用当前颜色、线型和线宽。\n"
              << "  fill on|off 开关多边形填充；\nfillrgb r g b 设置填充色，rgb 设置轮廓色。\n"
              <<"\n"
              << "挑战问题（任意模式可输入）：\n"
              << "  a2 x1 y1 x2 y2 r side  两点+半径画弧，side=±1 选圆心侧\n"
              << "  a3 x1 y1 x2 y2 x3 y3  三点画弧，弧从起点经第三点走向终点\n"
              << "实验二任务3（任意模式可输入）：\n"
              << "  clip x1 y1 x2 y2 xMin yMin xMax yMax  Cohen-Sutherland 矩形窗口裁剪\n"
              << "  clipc x1 y1 x2 y2 vx1 vy1 vx2 vy2 ...  凸多边形窗口裁剪（挑战问题）\n"
              << "  鼠标裁剪：先画线，再选矩形或凸多边形窗口，裁剪画布已有线段。\n"
              << "  clip / clipc 不带参数可切换裁剪工具；Backspace撤回，右键/Esc取消。\n"
              << "  窗口轮廓以灰色虚线绘制；可见部分按当前颜色、线型和线宽绘制。\n"
              << "样式命令：w n 设置线宽，ls solid|dash 设置线型，rgb r g b 设置颜色。\n"
              << "点击左侧工具直接选择模式；输入 m 仍可循环切换。\n"
              << "输入 c 清空，输入 q 退出。\n"
              << "鼠标：直线两次点击；圆弧三次点击（圆心→起点→终点）；\n"
              << "      三点圆弧三次点击（起点→终点→弧上一点）。\n";

    const auto cancelTools = [&] {
        curves.cancel();
        joining.cancel();
        translationActive=false; translationReference.reset(); translationIds.clear(); translationError.clear();
        scaleActive=false; scaleIds.clear(); scaleError.clear();
        rotateActive=false; rotateIds.clear(); rotateError.clear();
        lineTool.cancel(); arcTool.cancel(); arc3Tool.cancel(); polygonTool.cancel();
        clipPoints.clear();
        clipGuide.clear();
        hoverPoint.reset();
        clipMessage.clear();
        arcMessage.clear();
        draftPreview.reset();
    };

    // Preview is separate from committed pixels. Cancellation never erases
    // previous drawings, including shapes underneath the temporary polyline.
    const auto isClipMode = [&] {
        return mode == DrawMode::ClipRect || mode == DrawMode::ClipConvex;
    };
    const auto refreshPreview = [&] {
        if(joining.active) {
            auto preview=canvas;
            try {joining.overlay(preview);} catch(const std::exception& e) {joining.message=e.what();}
            draftPreview=std::move(preview);return;
        }
        if(translationActive) {
            auto preview=canvas;
            translationError.clear();
            try {
                if(translationReference && hoverPoint) {
                    auto candidate=scene;
                    candidate.transformBatch(translationIds,graphics::translationTo(*translationReference,
                        {double(hoverPoint->x),double(hoverPoint->y)}));
                    graphics::Canvas boundary(canvas.width(),canvas.height());
                    candidate.render(preview,boundary); candidate.drawSelection(preview);
                } else scene.drawSelection(preview);
            } catch(const std::exception&) { translationError=L"目标位置超出支持范围，请重新选点"; }
            const auto marker=[&](graphics::PointD p,graphics::Color color) {
                if(p.x<0 || p.y<0 || p.x>=canvas.width() || p.y>=canvas.height()) return;
                const int x=int(std::round(p.x)),y=int(std::round(p.y));
                for(int d=-5;d<=5;++d) { preview.setPixel({x+d,y},color); preview.setPixel({x,y+d},color); }
            };
            if(translationReference) marker(*translationReference,{230,130,30});
            if(hoverPoint) marker({double(hoverPoint->x),double(hoverPoint->y)},{50,110,220});
            draftPreview=std::move(preview); return;
        }
        if(scaleActive) {
            auto preview=canvas;
            scaleError.clear();
            try {
                if(hoverPoint) {
                    auto candidate=scene;
                    candidate.transformBatch(scaleIds,graphics::around({double(hoverPoint->x),double(hoverPoint->y)},
                        graphics::Affine2D::scaling(scaleFactorX,scaleFactorY)));
                    graphics::Canvas boundary(canvas.width(),canvas.height());
                    candidate.render(preview,boundary); candidate.drawSelection(preview);
                } else scene.drawSelection(preview);
            } catch(const std::exception&) { scaleError=L"该参考点无法放缩，请重新选点"; }
            if(hoverPoint && hoverPoint->x>=0 && hoverPoint->y>=0
                && hoverPoint->x<canvas.width() && hoverPoint->y<canvas.height()) {
                const int x=hoverPoint->x,y=hoverPoint->y;
                for(int d=-5;d<=5;++d) { preview.setPixel({x+d,y},{50,110,220}); preview.setPixel({x,y+d},{50,110,220}); }
            }
            draftPreview=std::move(preview); return;
        }
        if(rotateActive) {
            auto preview=canvas;
            rotateError.clear();
            try {
                if(hoverPoint) {
                    auto candidate=scene;
                    candidate.transformBatch(rotateIds,graphics::around({double(hoverPoint->x),double(hoverPoint->y)},
                        graphics::Affine2D::rotation(rotateDegrees*kPi/180)));
                    graphics::Canvas boundary(canvas.width(),canvas.height());
                    candidate.render(preview,boundary); candidate.drawSelection(preview);
                } else scene.drawSelection(preview);
            } catch(const std::exception&) { rotateError=L"该参考点无法旋转，请重新选点"; }
            if(hoverPoint && hoverPoint->x>=0 && hoverPoint->y>=0
                && hoverPoint->x<canvas.width() && hoverPoint->y<canvas.height()) {
                const int x=hoverPoint->x,y=hoverPoint->y;
                for(int d=-5;d<=5;++d) { preview.setPixel({x+d,y},{50,110,220}); preview.setPixel({x,y+d},{50,110,220}); }
            }
            draftPreview=std::move(preview); return;
        }
        if(curves.creating || (mode==DrawMode::Select && curves.state().visible)) {
            draftPreview=canvas;curves.overlay(*draftPreview);return;
        }
        if (mode == DrawMode::Select) {
            if (scene.selection().empty()) { draftPreview.reset(); return; }
            draftPreview = canvas;
            scene.drawSelection(*draftPreview);
            return;
        }
        if (mode == DrawMode::Arc) {
            if (!arcTool.center()) { draftPreview.reset(); return; }
            auto preview = canvas;
            const auto center = *arcTool.center();
            const auto marker = [&](graphics::Point p) {
                for (int d = -3; d <= 3; ++d) {
                    preview.setPixel({p.x + d, p.y}, {50, 110, 220});
                    preview.setPixel({p.x, p.y + d}, {50, 110, 220});
                }
            };
            const auto guide = [&](graphics::Point p) {
                const graphics::StrokeStyle dashed{{150,150,150}, 1, graphics::LineStyle::Dashed};
                for (auto q : graphics::rasterizeStroke(graphics::rasterizeLine(center, p), dashed))
                    preview.setPixel(q, dashed.color);
            };
            if (arcTool.startPoint()) { guide(*arcTool.startPoint()); marker(*arcTool.startPoint()); }
            if (hoverPoint) {
                guide(*hoverPoint);
                if (const auto arc = arcTool.preview(*hoverPoint)) {
                    for (auto p : graphics::rasterizeArc(*arc)) preview.setPixel(p, {50,110,220});
                }
            }
            marker(center);
            draftPreview = std::move(preview);
            return;
        }
        const auto& points = isClipMode() ? clipPoints : polygonTool.vertices();
        if (points.empty() && clipGuide.empty()) { draftPreview.reset(); return; }
        auto preview = canvas;
        if (isClipMode() && !points.empty()) {
            // A new window is an independent operation. Show the original
            // scene while selecting, without modifying the previous result.
            preview.clear();
            graphics::Canvas ignoredBoundary(canvas.width(), canvas.height());
            scene.render(preview, ignoredBoundary, true);
        }
        const auto path = [&](const std::vector<graphics::Point>& vertices, bool closed,
                              graphics::Color color, bool dashed) {
            if (vertices.empty()) return;
            const std::size_t count = closed ? vertices.size() : vertices.size() - 1;
            for (std::size_t i = 0; i < count; ++i) {
                const auto edge = graphics::rasterizeLine(vertices[i], vertices[(i + 1) % vertices.size()]);
                const graphics::StrokeStyle style{color, 1, dashed ? graphics::LineStyle::Dashed : graphics::LineStyle::Solid};
                for (auto p : graphics::rasterizeStroke(edge, style)) preview.setPixel(p, color);
            }
        };
        if (isClipMode()) {
            path(clipGuide, true, {150, 150, 150}, true);
            auto tentative = points;
            if (hoverPoint && !points.empty()) tentative.push_back(*hoverPoint);
            if (mode == DrawMode::ClipRect && tentative.size() >= 2) {
                const auto a = tentative.front(), b = tentative.back();
                path({a, {b.x, a.y}, b, {a.x, b.y}}, true, {50, 110, 220}, true);
            } else {
                path(points, points.size() >= 3, {50, 110, 220}, false);
                if (hoverPoint && !points.empty())
                    path({points.back(), *hoverPoint}, false, {50, 110, 220}, true);
            }
        } else {
            path(points, false, {50, 110, 220}, false);
        }
        for (const auto point : points) {
            for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx)
                preview.setPixel({point.x + dx, point.y + dy}, {50, 110, 220});
        }
        draftPreview = std::move(preview);
    };

    const auto trimText = [](std::string text) {
        const auto begin = text.find_first_not_of(" \t\r\n");
        if (begin == std::string::npos) return std::string{};
        const auto end = text.find_last_not_of(" \t\r\n");
        return text.substr(begin, end - begin + 1);
    };
    const auto enter3d = [&] {
        view3d = true;
        cancelTools();
        render3d();
        std::cout << "已进入三维光照视图；左键拖动旋转，滚轮缩放，Esc 返回二维。\n";
    };
    const auto exit3d = [&] {
        if (!view3d) return;
        view3d = false;
        orbiting3d = false;
        orbitPoint.reset();
        refreshPreview();
        std::cout << "已返回二维视图。\n";
    };
    const auto openModel = [&](const std::string& path) {
        try {
            auto loaded = graphics3d::loadObjFile(path);
            model3d = std::move(loaded);
            has3dModel = true;
            modelPath = path;
            camera3d.frame(model3d.center(), model3d.radius());
            view3d = true;
            orbiting3d = false;
            orbitPoint.reset();
            cancelTools();
            render3d();
            std::cout << "已加载模型 " << path << "：" << model3d.vertexCount()
                      << " 顶点，" << model3d.triangleCount() << " 三角形，法线"
                      << (model3d.normalsProvided ? "来自 OBJ" : "自动计算") << "。\n";
        } catch (const std::exception& error) {
            std::cout << "模型导入失败：" << error.what() << '\n';
        }
    };
    const auto writePpm = [&](const std::string& path) {
        std::ofstream output(std::filesystem::u8path(path), std::ios::binary);
        if (!output) throw std::runtime_error("无法写入 PPM：" + path);
        output << "P6\n" << canvas3d.width() << " " << canvas3d.height() << "\n255\n";
        for (auto pixel : canvas3d.pixels()) {
            const char rgb[3] = {static_cast<char>((pixel >> 16) & 255),
                                 static_cast<char>((pixel >> 8) & 255),
                                 static_cast<char>(pixel & 255)};
            output.write(rgb, 3);
        }
        if (!output) throw std::runtime_error("写入 PPM 失败：" + path);
    };
    const auto modelCommand = [&](const std::string& input) -> bool {
        std::istringstream stream(input);
        std::string command;
        if (!(stream >> command)) return false;
        if (command != "model" && command != "shading" && command != "light"
            && command != "camera" && command != "material" && command != "render"
            && command != "saveppm" && command != "view3d" && command != "3d"
            && command != "2d" && command != "back" && command != "modelinfo")
            return false;
        try {
            if (command == "model") {
                std::string path = trimText(input.size() > 5 ? input.substr(5) : std::string{});
                if (path.size() >= 2 && ((path.front() == '"' && path.back() == '"')
                    || (path.front() == '\'' && path.back() == '\'')))
                    path = path.substr(1, path.size() - 2);
                if (path.empty()) throw std::invalid_argument("用法：model <OBJ 路径>");
                openModel(path);
            } else if (command == "shading") {
                std::string value, extra;
                if (!(stream >> value) || (stream >> extra))
                    throw std::invalid_argument("用法：shading lambert|phong");
                if (value == "lambert") renderOptions3d.shading = graphics3d::ShadingModel::Lambert;
                else if (value == "phong") renderOptions3d.shading = graphics3d::ShadingModel::Phong;
                else throw std::invalid_argument("着色模型只能是 lambert 或 phong");
                if (has3dModel) render3d();
                std::cout << "光照模型已设置为 "
                          << (renderOptions3d.shading == graphics3d::ShadingModel::Lambert ? "Lambert" : "Phong")
                          << "。\n";
            } else if (command == "light") {
                graphics3d::Vec3 direction;
                std::string extra;
                if (!(stream >> direction.x >> direction.y >> direction.z) || (stream >> extra))
                    throw std::invalid_argument("用法：light x y z（表面指向光源的方向）");
                if (!(graphics3d::length(direction) > 1e-12))
                    throw std::invalid_argument("光源方向不能为零");
                light3d.towardLight = graphics3d::normalize(direction);
                if (has3dModel) render3d();
                std::cout << "光源方向已设置为 (" << light3d.towardLight.x << ", "
                          << light3d.towardLight.y << ", " << light3d.towardLight.z << ")。\n";
            } else if (command == "camera") {
                std::string mode;
                if (!(stream >> mode)) throw std::invalid_argument("用法：camera reset 或 camera yaw pitch distance");
                if (mode == "reset") {
                    if (has3dModel) camera3d.frame(model3d.center(), model3d.radius());
                    if (has3dModel) render3d();
                    std::cout << "视角已重置。\n";
                } else {
                    double yaw = 0, pitch = 0, distance = 0;
                    std::istringstream first(mode);
                    if (!(first >> yaw) || !(first >> std::ws).eof()
                        || !(stream >> pitch >> distance))
                        throw std::invalid_argument("用法：camera yaw pitch distance（角度制）");
                    if (!(distance > 0) || !std::isfinite(distance))
                        throw std::invalid_argument("相机距离必须为正数");
                    camera3d.yaw = yaw * kPi / 180.0;
                    camera3d.pitch = std::max(-1.45, std::min(1.45, pitch * kPi / 180.0));
                    camera3d.distance = distance;
                    if (has3dModel) render3d();
                    std::cout << "相机已更新：yaw " << yaw << "°，pitch " << pitch
                              << "°，距离 " << distance << "。\n";
                }
            } else if (command == "material") {
                int red = 0, green = 0, blue = 0;
                double shininess = material3d.shininess;
                if (!(stream >> red >> green >> blue) || red < 0 || red > 255
                    || green < 0 || green > 255 || blue < 0 || blue > 255)
                    throw std::invalid_argument("用法：material r g b [shininess]");
                std::string token;
                if (stream >> token) {
                    try { shininess = std::stod(token); }
                    catch (const std::exception&) { throw std::invalid_argument("高光指数必须是数值"); }
                    if (stream >> token) throw std::invalid_argument("用法：material r g b [shininess]");
                }
                if (!(shininess >= 1 && shininess <= 256))
                    throw std::invalid_argument("高光指数须为 1..256");
                material3d.color = {static_cast<std::uint8_t>(red), static_cast<std::uint8_t>(green),
                                    static_cast<std::uint8_t>(blue)};
                material3d.shininess = shininess;
                if (has3dModel) render3d();
                std::cout << "材质颜色已设置为 (" << red << ", " << green << ", " << blue
                          << ")，高光指数 " << shininess << "。\n";
            } else if (command == "render") {
                if (!has3dModel) throw std::invalid_argument("请先导入模型");
                render3d();
                std::cout << "已渲染 " << renderStats3d.triangles << " 个三角形，剔除 "
                          << renderStats3d.culled << " 个，光栅化 "
                          << renderStats3d.rasterized << " 个，覆盖 "
                          << renderStats3d.pixels << " 个像素。\n";
            } else if (command == "saveppm") {
                if (!has3dModel) throw std::invalid_argument("请先导入模型");
                std::string path = trimText(input.size() > 7 ? input.substr(7) : std::string{});
                if (path.size() >= 2 && ((path.front() == '"' && path.back() == '"')
                    || (path.front() == '\'' && path.back() == '\'')))
                    path = path.substr(1, path.size() - 2);
                if (path.empty()) throw std::invalid_argument("用法：saveppm <路径>");
                render3d();
                writePpm(path);
                std::cout << "已保存 PPM：" << path << '\n';
            } else if (command == "view3d" || command == "3d") {
                enter3d();
            } else if (command == "2d" || command == "back") {
                exit3d();
            } else if (command == "modelinfo") {
                if (!has3dModel) throw std::invalid_argument("请先导入模型");
                std::string name = std::filesystem::u8path(modelPath).filename().string();
                std::cout << "模型：" << name << "，顶点 " << model3d.vertexCount()
                          << "，三角形 " << model3d.triangleCount() << "，法线"
                          << (model3d.normalsProvided ? "来自 OBJ" : "自动计算")
                          << "；着色 "
                          << (renderOptions3d.shading == graphics3d::ShadingModel::Lambert ? "Lambert" : "Phong")
                          << "；相机 yaw " << camera3d.yaw * 180.0 / kPi << "°，pitch "
                          << camera3d.pitch * 180.0 / kPi << "°，距离 " << camera3d.distance << "。\n";
            }
        } catch (const std::exception& error) {
            std::cout << "三维操作失败：" << error.what() << '\n';
        }
        return true;
    };

    const auto submitPolygon = [&](const graphics::Polygon& polygon) {
        try {
            const auto id = scene.add(polygon);
            const auto stats = scene.stats(id);
            redraw();
            std::cout << "已保存第 " << polygonCount() << " 个多边形，"
                      << polygon.vertices.size() << " 个顶点，轮廓覆盖 "
                      << stats.coverage << " 个像素；";
            if (polygon.fill.enabled) {
                std::cout << "扫描线填充 " << stats.filled << " 个像素，"
                          << stats.spans << " 个水平区间。\n";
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
                polygonTool.cancel(); draftPreview.reset();
            }
        } catch (const std::invalid_argument& error) {
            std::cout << "无法闭合：" << error.what() << " 已保留选点，可继续选点或撤回。\n";
        }
    };

    const auto undoPolygonPoint = [&] {
        if (mode != DrawMode::Polygon) return;
        polygonTool.undo();
        refreshPreview();
        std::cout << "多边形当前有 " << polygonTool.vertices().size() << " 个待选顶点。\n";
    };

    const auto submitLine = [&](const graphics::LineSegment& line) {
        try {
            const auto id = scene.add(line);
            redraw();
            std::cout << "已保存第 " << scene.count<graphics::LineSegment>() << " 条线段，线宽 "
                      << line.stroke.width << "，覆盖 " << scene.stats(id).coverage << " 个像素。\n";
            return true;
        } catch (const std::length_error&) {
            std::cout << "线段过长或覆盖像素超过上限；本条线段未保存。\n";
        } catch (const std::invalid_argument&) {
            std::cout << "线段扩宽后超出整数坐标范围；本条线段未保存。\n";
        }
        return false;
    };
    const auto submitArc = [&](const graphics::ArcSegment& arc) {
        try {
            const auto id = scene.add(arc);
            redraw();
            std::cout << "已保存第 " << scene.count<graphics::ArcSegment>() << " 条圆弧，半径 "
                      << arc.radius << "，覆盖 " << scene.stats(id).coverage << " 个像素。\n";
            return true;
        } catch (const std::length_error&) {
            std::cout << "圆弧半径过大或覆盖像素超过上限；本条圆弧未保存。\n";
        } catch (const std::invalid_argument&) {
            std::cout << "圆弧参数无效或超出整数坐标范围；本条圆弧未保存。\n";
        }
        return false;
    };
    const auto submitEndpointArc = [&](const auto& arc, const char* name) {
        using Arc = std::decay_t<decltype(arc)>;
        try {
            const auto id = scene.add(arc);
            redraw();
            std::cout << "已保存第 " << scene.count<Arc>() << " 条" << name
                      << "，覆盖 " << scene.stats(id).coverage << " 个像素。\n";
            return true;
        } catch (const std::invalid_argument& error) {
            std::cout << name << "无解：" << error.what() << '\n';
        } catch (const std::length_error&) {
            std::cout << name << "超过像素上限；本条圆弧未保存。\n";
        }
        return false;
    };
    const auto submitArcByEndpoints = [&](const graphics::ArcByEndpoints& arc) {
        return submitEndpointArc(arc, "两点圆弧");
    };
    const auto submitArcThroughThree = [&](const graphics::ArcThroughThreePoints& arc) {
        return submitEndpointArc(arc, "三点圆弧");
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
            graphics::LineSegment visible;
            if (clipped) {
                if (!toPixel(clipped->start, visible.start) || !toPixel(clipped->end, visible.end))
                    throw std::invalid_argument("裁剪结果超出整数坐标范围。");
                visible.stroke = currentStyle;
            }
            std::vector<graphics::Geometry> additions{graphics::ClipWindow{vertices, windowStyle}};
            if (clipped) additions.push_back(visible);
            const auto ids = scene.addBatch(std::move(additions));
            redraw();
            if (degenerate) {
                std::cout << "已保存退化裁剪窗口（线段或点），覆盖 " << scene.stats(ids.front()).coverage << " 个像素。\n";
            } else {
                std::cout << "已保存第 " << polygonCount() << " 个多边形（裁剪窗口），轮廓覆盖 "
                          << scene.stats(ids.front()).coverage << " 个像素。\n";
            }
            if (clipped) {
                std::cout << "已保存第 " << scene.count<graphics::LineSegment>() << " 条线段，线宽 " << currentStyle.width
                          << "，覆盖 " << scene.stats(ids.back()).coverage << " 个像素。\n";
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

    const auto finishClip = [&] {
        if (!isClipMode()) return;
        const std::size_t required = mode == DrawMode::ClipRect ? 2u : 3u;
        if (clipPoints.size() < required) {
            clipMessage = L"窗口已选 " + std::to_wstring(clipPoints.size()) + L" 点，还需点击 "
                + std::to_wstring(required - clipPoints.size()) + L" 个顶点；鼠标虚线是预览";
            std::cout << "窗口顶点不足：已选 " << clipPoints.size() << " 点，还需 "
                      << required - clipPoints.size() << " 点。\n";
            return;
        }
        try {
            if ((scene.count<graphics::LineSegment>() == 0)) throw std::invalid_argument("画布上没有可裁剪的线段，请先使用直线工具绘制。");
            const auto asDouble = [](graphics::Point p) {
                return graphics::PointD{double(p.x), double(p.y)};
            };
            auto window = clipPoints;
            graphics::RectD rect{};
            if (mode == DrawMode::ClipRect) {
                const auto a = window[0], b = window[1];
                const int left = std::min(a.x, b.x), right = std::max(a.x, b.x);
                const int top = std::min(a.y, b.y), bottom = std::max(a.y, b.y);
                rect = {double(left), double(top), double(right), double(bottom)};
                window = {{left, top}, {right, top}, {right, bottom}, {left, bottom}};
            }
            std::vector<graphics::PointD> vertices;
            for (auto p : window) vertices.push_back(asDouble(p));
            const auto visibleCount = mode == DrawMode::ClipRect
                ? scene.clipLines(rect) : scene.clipLines(vertices);
            redraw();
            clipGuide = std::move(window);
            clipPoints.clear(); hoverPoint.reset();
            clipMessage = L"裁剪完成，显示 " + std::to_wstring(visibleCount) + L" 条｜点击开始独立裁剪，退格恢复原图";
            std::cout << "已从原始 " << scene.count<graphics::LineSegment>() << " 条线段独立裁剪，显示 " << visibleCount
                      << " 条；下次裁剪仍使用原始线段。\n";
        } catch (const std::invalid_argument& error) {
            clipMessage = L"裁剪无效：窗口须凸且不自交；退格修改，Esc取消";
            std::cout << "裁剪无效：" << error.what() << " 画布未改变，可撤回修改。\n";
        } catch (const std::length_error& error) {
            clipMessage = L"裁剪超过限制：画布未改变，退格修改";
            std::cout << "裁剪超过限制：" << error.what() << " 画布未改变。\n";
        }
        refreshPreview();
    };
    const auto finishDraft = [&] {
        if(curves.creating) {
            try { if(curves.finish()) {mode=DrawMode::Select;redraw();refreshPreview();} }
            catch(const std::exception& e) {curves.message=e.what();std::cout<<e.what()<<'\n';}
            return;
        }
        if (isClipMode()) finishClip();
        else finishPolygon();
    };
    const auto undoDraftPoint = [&] {
        if(transforming()) return;
        if(curves.creating) {curves.undoPoint();refreshPreview();return;}
        if (mode == DrawMode::Arc) {
            arcTool.undo(); hoverPoint.reset(); arcMessage.clear(); refreshPreview(); return;
        }
        if (!isClipMode()) { undoPolygonPoint(); return; }
        if (!clipPoints.empty()) clipPoints.pop_back();
        else if (scene.hasClipping()) {
            scene.clearClipping(); redraw(); clipGuide.clear();
        }
        hoverPoint.reset();
        clipMessage.clear();
        refreshPreview();
    };

    const auto selectMode = [&](DrawMode selected) {
        if (selected == mode && !transforming() && !view3d) return; // 重选当前工具不丢失已选起点。
        view3d = false;
        orbiting3d = false;
        orbitPoint.reset();
        mode = selected;
        cancelTools();
        if(mode==DrawMode::Bezier || mode==DrawMode::BSpline) curves.begin(mode==DrawMode::BSpline);
        std::cout << "已切换到"
          << (mode == DrawMode::Line ? "直线"
              : mode == DrawMode::Arc ? "圆心角圆弧"
              : mode == DrawMode::Arc3 ? "三点圆弧"
              : mode == DrawMode::Polygon ? "多边形"
              : mode == DrawMode::Fill ? "区域填充"
              : mode == DrawMode::ClipRect ? "矩形裁剪"
              : mode == DrawMode::Bezier ? "Bézier 曲线"
              : mode == DrawMode::BSpline ? "B 样条曲线"
              : mode == DrawMode::Select ? "选择图形" : "凸多边形裁剪")
          << "模式。\n";
    };

    std::wstring fillMessage;
    const auto fillRegion = [&](graphics::Point seed) {
        try {
            auto filledCanvas = canvas;
            const auto filled = graphics::scanlineFill(filledCanvas, seed, currentFill.color, {&fillBoundary, true});
            if (filled) {
                graphics::RegionFill layer{seed, currentFill.color, {}};
                for (int y = 0; y < canvas.height(); ++y) {
                    int x = 0;
                    while (x < canvas.width()) {
                        const auto changed = [&](int xx) {
                            const auto i = static_cast<std::size_t>(y) * canvas.width() + xx;
                            return canvas.pixels()[i] != filledCanvas.pixels()[i];
                        };
                        while (x < canvas.width() && !changed(x)) ++x;
                        const int start = x;
                        while (x < canvas.width() && changed(x)) ++x;
                        if (start < x) layer.spans.push_back({y, start, x});
                    }
                }
                scene.add(std::move(layer));
                redraw();
            }
            fillMessage = filled ? L"填充完成" : L"请点击区域内部；边界或同色区域不改写";
            std::cout << "扫描线种子填充已改写 " << filled << " 个像素。\n";
        } catch (const std::invalid_argument& error) {
            fillMessage = L"区域未闭合，请点击封闭区域内部";
            std::cout << "填充无效：" << error.what() << " 画布未改变。\n";
        }
    };

    const auto undoEdit = [&] {
        if (document.undo()) { cancelTools(); redraw(); refreshPreview(); }
    };
    const auto redoEdit = [&] {
        if (document.redo()) { cancelTools(); redraw(); refreshPreview(); }
    };
    const auto applyTranslation = [&](const graphics::Affine2D& operation, const std::vector<graphics::ObjectId>& ids) {
        document.transformObjects(ids,operation);
        cancelTools(); mode=DrawMode::Select; redraw(); refreshPreview();
    };
    const auto translateSelection = [&](double dx,double dy) {
        applyTranslation(graphics::Affine2D::translation(dx,dy),scene.selection());
    };
    const auto beginTranslation = [&](graphics::ReferencePointMode referenceMode) {
        if(scene.selection().empty()) throw std::invalid_argument("请先选择一个或多个图形");
        std::optional<graphics::PointD> reference;
        if(referenceMode==graphics::ReferencePointMode::Centroid) reference=scene.selectionCentroid();
        cancelTools(); mode=DrawMode::Select;
        translationIds=scene.selection(); translationReference=reference; translationActive=true;
        refreshPreview();
    };
    const auto translationClick = [&](graphics::Point point) {
        if(!translationReference) {
            translationReference=graphics::PointD{double(point.x),double(point.y)};
            hoverPoint.reset(); refreshPreview();
        } else {
            try { applyTranslation(graphics::translationTo(*translationReference,{double(point.x),double(point.y)}),translationIds); }
            catch(const std::exception& e) { translationError=L"平移失败，请重新选点或按 Esc 取消"; std::cout<<e.what()<<'\n'; }
        }
    };
    const auto curveCommand = [&](const std::string& input) {
        std::istringstream in(input);std::string command;in>>command;
        if(command!="bezier" && command!="bspline" && command!="point" && command!="degree"
            && command!="setdegree" && command!="setcp" && command!="delcp" && command!="curveinfo"
            && command!="controls" && command!="cancel") return false;
        const auto end=[&] {if(!(in>>std::ws).eof()) throw std::invalid_argument("参数过多或格式错误");};
        try {
            curves.message.clear();
            if(command=="cancel") {end();if(curves.dragging()) curves.cancelDrag();else {cancelTools();if(mode==DrawMode::Bezier||mode==DrawMode::BSpline) curves.begin(mode==DrawMode::BSpline);}}
            else if(command=="bezier"||command=="bspline") {
                if((in>>std::ws).eof()) {selectMode(command=="bezier"?DrawMode::Bezier:DrawMode::BSpline);if(!curves.creating) curves.begin(command=="bspline");}
                else {
                    int degree=3;if(command=="bspline"&&!(in>>degree)) throw std::invalid_argument("缺少 B 样条次数");
                    std::vector<graphics::PointD> pts;
                    while(!(in>>std::ws).eof()) {graphics::PointD p;if(!(in>>p.x>>p.y)) throw std::invalid_argument("需要成对的控制点坐标");pts.push_back(p);if(pts.size()>128) throw std::invalid_argument("最多128个控制点");}
                    graphics::Geometry g=graphics::BezierCurve{pts,currentStyle};
                    if(command=="bspline") g=graphics::BSplineCurve{pts,degree,graphics::uniformClampedKnots(pts.size(),degree),currentStyle};
                    auto id=scene.add(g);cancelTools();mode=DrawMode::Select;scene.select({id});
                    std::cout<<"已创建曲线 #"<<id<<'\n';
                }
            } else if(command=="point") {graphics::PointD p;if(!(in>>p.x>>p.y)) throw std::invalid_argument("point x y");end();curves.append(p);}
            else if(command=="degree") {int p;if(!(in>>p)) throw std::invalid_argument("degree 次数");end();curves.setDegree(p);}
            else if(command=="setdegree") {graphics::ObjectId id;int p;if(!(in>>id>>p)) throw std::invalid_argument("setdegree ID 次数");end();curves.setDegree(p,id);}
            else if(command=="setcp"||command=="delcp") {
                graphics::ObjectId id;int index;graphics::PointD p{};
                if(!(in>>id>>index)||(command=="setcp"&&!(in>>p.x>>p.y))) throw std::invalid_argument("setcp ID 编号 x y / delcp ID 编号");
                end();curves.setPoint(id,index,p,command=="delcp");
            } else if(command=="curveinfo") {graphics::ObjectId id;if(!(in>>id)) throw std::invalid_argument("curveinfo ID");end();curves.info(id,std::cout);}
            else if(command=="controls") {std::string value;in>>value;end();if(value!="on"&&value!="off") throw std::invalid_argument("controls on|off");curves.showControls=value=="on";}
            redraw();refreshPreview();
        } catch(const std::exception& e) {curves.message=e.what();std::cout<<"曲线操作失败："<<e.what()<<'\n';}
        return true;
    };
    const auto applyScale = [&](const graphics::Affine2D& operation, const std::vector<graphics::ObjectId>& ids) {
        document.transformObjects(ids,operation);
        cancelTools(); mode=DrawMode::Select; redraw(); refreshPreview();
    };
    const auto scaleSelection = [&](double sx,double sy,graphics::ReferencePointMode referenceMode) {
        if(!graphics::Affine2D::scaling(sx,sy).invertible()) throw std::invalid_argument("比例须为有限非零数值");
        if(scene.selection().empty()) throw std::invalid_argument("请先选择一个或多个图形");
        if(referenceMode==graphics::ReferencePointMode::Centroid) {
            applyScale(graphics::around(scene.selectionCentroid(),graphics::Affine2D::scaling(sx,sy)),scene.selection());
            return;
        }
        cancelTools(); mode=DrawMode::Select;
        scaleIds=scene.selection(); scaleFactorX=sx; scaleFactorY=sy; scaleActive=true;
        refreshPreview();
    };
    const auto scaleClick = [&](graphics::Point point) {
        try {
            applyScale(graphics::around({double(point.x),double(point.y)},
                graphics::Affine2D::scaling(scaleFactorX,scaleFactorY)),scaleIds);
        } catch(const std::exception& e) { scaleError=L"放缩失败，请重新选点或按 Esc 取消"; std::cout<<e.what()<<'\n'; }
    };
    const auto applyRotation = [&](const graphics::Affine2D& operation, const std::vector<graphics::ObjectId>& ids) {
        document.transformObjects(ids,operation);
        cancelTools(); mode=DrawMode::Select; redraw(); refreshPreview();
    };
    const auto rotateSelection = [&](double degrees,graphics::ReferencePointMode referenceMode) {
        if(!std::isfinite(degrees)) throw std::invalid_argument("旋转角度必须为有限数值");
        degrees=std::remainder(degrees,360.0);
        if(scene.selection().empty()) throw std::invalid_argument("请先选择一个或多个图形");
        if(referenceMode==graphics::ReferencePointMode::Centroid) {
            applyRotation(graphics::around(scene.selectionCentroid(),
                graphics::Affine2D::rotation(degrees*kPi/180)),scene.selection());
            return;
        }
        cancelTools(); mode=DrawMode::Select;
        rotateIds=scene.selection(); rotateDegrees=degrees; rotateActive=true;
        refreshPreview();
    };
    const auto rotateClick = [&](graphics::Point point) {
        try {
            applyRotation(graphics::around({double(point.x),double(point.y)},
                graphics::Affine2D::rotation(rotateDegrees*kPi/180)),rotateIds);
        } catch(const std::exception& e) { rotateError=L"旋转失败，请重新选点或按 Esc 取消"; std::cout<<e.what()<<'\n'; }
    };
    const auto beginJoin = [&] {
        if(!joining.available()) throw std::invalid_argument("拼接需要至少两个有轮廓的图形");
        cancelTools();mode=DrawMode::Select;joining.begin();refreshPreview();
    };
    const auto joinClick = [&](graphics::Point p) {
        try {if(joining.click(p)) redraw();}
        catch(const std::exception& e) {joining.message=e.what();}
        if(!joining.message.empty()) std::cout<<joining.message<<'\n';
        refreshPreview();
    };
    const auto handleInput = [&](const std::string& input) {
        if(input=="join" || input.rfind("join ",0)==0) {
            try {
                if(input=="join") beginJoin();
                else {
                    std::istringstream in(input.substr(5));graphics::ObjectId a,b;graphics::PointD p,q;
                    if(!(in>>a>>p.x>>p.y>>b>>q.x>>q.y)||!(in>>std::ws).eof())
                        throw std::invalid_argument("join 源ID x y 目标ID x y；或 join 启动鼠标拼接");
                    joining.byCoordinates(a,p,b,q);cancelTools();mode=DrawMode::Select;scene.select({a});
                    redraw();refreshPreview();std::cout<<"拼接完成\n";
                }
            } catch(const std::exception& e) {std::cout<<"拼接失败："<<e.what()<<'\n';}
            return true;
        }
        if (modelCommand(input)) return true;
        if(transforming() && input!="objects" && input!="q" && input!="Q") {cancelTools();refreshPreview();}
        if((mode==DrawMode::Bezier||mode==DrawMode::BSpline)&&!curves.creating) curves.begin(mode==DrawMode::BSpline);
        if(curveCommand(input)) return true;
        if(input.rfind("translate ",0)==0) {
            try {
                double dx,dy; std::istringstream in(input.substr(10));
                if(!(in>>dx>>dy) || !(in>>std::ws).eof()) throw std::invalid_argument("用法：translate dx dy");
                translateSelection(dx,dy);
            } catch(const std::exception& e) { std::cout<<"平移失败："<<e.what()<<'\n'; }
            return true;
        }
        if(input=="translate-to" || input=="translate-to custom") {
            try { beginTranslation(input=="translate-to" ? graphics::ReferencePointMode::Centroid : graphics::ReferencePointMode::Custom); }
            catch(const std::exception& e) { std::cout<<"平移失败："<<e.what()<<'\n'; }
            return true;
        }
        if(input.rfind("scale ",0)==0) {
            try {
                std::istringstream in(input.substr(6));
                std::vector<double> values; double value;
                while(in>>value) values.push_back(value);
                if(in.fail() && !in.eof()) throw std::invalid_argument("用法：scale sx sy 或 scale sx sy x y");
                if(values.size()==2) scaleSelection(values[0],values[1],graphics::ReferencePointMode::Centroid);
                else if(values.size()==4) applyScale(graphics::around({values[2],values[3]},
                    graphics::Affine2D::scaling(values[0],values[1])),scene.selection());
                else throw std::invalid_argument("用法：scale sx sy 或 scale sx sy x y");
            } catch(const std::exception& e) { std::cout<<"放缩失败："<<e.what()<<'\n'; }
            return true;
        }
        if(input.rfind("rotate ",0)==0) {
            try {
                std::istringstream in(input.substr(7));
                std::vector<double> values; double value;
                while(in>>value) values.push_back(value);
                if(in.fail() && !in.eof()) throw std::invalid_argument("用法：rotate angle 或 rotate angle x y");
                if(!values.empty() && std::isfinite(values[0])) {
                    if(values.size()==1) rotateSelection(values[0],graphics::ReferencePointMode::Centroid);
                    else if(values.size()==3) applyRotation(graphics::around({values[1],values[2]},
                        graphics::Affine2D::rotation(std::remainder(values[0],360.0)*kPi/180)),scene.selection());
                    else throw std::invalid_argument("用法：rotate angle 或 rotate angle x y");
                } else throw std::invalid_argument("旋转角度必须是有限数值");
            } catch(const std::exception& e) { std::cout<<"旋转失败："<<e.what()<<'\n'; }
            return true;
        }
        if (input == "undoedit") { undoEdit(); return true; }
        if (input == "redo") { redoEdit(); return true; }
        if (input == "q" || input == "Q") return false;
        if (input == "m" || input == "M") {
           selectMode(mode == DrawMode::Line ? DrawMode::Arc
         : mode == DrawMode::Arc ? DrawMode::Arc3
         : mode == DrawMode::Arc3 ? DrawMode::Polygon
         : mode == DrawMode::Polygon ? DrawMode::Fill
         : mode == DrawMode::Fill ? DrawMode::ClipRect
         : mode == DrawMode::ClipRect ? DrawMode::ClipConvex
                                     : DrawMode::Line);
            return true;
        }
        if (input == "c" || input == "C") {
            scene.clear(); redraw();
            fillMessage.clear();
            cancelTools();
            std::cout << "已清空画布和图形数据。\n";
            return true;
        }

        if (input == "select") { selectMode(DrawMode::Select); refreshPreview(); return true; }
        if (input == "unselect") { scene.clearSelection(); refreshPreview(); return true; }
        if (input == "objects") {
            std::cout << "场景对象 " << scene.objects().size() << " 个（按绘制顺序）：\n";
            for (const auto& object : scene.objects()) {
                const bool selected = std::find(scene.selection().begin(), scene.selection().end(), object.id) != scene.selection().end();
                std::cout << "#" << object.id << " " << graphics::Scene::typeName(object.geometry)
                          << (selected ? " [已选]" : "") << '\n';
            }
            return true;
        }
        if (input.rfind("select ", 0) == 0) {
            try {
                std::istringstream stream(input.substr(7));
                std::vector<graphics::ObjectId> ids;
                std::string token;
                while (stream >> token) {
                    if (token.empty() || token.find_first_not_of("0123456789") != std::string::npos)
                        throw std::invalid_argument("ID 必须是正整数");
                    ids.push_back(std::stoull(token));
                }
                if (ids.empty()) throw std::invalid_argument("请提供对象 ID");
                scene.select(ids); selectMode(DrawMode::Select); refreshPreview();
                std::cout << "已选中 " << scene.selection().size() << " 个图形。\n";
            } catch (const std::exception& error) {
                std::cout << "选择无效：" << error.what() << "；原选择保留。\n";
            }
            return true;
        }
        if (input == "redraw") {
            scene.rebuild(); redraw(); refreshPreview();
            std::cout << "已从场景对象重建画布，保留当前裁剪结果。\n";
            return true;
        }
        if (input == "restore") {
            scene.clearClipping(); redraw(); cancelTools(); refreshPreview();
            std::cout << "已恢复原始未裁剪图形。\n";
            return true;
        }
        if (input == "line") { selectMode(DrawMode::Line); return true; }
        if (input == "arc") { selectMode(DrawMode::Arc); return true; }
        if (input == "arc3") { selectMode(DrawMode::Arc3); return true; }
        if (input == "region") { selectMode(DrawMode::Fill); return true; }
        if (input == "clip") { selectMode(DrawMode::ClipRect); return true; }
        if (input == "clipc") { selectMode(DrawMode::ClipConvex); return true; }
        if (input == "poly") { selectMode(DrawMode::Polygon); return true; }
        if ((input.empty() || input == "done") && (curves.creating || mode == DrawMode::Polygon || isClipMode())) {
            finishDraft(); return true;
        }
        if (input == "undo" && (curves.creating || mode == DrawMode::Polygon || mode == DrawMode::Arc || isClipMode())) {
            undoDraftPoint(); return true;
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
                    fillRegion(seed);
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
                if (submitArc(arc)) {
                    arcTool.cancel();
                    arcMessage.clear();
                    hoverPoint.reset();
                }
            }
        } else if (mode == DrawMode::Arc3) {
            std::cout << "三点圆弧模式请用鼠标依次点击起点、终点、弧上一点；"
                         "键盘请输入 a3 x1 y1 x2 y2 x3 y3。\n";
        } else if (mode == DrawMode::Select) {
            std::cout << "选择模式：单击图形；Shift+单击多选；objects 查看 ID，select ID... 指定选择。\n";
        } else if (mode == DrawMode::Fill) {
            std::cout << "区域填充模式：左键点击要填充的区域；"
                        "键盘请输入 flood x y。\n";
        } else if (isClipMode()) {
            std::cout << "裁剪模式：选窗口裁剪已有线段；矩形拖拽或点两个对角，凸多边形Enter完成。\n";
        } else {
            std::cout << "多边形模式：左键逐点输入，Enter或done闭合，Backspace或undo撤回；"
                         "键盘请输入 poly x1 y1 x2 y2 x3 y3 ...。\n";
        }
        return true;
    };

    try {
        std::cout << "> " << std::flush;
        platform::WindowCallbacks callbacks;
        const auto is3dInput = [](const std::string& input) {
            const auto starts = [&](const char* prefix) { return input.rfind(prefix, 0) == 0; };
            return input == "render" || input == "view3d" || input == "3d" || input == "2d"
                || input == "back" || input == "modelinfo" || input == "model"
                || starts("model ") || starts("shading ") || starts("light ")
                || starts("camera ") || starts("material ") || starts("saveppm ");
        };
        callbacks.onInput = [&](const std::string& input) {
            const bool keepRunning = handleInput(input);
            if (!is3dInput(input))
                document.commit(input == "c" || input == "C" ? "清空画布" : "键盘操作");
            refreshPreview();
            if (keepRunning) std::cout << "> " << std::flush;
            return keepRunning;
        };

        callbacks.onCanvasClick = [&](graphics::Point point) {
            if (view3d) {
                if (!has3dModel) {
                    std::cout << "请先通过 实验五 → 导入模型… 或 model <路径> 加载 OBJ。\n";
                    return;
                }
                orbiting3d = true;
                orbitPoint = point;
                return;
            }
            if(joining.active) {joinClick(point);return;}
            if(translationActive) { translationClick(point); return; }
            if(scaleActive) { scaleClick(point); return; }
            if(rotateActive) { rotateClick(point); return; }
            if(!curves.creating&&(mode==DrawMode::Bezier||mode==DrawMode::BSpline)) curves.begin(mode==DrawMode::BSpline);
            if(curves.creating || mode==DrawMode::Select) {
                try {if(curves.press(point)) {refreshPreview();return;}} catch(const std::exception& e) {curves.message=e.what();return;}
            }
            std::cout << '\n';
            if (mode == DrawMode::Select) {
                scene.selectAt(point); refreshPreview();
                std::cout << "已选中 " << scene.selection().size() << " 个图形；Shift+单击可增减选择。\n";
            } else if (isClipMode()) {
                if (point.x < 0 || point.y < 0 || point.x >= canvas.width() || point.y >= canvas.height()) return;
                if ((scene.count<graphics::LineSegment>() == 0)) {
                    clipMessage = L"请先用直线工具绘制线段";
                } else if (mode == DrawMode::ClipConvex && clipPoints.size() >= 3
                    && std::abs(point.x - clipPoints[0].x) <= 4
                    && std::abs(point.y - clipPoints[0].y) <= 4) {
                    hoverPoint.reset(); finishClip();
                } else if (mode == DrawMode::ClipConvex && std::any_of(clipPoints.begin(), clipPoints.end(), [&](auto vertex) {
                    return std::abs(point.x - vertex.x) <= 4 && std::abs(point.y - vertex.y) <= 4;
                })) {
                    clipMessage = L"该顶点已选，请点击其他位置；至少三个不同顶点后按Enter";
                } else if (clipPoints.size() < (mode == DrawMode::ClipRect ? 2u : graphics::kMaxPolygonVertices)) {
                    if (clipPoints.empty()) clipGuide.clear();
                    clipPoints.push_back(point); hoverPoint.reset(); clipMessage.clear();
                    if (mode == DrawMode::ClipRect && clipPoints.size() == 2) finishClip();
                    else refreshPreview();
                }
            } else if (mode == DrawMode::Line) {
                const auto line = lineTool.click(point);
                if (line) {
                    graphics::LineSegment styled = *line;
                    styled.stroke = currentStyle;
                    submitLine(styled);
                } else {
                    std::cout << "已选择起点，请选择终点；右键取消。\n";
                }
            } else if (mode == DrawMode::Arc) {
                // Keep the draft until both geometry and drawing succeed.
                auto candidate = arcTool;
                const auto previousState = arcTool.state();
                const auto arc = candidate.click(point);
                if (arc) {
                    auto styled = *arc;
                    styled.stroke = currentStyle;
                    if (submitArc(styled)) {
                        arcTool = candidate;
                        arcMessage = L"圆弧已绘制；左键选择下一圆心";
                    } else arcMessage = L"绘制失败，已保留选点；请调整样式或重新选择终点";
                } else if (candidate.state() == previousState) {
                    arcMessage = previousState == interaction::ArcTool::State::HaveCenter
                        ? L"起点不能与圆心重合或半径超限，请重新选择起点"
                        : L"终点方向不能与圆心重合，请重新选择终点";
                } else {
                    arcTool = candidate;
                    arcMessage.clear();
                }
                hoverPoint.reset(); refreshPreview();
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
            } else if (mode == DrawMode::Fill) {
                fillRegion(point);
            } else {
                try {
                    auto candidate = polygonTool;
                    candidate.click(point);
                    (void)graphics::rasterizePolygonPath(candidate.vertices(), false);
                    polygonTool = std::move(candidate);
                    refreshPreview();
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

        callbacks.onCanvasModifiedClick = [&, click = callbacks.onCanvasClick](graphics::Point point, bool shift) {
            if(view3d) {click(point);return;}
            if(joining.active) {joinClick(point);return;}
            if(translationActive) { translationClick(point); return; }
            if(scaleActive) { scaleClick(point); return; }
            if(rotateActive) { rotateClick(point); return; }
            if (mode == DrawMode::Select) {
                if(!shift) {click(point);return;}
                curves.cancelDrag();
                scene.selectAt(point, shift); refreshPreview();
                std::cout << "已选中 " << scene.selection().size() << " 个图形。\n> " << std::flush;
            } else click(point);
        };
        callbacks.onCanvasDoubleClick = [&](graphics::Point) {
            if(view3d) return true;
            if(curves.creating) {curves.cancelDrag();finishDraft();return true;}
            if(transforming() || mode==DrawMode::Select) return true;
            if (mode == DrawMode::Arc) return true; // Ignore the second press at the same location.
            if (!isClipMode()) return false;
            // The first click already added the last vertex (or closed at the
            // first vertex). Never turn the second click into a new draft.
            if (mode == DrawMode::ClipConvex && !clipPoints.empty()) finishClip();
            return true;
        };
        callbacks.onCanvasMove = [&](std::optional<graphics::Point> point) {
            if(view3d) {
                if(orbiting3d && point && orbitPoint) {
                    camera3d.orbit(point->x - orbitPoint->x, point->y - orbitPoint->y);
                    orbitPoint = *point;
                    render3d();
                }
                return;
            }
            if(joining.active) {joining.move(point);refreshPreview();return;}
            if(!transforming() && (curves.creating || mode==DrawMode::Select)) {
                try {curves.move(point);} catch(const std::exception& e) {curves.message=e.what();}
                refreshPreview();return;
            }
            if(translationActive) { hoverPoint=point; refreshPreview(); return; }
            if(scaleActive) { hoverPoint=point; refreshPreview(); return; }
            if(rotateActive) { hoverPoint=point; refreshPreview(); return; }
            if (mode == DrawMode::Arc) {
                hoverPoint = point; refreshPreview(); return;
            }
            if (!isClipMode() || clipPoints.empty()) return;
            hoverPoint = point;
            refreshPreview();
        };
        callbacks.onCanvasRelease = [&](graphics::Point point) {
            if(view3d) {orbiting3d = false; orbitPoint.reset(); return;}
            if(curves.dragging()) {
                try {curves.move(point);curves.release();redraw();} catch(const std::exception& e) {curves.message=e.what();curves.cancelDrag();}
                refreshPreview();return;
            }
            if (mode != DrawMode::ClipRect || clipPoints.size() != 1) return;
            const auto first = clipPoints.front();
            if (std::abs(point.x - first.x) <= 3 && std::abs(point.y - first.y) <= 3) return;
            clipPoints.push_back(point); hoverPoint.reset(); finishClip();
        };
        callbacks.onCancel = [&] {
            if(view3d) {
                if(orbiting3d) {orbiting3d = false; orbitPoint.reset();}
                else exit3d();
                return;
            }
            if(curves.dragging()) {curves.cancelDrag();refreshPreview();return;}
            const bool wasTransforming=transforming();
            cancelTools();
            if(mode==DrawMode::Bezier||mode==DrawMode::BSpline) curves.begin(mode==DrawMode::BSpline);
            if (mode == DrawMode::Select && !wasTransforming) scene.clearSelection();
            refreshPreview();
            std::cout << "\n已取消当前选点。\n> " << std::flush;
        };

        callbacks.onFinish = [&] { if(view3d) return; finishDraft(); std::cout << "> " << std::flush; };
        callbacks.onUndoPoint = [&] { if(view3d) return; undoDraftPoint(); std::cout << "> " << std::flush; };
        callbacks.displayCanvas = [&]() -> const graphics::Canvas& {
            if (view3d) return canvas3d;
            return draftPreview ? *draftPreview : canvas;
        };

        callbacks.title = [&] {
            if(view3d) {
                std::wostringstream out;
                out<<L"实验五｜三维光照｜"
                   <<(renderOptions3d.shading==graphics3d::ShadingModel::Lambert?L"Lambert":L"Phong");
                if(has3dModel) out<<L"｜"<<modelTitle()<<L"｜"<<model3d.triangleCount()<<L" 三角形";
                else out<<L"｜请导入 OBJ 模型";
                return out.str();
            }
            if(joining.active) return std::wstring(L"拼接｜")+(joining.source?L"选择另一图形的目标轮廓点":L"选择要移动的图形轮廓点")+L"｜移动预览，Esc取消";
            if(curves.creating) return std::wstring(curves.spline?L"B 样条曲线":L"Bézier 曲线")+L"｜已选 "+std::to_wstring(curves.draft.size())+L" 个控制点｜单击添加，完成按钮提交";
            if(translationActive) {
                if(!translationError.empty()) return std::wstring(L"平移｜")+translationError;
                if(!translationReference) return std::wstring(L"平移｜请单击任意参考点｜Esc / 右键取消");
                std::wostringstream out;
                out<<L"平移｜参考点 ("<<translationReference->x<<L", "<<translationReference->y<<L")｜移动预览，单击目标点确认｜Esc取消";
                return out.str();
            }
            if(scaleActive) {
                if(!scaleError.empty()) return std::wstring(L"放缩｜")+scaleError;
                std::wostringstream out;
                out<<L"放缩｜比例 ("<<scaleFactorX<<L", "<<scaleFactorY<<L")｜移动预览，单击参考点确认｜Esc取消";
                return out.str();
            }
            if(rotateActive) {
                if(!rotateError.empty()) return std::wstring(L"旋转｜")+rotateError;
                std::wostringstream out;
                out<<L"旋转｜角度 "<<rotateDegrees<<L"°｜移动预览，单击参考点确认｜Esc取消";
                return out.str();
            }
            if (mode == DrawMode::Select) {
                std::wstring title = L"选择图形｜已选 " + std::to_wstring(scene.selection().size()) + L" 个";
                for (auto id : scene.selection()) title += L" #" + std::to_wstring(id);
                return title + L"｜Shift+单击多选，Esc清除选择";
            }
            if (isClipMode()) {
                const std::wstring prefix = mode == DrawMode::ClipRect
                    ? L"图形学实验二｜矩形裁剪｜" : L"图形学实验二｜凸多边形裁剪｜";
                if ((scene.count<graphics::LineSegment>() == 0)) return prefix + L"请先用直线工具绘制线段";
                if (!clipMessage.empty()) return prefix + clipMessage;
                if (mode == DrawMode::ClipRect)
                    return prefix + (clipPoints.empty() ? L"拖出窗口或点击两个对角，裁剪已有线段" : L"选择对角，裁剪已有线段");
                return prefix + L"窗口已选 " + std::to_wstring(clipPoints.size())
                    + L" 点｜沿边界选点，Enter或点击首顶点裁剪已有线段";
            }
            if (mode == DrawMode::Polygon) {
                return std::wstring(L"图形学实验二｜多边形模式｜已选 ")
                    + std::to_wstring(polygonTool.vertices().size())
                    + (currentFill.enabled ? L" 点｜填充开启｜" : L" 点｜仅轮廓｜")
                    + L"Enter闭合，Backspace撤回";
            }
            if (mode == DrawMode::Fill) {
                return std::wstring(L"图形学实验二｜区域填充｜")
                    + (fillMessage.empty() ? L"左键点击封闭区域内部" : fillMessage);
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
                if (!arcMessage.empty()) return std::wstring(L"图形学实验一｜圆弧模式｜") + arcMessage;
                switch (arcTool.state()) {
                case interaction::ArcTool::State::Idle:
                    return std::wstring(L"图形学实验一｜圆弧模式｜左键选择圆心");
                case interaction::ArcTool::State::HaveCenter:
                    return std::wstring(L"图形学实验一｜圆弧模式｜请选择圆弧起点（移动鼠标预览半径）");
                case interaction::ArcTool::State::HaveStart:
                    return std::wstring(L"图形学实验一｜圆弧模式｜请选择圆弧终点方向（逆时针），第三次点击完成");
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
        callbacks.instruction = [&]() -> std::wstring {
            if(view3d) {
                if(!has3dModel) return std::wstring{};
                return L"左键拖动旋转视角\n滚轮缩放\n实验五菜单切换\nLambert/Phong\nEsc 返回二维";
            }
            if(joining.active) {
                if(!joining.message.empty()) return L"请选择有效轮廓附近的点。\n不能选择同一图形或填色内部。\n8像素内吸附，Esc取消。";
                return joining.source?L"点击另一图形的轮廓作为目标。\n绿色十字为吸附点；单击拼接。\n目标不动，只移动第一个图形。":L"先点击要移动的图形轮廓。\n再点击另一图形的轮廓。\n8像素内吸附，Esc/右键取消。";
            }
            if(scaleActive) return L"放缩：指定参考点\n\n移动鼠标预览放缩，\n单击确定参考点。\nEsc / 右键取消。";
            if(rotateActive) return L"旋转：指定参考点\n\n移动鼠标预览旋转，\n单击确定参考点。\nEsc / 右键取消。";
            if(!transforming() && curves.state().visible) {
                const auto state=curves.state();
                if(state.creating) return std::wstring(L"单击添加，拖动已有点。\n完成 / Enter 提交；右键取消。\n")+(state.canFinish?L"已满足绘制条件。":L"还需 "+std::to_wstring((state.spline?state.degree+1:2)-state.count)+L" 个控制点。");
                return L"拖动控制点调整曲线。\n侧栏输入画布坐标可精确定位。\nEsc 取消拖动；编辑菜单撤销。";
            }
            if(!translationActive) return {};
            return translationReference
                ? L"平移：指定目标点\n\n橙色十字为参考点。\n移动预览，单击确认。\nEsc / 右键取消。"
                : L"平移：指定参考点\n\n单击画布任意位置。\n随后单击目标点。\nEsc / 右键取消。";
        };

        callbacks.tools = {
            {static_cast<int>(DrawMode::Line), L"直线", L"依次点击起点、终点。"},
            {static_cast<int>(DrawMode::Arc), L"圆心角圆弧", L"依次单击圆心、起点、\n终点方向，逆时针画弧。\n移动预览，退格撤回。"},
            {static_cast<int>(DrawMode::Arc3), L"三点圆弧", L"依次点击起点、终点、弧上一点。"},
            {static_cast<int>(DrawMode::Polygon), L"多边形", L"左键选点，回车闭合\n退格撤回，Esc取消\n填充设置见控制台"},
            {static_cast<int>(DrawMode::Fill), L"区域填充",
 L"点击封闭区域内部。\n边界受保护，未闭合\n区域不填色。"},
            {static_cast<int>(DrawMode::ClipRect), L"矩形裁剪",
             L"先画线，再拖出窗口\n或点击两个对角。\n裁剪已有线段，Esc取消。"},
            {static_cast<int>(DrawMode::ClipConvex), L"凸多边形裁剪",
             L"沿边界选至少3个点，\n回车/双击完成。每次\n独立裁剪原线段。"},
        };
        callbacks.tools.push_back({static_cast<int>(DrawMode::Select), L"选择图形", L"单击轮廓或填色区域。\nShift+单击增减选择。\n顶部 变换 → 平移/放缩/旋转。\n空白处或Esc取消。"});
        callbacks.tools.push_back({static_cast<int>(DrawMode::Bezier),L"Bézier 曲线",L"单击添加控制点，完成按钮提交。"});
        callbacks.tools.push_back({static_cast<int>(DrawMode::BSpline),L"B 样条曲线",L"设置次数，单击添加控制点。"});
        callbacks.tools.push_back({static_cast<int>(DrawMode::Model3D),L"三维模型",L"实验五：导入 OBJ 模型，\nLambert/Phong 光照。\n左键拖动旋转，滚轮缩放。"});
        callbacks.curveState = [&] {auto s=curves.state();if(transforming()||view3d) s.visible=false;return s;};
        callbacks.onPointerCancel = [&] {
            if(view3d) {orbiting3d=false;orbitPoint.reset();return;}
            curves.cancelDrag();joining.move(std::nullopt);refreshPreview();
        };
        callbacks.onPointerReleaseOutside = [&] {
            if(view3d) {orbiting3d=false;orbitPoint.reset();return;}
            curves.release();redraw();refreshPreview();
        };
        callbacks.selectedTool = [&] { return static_cast<int>(view3d ? DrawMode::Model3D : mode); };
        callbacks.onToolSelected = [&](int id) {
            if (id == static_cast<int>(DrawMode::Model3D)) {
                if(!view3d) { view3d=true; cancelTools(); render3d(); }
                refreshPreview();
                std::cout << "> " << std::flush;
                return;
            }
            if (id < static_cast<int>(DrawMode::Line) || id > static_cast<int>(DrawMode::BSpline)) return;
            if(view3d) {view3d=false;orbiting3d=false;orbitPoint.reset();}
            selectMode(static_cast<DrawMode>(id));
            refreshPreview();
            std::cout << "> " << std::flush;
        };

        // Only completed scene edits enter history. Pointer movement, tool
        // selection, invalid input and cancelled drafts leave redo intact.
        const auto recorded = [&](auto action, std::string label) {
            return [&, action, label](auto... args) {
                action(args...);
                if(!view3d) document.commit(label);
            };
        };
        callbacks.onCanvasClick = recorded(callbacks.onCanvasClick, "绘图或填充");
        callbacks.onCanvasModifiedClick = recorded(callbacks.onCanvasModifiedClick, "绘图或填充");
        callbacks.onCanvasRelease = recorded(callbacks.onCanvasRelease, "裁剪");
        callbacks.onFinish = recorded(callbacks.onFinish, "完成图形或裁剪");
        callbacks.onUndoPoint = recorded(callbacks.onUndoPoint, "恢复裁剪");
        const auto doubleClick = callbacks.onCanvasDoubleClick;
        callbacks.onCanvasDoubleClick = [&, doubleClick](graphics::Point point) {
            const bool handled = doubleClick(point);
            if(!view3d) document.commit("完成裁剪");
            return handled;
        };
        callbacks.documentState = [&] {
            platform::DocumentMenuState state{document.dirty(), document.canUndo(), document.canRedo(),
                document.path(), document.undoLabel(), document.redoLabel(), currentStyle, currentFill.color};
            state.canTransform=!view3d && !scene.selection().empty() && !transforming();
            state.transformActive=transforming() || view3d;
            state.canJoin=!view3d && joining.available()&&!transforming();
            bool haveStroke = false, haveFill = false;
            const auto sameColor = [](graphics::Color a, graphics::Color b) {
                return a.red == b.red && a.green == b.green && a.blue == b.blue;
            };
            const auto considerFill = [&](graphics::Color color) {
                if (haveFill) state.mixedFill |= !sameColor(state.fillColor, color);
                else { state.fillColor = color; haveFill = true; }
            };
            if (mode == DrawMode::Select) for (auto id : scene.selection()) {
                const auto* object = scene.find(id);
                if (!object) continue;
                std::visit([&](const auto& shape) {
                    using T = std::decay_t<decltype(shape)>;
                    if constexpr (std::is_same_v<T, graphics::RegionFill>) considerFill(shape.color);
                    else {
                        if (haveStroke) {
                            state.mixedColor |= !sameColor(state.stroke.color, shape.stroke.color);
                            state.mixedWidth |= state.stroke.width != shape.stroke.width;
                            state.mixedLineStyle |= state.stroke.lineStyle != shape.stroke.lineStyle;
                        } else { state.stroke = shape.stroke; haveStroke = true; }
                        if constexpr (std::is_same_v<T, graphics::Polygon>) considerFill(shape.fill.color);
                    }
                }, object->geometry);
            }
            return state;
        };
        callbacks.onUndoEdit = undoEdit;
        callbacks.onRedoEdit = redoEdit;
        callbacks.onTranslate = translateSelection;
        callbacks.onTranslateTo = beginTranslation;
        callbacks.onScale = scaleSelection;
        callbacks.onRotate = rotateSelection;
        callbacks.onJoin = beginJoin;
        callbacks.modelState = [&] {
            platform::ModelViewState state;
            state.active = view3d;
            state.hasModel = has3dModel;
            state.shading = renderOptions3d.shading == graphics3d::ShadingModel::Lambert ? 0 : 1;
            state.triangles = model3d.triangleCount();
            state.modelName = modelTitle();
            return state;
        };
        callbacks.onOpenModel = openModel;
        callbacks.onShading = [&](int shading) {
            renderOptions3d.shading = shading == 0
                ? graphics3d::ShadingModel::Lambert : graphics3d::ShadingModel::Phong;
            if (has3dModel) { view3d = true; cancelTools(); render3d(); }
        };
        callbacks.onResetView = [&] {
            if (!has3dModel) return;
            camera3d.frame(model3d.center(), model3d.radius());
            render3d();
        };
        callbacks.onExit3D = exit3d;
        callbacks.onWheel = [&](int delta) {
            if (!view3d || !has3dModel || delta == 0) return;
            camera3d.zoom(static_cast<double>(delta) / 120.0);
            render3d();
        };
        callbacks.onNewDocument = [&] {
            view3d = false; orbiting3d = false; orbitPoint.reset();
            document.newDocument(); cancelTools(); mode = DrawMode::Line;
            fillMessage.clear(); redraw(); refreshPreview();
        };
        callbacks.onOpenDocument = [&](const std::string& path) {
            view3d = false; orbiting3d = false; orbitPoint.reset();
            document.open(path); cancelTools(); mode = DrawMode::Line;
            fillMessage.clear(); redraw(); refreshPreview();
        };
        callbacks.onSaveDocument = [&](const std::string& path) { document.save(path); };
        callbacks.onStrokeColor = [&](graphics::Color color) {
            curves.cancelDrag();
            document.setStrokeColor(color, mode == DrawMode::Select); redraw(); refreshPreview();
        };
        callbacks.onFillColor = [&](graphics::Color color) {
            curves.cancelDrag();
            document.setFillColor(color, mode == DrawMode::Select); redraw(); refreshPreview();
        };
        callbacks.onStrokeWidth = [&](int width) {
            curves.cancelDrag();
            document.setWidth(width, mode == DrawMode::Select); redraw(); refreshPreview();
        };
        callbacks.onLineStyle = [&](graphics::LineStyle style) {
            curves.cancelDrag();
            document.setLineStyle(style, mode == DrawMode::Select); redraw(); refreshPreview();
        };

        platform::runCanvasWindow(canvas, std::move(callbacks));
    } catch (const std::exception& error) {
        std::cerr << "程序运行失败：" << error.what() << '\n';
        return 1;
    }

    std::cout << "退出时共有 " << scene.count<graphics::LineSegment>() << " 条线段、"
              << scene.count<graphics::ArcSegment>() + scene.count<graphics::ArcByEndpoints>() + scene.count<graphics::ArcThroughThreePoints>()
              << " 条圆弧、" << polygonCount() << " 个多边形。\n";
    if (degenerateCount() != 0)
        std::cout << "另有 " << degenerateCount() << " 个退化裁剪窗口。\n";
}
