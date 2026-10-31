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
constexpr UINT kModelImport = 3001;
constexpr UINT kModelLambert = 3002;
constexpr UINT kModelPhong = 3003;
constexpr UINT kModelReset = 3004;
constexpr UINT kModelExit = 3005;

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
    HWND curveInfo=nullptr,curveError=nullptr,curveDegree=nullptr,curveX=nullptr,curveY=nullptr;
    std::vector<std::pair<int,HWND>> curveButtons;
    HMENU curveMenu=nullptr;
    HMENU modelMenu=nullptr;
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

std::wstring wide(const std::string& text) {
    if(text.empty()) return {};
    int n=MultiByteToWideChar(CP_UTF8,0,text.data(),int(text.size()),nullptr,0);
    std::wstring result(n,L' ');MultiByteToWideChar(CP_UTF8,0,text.data(),int(text.size()),result.data(),n);return result;
}
bool curveEnabled(const interaction::CurvePanelState& s,int tag) {
    switch(tag) {
        case 3:case 7:case 8:case 12:return s.visible&&s.spline;
        case 4:case 13:return s.id&&s.point>=0;
        case 5:return s.canDelete;
        case 9:return s.canFinish;
        case 10:return s.creating&&s.count>0;
        case 11:return s.creating||s.dragging;
        case 14:return s.id!=0;
        default:return true;
    }
}
void curveAction(WindowState& state,int tag) {    const auto st=state.callbacks.curveState();std::string command;
    const auto field=[](HWND h) {
        wchar_t value[128]{};GetWindowTextW(h,value,128);
        std::string result;for(auto c:std::wstring(value)) result+=c<128?char(c):'?';return result;
    };
    if(tag==1) command="bezier";
    else if(tag==2) command="bspline";
    else if(tag==9) command="done";
    else if(tag==10) command="undo";
    else if(tag==11) command="cancel";
    else if(tag==14) command="select";
    else if(tag==12) {SetFocus(state.curveDegree);return;}
    else if(tag==13) {SetFocus(state.curveX);return;}
    else if(tag==3||tag==7||tag==8) command=(st.creating?"degree ":"setdegree "+std::to_string(st.id)+" ")+
        (tag==3?field(state.curveDegree):std::to_string(st.degree+(tag==7?-1:1)));
    else if(tag==4) command="setcp "+std::to_string(st.id)+" "+std::to_string(st.point)+" "+field(state.curveX)+" "+field(state.curveY);
    else if(tag==5) command="delcp "+std::to_string(st.id)+" "+std::to_string(st.point);
    else if(tag==6) command=st.showControls?"controls off":"controls on";
    if(!command.empty()) state.callbacks.onInput(command);
    SetFocus(state.window);
}
BOOL CALLBACK showCurveControls(HWND child, LPARAM show) {
    if (GetDlgCtrlID(child) != kToolListId)
        ShowWindow(child, show ? SW_SHOW : SW_HIDE);
    return TRUE;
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
    if(state.callbacks.curveState && state.curveInfo) {
        const auto st=state.callbacks.curveState();
        std::wstring info=st.visible?(std::wstring(st.spline?L"B 样条":L"Bézier")+L" · "+std::to_wstring(st.degree)+L" 次 · "+std::to_wstring(st.count)+L" 个点"):L"曲线参数：选择曲线工具或曲线";
        if(st.point>=0) info+=L"\n当前 P"+std::to_wstring(st.point);
        SetWindowTextW(state.curveInfo,info.c_str());SetWindowTextW(state.curveError,wide(st.message).c_str());
        const auto update=[](HWND h,const std::wstring& value) {if(GetFocus()!=h) SetWindowTextW(h,value.c_str());};
        update(state.curveDegree,std::to_wstring(st.degree));
        const auto number=[](double n) {std::wostringstream out;out.precision(8);out<<n;return out.str();};
        update(state.curveX,st.point>=0?number(st.position.x):L"");update(state.curveY,st.point>=0?number(st.position.y):L"");
        EnableWindow(state.curveDegree,st.visible&&st.spline);EnableWindow(state.curveX,st.id&&st.point>=0);EnableWindow(state.curveY,st.id&&st.point>=0);
        for(auto [tag,button]:state.curveButtons) {
            EnableWindow(button,curveEnabled(st,tag));
            if(tag==6) SendMessageW(button,BM_SETCHECK,st.showControls?BST_CHECKED:BST_UNCHECKED,0);
        }
        for(int tag=1;tag<=14;++tag) EnableMenuItem(state.curveMenu,2000+tag,MF_BYCOMMAND|(curveEnabled(st,tag)?MF_ENABLED:MF_GRAYED));
        CheckMenuItem(state.curveMenu,2006,MF_BYCOMMAND|(st.showControls?MF_CHECKED:MF_UNCHECKED));
    }
    if(state.callbacks.modelState && state.modelMenu) {
        const auto model=state.callbacks.modelState();
        CheckMenuRadioItem(state.modelMenu,kModelLambert,kModelPhong,
            model.shading==0?kModelLambert:kModelPhong,MF_BYCOMMAND);
        EnableMenuItem(state.modelMenu,kModelLambert,
            MF_BYCOMMAND|(model.hasModel?MF_ENABLED:MF_GRAYED));
        EnableMenuItem(state.modelMenu,kModelPhong,
            MF_BYCOMMAND|(model.hasModel?MF_ENABLED:MF_GRAYED));
        EnableMenuItem(state.modelMenu,kModelReset,
            MF_BYCOMMAND|(model.active&&model.hasModel?MF_ENABLED:MF_GRAYED));
        EnableMenuItem(state.modelMenu,kModelExit,
            MF_BYCOMMAND|(model.active?MF_ENABLED:MF_GRAYED));
    }
    if(state.callbacks.modelState) {
        const auto model=state.callbacks.modelState();
        EnumChildWindows(state.window,showCurveControls,model.active?0:1);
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
    case WM_ACTIVATE:
        if(LOWORD(wParam)==WA_INACTIVE && state->callbacks.onPointerCancel) {
            state->callbacks.onPointerCancel();refreshWindow(*state);
        }
        return 0;
    case WM_CANCELMODE:
        if(state->callbacks.onPointerCancel) {state->callbacks.onPointerCancel();refreshWindow(*state);}
        return 0;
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
            if(state->callbacks.curveState) {const auto c=state->callbacks.curveState();SetCursor(LoadCursorW(nullptr,c.dragging||c.hoverHandle?IDC_HAND:IDC_ARROW));}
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
            else if(state->callbacks.onPointerReleaseOutside) state->callbacks.onPointerReleaseOutside();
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
            if(LOWORD(wParam)>=2001 && LOWORD(wParam)<=2014) {
                if(curveEnabled(state->callbacks.curveState(),LOWORD(wParam)-2000)) curveAction(*state,LOWORD(wParam)-2000);
                refreshWindow(*state);return 0;
            }
            if(lParam==0 && LOWORD(wParam)>=kModelImport && LOWORD(wParam)<=kModelExit) {
                try {
                    switch(LOWORD(wParam)) {
                    case kModelImport:
                        if(state->documentUi && state->callbacks.onOpenModel) {
                            const auto path=state->documentUi->chooseModelFile();
                            if(path) state->callbacks.onOpenModel(*path);
                        }
                        SetFocus(window);
                        break;
                    case kModelLambert:
                        if(state->callbacks.onShading) state->callbacks.onShading(0);
                        break;
                    case kModelPhong:
                        if(state->callbacks.onShading) state->callbacks.onShading(1);
                        break;
                    case kModelReset:
                        if(state->callbacks.onResetView) state->callbacks.onResetView();
                        break;
                    case kModelExit:
                        if(state->callbacks.onExit3D) state->callbacks.onExit3D();
                        break;
                    default: break;
                    }
                } catch(const std::exception& error) {
                    MessageBoxW(window,wide(error.what()).c_str(),L"实验五",MB_OK|MB_ICONERROR);
                } catch(...) {
                    MessageBoxW(window,L"模型操作失败。",L"实验五",MB_OK|MB_ICONERROR);
                }
                if(IsWindow(window)) refreshWindow(*state);
                return 0;
            }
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
    case WM_MOUSEWHEEL:
        try {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(window, &point);
            const auto canvasPoint = canvasPointFromClient({point.x, point.y},
                state->canvas.width(), state->canvas.height());
            if (canvasPoint && state->callbacks.onWheel)
                state->callbacks.onWheel(static_cast<int>(GET_WHEEL_DELTA_WPARAM(wParam)));
            refreshWindow(*state);
        } catch (...) { state->windowError = std::current_exception(); DestroyWindow(window); }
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
        bool modelActive=false;
        if(state->callbacks.modelState) {
            const auto model=state->callbacks.modelState();
            modelActive=model.active;
            if(modelActive) {
                std::wstring info=L"实验五：三维光照\n\n";
                if(model.hasModel) {
                    info+=model.modelName+L"\n";
                    info+=std::to_wstring(model.triangles)+L" 三角形\n";
                    info+=model.shading==0?L"Lambert 光照":L"Phong 光照";
                } else {
                    info+=L"未加载模型\n\n通过 实验五 → 导入模型…";
                }
                RECT modelInfo{16, 252, kSidebarWidth - 16, 372};
                DrawTextW(dc, info.c_str(), -1, &modelInfo, DT_LEFT|DT_WORDBREAK|DT_NOPREFIX);
            }
        }
        RECT help{16, modelActive ? 384 : 515, kSidebarWidth - 16, 598};
        DrawTextW(dc, instruction.c_str(), -1, &help, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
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
            196, state.window,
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
        const auto child=[&](const wchar_t* cls,const wchar_t* label,int id,int x,int y,int w,int h,DWORD extra=0) {
            HWND control=CreateWindowExW(0,cls,label,WS_CHILD|WS_VISIBLE|extra,x,y,w,h,state.window,reinterpret_cast<HMENU>(INT_PTR(id)),instance,nullptr);
            if(!control) throw std::runtime_error("无法创建曲线面板");
            SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),TRUE);return control;
        };
        const auto button=[&](const wchar_t* label,int tag,int x,int y,int w,DWORD extra=BS_PUSHBUTTON) {
            auto h=child(L"BUTTON",label,2000+tag,x,y,w,28,WS_TABSTOP|extra);state.curveButtons.push_back({tag,h});return h;
        };
        state.curveInfo=child(L"STATIC",L"",2100,16,258,208,38);
        child(L"STATIC",L"次数",2101,16,302,34,24);
        state.curveDegree=child(L"EDIT",L"3",2102,54,299,50,24,WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL);
        button(L"−",7,108,297,30);button(L"+",8,138,297,30);button(L"应用",3,172,297,54);
        child(L"STATIC",L"X",2103,16,339,16,22);state.curveX=child(L"EDIT",L"",2104,34,335,80,24,WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL);
        child(L"STATIC",L"Y",2105,122,339,16,22);state.curveY=child(L"EDIT",L"",2106,140,335,84,24,WS_BORDER|WS_TABSTOP|ES_AUTOHSCROLL);
        button(L"应用坐标",4,12,370,104);button(L"删除控制点",5,120,370,108);
        button(L"显示控制折线",6,16,407,200,BS_AUTOCHECKBOX);
        button(L"完成",9,12,443,68);button(L"撤回点",10,82,443,76);button(L"取消",11,160,443,68);
        state.curveError=child(L"STATIC",L"",2107,16,476,208,32);
        state.curveMenu=CreatePopupMenu();
        for(auto entry:std::vector<std::pair<int,const wchar_t*>>{{1,L"新建 Bézier 曲线"},{2,L"新建 B 样条曲线"},{9,L"完成当前曲线"},{10,L"撤回最后一个控制点"},{11,L"取消当前绘制"},{14,L"编辑选中曲线的控制点"},{12,L"设置 B 样条次数…"},{13,L"设置控制点坐标…"},{5,L"删除选中控制点"},{6,L"显示控制折线"}})
            AppendMenuW(state.curveMenu,MF_STRING,2000+entry.first,entry.second);
        AppendMenuW(GetMenu(state.window),MF_POPUP,reinterpret_cast<UINT_PTR>(state.curveMenu),L"曲线");DrawMenuBar(state.window);
        state.modelMenu=CreatePopupMenu();
        AppendMenuW(state.modelMenu,MF_STRING,kModelImport,L"导入 OBJ 模型…");
        AppendMenuW(state.modelMenu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(state.modelMenu,MF_STRING,kModelLambert,L"Lambert 光照");
        AppendMenuW(state.modelMenu,MF_STRING,kModelPhong,L"Phong 光照");
        AppendMenuW(state.modelMenu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(state.modelMenu,MF_STRING,kModelReset,L"重置视角");
        AppendMenuW(state.modelMenu,MF_STRING,kModelExit,L"返回二维视图");
        AppendMenuW(GetMenu(state.window),MF_POPUP,reinterpret_cast<UINT_PTR>(state.modelMenu),L"实验五");DrawMenuBar(state.window);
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
        const bool editing=GetFocus()==state.curveDegree||GetFocus()==state.curveX||GetFocus()==state.curveY;
        if(editing && message.message==WM_KEYDOWN) {
            if((GetKeyState(VK_CONTROL)&0x8000) && message.wParam=='A') {SendMessageW(GetFocus(),EM_SETSEL,0,-1);continue;}
            if(message.wParam==VK_RETURN) {curveAction(state,GetFocus()==state.curveDegree?3:4);refreshWindow(state);continue;}
            if(message.wParam==VK_ESCAPE) {SetFocus(state.window);refreshWindow(state);continue;}
        }
        if (!(editing && message.message==WM_KEYDOWN && (message.wParam=='Z'||message.wParam=='Y'))
            && state.documentUi && state.documentUi->translate(message)) continue;
        // Drawing actions also work while the sidebar owns keyboard focus.
        if(editing && message.message==WM_KEYDOWN && message.wParam==VK_TAB) {
            SetFocus(GetFocus()==state.curveX?state.curveY:state.window);continue;
        }
        if (!editing && message.message == WM_KEYDOWN && (message.wParam == VK_ESCAPE
            || message.wParam == VK_RETURN || message.wParam == VK_BACK)) {
            SendMessageW(state.window, WM_KEYDOWN, message.wParam, 0);
            continue;
        }
        if (!editing && message.message == WM_KEYDOWN && message.wParam == VK_TAB) {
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
