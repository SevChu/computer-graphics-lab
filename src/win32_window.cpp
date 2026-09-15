#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>

#include "win32_window.hpp"

#include <atomic>
#include <deque>
#include <exception>
#include <stdexcept>
#include <utility>

namespace platform {
namespace {

constexpr UINT kInputReady = WM_APP + 1;
constexpr wchar_t kWindowClass[] = L"GraphicsLabPixelCanvas";

struct Lock {
    explicit Lock(SRWLOCK& value) : value_(value) { AcquireSRWLockExclusive(&value_); }
    ~Lock() { ReleaseSRWLockExclusive(&value_); }
    SRWLOCK& value_;
};

struct WindowState {
    WindowState(graphics::Canvas& target, WindowCallbacks handlers)
        : canvas(target), callbacks(std::move(handlers)) {}

    graphics::Canvas& canvas;
    WindowCallbacks callbacks;
    HWND window = nullptr;
    std::atomic<bool> stopping{false};
    SRWLOCK inputLock = SRWLOCK_INIT;
    std::deque<std::string> input;
    bool inputEnded = false;
    std::exception_ptr readerError;
    std::exception_ptr windowError;
};

void enqueue(WindowState& state, std::string line) {
    {
        Lock lock(state.inputLock);
        state.input.push_back(std::move(line));
    }
    PostMessageW(state.window, kInputReady, 0, 0);
}

// Console reading is the only worker-thread operation. It never changes the
// canvas or geometry: completed lines go to the window's message queue.
DWORD WINAPI readConsoleLines(void* parameter) {
    auto& state = *static_cast<WindowState*>(parameter);
    try {
        const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
        std::string line;
        bool tooLong = false;
        char buffer[1024];
        while (!state.stopping.load()) {
            DWORD count = 0;
            if (!ReadFile(input, buffer, sizeof(buffer), &count, nullptr) || count == 0) {
                if (!state.stopping.load() && (!line.empty() || tooLong)) {
                    enqueue(state, tooLong ? std::string{} : std::move(line));
                }
                break;
            }
            if (state.stopping.load()) break;
            for (DWORD i = 0; i < count; ++i) {
                if (buffer[i] == '\n') {
                    enqueue(state, tooLong ? std::string{} : std::move(line));
                    line.clear();
                    tooLong = false;
                } else if (buffer[i] != '\r' && !tooLong) {
                    if (line.size() >= 4096) {
                        tooLong = true;
                        line.clear();
                    } else {
                        line.push_back(buffer[i]);
                    }
                }
            }
        }
    } catch (...) {
        Lock lock(state.inputLock);
        state.readerError = std::current_exception();
    }
    {
        Lock lock(state.inputLock);
        state.inputEnded = true;
    }
    PostMessageW(state.window, kInputReady, 0, 0);
    return 0;
}

void refreshWindow(WindowState& state) {
    if (state.callbacks.title) {
        const auto title = state.callbacks.title();
        SetWindowTextW(state.window, title.c_str());
    }
    InvalidateRect(state.window, nullptr, FALSE);
}

void processInput(WindowState& state) {
    std::deque<std::string> pending;
    bool ended;
    std::exception_ptr error;
    {
        Lock lock(state.inputLock);
        pending.swap(state.input);
        ended = state.inputEnded;
        error = state.readerError;
    }
    for (const auto& line : pending) {
        if (!state.callbacks.onInput(line)) {
            DestroyWindow(state.window);
            return;
        }
    }
    if (error) std::rethrow_exception(error);
    if (ended) {
        DestroyWindow(state.window);
    } else {
        refreshWindow(state);
    }
}

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* state = reinterpret_cast<WindowState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        state = static_cast<WindowState*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }
    if (!state) return DefWindowProcW(window, message, wParam, lParam);

