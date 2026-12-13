#pragma once

#include "config.h"
#include "history_dialog.h"
#include "overlay.h"
#include "settings_dialog.h"
#include "upload_toast.h"
#include <windows.h>
#include <cstdint>
#include <vector>

namespace ols {

class App {
public:
    App() = default;
    ~App();

    bool Initialize(HINSTANCE hInst);
    int Run();
    void Shutdown();

    static constexpr UINT WM_APP_ACTIVATE_CAPTURE = WM_APP + 100;
    static const wchar_t* OwnerWindowClassName();

private:
    struct UploadThreadCtx {
        HWND targetHwnd = nullptr;
        AppConfig config;
        std::vector<uint8_t> pngBytes;
        std::string fileName;
        int width = 0;
        int height = 0;
        UploadAction action = UploadAction::NormalLink;
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static void OnOverlayUploadPng(
        const std::vector<uint8_t>& pngBytes,
        int width,
        int height,
        bool sharePublic,
        UploadAction action,
        const RECT& selRect,
        uint32_t lastColor,
        int lastStrokeWidth,
        void* userData);
    static void OnOverlayCopiedOrSaved(
        bool wasCopy,
        const std::wstring& savedPath,
        const RECT& selRect,
        uint32_t lastColor,
        int lastStrokeWidth,
        void* userData);
    static void OnSettingsSaved(const AppConfig& newConfig, void* userData);
    static void OnToastOpenSettings(void* userData);
    static unsigned __stdcall UploadWorkerProc(void* param);
    static unsigned __stdcall DirectOAuthWorkerProc(void* param);
    static void UploadProgressBridge(const std::string& statusUtf8, void* userData);

    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    void AddTrayIcon();
    void RemoveTrayIcon();
    void ShowTrayBalloon(const std::wstring& title, const std::wstring& text);
    void ShowTrayMenu();
    void RegisterHotkeys();
    void UnregisterHotkeys();
    void ApplyProxySettings();

    void StartCapture();
    void StartDirectBrowserOAuth();
    void InstantFullScreenSave();
    void InstantFullScreenUpload();
    void BeginUploadPng(const std::vector<uint8_t>& pngBytes, int width, int height, bool sharePublic, UploadAction action);
    void OpenSettings(int initialTab = 0);
    void OpenHistory();

    HINSTANCE hInst_ = nullptr;
    HWND hwnd_ = nullptr;
    HICON trayIcon_ = nullptr;
    UINT taskbarCreatedMsg_ = 0;
    bool trayAdded_ = false;

    AppConfig config_;
    CaptureOverlay overlay_;
    UploadToast toast_;
    SettingsDialog settingsDlg_;
    HistoryDialog historyDlg_;

    HANDLE uploadThread_ = nullptr;
    bool uploadRunning_ = false;
    HANDLE directOAuthThread_ = nullptr;
    bool directOAuthRunning_ = false;

    // Pending screenshot if user clicked Upload before connecting Google Drive
    std::vector<uint8_t> pendingPng_;
    int pendingW_ = 0;
    int pendingH_ = 0;
    bool pendingSharePublic_ = true;
    UploadAction pendingAction_ = UploadAction::NormalLink;
};

} // namespace ols
