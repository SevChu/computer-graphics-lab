#include "interaction/arc_tool.hpp"
#include <cmath>
#include <iostream>
#include <limits>

int main() {
    int failures = 0;
    auto expect = [&](bool ok) { if (!ok) ++failures; };
    interaction::ArcTool tool;
    expect(!tool.click({100, 100}));
    expect(tool.state() == interaction::ArcTool::State::HaveCenter);
    expect(!tool.click({150, 100}));
    expect(tool.state() == interaction::ArcTool::State::HaveStart);
    const auto preview = tool.preview({100,20});
    expect(preview && preview->radius == 50);
    expect(tool.state() == interaction::ArcTool::State::HaveStart);
    const auto arc = tool.click({100, 20});
    expect(arc && arc->radius == 50 && arc->center.x == 100
           && std::fabs(arc->startAngleRad) < 1e-9
           && std::fabs(arc->endAngleRad - 1.5707963267948966) < 1e-9);
    expect(tool.state() == interaction::ArcTool::State::Idle);
    for (int clicks : {1, 2}) {
        (void)tool.click({5, 5});
        if (clicks == 2) (void)tool.click({10, 5});
        tool.cancel();
        expect(!tool.center() && !tool.startPoint());
        expect(tool.state() == interaction::ArcTool::State::Idle);
    }
    (void)tool.click({5, 5}); (void)tool.click({5, 5});
    expect(tool.state() == interaction::ArcTool::State::HaveCenter);
    (void)tool.click({10, 5});
    expect(!tool.click({5, 5}));
    expect(tool.state() == interaction::ArcTool::State::HaveStart);
    expect(bool(tool.click({5,0})));
    expect(tool.state() == interaction::ArcTool::State::Idle);
    (void)tool.click({std::numeric_limits<int>::min(), 0});
    (void)tool.click({std::numeric_limits<int>::max(), 0});
    expect(!tool.click({0, 1}));
    tool.cancel();
    (void)tool.click({100,100});
    const auto circlePreview = tool.preview({120,100});
    expect(circlePreview && circlePreview->radius == 20
           && circlePreview->startAngleRad == circlePreview->endAngleRad);
    expect(tool.state() == interaction::ArcTool::State::HaveCenter);
    (void)tool.click({120,100}); tool.undo();
    expect(tool.state() == interaction::ArcTool::State::HaveCenter && !tool.startPoint());
    tool.undo(); expect(tool.state() == interaction::ArcTool::State::Idle);
    if (failures) { std::cerr << failures << " arc_tool failures\n"; return 1; }
    std::cout << "All arc_tool tests passed.\n";
}
