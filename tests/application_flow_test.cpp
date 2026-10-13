// Run the real application callbacks against an in-memory window adapter.
// This tests input -> geometry -> styles -> canvas, not Win32 event delivery.
#include "../src/canvas_window.hpp"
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

    expect(cb.tools.size() == 5, "sidebar must expose all five tools");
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
    expect(cb.selectedTool() == cb.tools[3].id, "cycle must include polygon");
    cb.onInput("m");
    expect(cb.selectedTool() == cb.tools[4].id, "cycle must include seed fill");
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

    cb.onInput("poly 300 300 340 300 340 340 300 340");
    expect(pixel(320,320) == 0xB4D2FA && pixel(300,320) == 0,
           "default fill must be light blue with black outline drawn last");
    clear();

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

    clear(); cb.onInput("w 1"); cb.onInput("ls solid");
    cb.onInput("fill off"); // retain and verify the explicit outline-only mode
    const int polygonId = cb.tools[3].id;
    cb.onToolSelected(polygonId);
    expect(titleHas(L"多边形模式") && titleHas(L"已选 0 点"), "polygon mode title");
    cb.onCanvasClick({100,100}); cb.onCanvasClick({160,100});
    const auto blank = canvas.pixels();
    expect(pixel(130,100) == 0xFFFFFF, "draft must not change committed canvas");
    expect(cb.displayCanvas().pixels()[100*canvas.width()+130] == 0x326EDC,
           "open polygon preview must show connecting edge");
    cb.onFinish();
    expect(titleHas(L"已选 2 点") && canvas.pixels() == blank, "premature Enter retains draft");
    cb.onToolSelected(polygonId);
    expect(titleHas(L"已选 2 点"), "reselect polygon retains draft");
    cb.onCanvasClick({130,100});
    expect(titleHas(L"已选 2 点"), "overlapping new edge rejected");
    cb.onCanvasClick({160,160}); cb.onCanvasClick({180,160}); cb.onCanvasClick({180,120});
    cb.onFinish();
    expect(titleHas(L"已选 5 点") && canvas.pixels() == blank,
           "intersecting closing edge must not commit any pixels");
    cb.onUndoPoint(); cb.onInput("undo"); cb.onCanvasClick({100,160});
    cb.onFinish();
    expect(titleHas(L"已选 0 点"), "successful Enter resets draft");
    expect(pixel(130,100) == 0x1E963C && pixel(100,130) == 0x1E963C
           && pixel(160,130) == 0x1E963C && pixel(130,160) == 0x1E963C,
           "all four edges, including final edge, must be drawn");
    expect(pixel(130,130) == 0xFFFFFF, "polygon interior remains unfilled");
    expect(cb.displayCanvas().pixels() == canvas.pixels(), "finished preview disappears");
    const auto savedRectangle = canvas.pixels();
    cb.onCanvasClick({100,100}); cb.onCanvasClick({160,100});
    cb.onCancel();
    expect(canvas.pixels() == savedRectangle && cb.displayCanvas().pixels() == savedRectangle,
           "cancel restores existing shape under preview exactly");
    cb.onCanvasClick({200,200});
    cb.onInput("poly 1 2 3"); cb.onInput("poly 0 0 10 10 0 10 10 0");
    expect(titleHas(L"已选 1 点") && canvas.pixels() == savedRectangle,
           "bad syntax and invalid polygon must retain draft and committed pixels");
    cb.onToolSelected(lineId);
    expect(cb.displayCanvas().pixels() == savedRectangle, "switching tools removes preview");
    cb.onToolSelected(polygonId);
    expect(titleHas(L"已选 0 点"), "switching away resets polygon draft");

    cb.onCanvasClick({400,400});
    cb.onInput("poly 200 200 280 200 280 280 240 240 200 280 200 200");
    expect(titleHas(L"已选 0 点"), "valid keyboard polygon cancels pending point");
    expect(pixel(240,200) == 0x1E963C && pixel(240,220) == 0xFFFFFF,
           "keyboard concave polygon draws outline only");
    cb.onCanvasClick({300,300}); cb.onCanvasClick({340,300}); cb.onCanvasClick({340,340});
    cb.onInput("done");
    expect(titleHas(L"已选 0 点") && pixel(320,320) == 0x1E963C,
           "console completion must close triangle");
    cb.onCanvasClick({350,350}); cb.onCanvasClick({390,350}); cb.onCanvasClick({390,390});
    cb.onInput("");
    expect(titleHas(L"已选 0 点") && pixel(370,370) == 0x1E963C,
           "console Enter must also finish polygon");
    cb.onCanvasClick({500,500});
    clear();
    expect(titleHas(L"已选 0 点")
           && std::all_of(cb.displayCanvas().pixels().begin(), cb.displayCanvas().pixels().end(),
                          [](auto c) { return c == 0xFFFFFF; }), "clear removes saved polygons and draft");
    cb.onInput("fill on"); cb.onInput("fillrgb 240 180 60"); cb.onInput("rgb 20 40 60");
    cb.onInput("poly 100 100 220 100 220 220 180 220 180 140 140 140 140 220 100 220");
    expect(pixel(120,180) == 0xF0B43C && pixel(200,180) == 0xF0B43C
           && pixel(160,180) == 0xFFFFFF, "concave fill must preserve the middle notch");
    expect(pixel(100,180) == 0x14283C && pixel(160,100) == 0x14283C,
           "outline color is independent and drawn over fill");
    const auto filledCanvas = canvas.pixels();
    cb.onCanvasClick({100,160}); cb.onCanvasClick({200,160}); cb.onCancel();
    expect(canvas.pixels() == filledCanvas && cb.displayCanvas().pixels() == filledCanvas,
           "cancel preview over fill restores original colors");
    cb.onInput("fill invalid"); cb.onInput("fillrgb 999 0 0");
    cb.onCanvasClick({300,300}); cb.onCanvasClick({350,300}); cb.onCanvasClick({350,350}); cb.onCanvasClick({300,350});
    cb.onFinish();
    expect(pixel(320,320) == 0xF0B43C, "mouse finish uses fill settings; bad commands preserve them");
    cb.onInput("fillrgb 10 100 200");
    expect(pixel(320,320) == 0xF0B43C, "changing fill style must not recolor saved polygons");
    cb.onInput("ls dash"); cb.onInput("w 3");
    cb.onInput("poly 400 300 480 300 480 380 400 380");
    expect(pixel(440,340) == 0x0A64C8 && pixel(490,340) == 0xFFFFFF,
           "geometric fill works with dashed wide outlines without leaking");
    const auto beforeRejected = canvas.pixels();
    cb.onInput("poly 2147483640 0 2147483647 0 2147483647 7 2147483640 7");
    expect(canvas.pixels() == beforeRejected, "stroke overflow must not leave partially filled polygon");
    cb.onInput("w 1"); cb.onInput("ls solid"); cb.onInput("fill off");
    cb.onInput("poly 500 300 540 300 540 340 500 340");
    expect(pixel(520,320) == 0xFFFFFF, "fill off keeps new polygon interior untouched");
    clear(); cb.onInput("fill on");
    cb.onInput("poly -10 -10 810 -10 810 610 -10 610");
    expect(std::all_of(canvas.pixels().begin(), canvas.pixels().end(),
                      [](auto c) { return c == 0x0A64C8; }), "offscreen edges can enclose the entire visible canvas");
    clear();
    expect(std::all_of(canvas.pixels().begin(), canvas.pixels().end(),
                      [](auto c) { return c == 0xFFFFFF; }), "clear removes filled polygons");
    cb.onInput("fill off"); cb.onInput("fillrgb 180 210 250");
    cb.onInput("poly 10 10 30 10 30 30 10 30");
    cb.onToolSelected(cb.tools[4].id);
    expect(titleHas(L"区域填充"), "sidebar must select seed fill mode");
    cb.onCanvasClick({15,15});
    expect(pixel(15,15) == 0xB4D2FA && pixel(100,100) == 0xFFFFFF,
           "mouse seed fill must recolor only the enclosed region");
    const auto seedFilled = canvas.pixels();
    cb.onCanvasClick({15,15});
    expect(canvas.pixels() == seedFilled, "same color seed fill must be a no-op");
    cb.onInput("fillrgb 240 180 60"); cb.onInput("flood 15 15");
    expect(pixel(15,15) == 0xF0B43C && pixel(100,100) == 0xFFFFFF,
           "keyboard seed fill must use current fill color");
    const auto recolored = canvas.pixels();
    cb.onInput("flood -1 15"); cb.onInput("flood 15 15 extra");
    expect(canvas.pixels() == recolored, "invalid seed commands must leave pixels unchanged");
    clear();
    expect(std::all_of(canvas.pixels().begin(), canvas.pixels().end(),
                      [](auto c) { return c == 0xFFFFFF; }), "clear removes seed fill");

    cb.onInput("w 1"); cb.onInput("ls solid"); cb.onInput("rgb 200 30 40");
    cb.onInput("clip 100 300 700 300 400 100 400 500");
    expect(pixel(400,300)==0xC81E28 && pixel(399,300)==0xFFFFFF
           && pixel(401,300)==0xFFFFFF, "zero-width window must keep the one-pixel intersection");
    clear();
    cb.onInput("clip 100 300 700 300 400 300 400 300");
    expect(pixel(400,300)==0xC81E28, "point window must keep the touching point");
    clear();
    cb.onInput("clip 400 0 400 600 100 300 700 300");
    expect(pixel(400,300)==0xC81E28 && pixel(400,299)==0xFFFFFF
           && pixel(400,301)==0xFFFFFF, "zero-height window must keep its intersection");
    clear();
    const auto beforeClipRejected = canvas.pixels();
    cb.onInput("w 101");
    cb.onInput("clip 0 50 45000 50 0 0 45000 100");
    expect(canvas.pixels()==beforeClipRejected,
           "failed wide clipped line must not leave a partially saved window");
    cb.onInput("w 1");
    cb.onInput("clip -1e200 -1e200 1e200 1e200 0 0 100 100");
    expect(pixel(0,0)==0xC81E28 && pixel(50,50)==0xC81E28 && pixel(100,100)==0xC81E28,
           "huge finite diagonal must reach the canvas through clipping");
    clear();
    cb.onInput("clipc 0 50 100 50 20 20 80 20 80 80 20 80");
    expect(pixel(20,50)==0xC81E28 && pixel(80,50)==0xC81E28
           && pixel(19,50)==0xFFFFFF && pixel(81,50)==0xFFFFFF,
           "convex clipping command must draw only the visible segment");
    clear();
    expect(!cb.onInput("q"), "q must request window shutdown");
    std::cout << "Application callback integration passed.\n";
}
} // namespace platform
