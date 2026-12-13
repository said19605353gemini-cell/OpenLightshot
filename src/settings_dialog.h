#pragma once

#include "config.h"
#include <windows.h>
#include <string>
#include <vector>

namespace ols {

class SettingsDialog {
public:
    SettingsDialog() = default;
    ~SettingsDialog();

    bool IsOpen() const { return hwnd_ != nullptr; }
    void Open(HINSTANCE hInst, HWND ownerHwnd, const AppConfig& config, void(*onSaved)(const AppConfig&, void*), void* userData, int initialTab = 0);
    void Close();

private:
    struct OAuthThreadCtx {
        HWND targetHwnd = nullptr;
        AppConfig config;
        HANDLE cancelEvent = nullptr;
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK HotkeyEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static unsigned __stdcall OAuthWorkerProc(void* param);
    static void OAuthStatusBridge(const std::string& statusUtf8, void* userData);

    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    void CreateControls();
    void SwitchTab(int tabIdx);
    void RefreshDriveModeUi();
    void RefreshConnectionUi();
    void RefreshLinkModeUi();
    void RefreshGeneralUi();
    void RefreshHotkeyUi();
    void RefreshProxyUi();
    void UpdateQualityLabel();
    void OnImportJson();
    void OnToggleConnect();
    void OnShowGuide();
    void OnCopyAppsScript();
    void OnTestAppsScript();
    void OnBrowseDefaultFolder();
    void OnSave();
    void CancelOAuthIfRunning();

    HINSTANCE hInst_ = nullptr;
    HWND ownerHwnd_ = nullptr;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    HFONT fontBold_ = nullptr;
    UINT dpi_ = 96;

    AppConfig workingCfg_;
    void (*onSaved_)(const AppConfig&, void*) = nullptr;
    void* userData_ = nullptr;

    HWND tabCtrl_ = nullptr;
    int activeTab_ = 0;
    std::vector<HWND> tabCtrls_[5];

    // Tab 0: Genel
    HWND chkAutoCopy_ = nullptr;
    HWND chkAutoCloseUpload_ = nullptr;
    HWND chkShowCopyNotif_ = nullptr;
    HWND chkRememberSel_ = nullptr;
    HWND chkCaptureCursor_ = nullptr;
    HWND chkAutoStart_ = nullptr;
    HWND comboLang_ = nullptr;

    // Tab 1: Google Drive
    HWND radioModeOAuth_ = nullptr;
    HWND radioModeScript_ = nullptr;
    std::vector<HWND> oauthCtrls_;
    std::vector<HWND> scriptCtrls_;

    HWND lblConnStatus_ = nullptr;
    HWND editClientId_ = nullptr;
    HWND editClientSecret_ = nullptr;
    HWND btnImportJson_ = nullptr;
    HWND btnGuide_ = nullptr;
    HWND btnConnect_ = nullptr;
    HWND btnDisconnect_ = nullptr;

    HWND editScriptUrl_ = nullptr;
    HWND editScriptToken_ = nullptr;
    HWND btnCopyScript_ = nullptr;
    HWND btnOpenScript_ = nullptr;
    HWND btnTestScript_ = nullptr;

    HWND editFolder_ = nullptr;
    HWND comboShareMode_ = nullptr;
    HWND comboLinkMode_ = nullptr;
    HWND chkOpenBrowser_ = nullptr;

    // Tab 2: Klavye Kısayolları
    HWND chkPrimaryHotkey_ = nullptr;
    HWND editPrimaryHotkey_ = nullptr;
    HWND chkInstantFull_ = nullptr;
    HWND editInstantFull_ = nullptr;
    HWND chkInstantUpload_ = nullptr;
    HWND editInstantUpload_ = nullptr;
    HWND chkSecondaryHotkey_ = nullptr;
    WNDPROC origHotkeyEditProc_ = nullptr;
    uint32_t recPrimaryVk_ = 0x2C, recPrimaryMods_ = 0;
    uint32_t recInstantSaveVk_ = 0x2C, recInstantSaveMods_ = MOD_SHIFT;
    uint32_t recInstantUploadVk_ = 0x2C, recInstantUploadMods_ = MOD_CONTROL;

    // Tab 3: Dosya Türü
    HWND comboFormat_ = nullptr;
    HWND sliderQuality_ = nullptr;
    HWND lblQualityVal_ = nullptr;
    HWND editDefaultDir_ = nullptr;
    HWND btnBrowseDir_ = nullptr;

    // Tab 4: Vekil Sunucu
    HWND radioProxyNone_ = nullptr;
    HWND radioProxySystem_ = nullptr;
    HWND radioProxyManual_ = nullptr;
    HWND editProxyHost_ = nullptr;
    HWND editProxyPort_ = nullptr;
    HWND chkProxyAuth_ = nullptr;
    HWND editProxyUser_ = nullptr;
    HWND editProxyPass_ = nullptr;

    HWND btnSave_ = nullptr;
    HWND btnCancel_ = nullptr;

    HANDLE oauthThread_ = nullptr;
    HANDLE oauthCancelEvent_ = nullptr;
    bool oauthRunning_ = false;
    HANDLE scriptTestThread_ = nullptr;
};

} // namespace ols
