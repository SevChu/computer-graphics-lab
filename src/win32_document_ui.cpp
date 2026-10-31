#include "win32_document_ui.hpp"
#include <commdlg.h>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <vector>
#include <cmath>
#include <sstream>
#include <locale>

namespace platform {
namespace {
enum Command : UINT {
    New = 1000, Open, Save, SaveAs, Close, Undo, Redo,
    StrokeCustom, FillCustom, WidthCustom, Solid, Dash,
    TranslateInput, TranslateTo, ScaleInput, ScalePivot, RotateInput, RotatePivot, JoinContours,
    StrokeBase = 1100, FillBase = 1200, WidthBase = 1300
};
struct Preset { const wchar_t* name; graphics::Color color; };
constexpr Preset kColors[] = {
    {L"黑色", {0,0,0}}, {L"红色", {220,40,40}}, {L"绿色", {32,144,80}},
    {L"蓝色", {40,100,220}}, {L"橙色", {239,138,32}},
    {L"紫色", {144,64,176}}, {L"白色", {255,255,255}}
};
constexpr int kWidths[] = {1,2,3,5,8,10,20};

std::wstring wide(const std::string& text) {
    if (text.empty()) return {};
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        throw std::length_error("文本过长");
    const int length = static_cast<int>(text.size());
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, nullptr, 0);
    if (!size) throw std::runtime_error("文本不是有效的 UTF-8");
    std::wstring result(size, L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, result.data(), size))
        throw std::runtime_error("无法转换文本");
    return result;
}
std::string utf8(const std::wstring& text) {
    if (text.empty()) return {};
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        throw std::length_error("路径过长");
    const int length = static_cast<int>(text.size());
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), length, nullptr, 0, nullptr, nullptr);
    if (!size) throw std::runtime_error("文件名包含无效字符");
    std::string result(size, '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), length, result.data(), size, nullptr, nullptr))
        throw std::runtime_error("无法转换文件名");
    return result;
}
std::wstring filename(const std::string& path) {
    const auto value = wide(path);
    const auto slash = value.find_last_of(L"/\\");
    return slash == std::wstring::npos ? value : value.substr(slash + 1);
}
struct MenuOwner {
    HMENU value;
    explicit MenuOwner(HMENU menu) : value(menu) {
        if (!menu) throw std::runtime_error("无法创建菜单");
    }
    ~MenuOwner() { if (value) DestroyMenu(value); }
    MenuOwner(const MenuOwner&) = delete;
    MenuOwner& operator=(const MenuOwner&) = delete;
    HMENU release() { auto menu = value; value = nullptr; return menu; }
};
HMENU submenu(HMENU parent, const wchar_t* label) {
    MenuOwner child(CreatePopupMenu());
    if (!AppendMenuW(parent, MF_POPUP, reinterpret_cast<UINT_PTR>(child.value), label))
        throw std::runtime_error("无法添加子菜单");
    return child.release();
}
void item(HMENU menu, UINT command, const wchar_t* label) {
    if (!AppendMenuW(menu, MF_STRING, command, label)) throw std::runtime_error("无法添加菜单项");
}
void separator(HMENU menu) {
    if (!AppendMenuW(menu, MF_SEPARATOR, 0, nullptr)) throw std::runtime_error("无法添加菜单分隔线");
}
void enable(HMENU menu, UINT command, bool enabled) {
    EnableMenuItem(menu, command, MF_BYCOMMAND | (enabled ? MF_ENABLED : MF_GRAYED));
}
void check(HMENU menu, UINT command, bool checked) {
    CheckMenuItem(menu, command, MF_BYCOMMAND | (checked ? MF_CHECKED : MF_UNCHECKED));
}
bool equal(graphics::Color a, graphics::Color b) {
    return a.red == b.red && a.green == b.green && a.blue == b.blue;
}
void label(HMENU menu, UINT command, const std::wstring& text) {
    MENUITEMINFOW info{};
    info.cbSize = sizeof(info); info.fMask = MIIM_STRING;
    info.dwTypeData = const_cast<wchar_t*>(text.c_str());
    SetMenuItemInfoW(menu, command, FALSE, &info);
}

