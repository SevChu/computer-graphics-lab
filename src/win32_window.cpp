#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>

#include "canvas_window.hpp"
#include "win32_document_ui.hpp"

#include <atomic>
#include <deque>
#include <exception>
#include <memory>
#include <stdexcept>
#include <utility>

namespace platform {
namespace {

constexpr UINT kInputReady = WM_APP + 1;
constexpr wchar_t kWindowClass[] = L"GraphicsLabPixelCanvas";

constexpr int kToolListId = 100;
constexpr int kPanelPadding = 12;
constexpr int kToolListTop = 52;

struct Lock {
    explicit Lock(SRWLOCK& value) : value_(value) { AcquireSRWLockExclusive(&value_); }
    ~Lock() { ReleaseSRWLockExclusive(&value_); }
    SRWLOCK& value_;
};

struct WindowState {
    WindowState(graphics::Canvas& target, WindowCallbacks handlers)
        : canvas(target), callbacks(std::move(handlers)) {}

    ~WindowState() { if (font) DeleteObject(font); }

    graphics::Canvas& canvas;
    WindowCallbacks callbacks;
    HWND window = nullptr;
    HWND toolList = nullptr;
    HFONT font = nullptr;
    std::unique_ptr<Win32DocumentUi> documentUi;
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
    // Accelerator dispatch also respects disabled menu items: update after each
    // edit, not only when the user opens a menu.
    if (state.documentUi) state.documentUi->refreshMenus();
    if (state.callbacks.title) {
        const auto toolTitle = state.callbacks.title();
        const auto title = state.documentUi ? state.documentUi->title(toolTitle) : toolTitle;
        SetWindowTextW(state.window, title.c_str());
    }
    if (state.toolList && state.callbacks.selectedTool) {
        const int selected = state.callbacks.selectedTool();
        int index = -1;
        for (std::size_t i = 0; i < state.callbacks.tools.size(); ++i) {
            if (state.callbacks.tools[i].id == selected) index = static_cast<int>(i);
        }
        SendMessageW(state.toolList, LB_SETCURSEL, index, 0);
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
    case WM_INITMENUPOPUP:
        if (HIWORD(lParam)) return DefWindowProcW(window, message, wParam, lParam);
        try {
            if (state->documentUi) state->documentUi->refreshMenus();
        } catch (...) {
            state->windowError = std::current_exception(); DestroyWindow(window);
        }
        return 0;
    case WM_MOUSEMOVE:
        try {
            const auto point = canvasPointFromClient({GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)},
                                                    state->canvas.width(), state->canvas.height());
            if (state->callbacks.onCanvasMove) state->callbacks.onCanvasMove(point);
            TRACKMOUSEEVENT tracking{sizeof(TRACKMOUSEEVENT), TME_LEAVE, window, 0};
            TrackMouseEvent(&tracking);
            refreshWindow(*state);
        } catch (...) { state->windowError = std::current_exception(); DestroyWindow(window); }
        return 0;
    case WM_MOUSELEAVE:
        try {
            if (state->callbacks.onCanvasMove) state->callbacks.onCanvasMove(std::nullopt);
            refreshWindow(*state);
        } catch (...) { state->windowError = std::current_exception(); DestroyWindow(window); }
        return 0;
    case WM_LBUTTONUP:
        ReleaseCapture();
        try {
            const auto point = canvasPointFromClient({GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)},
                                                    state->canvas.width(), state->canvas.height());
            if (point && state->callbacks.onCanvasRelease) state->callbacks.onCanvasRelease(*point);
            refreshWindow(*state);
        } catch (...) { state->windowError = std::current_exception(); DestroyWindow(window); }
        return 0;
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONDOWN:
        try {
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            const auto point = canvasPointFromClient({x, y}, state->canvas.width(), state->canvas.height());
            if (point && state->callbacks.onCanvasClick) {
                SetFocus(window);
                SetCapture(window);
                const bool handled = message == WM_LBUTTONDBLCLK && state->callbacks.onCanvasDoubleClick
                    && state->callbacks.onCanvasDoubleClick(*point);
                if (!handled) {
                    if (state->callbacks.onCanvasModifiedClick)
                        state->callbacks.onCanvasModifiedClick(*point, (wParam & MK_SHIFT) != 0);
                    else state->callbacks.onCanvasClick(*point);
                }
            }
            refreshWindow(*state);
        } catch (...) {
            state->windowError = std::current_exception();
            DestroyWindow(window);
        }
        return 0;
    case WM_COMMAND:
        try {
            if (lParam == 0 && state->documentUi && state->documentUi->handleCommand(LOWORD(wParam))) {
                if (IsWindow(window)) refreshWindow(*state);
                return 0;
            }
        } catch (...) {
            state->windowError = std::current_exception(); DestroyWindow(window); return 0;
        }
        if (LOWORD(wParam) == kToolListId && HIWORD(wParam) == LBN_SELCHANGE) {
            try {
                const auto index = SendMessageW(state->toolList, LB_GETCURSEL, 0, 0);
                if (index != LB_ERR && static_cast<std::size_t>(index) < state->callbacks.tools.size()
                    && state->callbacks.onToolSelected) {
                    state->callbacks.onToolSelected(state->callbacks.tools[index].id);
                }
                refreshWindow(*state);
            } catch (...) {
                state->windowError = std::current_exception();
                DestroyWindow(window);
            }
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    case WM_CTLCOLORLISTBOX: {
        const HDC dc = reinterpret_cast<HDC>(wParam);
        SetTextColor(dc, RGB(40, 45, 55));
        SetBkColor(dc, RGB(242, 244, 247));
        SetDCBrushColor(dc, RGB(242, 244, 247));
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    }
    case WM_RBUTTONDOWN:
    case WM_KEYDOWN:
        if (message == WM_KEYDOWN && wParam != VK_ESCAPE
            && wParam != VK_RETURN && wParam != VK_BACK) {
            return DefWindowProcW(window, message, wParam, lParam);
        }
        try {
            if (message == WM_KEYDOWN && wParam == VK_RETURN) {
                if (state->callbacks.onFinish) state->callbacks.onFinish();
            } else if (message == WM_KEYDOWN && wParam == VK_BACK) {
                if (state->callbacks.onUndoPoint) state->callbacks.onUndoPoint();
            } else if (state->callbacks.onCancel) state->callbacks.onCancel();
            refreshWindow(*state);
        } catch (...) {
            state->windowError = std::current_exception();
            DestroyWindow(window);
        }
        return 0;
    case kInputReady:
        // Native dialogs dispatch window messages in a nested loop. Leave the
        // console queue intact; the UI adapter posts a wake-up after dismissal.
        if (state->documentUi && state->documentUi->busy()) return 0;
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

        RECT panel{0, 0, kSidebarWidth, state->canvas.height()};
        SetDCBrushColor(dc, RGB(242, 244, 247));
        FillRect(dc, &panel, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        RECT divider{kSidebarWidth - 1, 0, kSidebarWidth, state->canvas.height()};
        SetDCBrushColor(dc, RGB(215, 220, 228));
        FillRect(dc, &divider, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        const auto oldFont = SelectObject(dc, state->font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(40, 45, 55));
        RECT heading{16, 16, kSidebarWidth - 12, 42};
        DrawTextW(dc, L"绘图工具", -1, &heading, DT_LEFT | DT_SINGLELINE);
        std::wstring instruction;
        if (state->callbacks.selectedTool) {
            const int selected = state->callbacks.selectedTool();
            for (const auto& tool : state->callbacks.tools) {
                if (tool.id == selected) instruction = tool.label + L"\n\n" + tool.instruction;
            }
        }
        if(state->callbacks.instruction) {
            const auto current=state->callbacks.instruction(); if(!current.empty()) instruction=current;
        }
        RECT help{16, state->canvas.height() - 174, kSidebarWidth - 16, state->canvas.height() - 62};
        DrawTextW(dc, instruction.c_str(), -1, &help, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        SetTextColor(dc, RGB(95, 103, 115));
        RECT hint{16, state->canvas.height() - 52, kSidebarWidth - 12, state->canvas.height() - 8};
        DrawTextW(dc, L"Esc / 画布右键取消\n控制台 m 循环切换", -1, &hint, DT_LEFT | DT_WORDBREAK);
        SelectObject(dc, oldFont);

        // 画布位于侧栏右侧，画布内部仍为 800 × 600。
        const auto& displayed = state->callbacks.displayCanvas
            ? state->callbacks.displayCanvas() : state->canvas;
        BITMAPINFO bitmap{};
        bitmap.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bitmap.bmiHeader.biWidth       = state->canvas.width();
        bitmap.bmiHeader.biHeight      = -state->canvas.height();
        bitmap.bmiHeader.biPlanes      = 1;
        bitmap.bmiHeader.biBitCount    = 32;
        bitmap.bmiHeader.biCompression = BI_RGB;
        SetDIBitsToDevice(dc, kSidebarWidth, 0,
                          state->canvas.width(), state->canvas.height(),
                          0, 0, 0, state->canvas.height(),
                          displayed.pixels().data(),
                          &bitmap, DIB_RGB_COLORS);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_CLOSE:
        try {
            if (!state->documentUi || state->documentUi->requestClose()) DestroyWindow(window);
            else refreshWindow(*state); // A cancelled close may still have saved a file.
        } catch (...) { state->windowError = std::current_exception(); DestroyWindow(window); }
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
    SetProcessDPIAware();
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW windowClass{};
    windowClass.style = CS_DBLCLKS;
    windowClass.lpfnWndProc = windowProcedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kWindowClass;
    if (!RegisterClassW(&windowClass)) {
        throw std::runtime_error("无法注册画布窗口。");
    }

    WindowState state{canvas, std::move(callbacks)};
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;

    // 侧栏只改变窗口宽度，不改变图形坐标。
    RECT bounds{0, 0, canvas.width() + kSidebarWidth, canvas.height()};
    AdjustWindowRectEx(&bounds, style, FALSE, 0);
    state.window = CreateWindowExW(0, kWindowClass,
        L"计算机图形学实验 — 画布", style,
        CW_USEDEFAULT, CW_USEDEFAULT, bounds.right - bounds.left, bounds.bottom - bounds.top,
        nullptr, nullptr, instance, &state);
    if (!state.window) {
        UnregisterClassW(kWindowClass, instance);
        throw std::runtime_error("无法创建画布窗口。");
    }

    try {
        state.documentUi = std::make_unique<Win32DocumentUi>(state.window, state.callbacks, kInputReady);
        state.documentUi->refreshMenus();
        // Preserve the full logical canvas after adding the native menu bar.
        RECT withMenu{0, 0, canvas.width() + kSidebarWidth, canvas.height()};
        if (!AdjustWindowRectEx(&withMenu, style, TRUE, 0) ||
            !SetWindowPos(state.window, nullptr, 0, 0, withMenu.right-withMenu.left,
                          withMenu.bottom-withMenu.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE))
            throw std::runtime_error("无法设置菜单栏窗口尺寸。");
        state.font = CreateFontW(-18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        if (!state.font) throw std::runtime_error("无法创建工具栏字体。");
        // Native single-selection list: accessible, keyboard navigable and scrollable.
        state.toolList = CreateWindowExW(0, L"LISTBOX", L"绘图工具",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
            kPanelPadding, kToolListTop, kSidebarWidth - 2 * kPanelPadding,
            canvas.height() - kToolListTop - 194, state.window,
            reinterpret_cast<HMENU>(kToolListId), instance, nullptr);
        if (!state.toolList) throw std::runtime_error("无法创建工具选择面板。");
        SendMessageW(state.toolList, WM_SETFONT, reinterpret_cast<WPARAM>(state.font), TRUE);
        SendMessageW(state.toolList, LB_SETITEMHEIGHT, 0, 42);
        for (const auto& tool : state.callbacks.tools) {
            const std::wstring label = L"  " + tool.label;
            const auto result = SendMessageW(state.toolList, LB_ADDSTRING, 0,
                                            reinterpret_cast<LPARAM>(label.c_str()));
            if (result == LB_ERR || result == LB_ERRSPACE)
                throw std::runtime_error("无法添加绘图工具。");
        }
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
        // Translate before the sidebar/drawing shortcuts, including when the
        // tool list owns focus. Native modal dialogs keep their own key handling.
        if (state.documentUi && state.documentUi->translate(message)) continue;
        // Drawing actions also work while the sidebar owns keyboard focus.
        if (message.message == WM_KEYDOWN && (message.wParam == VK_ESCAPE
            || message.wParam == VK_RETURN || message.wParam == VK_BACK)) {
            SendMessageW(state.window, WM_KEYDOWN, message.wParam, 0);
            continue;
        }
        if (message.message == WM_KEYDOWN && message.wParam == VK_TAB) {
            SetFocus(GetFocus() == state.toolList ? state.window : state.toolList);
            continue;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    state.stopping.store(true);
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
