#pragma once

#include "graphics/canvas.hpp"

#include <functional>
#include <string>
#include <optional>
#include <vector>

namespace platform {

// Called on the window thread for each console input line.
// Update the canvas here; return false to close the application.
using InputHandler = std::function<bool(const std::string&)>;

// UI layout is independent of geometry coordinates.
inline constexpr int kSidebarWidth = 200;
inline std::optional<graphics::Point> canvasPointFromClient(graphics::Point point,
                                                           int width, int height) {
    if (point.x < kSidebarWidth || point.y < 0 || point.y >= height) return std::nullopt;
    point.x -= kSidebarWidth;
    if (point.x >= width) return std::nullopt;
    return point;
}

// IDs are application-defined; the window does not interpret drawing modes.
struct ToolOption {
    int id;
    std::wstring label;
    std::wstring instruction;
};

// The window reports input; the application decides what that input means.
// All callbacks execute on the window thread.
struct WindowCallbacks {
    InputHandler onInput;
    std::function<void(graphics::Point)> onCanvasClick;
    std::function<void()> onCancel;
    std::function<std::wstring()> title;
    std::vector<ToolOption> tools;
    std::function<int()> selectedTool;
    std::function<void(int)> onToolSelected;
    std::function<void()> onFinish;
    std::function<void()> onUndoPoint;
    // Optional presentation buffer, same dimensions as canvas. Application-owned.
    std::function<const graphics::Canvas&()> displayCanvas;
};

// Displays a fixed-size canvas while console input remains available.
// Closing the window cancels pending console input and returns cleanly.
void runCanvasWindow(graphics::Canvas& canvas, WindowCallbacks callbacks);

} // namespace platform
