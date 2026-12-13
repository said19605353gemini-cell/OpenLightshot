#pragma once

#include "config.h"
#include <windows.h>
#include <vector>

namespace ols {

class HistoryDialog {
public:
    HistoryDialog() = default;
    ~HistoryDialog();

    bool IsOpen() const { return hwnd_ != nullptr; }
    void Open(HINSTANCE hInst, HWND ownerHwnd, const std::string& lang = "tr");
    void Close();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    void CreateControls();
    void PopulateList();
    int GetSelectedIndex() const;

    HINSTANCE hInst_ = nullptr;
    HWND ownerHwnd_ = nullptr;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    UINT dpi_ = 96;
    std::string lang_ = "tr";

    HWND listView_ = nullptr;
    HWND btnCopy_ = nullptr;
    HWND btnOpen_ = nullptr;
    HWND btnClear_ = nullptr;
    HWND btnClose_ = nullptr;

    std::vector<HistoryEntry> entries_;
};

} // namespace ols
