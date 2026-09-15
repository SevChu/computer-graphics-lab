#include "graphics/canvas.hpp"
#include "graphics/rasterize_line.hpp"
#include "../src/console_encoding.hpp"

#include <algorithm>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
}

int main() {
    ConsoleEncoding encoding;
    try {
        graphics::Canvas canvas(8, 6);
        require(canvas.pixels().size() == 48, "画布尺寸");
        require(std::all_of(canvas.pixels().begin(), canvas.pixels().end(),
                           [](auto value) { return value == 0x00ffffff; }), "白色初始画布");
        require(canvas.setPixel({7, 5}, {0x12, 0x34, 0x56}), "右下角写入");
        require(canvas.pixels()[47] == 0x00123456, "颜色通道及行顺序");
        const auto before = canvas.pixels();
        const int lo = std::numeric_limits<int>::min();
        const int hi = std::numeric_limits<int>::max();
        for (graphics::Point point : {graphics::Point{-1, 0}, {0, -1}, {8, 0}, {0, 6}, {lo, hi}})
            require(!canvas.setPixel(point, {}), "拒绝画布外写入");
        require(canvas.pixels() == before, "画布外写入不能改变边缘");

        canvas.clear();
        std::size_t visible = 0;
        for (auto point : graphics::rasterizeLine({-4, 2}, {12, 2}))
            if (canvas.setPixel(point, {})) ++visible;
        require(visible == 8, "穿过画布的线段可见数量");
        for (int y = 0; y < 6; ++y)
            for (int x = 0; x < 8; ++x)
                require(canvas.pixels()[y * 8 + x] == (y == 2 ? 0u : 0x00ffffffu), "逐像素显示位置");
        canvas.clear({255, 0, 0});
        require(std::all_of(canvas.pixels().begin(), canvas.pixels().end(),
                           [](auto value) { return value == 0x00ff0000; }), "清空为指定颜色");
        bool rejected = false;
        try { graphics::Canvas invalid(0, 6); }
        catch (const std::invalid_argument&) { rejected = true; }
        require(rejected, "拒绝无效尺寸");
        rejected = false;
        try { graphics::Canvas oversized(hi, hi); }
        catch (const std::length_error&) { rejected = true; }
        require(rejected, "拒绝过大画布");
        std::cout << "测试通过：画布颜色、行顺序、边界、清空及直线像素写入。\n";
    } catch (const std::exception& error) {
        std::cerr << "测试失败：" << error.what() << '\n';
        return 1;
    }
}
