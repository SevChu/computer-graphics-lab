// Run the real application callbacks against an in-memory window adapter.
// This tests input -> geometry -> styles -> canvas, not Win32 event delivery.
#include "../src/win32_window.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace platform {
void runCanvasWindow(graphics::Canvas& canvas, WindowCallbacks cb) {
    auto expect = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    auto pixel = [&](int x, int y) { return canvas.pixels()[y * canvas.width() + x]; };
    auto titleHas = [&](const wchar_t* text) { return cb.title().find(text) != std::wstring::npos; };
    auto clear = [&] { expect(cb.onInput("c"), "clear must keep application running"); };

    expect(cb.tools.size() == 3, "sidebar must expose all three tools");
    const int lineId = cb.tools[0].id, arcId = cb.tools[1].id, arc3Id = cb.tools[2].id;
    expect(cb.selectedTool() == lineId, "initial sidebar selection must be line");
    cb.onToolSelected(arc3Id);
    expect(titleHas(L"三点圆弧模式"), "sidebar must jump directly from line to three-point arc");
    cb.onCanvasClick({50, 50});
    cb.onToolSelected(arc3Id);
    expect(titleHas(L"请选择终点"), "reselecting current tool must preserve pending point");
    cb.onToolSelected(lineId);
    cb.onToolSelected(arc3Id);
    expect(titleHas(L"左键选择起点"), "switching away must cancel unfinished tool selection");
    cb.onInput("m");
    expect(cb.selectedTool() == lineId, "keyboard mode cycling must update sidebar state");
    cb.onToolSelected(-1);
    expect(cb.selectedTool() == lineId, "invalid tool ID must not change mode");

    const auto origin = canvasPointFromClient({kSidebarWidth, 0}, 800, 600);
    const auto edge = canvasPointFromClient({kSidebarWidth + 799, 599}, 800, 600);
    expect(origin && origin->x == 0 && origin->y == 0, "canvas origin must exclude sidebar width");
    expect(edge && edge->x == 799 && edge->y == 599, "bottom-right canvas point must stay reachable");
    expect(!canvasPointFromClient({kSidebarWidth - 1, 20}, 800, 600)
           && !canvasPointFromClient({kSidebarWidth + 800, 20}, 800, 600)
           && !canvasPointFromClient({kSidebarWidth, 600}, 800, 600)
           && !canvasPointFromClient({kSidebarWidth, -1}, 800, 600),
           "panel and out-of-canvas clicks must not draw");

    expect(cb.onInput("rgb 200 30 40"), "color command must keep running");
    expect(cb.onInput("w 2"), "width command must keep running");
    cb.onCanvasClick({20, 20});
    expect(titleHas(L"请选择终点"), "first line click must update title");
    cb.onCanvasClick({40, 20});
    expect(pixel(30, 20) == 0xC81E28 && pixel(30, 21) == 0xC81E28,
           "mouse line must use keyboard color and continuous even width");
    expect(pixel(30, 19) == 0xFFFFFF && pixel(30, 22) == 0xFFFFFF,
           "width two must occupy exactly two rows");
    cb.onCanvasClick({60, 60}); cb.onCancel();
    expect(titleHas(L"左键选择起点"), "cancel must reset pending line");
    cb.onCanvasClick({60, 60});
    cb.onInput("invalid");
    expect(titleHas(L"请选择终点"), "bad keyboard input must retain pending mouse point");
    cb.onInput("80 80 90 80");
    expect(titleHas(L"左键选择起点"), "valid keyboard line must cancel pending point");
    clear();
    cb.onInput("w 1"); cb.onInput("rgb 30 150 60");
    cb.onToolSelected(arcId);
    expect(titleHas(L"左键选择圆心"), "sidebar must select arc mode");
    cb.onCanvasClick({100, 100}); cb.onCanvasClick({120, 100});
    expect(titleHas(L"请选择圆弧终点"), "arc must await third click");
    cb.onCanvasClick({100, 80});
    expect(pixel(120, 100) == 0x1E963C && pixel(100, 80) == 0x1E963C,
           "mouse midpoint arc must appear in the correct quadrant");
    cb.onCanvasClick({200, 200}); cb.onCancel();
    expect(titleHas(L"左键选择圆心"), "arc cancel must reset center");
    cb.onCanvasClick({200, 200}); cb.onToolSelected(arc3Id);
    expect(titleHas(L"三点圆弧模式"), "sidebar must select three-point mode");
    cb.onCanvasClick({200, 200}); cb.onCanvasClick({240, 200}); cb.onCanvasClick({220, 180});
    expect(pixel(200, 200) == 0x1E963C && pixel(240, 200) == 0x1E963C
           && pixel(220, 180) == 0x1E963C, "three-point mouse arc must cover supplied points");
    cb.onCanvasClick({300, 300});
    cb.onInput("a2 300 300 340 300 20 1");
    expect(titleHas(L"左键选择起点"), "keyboard challenge arc must cancel pending mouse point");
    cb.onToolSelected(lineId);
    expect(titleHas(L"直线模式"), "sidebar must select line mode");
    clear();
    expect(std::all_of(canvas.pixels().begin(), canvas.pixels().end(),
                       [](auto c) { return c == 0xFFFFFF; }), "clear must erase all shape types");
    cb.onInput("ls dash"); cb.onInput("w 4"); cb.onInput("20 40 50 40");
    expect(pixel(20, 40) == 0x1E963C && pixel(26, 40) == 0xFFFFFF
           && pixel(30, 40) == 0x1E963C, "wide dash must leave gaps on actual canvas");
    expect(!cb.onInput("q"), "q must request window shutdown");
    std::cout << "Application callback integration passed.\n";
}
} // namespace platform
