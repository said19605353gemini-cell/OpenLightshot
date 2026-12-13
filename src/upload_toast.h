#pragma once

#include <windows.h>
#include <string>

namespace ols {

class UploadToast {
public:
    UploadToast() = default;
    ~UploadToast();

    void ShowProgress(HINSTANCE hInst, HWND ownerHwnd, const std::string& statusUtf8, const std::string& lang = "tr");
    void UpdateProgress(const std::string& statusUtf8);
    void ShowSuccess(HINSTANCE hInst, HWND ownerHwnd, const std::string& urlUtf8, bool autoCopied, bool isPublic, const std::string& lang = "tr");
    void ShowError(HINSTANCE hInst, HWND ownerHwnd, const std::string& errorUtf8, void(*onOpenSettings)(void*), void* userData, const std::string& lang = "tr");
    void Close();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    void EnsureCreated(HINSTANCE hInst, HWND ownerHwnd);
    void LayoutControls(bool showProgress, bool showUrl, bool showSettingsBtn);

    HWND hwnd_ = nullptr;
    HWND ownerHwnd_ = nullptr;
    HFONT fontTitle_ = nullptr;
    HFONT fontBody_ = nullptr;
    UINT dpi_ = 96;

    HWND lblTitle_ = nullptr;
    HWND lblStatus_ = nullptr;
    HWND progressBar_ = nullptr;
    HWND editUrl_ = nullptr;
    HWND btnCopy_ = nullptr;
    HWND btnOpen_ = nullptr;
    HWND btnSettings_ = nullptr;
    HWND btnClose_ = nullptr;

    std::string currentUrl_;
    void (*onOpenSettings_)(void*) = nullptr;
    void* settingsUserData_ = nullptr;
};

} // namespace ols
