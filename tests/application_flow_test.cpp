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
    cb.onButtonClick();
    expect(titleHas(L"左键选择圆心"), "button must switch to arc mode");
    cb.onCanvasClick({100, 100}); cb.onCanvasClick({120, 100});
    expect(titleHas(L"请选择圆弧终点"), "arc must await third click");
    cb.onCanvasClick({100, 80});
    expect(pixel(120, 100) == 0x1E963C && pixel(100, 80) == 0x1E963C,
           "mouse midpoint arc must appear in the correct quadrant");
    cb.onCanvasClick({200, 200}); cb.onCancel();
    expect(titleHas(L"左键选择圆心"), "arc cancel must reset center");
    cb.onCanvasClick({200, 200}); cb.onButtonClick();
    expect(titleHas(L"三点圆弧模式"), "button must switch to three-point mode");
    cb.onCanvasClick({200, 200}); cb.onCanvasClick({240, 200}); cb.onCanvasClick({220, 180});
    expect(pixel(200, 200) == 0x1E963C && pixel(240, 200) == 0x1E963C
           && pixel(220, 180) == 0x1E963C, "three-point mouse arc must cover supplied points");
    cb.onCanvasClick({300, 300});
    cb.onInput("a2 300 300 340 300 20 1");
    expect(titleHas(L"左键选择起点"), "keyboard challenge arc must cancel pending mouse point");
    cb.onButtonClick();
    expect(titleHas(L"直线模式"), "button must cycle back to line mode");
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
