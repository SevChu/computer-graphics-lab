#include "interaction/arc3_tool.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using graphics::Point;
int g_failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        ++g_failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

void testThreeClicksProduceArc() {
    interaction::Arc3Tool tool;

    expect(tool.state() == interaction::Arc3Tool::State::Idle, "initial state is Idle");
    expect(!tool.click({10, 20}), "first click should not produce an arc");
    expect(tool.state() == interaction::Arc3Tool::State::HaveStart,
           "after first click state is HaveStart");
    expect(tool.startPoint() && tool.startPoint()->x == 10 && tool.startPoint()->y == 20,
           "first click records the start point");

    expect(!tool.click({80, 20}), "second click should not produce an arc");
    expect(tool.state() == interaction::Arc3Tool::State::HaveEnd,
           "after second click state is HaveEnd");
    expect(tool.endPoint() && tool.endPoint()->x == 80 && tool.endPoint()->y == 20,
           "second click records the end point");

    const auto arc = tool.click({45, 60});
    expect(arc.has_value(), "third click should produce an arc");
    if (arc) {
        expect(arc->start.x == 10 && arc->start.y == 20, "arc start matches first click");
        expect(arc->end.x == 80 && arc->end.y == 20, "arc end matches second click");
        expect(arc->through.x == 45 && arc->through.y == 60,
               "arc through point matches third click");
    }
    expect(tool.state() == interaction::Arc3Tool::State::Idle,
           "tool resets after producing an arc");
}

void testCancelAndRestart() {
    interaction::Arc3Tool tool;
    tool.click({1, 1});
    tool.click({2, 2});
    tool.cancel();
    expect(tool.state() == interaction::Arc3Tool::State::Idle,
           "cancel returns to Idle from HaveEnd");
    expect(!tool.startPoint() && !tool.endPoint(), "cancel clears stored points");

    // 取消后重新开始，三点为全新一组。
    expect(!tool.click({100, 100}), "restart: first click stores new start");
    expect(!tool.click({200, 100}), "restart: second click stores new end");
    const auto arc = tool.click({150, 160});
    expect(arc.has_value(), "restart: third click produces arc");
    if (arc) {
        expect(arc->start.x == 100 && arc->start.y == 100,
               "restart uses the new start point");
        expect(arc->through.x == 150 && arc->through.y == 160,
               "restart uses the new through point");
    }
}

void testSamePointClicksAreKeptForSolver() {
    interaction::Arc3Tool tool;
    // 工具层不拒绝同点；重合/共线的无解判定统一交给 rasterizeArc，
    // 与键盘 a3 命令走同一条求解路径。
    tool.click({5, 5});
    tool.click({5, 5});
    const auto arc = tool.click({9, 9});
    expect(arc.has_value(), "tool assembles even degenerate input for the solver");
    if (arc) {
        expect(arc->start.x == 5 && arc->end.x == 5,
               "degenerate endpoints are passed through unchanged");
    }
}

} // namespace

int main() {
    testThreeClicksProduceArc();
    testCancelAndRestart();
    testSamePointClicksAreKeptForSolver();

    if (g_failures == 0) {
        std::cout << "All arc3_tool tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " arc3_tool test(s) failed.\n";
    return 1;
}
