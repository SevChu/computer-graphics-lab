#include "interaction/line_tool.hpp"
#include "../src/console_encoding.hpp"

#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
bool same(graphics::Point a, graphics::Point b) {
    return a.x == b.x && a.y == b.y;
}
}

int main() {
    ConsoleEncoding encoding;
    try {
        interaction::LineTool tool;
        require(!tool.click({8, 2}), "首次点击不能创建线段");
        const auto line = tool.click({5, 10});
        require(line && same(line->start, {8, 2}) && same(line->end, {5, 10}), "保留点击顺序");
        require(!tool.start(), "完成后应等待新起点");

        tool.click({10, 20});
        tool.cancel();
        tool.cancel();
        require(!tool.click({30, 40}), "取消后必须重新选起点");
        const auto afterCancel = tool.click({50, 60});
        require(afterCancel && same(afterCancel->start, {30, 40})
                && same(afterCancel->end, {50, 60}), "取消不能遗留旧端点");

        tool.click({6, 6});
        const auto point = tool.click({6, 6});
        require(point && same(point->start, point->end), "两次同点应创建退化线段");

        tool.click({0, 0});
        tool.cancel(); // Also used when clearing or completing a keyboard line.
        require(!tool.start(), "清空和切换输入方式时取消状态");
        std::cout << "测试通过：两次选点、完成后重置、取消后重新选点及同点输入。\n";
    } catch (const std::exception& error) {
        std::cerr << "测试失败：" << error.what() << '\n';
        return 1;
    }
}
