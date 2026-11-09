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

    expect(cb.tools.size() == 11, "sidebar must expose original tools and two curve tools");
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
    expect(cb.selectedTool() == cb.tools[5].id, "cycle must include rectangle clipping");
    cb.onInput("m");
    expect(cb.selectedTool() == cb.tools[6].id, "cycle must include convex clipping");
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
    expect(pixel(320,320) == 0xFFFFFF && pixel(300,320) == 0,
           "default polygon must draw only its outline for a separate seed fill");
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
    cb.onCanvasClick({300,300});
    expect(cb.onCanvasDoubleClick({300,300}), "arc double click must not count as radius selection");
    expect(titleHas(L"请选择圆弧起点"), "double-click center retains one selected point");
    cb.onCanvasMove(graphics::Point{320,300});
    expect(cb.displayCanvas().pixels()[300*800+320] == 0x326EDC && pixel(320,300) == 0xFFFFFF,
           "radius preview must be visible without committing pixels");
    cb.onCanvasClick({300,300});
    expect(titleHas(L"起点不能与圆心重合"), "repeated center reports error without consuming selection");
    cb.onCanvasClick({320,300}); cb.onCanvasMove(graphics::Point{300,280});
    expect(cb.displayCanvas().pixels()[280*800+300] == 0x326EDC && pixel(300,280) == 0xFFFFFF,
           "third-point preview shows the actual counterclockwise arc");
    cb.onCanvasClick({300,300});
    expect(titleHas(L"终点方向不能与圆心重合"), "bad third click must retain center and start");
    cb.onCanvasClick({300,280});
    expect(pixel(320,300) == 0x1E963C && pixel(300,280) == 0x1E963C
           && cb.displayCanvas().pixels() == canvas.pixels(),
           "valid replacement third click commits arc and removes preview");
    cb.onCanvasDoubleClick({300,280});
    expect(titleHas(L"圆弧已绘制"), "second completion press must not create a phantom center");
    cb.onCanvasClick({400,300}); cb.onCanvasClick({430,300}); cb.onUndoPoint();
    expect(titleHas(L"请选择圆弧起点"), "arc undo returns from end selection to radius selection");
    cb.onInput("undo"); expect(titleHas(L"左键选择圆心"), "arc second undo clears center");
    cb.onCanvasClick({500,500}); cb.onCanvasClick({501,499}); cb.onCanvasClick({501,498});
    expect(pixel(501,499) == 0x1E963C, "small valid mouse arc must not silently disappear");
    cb.onCanvasClick({550,500}); cb.onCanvasClick({550,500});
    cb.onInput("550 500 10 0 90");
    expect(titleHas(L"左键选择圆心") && cb.displayCanvas().pixels() == canvas.pixels(),
           "keyboard arc clears pending mouse draft and stale validation message");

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
    // Region filling protects geometric boundaries, including invisible dash gaps.
    cb.onInput("fill off"); cb.onInput("ls dash"); cb.onInput("fillrgb 0 0 0");
    cb.onInput("poly 100 100 200 100 200 200 100 200");
    cb.onToolSelected(cb.tools[4].id); cb.onCanvasClick({150,150});
    expect(pixel(150,150) == 0 && pixel(50,50) == 0xFFFFFF,
           "dashed polygon must fill inside without leaking through dash gaps");
    const auto enclosed = canvas.pixels();
    cb.onCanvasClick({50,50});
    expect(canvas.pixels() == enclosed && titleHas(L"区域未闭合"),
           "clicking outside rejects the whole fill without flooding the board");
    cb.onInput("fillrgb 30 160 90"); cb.onCanvasClick({100,100});
    expect(canvas.pixels() == enclosed, "clicking boundary cannot recolor its connected outline");
    cb.onCanvasClick({150,150});
    expect(pixel(150,150) == 0x1EA05A && pixel(100,100) == 0xC81E28,
           "refilling a region must retain the outline");
    clear(); cb.onCanvasClick({300,300});
    expect(std::all_of(canvas.pixels().begin(), canvas.pixels().end(), [](auto c) { return c == 0xFFFFFF; }),
           "empty canvas must not be flood-filled by the region tool");
    cb.onInput("ls solid");
    cb.onToolSelected(lineId);
    cb.onCanvasClick({100,100}); cb.onCanvasClick({200,100});
    cb.onCanvasClick({200,100}); cb.onCanvasClick({200,200});
    cb.onCanvasClick({200,200}); cb.onCanvasClick({100,200});
    cb.onToolSelected(cb.tools[4].id);
    const auto openOutline = canvas.pixels(); cb.onCanvasClick({150,150});
    expect(canvas.pixels() == openOutline, "open three-sided region must reject fill atomically");
    cb.onToolSelected(lineId); cb.onCanvasClick({100,200}); cb.onCanvasClick({100,100});
    cb.onToolSelected(cb.tools[4].id); cb.onCanvasClick({150,150});
    expect(pixel(150,150) == 0x1EA05A && pixel(50,50) == 0xFFFFFF,
           "separate line segments forming a closed loop must support region fill");
    clear();

    // Window-first mouse interaction operates on previously saved lines.
    const int rectId = cb.tools[5].id, convexId = cb.tools[6].id;
    cb.onToolSelected(rectId); cb.onCanvasClick({200,150});
    expect(titleHas(L"请先用直线工具"), "empty canvas explains that clipping requires existing lines");
    cb.onToolSelected(lineId);
    cb.onCanvasClick({100,300}); cb.onCanvasClick({700,300});
    cb.onCanvasClick({400,50}); cb.onCanvasClick({400,550});
    cb.onCanvasClick({20,20}); cb.onCanvasClick({60,20});
    cb.onToolSelected(rectId);
    const auto beforeWindow = canvas.pixels();
    cb.onCanvasClick({600,450}); cb.onCanvasMove(graphics::Point{200,150});
    expect(canvas.pixels() == beforeWindow && cb.displayCanvas().pixels() != beforeWindow,
           "moving mouse previews window without changing existing lines");
    cb.onToolSelected(rectId);
    expect(titleHas(L"选择对角"), "reselect retains window first corner");
    cb.onUndoPoint(); expect(titleHas(L"拖出窗口"), "undo removes first corner");
    cb.onCanvasClick({600,450}); cb.onCanvasClick({200,150});
    expect(pixel(200,300) == 0xC81E28 && pixel(600,300) == 0xC81E28
           && pixel(199,300) == 0xFFFFFF && pixel(601,300) == 0xFFFFFF
           && pixel(400,150) == 0xC81E28 && pixel(400,450) == 0xC81E28
           && pixel(400,149) == 0xFFFFFF && pixel(30,20) == 0xFFFFFF,
           "rectangle crops every saved line, deleting outside segments without leftovers");
    const auto firstClip = canvas.pixels();
    cb.onCanvasClick({300,200}); cb.onCanvasMove(graphics::Point{500,400}); cb.onCancel();
    expect(canvas.pixels() == firstClip && cb.displayCanvas().pixels() == firstClip,
           "cancel removes window preview and guide without undoing committed pixels");
    cb.onCanvasClick({300,200}); cb.onCanvasRelease({300,200});
    expect(canvas.pixels() == firstClip, "ordinary mouse release must not complete a zero-size window");
    cb.onCanvasMove(graphics::Point{500,400}); cb.onCanvasRelease({500,400});
    expect(pixel(300,300) == 0xC81E28 && pixel(299,300) == 0xFFFFFF
           && pixel(400,200) == 0xC81E28 && pixel(400,199) == 0xFFFFFF,
           "drag release crops previously clipped lines with the new window");
    clear();
    cb.onToolSelected(lineId); cb.onCanvasClick({100,300}); cb.onCanvasClick({700,300});
    cb.onInput("clipc");
    cb.onCanvasClick({400,100}); cb.onCanvasClick({700,500});
    cb.onCanvasMove(graphics::Point{100,500}); cb.onFinish();
    expect(titleHas(L"窗口已选 2 点") && titleHas(L"还需点击 1") && pixel(100,300) == 0xC81E28,
           "premature Enter preserves original line and draft");
    cb.onCanvasClick({100,500}); cb.onFinish();
    expect(pixel(250,300) == 0xC81E28 && pixel(550,300) == 0xC81E28
           && pixel(249,300) == 0xFFFFFF && pixel(551,300) == 0xFFFFFF,
           "Enter clips existing line against the mouse triangle");
    // A second convex clip must work without changing tools, in reverse winding.
    cb.onCanvasClick({300,100}); cb.onCanvasClick({300,500});
    cb.onCanvasClick({500,500}); cb.onCanvasClick({500,100}); cb.onFinish();
    expect(pixel(300,300) == 0xC81E28 && pixel(500,300) == 0xC81E28
           && pixel(299,300) == 0xFFFFFF && pixel(501,300) == 0xFFFFFF,
           "second convex clip in the same tool must produce the new window result");
    // Accidental repeated click on the most recent vertex must not poison a draft.
    cb.onCanvasClick({350,100}); cb.onCanvasClick({450,100});
    cb.onCanvasClick({450,100});
    cb.onCanvasClick({450,500}); cb.onCanvasClick({350,500}); cb.onFinish();
    expect(pixel(350,300) == 0xC81E28 && pixel(450,300) == 0xC81E28
           && pixel(349,300) == 0xFFFFFF && pixel(451,300) == 0xFFFFFF,
           "duplicate click must not prevent a third convex clip");
    // Independent windows must recover source portions outside previous results.
    cb.onCanvasClick({100,100}); cb.onCanvasClick({200,100});
    cb.onCanvasClick({200,500}); cb.onCanvasClick({100,500}); cb.onFinish();
    expect(pixel(100,300) == 0xC81E28 && pixel(200,300) == 0xC81E28
           && pixel(201,300) == 0xFFFFFF && pixel(400,300) == 0xFFFFFF,
           "disjoint next window clips original line independently of previous result");
    cb.onCanvasClick({10,10}); cb.onCanvasClick({30,10}); cb.onCanvasClick({30,30}); cb.onFinish();
    expect(titleHas(L"显示 0 条") && !titleHas(L"请先用直线工具")
           && std::all_of(canvas.pixels().begin(), canvas.pixels().end(), [](auto c) { return c == 0xFFFFFF; }),
           "rejecting every line must preserve sources and allow another clip");
    cb.onCanvasClick({600,100}); cb.onCanvasClick({680,100});
    cb.onCanvasClick({680,500}); cb.onCanvasClick({600,500});
    expect(cb.onCanvasDoubleClick({600,500}), "convex double click must be consumed");
    expect(pixel(600,300) == 0xC81E28 && pixel(680,300) == 0xC81E28 && titleHas(L"裁剪完成"),
           "double-click completion after an empty result must clip original sources");
    cb.onCanvasDoubleClick({600,500});
    expect(titleHas(L"裁剪完成"), "second close click must not start an accidental new draft");
    cb.onUndoPoint();
    expect(pixel(100,300) == 0xC81E28 && pixel(700,300) == 0xC81E28,
           "undo without a draft restores original uncut lines");
    clear();
    cb.onToolSelected(lineId); cb.onCanvasClick({50,200}); cb.onCanvasClick({450,200});
    cb.onToolSelected(convexId);
    cb.onCanvasClick({100,100}); cb.onCanvasClick({400,100});
    cb.onCanvasClick({250,150}); cb.onCanvasClick({400,400}); cb.onCanvasClick({100,400});
    const auto beforeConcave = canvas.pixels(); cb.onInput("done");
    expect(titleHas(L"裁剪无效") && canvas.pixels() == beforeConcave,
           "invalid window retains original lines atomically");
    cb.onInput("undo"); cb.onUndoPoint(); cb.onUndoPoint();
    cb.onCanvasClick({400,400}); cb.onCanvasClick({100,400}); cb.onCanvasClick({102,102});
    expect(pixel(100,200) == 0xC81E28 && pixel(400,200) == 0xC81E28
           && pixel(99,200) == 0xFFFFFF && pixel(401,200) == 0xFFFFFF,
           "clicking window first vertex crops existing line after repairing invalid draft");
    clear();
    // Removing a line reveals fills and earlier shapes instead of white erasure.
    cb.onInput("poly 50 50 250 50 250 250 50 250");
    cb.onInput("flood 100 100");
    cb.onToolSelected(lineId); cb.onCanvasClick({60,120}); cb.onCanvasClick({240,120});
    cb.onInput("rgb 0 0 255"); // cropping must retain the original line's red style
    cb.onToolSelected(rectId); cb.onCanvasClick({100,80}); cb.onCanvasClick({200,200});
    expect(pixel(80,120) == 0x1EA05A && pixel(220,120) == 0x1EA05A
           && pixel(150,120) == 0xC81E28 && pixel(50,100) == 0xC81E28,
           "clipping preserves underlay fill, polygon boundary and original line style");
    clear();
    expect(titleHas(L"请先用直线工具") && cb.displayCanvas().pixels() == canvas.pixels(),
           "clear discards scene layers, pending window and clipping guide");
    // Scene redraw and selection work through the same callbacks on both platforms.
    cb.onInput("line"); cb.onInput("w 1"); cb.onInput("ls solid");
    cb.onInput("100 100 200 100"); cb.onInput("100 200 200 200");
    const auto beforeSelection = canvas.pixels();
    cb.onInput("select"); cb.onCanvasClick({150,100});
    expect(titleHas(L"已选 1 个") && canvas.pixels()==beforeSelection
           && cb.displayCanvas().pixels()!=canvas.pixels(), "selection is an overlay on immutable committed pixels");
    const auto firstTitle = cb.title();
    const auto idStart = firstTitle.find(L'#') + 1;
    const auto selectedId = std::to_string(std::stoull(firstTitle.substr(idStart)));
    cb.onCanvasModifiedClick({150,200}, true);
    expect(titleHas(L"已选 2 个"), "Shift click adds a second object");
    cb.onCanvasModifiedClick({150,100}, true);
    expect(titleHas(L"已选 1 个"), "Shift click toggles an existing object off");
    cb.onInput("select " + selectedId);
    expect(cb.title()==firstTitle, "ID selection picks the same stable object");
    cb.onInput("select 999999");
    expect(cb.title()==firstTitle, "invalid ID preserves selection");
    cb.onInput("redraw");
    expect(canvas.pixels()==beforeSelection && titleHas(L"已选 1 个"), "rebuilding preserves selected objects and their pixels");
    cb.onCanvasClick({500,500});
    expect(titleHas(L"已选 0 个") && cb.displayCanvas().pixels()==canvas.pixels(), "empty click clears overlay");
    cb.onInput("select " + selectedId); cb.onCancel();
    expect(titleHas(L"已选 0 个") && cb.displayCanvas().pixels()==canvas.pixels(), "Esc cancels selection without removing objects");
    cb.onInput("clip"); cb.onCanvasClick({125,50}); cb.onCanvasClick({175,250});
    const auto clippedScene=canvas.pixels(); cb.onInput("redraw");
    expect(canvas.pixels()==clippedScene && pixel(100,100)==0xFFFFFF, "redraw keeps current independent clipping view");
    cb.onInput("line"); cb.onCanvasModifiedClick({300,300},false); cb.onCanvasModifiedClick({350,300},false);
    cb.onInput("redraw");
    expect(pixel(100,100)==0xFFFFFF && pixel(325,300)==0x0000FF, "new drawings survive redraw without restoring older clipped lines");
    cb.onInput("restore");
    expect(pixel(100,100)==0x0000FF && pixel(325,300)==0x0000FF, "restore recovers source lines and retains later drawings");
    cb.onInput("select " + selectedId); clear();
    cb.onInput("select " + selectedId);
    expect(titleHas(L"已选 0 个"), "clear removes objects and their selection");
    // Native menu callbacks use the same history and document state as console edits.
    expect(bool(cb.documentState)&&bool(cb.onNewDocument)&&bool(cb.onUndoEdit)&&bool(cb.onRedoEdit), "menu callbacks must be wired");
    cb.onNewDocument();
    expect(!cb.documentState().dirty&&!cb.documentState().canUndo, "new document has no history or unsaved content");
    cb.onCanvasClick({100,100});
    expect(!cb.documentState().canUndo, "unfinished first point must not enter edit history");
    cb.onCanvasClick({200,100}); const auto drawn=canvas.pixels();
    expect(cb.documentState().canUndo&&cb.documentState().dirty, "completed mouse line is an undoable edit");
    cb.onUndoEdit();
    expect(pixel(150,100)==0xFFFFFF&&cb.documentState().canRedo&&!cb.documentState().dirty, "undo returns to clean empty document");
    cb.onToolSelected(cb.tools[7].id); cb.onCanvasClick({500,500});cb.onInput("redraw");
    expect(cb.documentState().canRedo, "tool switches, selection and redraw must not erase redo");
    cb.onRedoEdit();expect(canvas.pixels()==drawn&&!cb.documentState().canRedo, "redo restores completed drawing exactly");
    cb.onCanvasClick({150,100});cb.onStrokeColor({220,40,40});cb.onStrokeWidth(5);
    expect(pixel(150,100)==0xDC2828&&pixel(150,102)==0xDC2828, "style menu edits selected line color and width");
    cb.onUndoEdit();expect(pixel(150,102)==0xFFFFFF&&pixel(150,100)==0xDC2828, "undo width retains previous color edit");
    cb.onRedoEdit();expect(pixel(150,102)==0xDC2828, "redo restores width edit");
    cb.onLineStyle(graphics::LineStyle::Dashed);const auto dashed=canvas.pixels();
    cb.onUndoEdit();cb.onRedoEdit();expect(canvas.pixels()==dashed, "redo restores line style");
    cb.onUndoEdit();cb.onInput("unselect");cb.onInput("line");cb.onCanvasClick({100,200});cb.onCanvasClick({200,200});
    expect(!cb.documentState().canRedo, "new drawing after undo branches history");
    cb.onInput("c");cb.onUndoEdit();expect(pixel(150,200)==0xDC2828, "undo clear restores both geometry and styles");
    cb.onRedoEdit();expect(pixel(150,200)==0xFFFFFF, "redo clear works");
    cb.onNewDocument();
    expect(bool(cb.onTranslate)&&bool(cb.onTranslateTo)&&!cb.documentState().canTransform,"translation callbacks exist but empty selection disables menu");
    cb.onInput("100 100 200 100");cb.onInput("100 200 200 200");
    cb.onInput("select");cb.onCanvasModifiedClick({150,100},false);cb.onCanvasModifiedClick({150,200},true);
    expect(cb.documentState().canTransform,"single and multiple selection enable transform menu");
    const auto initialLines=canvas.pixels();
    cb.onTranslate(20,30);
    expect(pixel(170,130)==0&&pixel(170,230)==0&&pixel(150,100)==0xFFFFFF
        &&cb.documentState().undoLabel=="平移","numeric translation moves all selected shapes in one edit");
    cb.onUndoEdit();expect(canvas.pixels()==initialLines,"one undo restores entire selected group");
    expect(cb.documentState().canRedo,"translation has a redo step");
    cb.onTranslate(0,0);expect(cb.documentState().canRedo,"zero displacement does not discard redo");
    cb.onTranslateTo(graphics::ReferencePointMode::Centroid);
    expect(cb.documentState().transformActive&&!cb.documentState().canTransform&&titleHas(L"参考点 (150, 150)"),"multi-selection pivot averages object centroids");
    cb.onCanvasMove(graphics::Point{250,250});
    expect(canvas.pixels()==initialLines&&cb.displayCanvas().pixels()!=initialLines,"translation preview does not mutate committed pixels");
    cb.onCancel();
    expect(canvas.pixels()==initialLines&&titleHas(L"已选 2 个")&&cb.documentState().canRedo,"cancel keeps selection and prior redo branch");
    cb.onTranslateTo(graphics::ReferencePointMode::Centroid);cb.onCanvasClick({250,250});
    expect(pixel(250,200)==0&&pixel(250,300)==0&&titleHas(L"已选 2 个"),"default pivot reaches target and selection is retained");
    cb.onUndoEdit();
    cb.onTranslateTo(graphics::ReferencePointMode::Custom);
    cb.onCanvasModifiedClick({20,30},false);
    expect(cb.documentState().transformActive&&titleHas(L"参考点 (20, 30)"),"custom reference may be outside any shape");
    cb.onCanvasMove(graphics::Point{70,80});cb.onCanvasModifiedClick({70,80},true);
    expect(pixel(200,150)==0&&pixel(200,250)==0&&!cb.documentState().transformActive,"custom target uses common displacement, Shift does not change selection");
    cb.onUndoEdit();expect(canvas.pixels()==initialLines,"custom reference operation is one undo step");
    cb.onRedoEdit();const auto customMove=canvas.pixels();
    bool rejected=false;try {cb.onTranslate(1e100,0);} catch(const std::exception&) {rejected=true;}
    expect(rejected&&canvas.pixels()==customMove,"invalid displacement leaves entire edit unchanged");
    cb.onTranslateTo(graphics::ReferencePointMode::Custom);cb.onToolSelected(lineId);
    expect(!cb.documentState().transformActive&&canvas.pixels()==customMove,"tool change cancels translation draft");
    cb.onInput("c");cb.onInput("line");
    cb.onInput("100 100 200 100");cb.onInput("100 200 200 200");
    cb.onInput("select");cb.onCanvasModifiedClick({150,100},false);cb.onCanvasModifiedClick({150,200},true);
    expect(bool(cb.onScale)&&cb.documentState().canTransform,"scaling callback exists and selection enables the menu");
    const auto preScale=canvas.pixels();
    cb.onScale(2,2,graphics::ReferencePointMode::Centroid);
    expect(pixel(100,50)==0&&pixel(100,250)==0&&pixel(100,100)==0xFFFFFF
        &&cb.documentState().undoLabel=="放缩","centroid scaling moves all selected shapes in one 放缩 edit");
    cb.onUndoEdit();
    expect(canvas.pixels()==preScale&&cb.documentState().canRedo,"one undo restores pre-scale pixels and keeps redo");
    cb.onScale(2,2,graphics::ReferencePointMode::Custom);
    expect(cb.documentState().transformActive&&!cb.documentState().canTransform,"custom scaling awaits a pivot");
    cb.onCanvasMove(graphics::Point{0,0});
    expect(canvas.pixels()==preScale&&cb.displayCanvas().pixels()!=preScale,"scaling preview does not mutate committed pixels");
    cb.onCancel();
    expect(canvas.pixels()==preScale&&titleHas(L"已选 2 个"),"cancel keeps selection and prior pixels");
    bool scaleRejected=false;try {cb.onScale(0,2,graphics::ReferencePointMode::Centroid);} catch(const std::exception&) {scaleRejected=true;}
    expect(scaleRejected&&canvas.pixels()==preScale,"zero scale factor leaves the edit unchanged");
    expect(!cb.onInput("q"), "q must request window shutdown");
    cb.onNewDocument();cb.onInput("bezier");
    expect(cb.curveState().creating&&!cb.curveState().canFinish,"curve tool begins draft");
    cb.onCanvasModifiedClick({100,300},false);cb.onCanvasRelease({100,300});
    cb.onCanvasModifiedClick({200,100},false);cb.onCanvasRelease({200,100});
    cb.onInput("point 400 300");
    expect(cb.curveState().count==3&&cb.curveState().canFinish,"mouse and console share draft");
    const auto beforeCurve=canvas.pixels();cb.onCanvasMove(graphics::Point{500,200});
    expect(canvas.pixels()==beforeCurve,"hover preview is not committed");cb.onFinish();
    expect(cb.curveState().id&&cb.curveState().count==3&&!cb.curveState().creating,"finish excludes hovering point and selects curve");
    const auto curveId=cb.curveState().id;const auto originalCurve=canvas.pixels();
    cb.onCanvasModifiedClick({200,100},false);cb.onCanvasMove(graphics::Point{240,150});
    expect(cb.curveState().dragging&&canvas.pixels()==originalCurve,"mouse drag preview keeps committed pixels");
    cb.onCancel();expect(!cb.curveState().dragging&&canvas.pixels()==originalCurve,"escape restores drag");
    cb.onCanvasModifiedClick({200,100},false);cb.onCanvasMove(graphics::Point{240,150});cb.onCanvasMove(std::nullopt);cb.onPointerReleaseOutside();
    expect(!cb.curveState().dragging&&canvas.pixels()!=originalCurve,"release outside commits last valid point");
    cb.onUndoEdit();expect(canvas.pixels()==originalCurve,"drag is one history step");cb.onRedoEdit();
    cb.onTranslate(20,30);cb.onCanvasModifiedClick({260,180},false);cb.onCanvasMove(graphics::Point{280,200});cb.onCanvasRelease({280,200});
    expect(cb.curveState().position.x==280&&cb.curveState().position.y==200,"transformed handles use world coordinates");
    const auto stable=canvas.pixels();cb.onInput("setcp "+std::to_string(curveId)+" 99 1 2");
    expect(canvas.pixels()==stable&&!cb.curveState().message.empty(),"bad command preserves curve with visible error");
    cb.onInput("bspline");cb.onInput("degree 3");cb.onInput("point 100 400");cb.onInput("point 200 200");cb.onInput("point 350 200");
    cb.onFinish();expect(cb.curveState().creating&&cb.curveState().count==3,"insufficient controls preserve draft");
    cb.onCanvasClick({500,400});cb.onCanvasRelease({500,400});cb.onCanvasDoubleClick({500,400});
    expect(cb.curveState().spline&&cb.curveState().count==4&&!cb.curveState().creating,"double click completes without duplicate");
    auto splineId=cb.curveState().id;cb.onInput("setdegree "+std::to_string(splineId)+" 2");
    expect(cb.curveState().degree==2,"console changes selected spline degree");
    cb.onCanvasClick({200,200});cb.onCanvasMove(graphics::Point{230,220});cb.onPointerCancel();
    expect(!cb.curveState().dragging&&cb.curveState().position.x==200,"focus loss cancels drag");
    cb.onInput("controls off");expect(!cb.curveState().showControls,"control polygon toggle");
    cb.onInput("bezier");cb.onInput("c");cb.onCanvasClick({20,20});expect(cb.curveState().count==1,"clear leaves curve tool usable");
    cb.onCancel();expect(cb.curveState().creating&&cb.curveState().count==0,"cancel ready for new curve");
    cb.onNewDocument();cb.onInput("bspline 2 100 200 150 100 250 100 300 200");
    const auto beforeAffine=canvas.pixels();
    cb.onScale(1.2,.8,graphics::ReferencePointMode::Custom);
    expect(!cb.curveState().visible,"transform hides curve panel to prevent competing edits");
    cb.onCanvasMove(graphics::Point{200,200});
    expect(canvas.pixels()==beforeAffine&&cb.displayCanvas().pixels()!=beforeAffine,"selected spline must not intercept scale preview");
    cb.onCancel();expect(canvas.pixels()==beforeAffine&&cb.curveState().visible,"scale cancellation restores curve editing");
    cb.onRotate(90,graphics::ReferencePointMode::Custom);cb.onCanvasMove(graphics::Point{200,200});
    expect(canvas.pixels()==beforeAffine&&cb.displayCanvas().pixels()!=beforeAffine,"selected spline must not intercept rotation preview");
    cb.onCanvasModifiedClick({200,200},true);
    expect(pixel(200,300)==0&&cb.documentState().undoLabel=="旋转","custom rotation commits and Shift does not alter selection");
    cb.onCanvasClick({100,250});cb.onCanvasMove(graphics::Point{120,260});cb.onCanvasRelease({120,260});
    expect(cb.curveState().position.x==120&&cb.curveState().position.y==260,"drag works after native rotation callback");
    cb.onUndoEdit();cb.onUndoEdit();expect(canvas.pixels()==beforeAffine,"drag then rotation undo independently");
    cb.onNewDocument();cb.onInput("100 100 200 100");cb.onInput("300 300 400 300");
    expect(cb.documentState().canJoin&&bool(cb.onJoin),"two outlines enable join menu");
    const auto beforeJoin=canvas.pixels();cb.onJoin();
    cb.onCanvasClick({200,102});cb.onCanvasMove(graphics::Point{300,301});
    expect(canvas.pixels()==beforeJoin&&cb.displayCanvas().pixels()!=beforeJoin,"join snaps near contours and previews without committing");
    cb.onCanvasClick({150,100});
    expect(cb.documentState().transformActive,"same source contour is not a valid target");
    cb.onCancel();expect(canvas.pixels()==beforeJoin&&!cb.documentState().transformActive,"cancel join preserves scene");
    cb.onInput("join");cb.onCanvasModifiedClick({200,100},false);cb.onCanvasMove(graphics::Point{300,300});
    cb.onCanvasModifiedClick({300,300},true);
    expect(pixel(250,300)==0&&pixel(150,100)==0xFFFFFF&&cb.documentState().undoLabel=="拼接","mouse join moves only first shape");
    cb.onUndoEdit();expect(canvas.pixels()==beforeJoin,"join undoes once");cb.onRedoEdit();
    const auto afterJoin=canvas.pixels();cb.onInput("join 1 300 300 1 200 300");
    expect(canvas.pixels()==afterJoin,"console rejects same-object join atomically");
    cb.onUndoEdit();cb.onInput("join 1 200 100 2 300 300");
    expect(canvas.pixels()==afterJoin,"console and mouse join produce same geometry");
    cb.onInput("join");cb.onToolSelected(lineId);expect(!cb.documentState().transformActive,"changing tool cancels join");
    const auto savedExperiment=canvas.pixels();const auto savedDoc=cb.documentState();const auto savedTool=cb.selectedTool();
    expect(cb.animationState&&!cb.animationState().active&&cb.onTick,"animation callbacks registered");
    cb.onInput("park");expect(cb.animationState().active&&cb.selectedTool()==100,"enter animation via console");
    expect(cb.displayCanvas().pixels()!=savedExperiment,"animation has independent display buffer");
    cb.onInput("c");cb.onUndoEdit();cb.onFillColor({255,0,0});cb.onRotate(30,graphics::ReferencePointMode::Centroid);
    expect(canvas.pixels()==savedExperiment,"animation must protect experiment edits");
    cb.onAnimationAction("play");const auto firstFrame=cb.displayCanvas().pixels();
    for(int i=0;i<12;++i)cb.onTick(.02);
    expect(cb.displayCanvas().pixels()!=firstFrame,"native frame callback animates");
    cb.onFinish();expect(!cb.animationState().playing,"Enter pauses animation");
    cb.onAnimationAction("night");cb.onAnimationAction("guides");cb.onAnimationAction("road");
    cb.onCanvasClick({190,547});cb.onCanvasMove(graphics::Point{210,555});cb.onCancel();cb.displayCanvas();
    cb.onAnimationAction("exit");
    expect(!cb.animationState().active&&cb.selectedTool()==savedTool&&cb.displayCanvas().pixels()==savedExperiment,"exit restores experiment pixels/tool");
    auto restored=cb.documentState();expect(restored.dirty==savedDoc.dirty&&restored.canUndo==savedDoc.canUndo&&restored.canRedo==savedDoc.canRedo&&restored.undoLabel==savedDoc.undoLabel,"animation polluted experiment history");
    cb.onToolSelected(100);cb.onAnimationAction("play");cb.onToolSelected(lineId);
    expect(!cb.animationState().active&&!cb.animationState().playing&&canvas.pixels()==savedExperiment,"tool switch exits without changing document");
    cb.onInput("park speed -1");expect(!cb.animationState().active,"invalid command must not enter presentation");
    std::cout << "Application callback integration passed.\n";
}
} // namespace platform
