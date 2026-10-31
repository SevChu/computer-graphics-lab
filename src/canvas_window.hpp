#pragma once

#include "graphics/canvas.hpp"
#include "graphics/transform2d.hpp"
#include "interaction/curve_editor.hpp"

#include <functional>
#include <string>
#include <optional>
#include <vector>

namespace platform {

// Called on the window thread for each console input line.
// Update the canvas here; return false to close the application.
using InputHandler = std::function<bool(const std::string&)>;

// UI layout is independent of geometry coordinates.
inline constexpr int kSidebarWidth = 240;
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

struct DocumentMenuState {
    bool dirty = false, canUndo = false, canRedo = false;
    std::string path, undoLabel, redoLabel;
    graphics::StrokeStyle stroke{};
    graphics::Color fillColor{};
    bool mixedColor = false, mixedWidth = false, mixedLineStyle = false, mixedFill = false;
    bool canTransform = false, transformActive = false, canJoin = false;
};

struct ModelViewState {
    bool active = false;
    bool hasModel = false;
    int shading = 1; // 0 = Lambert, 1 = Phong.
    std::size_t triangles = 0;
    std::wstring modelName;
};

// The window reports input; the application decides what that input means.
// All callbacks execute on the window thread.
struct WindowCallbacks {
    InputHandler onInput;
    std::function<interaction::CurvePanelState()> curveState;
    std::function<void()> onPointerCancel, onPointerReleaseOutside;
    std::function<DocumentMenuState()> documentState;
    std::function<void()> onNewDocument, onUndoEdit, onRedoEdit;
    std::function<void(const std::string&)> onOpenDocument, onSaveDocument;
    std::function<void(graphics::Color)> onStrokeColor, onFillColor;
    std::function<void(int)> onStrokeWidth;
    std::function<void(graphics::LineStyle)> onLineStyle;
    std::function<void()> onJoin;
    // Lab 5 model viewer. The window owns the file dialog and reports the path.
    std::function<ModelViewState()> modelState;
    std::function<void(const std::string&)> onOpenModel;
    std::function<void(int)> onShading;
    std::function<void()> onResetView, onExit3D;
    std::function<void(int)> onWheel;
    std::function<void(double, double)> onTranslate;
    std::function<void(graphics::ReferencePointMode)> onTranslateTo;
    // Scaling about a reference point: Centroid applies immediately, Custom
    // starts the mouse reference-point interaction with these factors.
    std::function<void(double, double, graphics::ReferencePointMode)> onScale;
    // Rotation by degrees (positive is visually counterclockwise): Centroid
    // applies immediately, Custom starts the mouse reference-point interaction.
    std::function<void(double, graphics::ReferencePointMode)> onRotate;
    std::function<void(graphics::Point)> onCanvasClick;
    // Shift state for selection; falls back to onCanvasClick when absent.
    std::function<void(graphics::Point, bool)> onCanvasModifiedClick;
    // Return true to consume the second click without adding a duplicate vertex.
    std::function<bool(graphics::Point)> onCanvasDoubleClick;
    std::function<void(std::optional<graphics::Point>)> onCanvasMove;
    std::function<void(graphics::Point)> onCanvasRelease;
    std::function<void()> onCancel;
    std::function<std::wstring()> title;
    std::function<std::wstring()> instruction; // Empty uses the selected tool's help.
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