    switch (message) {
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_KEYDOWN:
        if (message == WM_KEYDOWN && wParam != VK_ESCAPE) {
            return DefWindowProcW(window, message, wParam, lParam);
        }
        try {
            if (message == WM_LBUTTONDOWN) {
                const graphics::Point point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                if (point.x >= 0 && point.x < state->canvas.width()
                    && point.y >= 0 && point.y < state->canvas.height()
                    && state->callbacks.onCanvasClick) {
                    state->callbacks.onCanvasClick(point);
                }
            } else if (state->callbacks.onCancel) {
                state->callbacks.onCancel();
            }
            refreshWindow(*state);
        } catch (...) {
            state->windowError = std::current_exception();
            DestroyWindow(window);
        }
        return 0;
    case kInputReady:
        try {
            processInput(*state);
        } catch (...) {
            state->windowError = std::current_exception();
            DestroyWindow(window);
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(window, &paint);
        BITMAPINFO bitmap{};
        bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bitmap.bmiHeader.biWidth = state->canvas.width();
        // Negative height displays row 0 at the top, matching our coordinates.
        bitmap.bmiHeader.biHeight = -state->canvas.height();
        bitmap.bmiHeader.biPlanes = 1;
        bitmap.bmiHeader.biBitCount = 32;
        bitmap.bmiHeader.biCompression = BI_RGB;
        // Transfer our pixels 1:1. No system line-drawing primitive is used.
        SetDIBitsToDevice(dc, 0, 0, state->canvas.width(), state->canvas.height(),
                         0, 0, 0, state->canvas.height(), state->canvas.pixels().data(),
                         &bitmap, DIB_RGB_COLORS);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1; // WM_PAINT transfers the entire persistent canvas.
    case WM_CLOSE:
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        state->stopping.store(true);
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

} // namespace

void runCanvasWindow(graphics::Canvas& canvas, WindowCallbacks callbacks) {
    // Avoid legacy DPI virtualization on the primary/system-DPI display.
    SetProcessDPIAware();
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = windowProcedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kWindowClass;
    if (!RegisterClassW(&windowClass)) {
        throw std::runtime_error("无法注册画布窗口。");
    }

    WindowState state{canvas, std::move(callbacks)};
    // Fix the client area to the canvas dimensions; keep move/minimize/close.
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT bounds{0, 0, canvas.width(), canvas.height()};
    AdjustWindowRectEx(&bounds, style, FALSE, 0);
    state.window = CreateWindowExW(0, kWindowClass,
        L"计算机图形学实验一 — 画布（坐标请在控制台输入）", style,
        CW_USEDEFAULT, CW_USEDEFAULT, bounds.right - bounds.left, bounds.bottom - bounds.top,
        nullptr, nullptr, instance, &state);
    if (!state.window) {
        UnregisterClassW(kWindowClass, instance);
        throw std::runtime_error("无法创建画布窗口。");
    }

    try {
        refreshWindow(state);
    } catch (...) {
        DestroyWindow(state.window);
        UnregisterClassW(kWindowClass, instance);
        throw;
    }
    ShowWindow(state.window, SW_SHOWNORMAL);
    UpdateWindow(state.window);
    const HANDLE reader = CreateThread(nullptr, 0, readConsoleLines, &state, 0, nullptr);
    if (!reader) {
        DestroyWindow(state.window);
        UnregisterClassW(kWindowClass, instance);
        throw std::runtime_error("无法启动控制台输入。");
    }

    MSG message{};
    BOOL result;
    while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    state.stopping.store(true);
    // Repeated cancellation covers the narrow race between the stop check and
    // entering ReadFile. Never detach a reader that refers to local state.
    while (WaitForSingleObject(reader, 20) == WAIT_TIMEOUT) {
        CancelSynchronousIo(reader);
    }
    CloseHandle(reader);
    if (IsWindow(state.window)) DestroyWindow(state.window);
    UnregisterClassW(kWindowClass, instance);
    if (state.windowError) std::rethrow_exception(state.windowError);
    if (result == -1) throw std::runtime_error("窗口消息处理失败。");
}

} // namespace platform