// Create controls in WM_INITDIALOG so no .rc file / resource compiler is required.
constexpr int kWidthInput = 200, kWidthHelp = 201;
struct WidthInput { int value; bool failed = false; };
INT_PTR CALLBACK widthProcedure(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* input = reinterpret_cast<WidthInput*>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        input = reinterpret_cast<WidthInput*>(lParam);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(input));
        SetWindowTextW(dialog, L"设置线宽");
        const auto control = [&](const wchar_t* type, const wchar_t* text, DWORD style,
                                 int id, RECT bounds, DWORD extended = 0) {
            MapDialogRect(dialog, &bounds);
            HWND child = CreateWindowExW(extended, type, text, WS_CHILD | WS_VISIBLE | style,
                bounds.left, bounds.top, bounds.right-bounds.left, bounds.bottom-bounds.top,
                dialog, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
            if (!child) input->failed = true;
            else SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
            return child;
        };
        control(L"STATIC", L"输入 1～101 的整数（像素）：", 0, kWidthHelp, {10,10,225,28});
        HWND edit = control(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, kWidthInput, {10,32,225,48}, WS_EX_CLIENTEDGE);
        control(L"BUTTON", L"应用", WS_TABSTOP | BS_DEFPUSHBUTTON, IDOK, {112,62,165,79});
        control(L"BUTTON", L"取消", WS_TABSTOP | BS_PUSHBUTTON, IDCANCEL, {172,62,225,79});
        if (input->failed) { EndDialog(dialog, -1); return TRUE; }
        SendMessageW(dialog, DM_SETDEFID, IDOK, 0);
        SendMessageW(edit, EM_SETLIMITTEXT, 16, 0);
        SetDlgItemInt(dialog, kWidthInput, static_cast<UINT>(input->value), FALSE);
        SetFocus(edit); SendMessageW(edit, EM_SETSEL, 0, -1);
        return FALSE; // We assigned keyboard focus ourselves.
    }
    if (!input) return FALSE;
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)) {
        EndDialog(dialog, IDCANCEL); return TRUE;
    }
    if (message == WM_COMMAND && LOWORD(wParam) == IDOK) {
        wchar_t text[32]{}; GetDlgItemTextW(dialog, kWidthInput, text, static_cast<int>(std::size(text)));
        int value = 0; bool valid = text[0] != L'\0';
        for (const wchar_t* p = text; *p; ++p) {
            if (*p < L'0' || *p > L'9' || value > 101) { valid = false; break; }
            value = value * 10 + (*p - L'0');
        }
        if (!valid || value < 1 || value > 101) {
            SetDlgItemTextW(dialog, kWidthHelp, L"输入无效，请输入 1～101 的整数。");
            SetFocus(GetDlgItem(dialog, kWidthInput));
            SendDlgItemMessageW(dialog, kWidthInput, EM_SETSEL, 0, -1);
            return TRUE;
        }
        input->value = value; EndDialog(dialog, IDOK); return TRUE;
    }
    return FALSE;
}
constexpr int kTranslateX=220,kTranslateY=221,kTranslateHelp=222;
struct TranslationInput {
    WindowCallbacks* callbacks;
    bool reference, custom=false, failed=false;
};
INT_PTR CALLBACK translationProcedure(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* input=reinterpret_cast<TranslationInput*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if(message==WM_INITDIALOG) {
        input=reinterpret_cast<TranslationInput*>(lParam);
        SetWindowLongPtrW(dialog,DWLP_USER,reinterpret_cast<LONG_PTR>(input));
        SetWindowTextW(dialog,input->reference ? L"参考点移至" : L"输入位移");
        const auto control=[&](const wchar_t* type,const wchar_t* text,DWORD style,int id,RECT bounds,DWORD ex=0) {
            MapDialogRect(dialog,&bounds);
            HWND child=CreateWindowExW(ex,type,text,WS_CHILD|WS_VISIBLE|style,
                bounds.left,bounds.top,bounds.right-bounds.left,bounds.bottom-bounds.top,
                dialog,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
            if(!child) input->failed=true;
            else SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),TRUE);
            return child;
        };
        control(L"STATIC",input->reference ? L"选择参考点方式，再到画布单击目标点。\n移动鼠标可预览；Esc 或右键取消。"
            : L"单位：像素。向右、向下为正。\n可输入负数和小数。",0,kTranslateHelp,{10,8,290,40});
        HWND first=nullptr;
        if(input->reference) {
            first=control(L"BUTTON",L"默认重心（多选取各重心平均位置）",WS_TABSTOP|WS_GROUP|BS_AUTORADIOBUTTON,kTranslateX,{10,48,290,66});
            control(L"BUTTON",L"自定义：先单击参考点，再单击目标点",BS_AUTORADIOBUTTON,kTranslateY,{10,75,290,93});
            CheckRadioButton(dialog,kTranslateX,kTranslateY,kTranslateX);
        } else {
            control(L"STATIC",L"水平位移 dx",0,230,{10,49,90,66});
            control(L"STATIC",L"垂直位移 dy",0,231,{10,77,90,94});
            first=control(L"EDIT",L"0",WS_TABSTOP|ES_AUTOHSCROLL,kTranslateX,{95,46,290,66},WS_EX_CLIENTEDGE);
            HWND second=control(L"EDIT",L"0",WS_TABSTOP|ES_AUTOHSCROLL,kTranslateY,{95,74,290,94},WS_EX_CLIENTEDGE);
            SendMessageW(first,EM_SETLIMITTEXT,64,0); SendMessageW(second,EM_SETLIMITTEXT,64,0);
        }
        control(L"BUTTON",L"确定",WS_TABSTOP|BS_DEFPUSHBUTTON,IDOK,{175,108,230,127});
        control(L"BUTTON",L"取消",WS_TABSTOP|BS_PUSHBUTTON,IDCANCEL,{237,108,290,127});
        if(input->failed) { EndDialog(dialog,-1); return TRUE; }
        SendMessageW(dialog,DM_SETDEFID,IDOK,0); SetFocus(first);
        if(!input->reference) SendMessageW(first,EM_SETSEL,0,-1);
        return FALSE;
    }
    if(!input) return FALSE;
    if(message==WM_CLOSE || (message==WM_COMMAND && LOWORD(wParam)==IDCANCEL)) {
        EndDialog(dialog,IDCANCEL); return TRUE;
    }
    if(message==WM_COMMAND && LOWORD(wParam)==IDOK) {
        try {
            if(input->reference) input->custom=IsDlgButtonChecked(dialog,kTranslateY)==BST_CHECKED;
            else {
                double values[2]{};
                for(int i=0;i<2;++i) {
                    wchar_t buffer[80]{}; GetDlgItemTextW(dialog,kTranslateX+i,buffer,80);
                    std::wistringstream in(buffer); in.imbue(std::locale::classic());
                    if(!(in>>values[i]) || !(in>>std::ws).eof() || !std::isfinite(values[i]))
                        throw std::invalid_argument("请输入有效的位移数值，可使用负数和小数。");
                }
                input->callbacks->onTranslate(values[0],values[1]);
            }
            EndDialog(dialog,IDOK);
        } catch(const std::exception& e) { SetDlgItemTextW(dialog,kTranslateHelp,wide(e.what()).c_str()); }
        return TRUE;
    }
    return FALSE;
}
constexpr int kScaleX=240,kScaleY=241,kScaleHelp=242;
struct ScaleValues {
    WindowCallbacks* callbacks;
    bool custom, failed=false;
};
INT_PTR CALLBACK scaleProcedure(HWND dialog,UINT message,WPARAM wParam,LPARAM lParam) {
    auto* input=reinterpret_cast<ScaleValues*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if(message==WM_INITDIALOG) {
        input=reinterpret_cast<ScaleValues*>(lParam);
        SetWindowLongPtrW(dialog,DWLP_USER,reinterpret_cast<LONG_PTR>(input));
        SetWindowTextW(dialog,input->custom ? L"参考点放缩" : L"输入比例");
        const auto control=[&](const wchar_t* type,const wchar_t* text,DWORD style,int id,RECT bounds,DWORD ex=0) {
            MapDialogRect(dialog,&bounds);
            HWND child=CreateWindowExW(ex,type,text,WS_CHILD|WS_VISIBLE|style,
                bounds.left,bounds.top,bounds.right-bounds.left,bounds.bottom-bounds.top,
                dialog,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
            if(!child) input->failed=true;
            else SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),TRUE);
            return child;
        };
        control(L"STATIC",input->custom ? L"确定后在画布单击参考点。\n移动鼠标预览；Esc 或右键取消。"
            : L"倍数：1 保持不变，大于 1 放大，小于 1 缩小。\n可输入正数或负数，支持小数。",0,kScaleHelp,{10,8,290,44});
        control(L"STATIC",L"水平比例 sx",0,230,{10,49,90,66});
        control(L"STATIC",L"垂直比例 sy",0,231,{10,77,90,94});
        HWND first=control(L"EDIT",L"1",WS_TABSTOP|ES_AUTOHSCROLL,kScaleX,{95,46,290,66},WS_EX_CLIENTEDGE);
        HWND second=control(L"EDIT",L"1",WS_TABSTOP|ES_AUTOHSCROLL,kScaleY,{95,74,290,94},WS_EX_CLIENTEDGE);
        SendMessageW(first,EM_SETLIMITTEXT,64,0); SendMessageW(second,EM_SETLIMITTEXT,64,0);
        control(L"BUTTON",L"确定",WS_TABSTOP|BS_DEFPUSHBUTTON,IDOK,{175,108,230,127});
        control(L"BUTTON",L"取消",WS_TABSTOP|BS_PUSHBUTTON,IDCANCEL,{237,108,290,127});
        if(input->failed) { EndDialog(dialog,-1); return TRUE; }
        SendMessageW(dialog,DM_SETDEFID,IDOK,0); SetFocus(first); SendMessageW(first,EM_SETSEL,0,-1);
        return FALSE;
    }
    if(!input) return FALSE;
    if(message==WM_CLOSE || (message==WM_COMMAND && LOWORD(wParam)==IDCANCEL)) {
        EndDialog(dialog,IDCANCEL); return TRUE;
    }
    if(message==WM_COMMAND && LOWORD(wParam)==IDOK) {
        try {
            double values[2]{};
            for(int i=0;i<2;++i) {
                wchar_t buffer[80]{}; GetDlgItemTextW(dialog,kScaleX+i,buffer,80);
                std::wistringstream in(buffer); in.imbue(std::locale::classic());
                if(!(in>>values[i]) || !(in>>std::ws).eof() || !std::isfinite(values[i]))
                    throw std::invalid_argument("请输入有效的比例数值，可使用负数和小数。");
                if(values[i]==0) throw std::invalid_argument("比例不能为 0。");
            }
            input->callbacks->onScale(values[0],values[1],
                input->custom ? graphics::ReferencePointMode::Custom : graphics::ReferencePointMode::Centroid);
            EndDialog(dialog,IDOK);
        } catch(const std::exception& e) { SetDlgItemTextW(dialog,kScaleHelp,wide(e.what()).c_str()); }
        return TRUE;
    }
    return FALSE;
}
constexpr int kRotateAngle=250,kRotateHelp=251;
struct RotationValues {
    WindowCallbacks* callbacks;
    bool custom, failed=false;
};
INT_PTR CALLBACK rotationProcedure(HWND dialog,UINT message,WPARAM wParam,LPARAM lParam) {
    auto* input=reinterpret_cast<RotationValues*>(GetWindowLongPtrW(dialog,DWLP_USER));
    if(message==WM_INITDIALOG) {
        input=reinterpret_cast<RotationValues*>(lParam);
        SetWindowLongPtrW(dialog,DWLP_USER,reinterpret_cast<LONG_PTR>(input));
        SetWindowTextW(dialog,input->custom ? L"参考点旋转" : L"输入角度");
        const auto control=[&](const wchar_t* type,const wchar_t* text,DWORD style,int id,RECT bounds,DWORD ex=0) {
            MapDialogRect(dialog,&bounds);
            HWND child=CreateWindowExW(ex,type,text,WS_CHILD|WS_VISIBLE|style,
                bounds.left,bounds.top,bounds.right-bounds.left,bounds.bottom-bounds.top,
                dialog,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
            if(!child) input->failed=true;
            else SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),TRUE);
            return child;
        };
        control(L"STATIC",input->custom ? L"单位：度，逆时针为正。\n确定后在画布单击参考点；移动鼠标预览，Esc 或右键取消。"
            : L"单位：度，逆时针为正，可输入负数和小数。\n默认参考点为图形重心。",0,kRotateHelp,{10,8,290,44});
        control(L"STATIC",L"旋转角度",0,252,{10,53,80,70});
        HWND first=control(L"EDIT",L"90",WS_TABSTOP|ES_AUTOHSCROLL,kRotateAngle,{95,50,290,70},WS_EX_CLIENTEDGE);
        SendMessageW(first,EM_SETLIMITTEXT,64,0);
        control(L"BUTTON",L"确定",WS_TABSTOP|BS_DEFPUSHBUTTON,IDOK,{175,92,230,111});
        control(L"BUTTON",L"取消",WS_TABSTOP|BS_PUSHBUTTON,IDCANCEL,{237,92,290,111});
        if(input->failed) { EndDialog(dialog,-1); return TRUE; }
        SendMessageW(dialog,DM_SETDEFID,IDOK,0); SetFocus(first); SendMessageW(first,EM_SETSEL,0,-1);
        return FALSE;
    }
    if(!input) return FALSE;
    if(message==WM_CLOSE || (message==WM_COMMAND && LOWORD(wParam)==IDCANCEL)) {
        EndDialog(dialog,IDCANCEL); return TRUE;
    }
    if(message==WM_COMMAND && LOWORD(wParam)==IDOK) {
        try {
            wchar_t buffer[80]{}; GetDlgItemTextW(dialog,kRotateAngle,buffer,80);
            std::wistringstream in(buffer); in.imbue(std::locale::classic());
            double degrees=0;
            if(!(in>>degrees) || !(in>>std::ws).eof() || !std::isfinite(degrees))
                throw std::invalid_argument("请输入有效的角度数值，可使用负数和小数。");
            input->callbacks->onRotate(degrees,
                input->custom ? graphics::ReferencePointMode::Custom : graphics::ReferencePointMode::Centroid);
            EndDialog(dialog,IDOK);
        } catch(const std::exception& e) { SetDlgItemTextW(dialog,kRotateHelp,wide(e.what()).c_str()); }
        return TRUE;
    }
    return FALSE;
}
} // namespace

