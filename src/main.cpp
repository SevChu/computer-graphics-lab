#include "graphics/types.hpp"
#include "graphics/rasterize_line.hpp"
#include "graphics/rasterize_arc.hpp"
#include "graphics/arc_segment.hpp"
#include "graphics/canvas.hpp"
#include "interaction/line_tool.hpp"
#include "interaction/arc_tool.hpp"
#include "console_encoding.hpp"
#include "win32_window.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;
enum class DrawMode { Line, Arc };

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
    if (!stream.eof() || radius <= 0) return false;

    graphics::ArcSegment candidate;
    candidate.center        = center;
    candidate.radius        = radius;
    candidate.startAngleRad = startDeg * kPi / 180.0;
    candidate.endAngleRad   = endDeg   * kPi / 180.0;
    arc = candidate;
    return true;
}

} // namespace

int main() {
    ConsoleEncoding consoleEncoding;

    std::vector<graphics::LineSegment> lines;
    std::vector<graphics::ArcSegment>  arcs;
    graphics::Canvas canvas(800, 600);
    interaction::LineTool lineTool;
    interaction::ArcTool  arcTool;
    DrawMode mode = DrawMode::Line;

    std::cout << "计算机图形学实验一：Bresenham 直线 / 圆弧像素生成\n"
              << "直线模式键盘输入：起点 x、起点 y、终点 x、终点 y。\n"
              << "圆弧模式键盘输入：圆心 x、圆心 y、半径、起始角(度)、终止角(度)。\n"
              << "  角度按屏幕逆时针：0° 右，90° 上，180° 左，-90° 下。\n"
              << "  起始角 = 终止角（或相差 360°）时绘制整圆。\n"
              << "点击顶部按钮或输入 m 切换模式。输入 c 清空，输入 q 退出。\n"
              << "鼠标：直线两次点击，圆弧三次点击（圆心→起点→终点）。\n";

    const auto submitLine = [&](const graphics::LineSegment& line) {
        std::vector<graphics::Point> pixels;
        try {
            pixels = graphics::rasterizeLine(line.start, line.end);
        } catch (const std::length_error&) {
            std::cout << "线段过长；本条线段未保存。\n";
            return false;
        }
        lines.push_back(line);
        for (const auto pixel : pixels) canvas.setPixel(pixel, line.stroke.color);
        std::cout << "已保存第 " << lines.size() << " 条线段。\n";
        return true;
    };

    const auto submitArc = [&](const graphics::ArcSegment& arc) {
        std::vector<graphics::Point> pixels =
            graphics::rasterizeArc(arc.center, arc.radius, arc.startAngleRad, arc.endAngleRad);
        arcs.push_back(arc);
        for (const auto pixel : pixels) canvas.setPixel(pixel, arc.color);
        std::cout << "已保存第 " << arcs.size() << " 条圆弧，半径 "
                  << arc.radius << "，共 " << pixels.size() << " 个像素。\n";
        return true;
    };

    const auto switchMode = [&]() {
        mode = (mode == DrawMode::Line) ? DrawMode::Arc : DrawMode::Line;
        lineTool.cancel();
        arcTool.cancel();
        std::cout << "已切换到" << (mode == DrawMode::Line ? "直线" : "圆弧") << "模式。\n";
    };

    const auto handleInput = [&](const std::string& input) {
        if (input == "q" || input == "Q") return false;
        if (input == "m" || input == "M") { switchMode(); return true; }
        if (input == "c" || input == "C") {
            lines.clear(); arcs.clear(); canvas.clear();
            lineTool.cancel(); arcTool.cancel();
            std::cout << "已清空画布和图形数据。\n";
            return true;
        }

        if (mode == DrawMode::Line) {
            graphics::LineSegment line;
            if (!parseLine(input, line)) {
                std::cout << "输入无效：直线模式需要 4 个整数（x1 y1 x2 y2）。\n";
            } else if (submitLine(line)) { lineTool.cancel(); }
        } else {
            graphics::ArcSegment arc;
            if (!parseArc(input, arc)) {
                std::cout << "输入无效：圆弧模式需要 x y 半径 起始角度和终点角度。\n";
            } else if (submitArc(arc)) { arcTool.cancel(); }
        }
        return true;
    };

    try {
        std::cout << "> " << std::flush;
        platform::WindowCallbacks callbacks;
        callbacks.onInput = [&](const std::string& input) {
            const bool keepRunning = handleInput(input);
            if (keepRunning) std::cout << "> " << std::flush;
            return keepRunning;
        };

        callbacks.onCanvasClick = [&](graphics::Point point) {
            std::cout << '\n';
            if (mode == DrawMode::Line) {
                const auto line = lineTool.click(point);
                if (line) submitLine(*line);
                else std::cout << "已选择起点，请选择终点；右键取消。\n";
            } else {
                const auto arc = arcTool.click(point);
                if (arc) submitArc(*arc);
                else if (arcTool.state() == interaction::ArcTool::State::HaveCenter)
                    std::cout << "已选择圆心，请选择圆弧起点。\n";
                else if (arcTool.state() == interaction::ArcTool::State::HaveStart)
                    std::cout << "已选择圆弧起点，请选择圆弧终点。\n";
            }
            std::cout << "> " << std::flush;
        };

        callbacks.onCancel = [&] {
            lineTool.cancel(); arcTool.cancel();
            std::cout << "\n已取消当前选点。\n> " << std::flush;
        };

        callbacks.title = [&] {
            if (mode == DrawMode::Line) {
                if (lineTool.start()) {
                    const auto start = *lineTool.start();
                    return std::wstring(L"图形学实验一｜直线模式｜起点 (")
                        + std::to_wstring(start.x) + L", " + std::to_wstring(start.y)
                        + L")，请选择终点";
                }
                return std::wstring(L"图形学实验一｜直线模式｜左键选择起点");
            }
            switch (arcTool.state()) {
            case interaction::ArcTool::State::Idle:
                return std::wstring(L"图形学实验一｜圆弧模式｜左键选择圆心");
            case interaction::ArcTool::State::HaveCenter:
                return std::wstring(L"图形学实验一｜圆弧模式｜请选择圆弧起点");
            case interaction::ArcTool::State::HaveStart:
                return std::wstring(L"图形学实验一｜圆弧模式｜请选择圆弧终点");
            }
            return std::wstring(L"图形学实验一");
        };

        callbacks.buttonLabel = [&] {
            return mode == DrawMode::Line
                ? std::wstring(L"模式：直线（点击切换到圆弧）")
                : std::wstring(L"模式：圆弧（点击切换到直线）");
        };

        callbacks.onButtonClick = [&] {
            switchMode();
            std::cout << "> " << std::flush;
        };

        platform::runCanvasWindow(canvas, std::move(callbacks));
    } catch (const std::exception& error) {
        std::cerr << "程序运行失败：" << error.what() << '\n';
        return 1;
    }

    std::cout << "退出时共有 " << lines.size() << " 条线段和 "
              << arcs.size() << " 条圆弧。\n";
}