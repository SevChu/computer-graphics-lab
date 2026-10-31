#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "canvas_window.hpp"
#include <exception>

namespace platform {

// Windows presentation adapter; document data and edit history stay in main/Document.
class Win32DocumentUi {
public:
    Win32DocumentUi(HWND owner, WindowCallbacks& callbacks, UINT resumeInputMessage);
    ~Win32DocumentUi();
    Win32DocumentUi(const Win32DocumentUi&) = delete;
    Win32DocumentUi& operator=(const Win32DocumentUi&) = delete;

    bool handleCommand(UINT command);
    bool translate(MSG& message);
    bool requestClose();
    bool busy() const { return busy_; }
    std::optional<std::string> chooseModelFile();
    void refreshMenus();
    std::wstring title(const std::wstring& toolTitle) const;

private:
    class Interaction;
    bool confirmDiscard();
    bool save(bool saveAs);
    std::optional<std::string> chooseFile(bool saving);
    void chooseColor(bool fill);
    void chooseWidth();
    void chooseTranslation(bool reference);
    void chooseScale(bool custom);
    void chooseRotation(bool custom);
    void showError(const std::exception& error) const;

    HWND owner_;
    WindowCallbacks& callbacks_;
    UINT resumeInputMessage_;
    bool busy_ = false;
    HMENU file_ = nullptr, edit_ = nullptr;
    HMENU strokeColors_ = nullptr, fillColors_ = nullptr;
    HMENU widths_ = nullptr, lines_ = nullptr;
    HMENU transforms_ = nullptr, translation_ = nullptr, scale_ = nullptr, rotation_ = nullptr;
    HACCEL accelerators_ = nullptr;
    COLORREF customColors_[16]{};
};

} // namespace platform