// Common dialogs run nested message loops. Keep queued console commands out of
// the document while a menu operation is deciding whether/how to save it.
class Win32DocumentUi::Interaction {
public:
    explicit Interaction(Win32DocumentUi& ui) : ui_(ui) { ui_.busy_ = true; }
    ~Interaction() {
        ui_.busy_ = false;
        if (IsWindow(ui_.owner_)) PostMessageW(ui_.owner_, ui_.resumeInputMessage_, 0, 0);
    }
private:
    Win32DocumentUi& ui_;
};

Win32DocumentUi::Win32DocumentUi(HWND owner, WindowCallbacks& callbacks, UINT resumeInputMessage)
    : owner_(owner), callbacks_(callbacks), resumeInputMessage_(resumeInputMessage) {
    MenuOwner root(CreateMenu());
    file_ = submenu(root.value, L"文件(&F)");
    item(file_, New, L"新建(&N)\tCtrl+N"); item(file_, Open, L"打开(&O)…\tCtrl+O");
    item(file_, Save, L"保存(&S)\tCtrl+S"); item(file_, SaveAs, L"另存为(&A)…\tCtrl+Shift+S");
    separator(file_); item(file_, Close, L"关闭窗口(&C)\tCtrl+W / Alt+F4");
    edit_ = submenu(root.value, L"编辑(&E)");
    item(edit_, Undo, L"撤销(&U)\tCtrl+Z"); item(edit_, Redo, L"重做(&R)\tCtrl+Y / Ctrl+Shift+Z");
    const HMENU style = submenu(root.value, L"样式(&S)");
    strokeColors_ = submenu(style, L"描边颜色(&C)"); fillColors_ = submenu(style, L"填充颜色(&F)");
    for (UINT i = 0; i < std::size(kColors); ++i) {
        item(strokeColors_, StrokeBase+i, kColors[i].name); item(fillColors_, FillBase+i, kColors[i].name);
    }
    separator(strokeColors_); item(strokeColors_, StrokeCustom, L"自定义颜色…");
    separator(fillColors_); item(fillColors_, FillCustom, L"自定义颜色…");
    widths_ = submenu(style, L"线宽(&W)");
    for (UINT i = 0; i < std::size(kWidths); ++i)
        item(widths_, WidthBase+i, (std::to_wstring(kWidths[i])+L" 像素").c_str());
    separator(widths_); item(widths_, WidthCustom, L"自定义线宽…");
    lines_ = submenu(style, L"线样式(&L)");
    item(lines_, Solid, L"实线"); item(lines_, Dash, L"虚线");
    transforms_=submenu(root.value,L"变换(&T)");
    translation_=submenu(transforms_,L"平移");
    item(translation_,TranslateInput,L"输入位移…"); item(translation_,TranslateTo,L"参考点移至…");
    scale_=submenu(transforms_,L"放缩");
    item(scale_,ScaleInput,L"输入比例…"); item(scale_,ScalePivot,L"参考点放缩…");
    rotation_=submenu(transforms_,L"旋转");
    item(rotation_,RotateInput,L"输入角度…"); item(rotation_,RotatePivot,L"参考点旋转…");
    separator(transforms_); item(transforms_,JoinContours,L"轮廓点拼接…");
    constexpr BYTE ctrl = FVIRTKEY | FCONTROL, shiftCtrl = FVIRTKEY | FCONTROL | FSHIFT;
    ACCEL keys[] = {{ctrl,'N',New}, {ctrl,'O',Open}, {shiftCtrl,'S',SaveAs}, {ctrl,'S',Save},
        {shiftCtrl,'Z',Redo}, {ctrl,'Z',Undo}, {ctrl,'Y',Redo}, {ctrl,'W',Close}};
    HACCEL accelerators = CreateAcceleratorTableW(keys, static_cast<int>(std::size(keys)));
    if (!accelerators) throw std::runtime_error("无法创建快捷键");
    if (!SetMenu(owner_, root.value)) {
        DestroyAcceleratorTable(accelerators); throw std::runtime_error("无法安装菜单栏");
    }
    root.release(); // The window owns and destroys the installed menu tree.
    accelerators_ = accelerators;
}
Win32DocumentUi::~Win32DocumentUi() { if (accelerators_) DestroyAcceleratorTable(accelerators_); }

