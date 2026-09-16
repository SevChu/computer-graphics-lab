#include "graphics/types.hpp"
#include "graphics/rasterize_line.hpp"
#include "graphics/canvas.hpp"
#include "interaction/line_tool.hpp"
#include "console_encoding.hpp"
#include "win32_window.hpp"

#include <algorithm>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

// Parse into a temporary value: invalid input must not modify the caller's line.
bool parseLine(const std::string& input, graphics::LineSegment& line) {
    std::istringstream stream(input);
    graphics::LineSegment candidate;
    if (!(stream >> candidate.start.x >> candidate.start.y
                 >> candidate.end.x >> candidate.end.y)) {
        return false;
    }

    stream >> std::ws;
    if (!stream.eof()) {
        return false;
    }

    line = candidate;
    return true;
}

} // namespace

int main() {
    ConsoleEncoding consoleEncoding;
    // Keep geometric objects, not just the pixels that will represent them.
    std::vector<graphics::LineSegment> lines;
    graphics::Canvas canvas(800, 600);
    interaction::LineTool lineTool;

    std::cout << "计算机图形学实验一：Bresenham 直线像素生成\n"
              << "坐标约定：左上角为原点，x 向右增大，y 向下增大。\n"
              << "请输入四个整数：起点 x、起点 y、终点 x、终点 y。\n"
              << "输入示例：20 30 180 90\n"
              << "每个坐标的整数范围：[" << std::numeric_limits<int>::min()
              << "，" << std::numeric_limits<int>::max() << "]。\n"
              << "画布为800×600像素，可见范围：x=0～799，y=0～599。\n"
              << "默认样式为黑色、实线、宽度 1 像素。画布外的像素不显示。\n"
              << "每条线段最多生成 " << graphics::kMaxLinePixels << " 个像素。\n"
              << "请在本控制台输入坐标，结果会出现在独立画布窗口中。\n"
              << "也可以在画布内左键点击两次：先选起点，再选终点。\n"
              << "窗口标题会提示选点状态；画布内右键或 Esc 取消未完成的选点。\n"
              << "输入 c 清空画布，输入 q 或关闭画布窗口退出程序。\n";

    // Shared submission path: neither rasterization nor display knows whether
    // these endpoints came from the keyboard or from two mouse clicks.
    const auto submitLine = [&](const graphics::LineSegment& line) {
        std::vector<graphics::Point> pixels;
        try {
            pixels = graphics::rasterizeLine(line.start, line.end);
        } catch (const std::length_error&) {
            std::cout << "线段过长：预计像素数超过 " << graphics::kMaxLinePixels
                      << "，请缩短端点间距；本条线段未保存。\n";
            return false;
        }

        lines.push_back(line);
        std::size_t visibleCount = 0;
        for (const auto pixel : pixels) {
            if (canvas.setPixel(pixel, line.stroke.color)) ++visibleCount;
        }
        std::cout << "已保存第 " << lines.size()
                  << " 条线段：(" << line.start.x << ", " << line.start.y << ") -> ("
                  << line.end.x << ", " << line.end.y << ")\n";

        std::cout << "共生成 " << pixels.size() << " 个像素，按输入起点到终点排列：\n";
        constexpr std::size_t previewLimit = 12;
        const auto previewCount = std::min(pixels.size(), previewLimit);
        for (std::size_t i = 0; i < previewCount; ++i) {
            if (i != 0) {
                std::cout << " -> ";
            }
            std::cout << '(' << pixels[i].x << ", " << pixels[i].y << ')';
        }
        if (pixels.size() > previewLimit) {
            std::cout << " ...（其余像素省略；终点为 "
                      << pixels.back().x << ", " << pixels.back().y << "）";
        }
        std::cout << '\n';
        std::cout << "其中 " << visibleCount << " 个像素位于画布内，"
                  << pixels.size() - visibleCount << " 个位于画布外。\n";
        return true;
    };

    const auto handleInput = [&](const std::string& input) {
        if (input == "q" || input == "Q") return false;
        if (input == "c" || input == "C") {
            lines.clear();
            canvas.clear();
            lineTool.cancel();
            std::cout << "已清空画布和线段数据。\n";
            return true;
        }
        graphics::LineSegment line;
        if (!parseLine(input, line)) {
            std::cout << "输入无效：请用空格分隔四个范围内的整数，不要附加其他内容。\n";
            return true;
        }
        if (submitLine(line)) {
            // A completed keyboard command ends any unfinished mouse gesture.
            if (lineTool.start()) std::cout << "已取消此前未完成的鼠标选点。\n";
            lineTool.cancel();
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
            const auto line = lineTool.click(point);
            if (line) {
                submitLine(*line);
            } else {
                std::cout << "已选择起点：(" << point.x << ", " << point.y
                          << ")，请左键选择终点；右键或 Esc 取消。\n";
            }
            std::cout << "> " << std::flush;
        };
        callbacks.onCancel = [&] {
            if (lineTool.start()) {
                lineTool.cancel();
                std::cout << "\n已取消选点，下一次左键点击将选择新的起点。\n> " << std::flush;
            }
        };
        callbacks.title = [&] {
            if (lineTool.start()) {
                const auto start = *lineTool.start();
                return std::wstring(L"图形学实验一｜起点 (") + std::to_wstring(start.x)
                    + L", " + std::to_wstring(start.y) + L")，请选择终点；右键/Esc取消";
            }
            return std::wstring(L"图形学实验一｜左键选择起点；也可在控制台输入坐标");
        };
        platform::runCanvasWindow(canvas, std::move(callbacks));
    } catch (const std::exception& error) {
        std::cerr << "程序运行失败：" << error.what() << '\n';
        return 1;
    }

    std::cout << "退出时共有 " << lines.size()
              << " 条线段。数据仅保存在运行时内存中，退出后不保留。\n";
}
