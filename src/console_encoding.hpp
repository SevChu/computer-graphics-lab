#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

// The source and execution strings use UTF-8. Restore the shared Windows
// console's original output code page when this program exits normally.
class ConsoleEncoding {
public:
    ConsoleEncoding() {
#ifdef _WIN32
        originalCodePage_ = GetConsoleOutputCP();
        if (originalCodePage_ != 0) {
            changed_ = SetConsoleOutputCP(CP_UTF8) != 0;
        }
#endif
    }

    ~ConsoleEncoding() {
#ifdef _WIN32
        if (changed_) {
            SetConsoleOutputCP(originalCodePage_);
        }
#endif
    }

    ConsoleEncoding(const ConsoleEncoding&) = delete;
    ConsoleEncoding& operator=(const ConsoleEncoding&) = delete;

private:
#ifdef _WIN32
    UINT originalCodePage_ = 0;
    bool changed_ = false;
#endif
};