std::wstring Win32DocumentUi::title(const std::wstring& toolTitle) const {
    if (!callbacks_.documentState) return toolTitle;
    const auto state = callbacks_.documentState();
    return (state.path.empty() ? L"未命名" : filename(state.path)) +
        std::wstring(state.dirty ? L" · 未保存 — " : L" — ") + toolTitle;
}
void Win32DocumentUi::refreshMenus() {
    const auto state = callbacks_.documentState ? callbacks_.documentState() : DocumentMenuState{};
    enable(file_, New, !busy_ && bool(callbacks_.onNewDocument));
    enable(translation_,TranslateInput,!busy_ && state.canTransform && bool(callbacks_.onTranslate));
    enable(translation_,TranslateTo,!busy_ && state.canTransform && bool(callbacks_.onTranslateTo));
    enable(scale_,ScaleInput,!busy_ && state.canTransform && bool(callbacks_.onScale));
    enable(scale_,ScalePivot,!busy_ && state.canTransform && bool(callbacks_.onScale));
    enable(rotation_,RotateInput,!busy_ && state.canTransform && bool(callbacks_.onRotate));
    enable(transforms_,JoinContours,!busy_ && state.canJoin && bool(callbacks_.onJoin));
    enable(rotation_,RotatePivot,!busy_ && state.canTransform && bool(callbacks_.onRotate));
    enable(file_, Open, !busy_ && bool(callbacks_.onOpenDocument));
    enable(file_, Save, !busy_ && bool(callbacks_.onSaveDocument));
    enable(file_, SaveAs, !busy_ && bool(callbacks_.onSaveDocument));
    enable(file_, Close, !busy_);
    label(edit_, Undo, L"撤销(&U)" + (state.canUndo ? L" " + wide(state.undoLabel) : L"") + L"\tCtrl+Z");
    label(edit_, Redo, L"重做(&R)" + (state.canRedo ? L" " + wide(state.redoLabel) : L"") + L"\tCtrl+Y / Ctrl+Shift+Z");
    enable(edit_, Undo, !busy_ && state.canUndo && bool(callbacks_.onUndoEdit));
    enable(edit_, Redo, !busy_ && state.canRedo && bool(callbacks_.onRedoEdit));
    for (UINT i = 0; i < std::size(kColors); ++i) {
        enable(strokeColors_, StrokeBase+i, !busy_ && !state.transformActive && bool(callbacks_.onStrokeColor));
        enable(fillColors_, FillBase+i, !busy_ && !state.transformActive && bool(callbacks_.onFillColor));
        check(strokeColors_, StrokeBase+i, !state.mixedColor && equal(state.stroke.color,kColors[i].color));
        check(fillColors_, FillBase+i, !state.mixedFill && equal(state.fillColor,kColors[i].color));
    }
    enable(strokeColors_, StrokeCustom, !busy_ && !state.transformActive && bool(callbacks_.onStrokeColor));
    enable(fillColors_, FillCustom, !busy_ && !state.transformActive && bool(callbacks_.onFillColor));
    for (UINT i = 0; i < std::size(kWidths); ++i) {
        enable(widths_, WidthBase+i, !busy_ && !state.transformActive && bool(callbacks_.onStrokeWidth));
        check(widths_, WidthBase+i, !state.mixedWidth && state.stroke.width == kWidths[i]);
    }
    enable(widths_, WidthCustom, !busy_ && !state.transformActive && bool(callbacks_.onStrokeWidth));
    enable(lines_, Solid, !busy_ && !state.transformActive && bool(callbacks_.onLineStyle));
    enable(lines_, Dash, !busy_ && !state.transformActive && bool(callbacks_.onLineStyle));
    check(lines_, Solid, !state.mixedLineStyle && state.stroke.lineStyle == graphics::LineStyle::Solid);
    check(lines_, Dash, !state.mixedLineStyle && state.stroke.lineStyle == graphics::LineStyle::Dashed);
}
bool Win32DocumentUi::translate(MSG& message) {
    return !busy_ && TranslateAcceleratorW(owner_, accelerators_, &message) != 0;
}
void Win32DocumentUi::showError(const std::exception& error) const {
    std::wstring message;
    try { message = wide(error.what()); } catch (...) { message = L"操作失败，请检查文件路径、权限或输入内容。"; }
    MessageBoxW(owner_, message.c_str(), L"操作未完成", MB_OK | MB_ICONERROR);
}
std::optional<std::string> Win32DocumentUi::chooseFile(bool saving) {
    std::vector<wchar_t> path(32768, L'\0');
    const auto state = callbacks_.documentState ? callbacks_.documentState() : DocumentMenuState{};
    if (saving) {
        const auto initial = state.path.empty() ? std::wstring(L"未命名.cgl") : wide(state.path);
        if (initial.size() >= path.size()) throw std::length_error("文件路径过长");
        std::copy(initial.begin(), initial.end(), path.begin());
    }
    OPENFILENAMEW dialog{}; dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = owner_;
    dialog.lpstrFilter = L"图形实验文档 (*.cgl)\0*.cgl\0所有文件 (*.*)\0*.*\0\0";
    dialog.nFilterIndex = 1; dialog.lpstrFile = path.data(); dialog.nMaxFile = static_cast<DWORD>(path.size());
    dialog.lpstrDefExt = L"cgl"; dialog.lpstrTitle = saving ? L"保存图形文档" : L"打开图形文档";
    dialog.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY |
        (saving ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (saving ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog)) return utf8(path.data());
    const auto error = CommDlgExtendedError();
    if (error) throw std::runtime_error("文件弹窗失败，错误码：" + std::to_string(error));
    return std::nullopt;
}
std::optional<std::string> Win32DocumentUi::chooseModelFile() {
    Interaction interaction(*this);
    std::vector<wchar_t> path(32768, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner_;
    dialog.lpstrFilter = L"OBJ 三维模型 (*.obj)\0*.obj\0所有文件 (*.*)\0*.*\0\0";
    dialog.nFilterIndex = 1;
    dialog.lpstrFile = path.data();
    dialog.nMaxFile = static_cast<DWORD>(path.size());
    dialog.lpstrDefExt = L"obj";
    dialog.lpstrTitle = L"导入三维模型";
    dialog.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST;
    if (GetOpenFileNameW(&dialog)) return utf8(path.data());
    const auto error = CommDlgExtendedError();
    if (error) throw std::runtime_error("模型文件弹窗失败，错误码：" + std::to_string(error));
    return std::nullopt;
}
bool Win32DocumentUi::save(bool saveAs) {
    if (!callbacks_.onSaveDocument || !callbacks_.documentState) return false;
    std::string path = callbacks_.documentState().path;
    if (saveAs || path.empty()) {
        const auto chosen = chooseFile(true); if (!chosen) return false; path = *chosen;
    }
    callbacks_.onSaveDocument(path); return true;
}
bool Win32DocumentUi::confirmDiscard() {
    if (!callbacks_.documentState || !callbacks_.documentState().dirty) return true;
    const int choice = MessageBoxW(owner_,
        L"是否保存对当前文档的更改？\n\n是：保存后继续\n否：不保存并继续\n取消：返回当前文档",
        L"文档尚未保存", MB_YESNOCANCEL | MB_ICONWARNING | MB_DEFBUTTON3);
    if (choice == IDYES) return save(false);
    return choice == IDNO;
}
bool Win32DocumentUi::requestClose() {
    if (busy_) return false;
    Interaction interaction(*this);
    try { return confirmDiscard(); }
    catch (const std::exception& error) { showError(error); return false; }
}
void Win32DocumentUi::chooseColor(bool fill) {
    const auto state = callbacks_.documentState();
    const auto current = fill ? state.fillColor : state.stroke.color;
    CHOOSECOLORW dialog{}; dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = owner_;
    dialog.rgbResult = RGB(current.red,current.green,current.blue); dialog.lpCustColors = customColors_;
    dialog.Flags = CC_RGBINIT | CC_FULLOPEN;
    if (ChooseColorW(&dialog)) {
        const graphics::Color color{GetRValue(dialog.rgbResult),GetGValue(dialog.rgbResult),GetBValue(dialog.rgbResult)};
        if (fill) callbacks_.onFillColor(color); else callbacks_.onStrokeColor(color);
    } else {
        const auto error = CommDlgExtendedError();
        if (error) throw std::runtime_error("颜色弹窗失败，错误码：" + std::to_string(error));
    }
}
void Win32DocumentUi::chooseWidth() {
    struct alignas(DWORD) EmptyDialog {
        DLGTEMPLATE dialog;
        WORD menu = 0, windowClass = 0, title = 0;
    } layout{};
    static_assert(offsetof(EmptyDialog, menu) == sizeof(DLGTEMPLATE), "dialog arrays must follow header");
    layout.dialog.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER;
    layout.dialog.cx = 235; layout.dialog.cy = 89;
    WidthInput input{callbacks_.documentState().stroke.width};
    const auto result = DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &layout.dialog, owner_,
        widthProcedure, reinterpret_cast<LPARAM>(&input));
    if (result == -1 || result == 0 || input.failed) throw std::runtime_error("无法创建线宽输入框");
    if (result == IDOK) callbacks_.onStrokeWidth(input.value);
}
bool Win32DocumentUi::handleCommand(UINT command) {
    const bool stroke = command >= StrokeBase && command < StrokeBase+std::size(kColors);
    const bool fill = command >= FillBase && command < FillBase+std::size(kColors);
    const bool width = command >= WidthBase && command < WidthBase+std::size(kWidths);
    if (!(command >= New && command <= JoinContours) && !stroke && !fill && !width) return false;
    if (busy_) return true;
    if (command == Close) { SendMessageW(owner_, WM_CLOSE, 0, 0); return true; }
    Interaction interaction(*this);
    try {
        if (stroke && callbacks_.onStrokeColor) callbacks_.onStrokeColor(kColors[command-StrokeBase].color);
        else if (fill && callbacks_.onFillColor) callbacks_.onFillColor(kColors[command-FillBase].color);
        else if (width && callbacks_.onStrokeWidth) callbacks_.onStrokeWidth(kWidths[command-WidthBase]);
        else switch (command) {
        case New: if (callbacks_.onNewDocument && confirmDiscard()) callbacks_.onNewDocument(); break;
        case Open:
            if (callbacks_.onOpenDocument) {
                const auto path = chooseFile(false);
                if (path && confirmDiscard()) callbacks_.onOpenDocument(*path);
            }
            break;
        case Save: save(false); break;
        case SaveAs: save(true); break;
        case Undo: if (callbacks_.onUndoEdit && callbacks_.documentState && callbacks_.documentState().canUndo) callbacks_.onUndoEdit(); break;
        case Redo: if (callbacks_.onRedoEdit && callbacks_.documentState && callbacks_.documentState().canRedo) callbacks_.onRedoEdit(); break;
        case StrokeCustom: if (callbacks_.onStrokeColor && callbacks_.documentState) chooseColor(false); break;
        case FillCustom: if (callbacks_.onFillColor && callbacks_.documentState) chooseColor(true); break;
        case WidthCustom: if (callbacks_.onStrokeWidth && callbacks_.documentState) chooseWidth(); break;
        case Solid: if (callbacks_.onLineStyle) callbacks_.onLineStyle(graphics::LineStyle::Solid); break;
        case Dash: if (callbacks_.onLineStyle) callbacks_.onLineStyle(graphics::LineStyle::Dashed); break;
        case TranslateInput: case TranslateTo:
            if(callbacks_.documentState && callbacks_.documentState().canTransform
               && callbacks_.onTranslate && callbacks_.onTranslateTo) chooseTranslation(command==TranslateTo);
            break;
        case ScaleInput: case ScalePivot:
            if(callbacks_.documentState && callbacks_.documentState().canTransform
               && callbacks_.onScale) chooseScale(command==ScalePivot);
            break;
        case JoinContours:
            if(callbacks_.documentState && callbacks_.documentState().canJoin && callbacks_.onJoin) callbacks_.onJoin();
            break;
        case RotateInput: case RotatePivot:
            if(callbacks_.documentState && callbacks_.documentState().canTransform
               && callbacks_.onRotate) chooseRotation(command==RotatePivot);
            break;
        default: break;
        }
    } catch (const std::exception& error) { showError(error); }
    return true;
}
void Win32DocumentUi::chooseTranslation(bool reference) {
    struct alignas(DWORD) EmptyDialog {
        DLGTEMPLATE dialog;
        WORD menu=0,windowClass=0,title=0;
    } layout{};
    static_assert(offsetof(EmptyDialog,menu)==sizeof(DLGTEMPLATE),"dialog arrays must follow header");
    layout.dialog.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER;
    layout.dialog.cx=300; layout.dialog.cy=137;
    TranslationInput input{&callbacks_,reference};
    const auto result=DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&layout.dialog,owner_,
        translationProcedure,reinterpret_cast<LPARAM>(&input));
    if(result==-1 || result==0 || input.failed) throw std::runtime_error("无法创建平移输入框");
    if(result==IDOK && reference) callbacks_.onTranslateTo(input.custom
        ? graphics::ReferencePointMode::Custom : graphics::ReferencePointMode::Centroid);
}
void Win32DocumentUi::chooseScale(bool custom) {
    struct alignas(DWORD) EmptyDialog {
        DLGTEMPLATE dialog;
        WORD menu=0,windowClass=0,title=0;
    } layout{};
    static_assert(offsetof(EmptyDialog,menu)==sizeof(DLGTEMPLATE),"dialog arrays must follow header");
    layout.dialog.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER;
    layout.dialog.cx=300; layout.dialog.cy=137;
    ScaleValues input{&callbacks_,custom};
    const auto result=DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&layout.dialog,owner_,
        scaleProcedure,reinterpret_cast<LPARAM>(&input));
    if(result==-1 || result==0 || input.failed) throw std::runtime_error("无法创建放缩输入框");
}
void Win32DocumentUi::chooseRotation(bool custom) {
    struct alignas(DWORD) EmptyDialog {
        DLGTEMPLATE dialog;
        WORD menu=0,windowClass=0,title=0;
    } layout{};
    static_assert(offsetof(EmptyDialog,menu)==sizeof(DLGTEMPLATE),"dialog arrays must follow header");
    layout.dialog.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER;
    layout.dialog.cx=300; layout.dialog.cy=121;
    RotationValues input{&callbacks_,custom};
    const auto result=DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&layout.dialog,owner_,
        rotationProcedure,reinterpret_cast<LPARAM>(&input));
    if(result==-1 || result==0 || input.failed) throw std::runtime_error("无法创建旋转输入框");
}
} // namespace platform
