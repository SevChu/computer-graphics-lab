#pragma once

#include "graphics/canvas.hpp"

#include <functional>
#include <string>

namespace platform {

// Called on the window thread for each console input line.
// Update the canvas here; return false to close the application.
using InputHandler = std::function<bool(const std::string&)>;

// The window reports input; the application decides what that input means.
// All callbacks execute on the window thread.
struct WindowCallbacks {
    InputHandler onInput;
    std::function<void(graphics::Point)> onCanvasClick;
    std::function<void()> onCancel;
    std::function<std::wstring()> title;
    //新增顶部工具栏按钮
    std::function<std::wstring()> buttonLabel;
    std::function<void()> onButtonClick;
};

// Displays a fixed-size canvas while console input remains available.
// Closing the window cancels pending console input and returns cleanly.
void runCanvasWindow(graphics::Canvas& canvas, WindowCallbacks callbacks);

} // namespace platform
