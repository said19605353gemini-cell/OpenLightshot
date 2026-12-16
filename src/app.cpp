#include "app.h"
#include "capture.h"
#include "crypto_util.h"
#include "gdrive.h"
#include "http_client.h"
#include "i18n.h"
#include "resource.h"
#include "win7_compat.h"
#include <shellapi.h>
#include <shlobj.h>
#include <cstring>

namespace ols {

namespace {

constexpr wchar_t kOwnerClassName[] = L"OpenLightshotTrayOwnerWnd";
constexpr UINT kTrayIconId = 1;
constexpr UINT WM_APP_TRAY = WM_APP + 10;
constexpr UINT WM_APP_UPLOAD_PROGRESS = WM_APP + 11;
constexpr UINT WM_APP_UPLOAD_DONE = WM_APP + 12;
constexpr UINT WM_APP_DIRECT_OAUTH_DONE = WM_APP + 13;

constexpr int HOTKEY_PRIMARY_ID = 1;
constexpr int HOTKEY_SECONDARY_ID = 2;
constexpr int HOTKEY_INSTANT_SAVE_ID = 3;
constexpr int HOTKEY_INSTANT_UPLOAD_ID = 4;

constexpr int IDM_CAPTURE = 4001;
constexpr int IDM_CONNECT_GOOGLE = 4005;
constexpr int IDM_SETUP_SCRIPT = 4006;
constexpr int IDM_HISTORY = 4002;
constexpr int IDM_SETTINGS = 4003;
constexpr int IDM_AUTOSTART = 4007;
constexpr int IDM_EXIT = 4004;

struct DirectOAuthThreadCtx {
    HWND targetHwnd = nullptr;
    AppConfig config;
};

struct DirectOAuthDonePayload {
    bool success = false;
    AppConfig updatedConfig;
    std::string errorUtf8;
};

struct UploadDonePayload {
    bool success = false;
    DriveUploadResult result;
    AppConfig updatedConfig;
    std::string errorUtf8;
    int width = 0;
    int height = 0;
    UploadAction action = UploadAction::NormalLink;
};

std::wstring GetDefaultSaveDirectory() {
    wchar_t path[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_MYPICTURES, nullptr, SHGFP_TYPE_CURRENT, path))) {
        return std::wstring(path);
    }
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, SHGFP_TYPE_CURRENT, path))) {
        return std::wstring(path);
    }
    return L".";
}

} // namespace

const wchar_t* App::OwnerWindowClassName() {
    return kOwnerClassName;
}

App::~App() {
    Shutdown();
}

bool App::Initialize(HINSTANCE hInst) {
    hInst_ = hInst;
    LoadConfig(config_);
    RefreshAutoStartPathIfEnabled();
    ApplyProxySettings();

    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst_;
    wc.lpszClassName = kOwnerClassName;
    if (!RegisterClassExW(&wc)) {
        return false;
    }

    hwnd_ = CreateWindowExW(
        0,
        kOwnerClassName,
        L"OpenLightshot",
        WS_OVERLAPPED,
        0, 0, 0, 0,
        nullptr,
        nullptr,
        hInst_,
        this);
    if (!hwnd_) {
        return false;
    }

    trayIcon_ = LoadIconW(hInst_, MAKEINTRESOURCEW(IDI_APP_ICON));
    AddTrayIcon();
    RegisterHotkeys();
    return true;
}

int App::Run() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (settingsDlg_.IsOpen() && IsDialogMessageW(GetActiveWindow(), &msg)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

void App::Shutdown() {
    overlay_.Close();
    toast_.Close();
    settingsDlg_.Close();
    historyDlg_.Close();
    UnregisterHotkeys();
    RemoveTrayIcon();

    if (uploadThread_) {
        WaitForSingleObject(uploadThread_, 3000);
        CloseHandle(uploadThread_);
        uploadThread_ = nullptr;
    }
    if (directOAuthThread_) {
        WaitForSingleObject(directOAuthThread_, 2000);
        CloseHandle(directOAuthThread_);
        directOAuthThread_ = nullptr;
    }
    if (hwnd_) {
        HWND h = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(h);
    }
}

void App::ApplyProxySettings() {
    ProxyConfig p;
    p.mode = config_.proxyMode;
    p.host = config_.proxyHost;
    p.port = config_.proxyPort;
    p.useAuth = config_.proxyUseAuth;
    p.user = config_.proxyUser;
    p.pass = config_.proxyPass;
    HttpClient::SetProxyConfig(p);
}

void App::AddTrayIcon() {
    if (!hwnd_ || !trayIcon_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = trayIcon_;
    wcsncpy(nid.szTip, L"OpenLightshot — Ekran Görüntüsü & Google Drive", _countof(nid.szTip) - 1);
    trayAdded_ = (Shell_NotifyIconW(NIM_ADD, &nid) != FALSE);
}

void App::RemoveTrayIcon() {
    if (!hwnd_ || !trayAdded_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayIconId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    trayAdded_ = false;
}

void App::ShowTrayBalloon(const std::wstring& title, const std::wstring& text) {
    if (!hwnd_ || !trayAdded_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = NIIF_INFO;
    wcsncpy(nid.szInfoTitle, title.c_str(), _countof(nid.szInfoTitle) - 1);
    wcsncpy(nid.szInfo, text.c_str(), _countof(nid.szInfo) - 1);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void App::ShowTrayMenu() {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    const std::string& lang = config_.language;
    AppendMenuW(menu, MF_STRING, IDM_CAPTURE, LText(lang, L"Ekran Görüntüsü Al", L"Take a screenshot"));
    if (config_.IsConnected()) {
        std::wstring label;
        if (config_.driveAuthMode == "apps_script") {
            label = LText(lang, L"Google Drive: Apps Script (Bağlı)", L"Google Drive: Apps Script (Connected)");
        } else {
            label = L"Google Drive: " + (config_.accountEmail.empty()
                ? std::wstring(LText(lang, L"Bağlı", L"Connected"))
                : Utf8ToWide(config_.accountEmail));
        }
        AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, label.c_str());
    } else {
        AppendMenuW(menu, MF_STRING, IDM_CONNECT_GOOGLE,
            LText(lang, L"Google Hesabını Bağla (OAuth — Tarayıcı)", L"Connect Google Account (OAuth — Browser)"));
        AppendMenuW(menu, MF_STRING, IDM_SETUP_SCRIPT,
            LText(lang, L"Apps Script Köprüsü Kur (Console'suz)...", L"Setup Apps Script Bridge (No Console)..."));
    }
    AppendMenuW(menu, MF_STRING, IDM_HISTORY, LText(lang, L"Yükleme Geçmişi...", L"Upload History..."));
    AppendMenuW(menu, MF_STRING, IDM_SETTINGS, LText(lang, L"Seçenekler...", L"Options..."));
    UINT autoFlags = MF_STRING | (IsAutoStartEnabled() ? MF_CHECKED : MF_UNCHECKED);
    AppendMenuW(menu, autoFlags, IDM_AUTOSTART,
        LText(lang, L"Windows yeniden başladığında çalıştır", L"Run when Windows starts"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_EXIT, LText(lang, L"Çıkış", L"Exit"));
    SetMenuDefaultItem(menu, IDM_CAPTURE, FALSE);

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

void App::RegisterHotkeys() {
    UnregisterHotkeys();
    if (!hwnd_) return;

    if (config_.primaryHotkeyEnabled) {
        RegisterHotKey(hwnd_, HOTKEY_PRIMARY_ID, config_.hotkeyMods, config_.hotkeyVk);
    }

    bool primaryIsCtrlShiftS =
        config_.primaryHotkeyEnabled &&
        (config_.hotkeyVk == 'S' && config_.hotkeyMods == (MOD_CONTROL | MOD_SHIFT));
    if (config_.secondaryHotkeyEnabled && !primaryIsCtrlShiftS) {
        RegisterHotKey(hwnd_, HOTKEY_SECONDARY_ID, MOD_CONTROL | MOD_SHIFT, 'S');
    }

    if (config_.instantFullScreenEnabled) {
        RegisterHotKey(hwnd_, HOTKEY_INSTANT_SAVE_ID, config_.instantSaveMods, config_.instantSaveVk);
    }
    if (config_.instantUploadEnabled) {
        RegisterHotKey(hwnd_, HOTKEY_INSTANT_UPLOAD_ID, config_.instantUploadMods, config_.instantUploadVk);
    }
}

void App::UnregisterHotkeys() {
    if (!hwnd_) return;
    UnregisterHotKey(hwnd_, HOTKEY_PRIMARY_ID);
    UnregisterHotKey(hwnd_, HOTKEY_SECONDARY_ID);
    UnregisterHotKey(hwnd_, HOTKEY_INSTANT_SAVE_ID);
    UnregisterHotKey(hwnd_, HOTKEY_INSTANT_UPLOAD_ID);
}

void App::StartCapture() {
    if (overlay_.IsOpen()) return;
    OverlayCallbacks cb{};
    cb.userData = this;
    cb.onUploadPng = OnOverlayUploadPng;
    cb.onCopiedOrSaved = OnOverlayCopiedOrSaved;
    overlay_.Open(hInst_, hwnd_, config_, cb);
}

void App::InstantFullScreenSave() {
    CapturedScreen screen;
    if (!CaptureVirtualScreen(screen, config_.captureCursor)) return;

    RECT full{ 0, 0, screen.vw, screen.vh };
    std::vector<AnnotationItem> empty;
    auto bmp = RenderCroppedBitmap(screen, full, empty);
    if (!bmp) return;

    std::wstring dir = !config_.defaultSaveDir.empty()
        ? config_.defaultSaveDir
        : (!config_.lastSaveDir.empty() ? config_.lastSaveDir : GetDefaultSaveDirectory());
    EnsureDirectoryExistsW(dir);
    if (!dir.empty() && dir.back() != L'\\' && dir.back() != L'/') dir += L'\\';

    std::wstring fileName = Utf8ToWide(GenerateScreenshotFileName(config_.defaultFormat));
    std::wstring fullPath = dir + fileName;
    if (SaveBitmapToFile(bmp.get(), fullPath, config_.jpegQuality) && config_.showCopyNotification) {
        ShowTrayBalloon(
            L"OpenLightshot",
            std::wstring(LText(config_.language, L"Tam ekran kaydedildi: ", L"Fullscreen saved: ")) + fileName);
    }
}

void App::InstantFullScreenUpload() {
    CapturedScreen screen;
    if (!CaptureVirtualScreen(screen, config_.captureCursor)) return;

    RECT full{ 0, 0, screen.vw, screen.vh };
    std::vector<AnnotationItem> empty;
    auto bmp = RenderCroppedBitmap(screen, full, empty);
    if (!bmp) return;

    std::vector<uint8_t> pngBytes;
    if (!EncodePngToMemory(bmp.get(), pngBytes)) return;

    BeginUploadPng(
        pngBytes,
        static_cast<int>(bmp->GetWidth()),
        static_cast<int>(bmp->GetHeight()),
        config_.shareMode != "private",
        UploadAction::NormalLink);
}

void App::OnOverlayCopiedOrSaved(
    bool wasCopy,
    const std::wstring& savedPath,
    const RECT& selRect,
    uint32_t lastColor,
    int lastStrokeWidth,
    void* userData) {

    auto* self = static_cast<App*>(userData);
    if (!self) return;

    self->config_.lastColor = lastColor;
    self->config_.lastStrokeWidth = lastStrokeWidth;
    self->config_.lastSelLeft = selRect.left;
    self->config_.lastSelTop = selRect.top;
    self->config_.lastSelRight = selRect.right;
    self->config_.lastSelBottom = selRect.bottom;

    if (!savedPath.empty()) {
        size_t pos = savedPath.find_last_of(L"\\/");
        if (pos != std::wstring::npos) {
            self->config_.lastSaveDir = savedPath.substr(0, pos);
        }
    }
    SaveConfig(self->config_);

    if (self->config_.showCopyNotification) {
        if (wasCopy) {
            self->ShowTrayBalloon(
                L"OpenLightshot",
                LText(self->config_.language, L"Ekran görüntüsü panoya kopyalandı.", L"Screenshot copied to clipboard."));
        } else if (!savedPath.empty()) {
            size_t pos = savedPath.find_last_of(L"\\/");
            std::wstring fname = (pos != std::wstring::npos) ? savedPath.substr(pos + 1) : savedPath;
            self->ShowTrayBalloon(
                L"OpenLightshot",
                std::wstring(LText(self->config_.language, L"Kaydedildi: ", L"Saved: ")) + fname);
        }
    }
}

void App::OnOverlayUploadPng(
    const std::vector<uint8_t>& pngBytes,
    int width,
    int height,
    bool sharePublic,
    UploadAction action,
    const RECT& selRect,
    uint32_t lastColor,
    int lastStrokeWidth,
    void* userData) {

    auto* self = static_cast<App*>(userData);
    if (!self) return;

    self->config_.lastColor = lastColor;
    self->config_.lastStrokeWidth = lastStrokeWidth;
    self->config_.lastSelLeft = selRect.left;
    self->config_.lastSelTop = selRect.top;
    self->config_.lastSelRight = selRect.right;
    self->config_.lastSelBottom = selRect.bottom;
    SaveConfig(self->config_);

    self->BeginUploadPng(pngBytes, width, height, sharePublic, action);
}

void App::BeginUploadPng(
    const std::vector<uint8_t>& pngBytes,
    int width,
    int height,
    bool sharePublic,
    UploadAction action) {

    if (pngBytes.empty()) return;

    if (!config_.IsConnected()) {
        pendingPng_ = pngBytes;
        pendingW_ = width;
        pendingH_ = height;
        pendingSharePublic_ = sharePublic;
        pendingAction_ = action;
        if (config_.HasOAuthClient()) {
            StartDirectBrowserOAuth();
            return;
        }
        int ans = MessageBoxW(
            hwnd_,
            LText(config_.language,
                L"Google Drive hesabınız henüz bağlı değil.\n\n"
                L"Seçenekler -> Google Drive sekmesinden OAuth Client ID / JSON yükleyip 'Google Hesabını Bağla'ya bastığınızda varsayılan tarayıcınız açılır ve ekran görüntünüz otomatik yüklenir.\n\n"
                L"Google Drive ayarları açılsın mı?",
                L"Your Google Drive account is not connected yet.\n\n"
                L"Configure OAuth Client ID / JSON in Google Drive settings, then your default browser will open for sign-in and upload automatically.\n\n"
                L"Open Google Drive settings now?"),
            L"OpenLightshot — Google Drive",
            MB_YESNO | MB_ICONINFORMATION);
        if (ans == IDYES) {
            OpenSettings(1);
        } else {
            pendingPng_.clear();
        }
        return;
    }

    if (uploadRunning_) {
        toast_.ShowError(
            hInst_, hwnd_,
            config_.language == "en" ? "An upload is already in progress, please wait." : "Devam eden bir yükleme zaten var, lütfen bekleyin.",
            nullptr, nullptr, config_.language);
        return;
    }

    toast_.ShowProgress(
        hInst_, hwnd_,
        config_.language == "en" ? "Uploading to Google Drive..." : "Google Drive'a yükleniyor...",
        config_.language);

    auto* ctx = new UploadThreadCtx();
    ctx->targetHwnd = hwnd_;
    ctx->config = config_;
    ctx->config.shareMode = sharePublic ? "public" : "private";
    ctx->pngBytes = pngBytes;
    ctx->fileName = GenerateScreenshotFileName("png");
    ctx->width = width;
    ctx->height = height;
    ctx->action = action;

    uploadRunning_ = true;
    uploadThread_ = StartWorkerThread(UploadWorkerProc, ctx);
    if (!uploadThread_) {
        delete ctx;
        uploadRunning_ = false;
        toast_.ShowError(hInst_, hwnd_, "Yükleme iş parçacığı başlatılamadı.", OnToastOpenSettings, this, config_.language);
    }
}

void App::UploadProgressBridge(const std::string& statusUtf8, void* userData) {
    HWND target = static_cast<HWND>(userData);
    if (target && IsWindow(target)) {
        auto* s = new std::string(statusUtf8);
        PostMessageW(target, WM_APP_UPLOAD_PROGRESS, 0, reinterpret_cast<LPARAM>(s));
    }
}

unsigned __stdcall App::UploadWorkerProc(void* param) {
    auto* ctx = static_cast<UploadThreadCtx*>(param);
    auto* done = new UploadDonePayload();
    done->updatedConfig = ctx->config;
    done->width = ctx->width;
    done->height = ctx->height;
    done->action = ctx->action;

    done->success = UploadScreenshotAndCreatePublicLink(
        done->updatedConfig,
        ctx->pngBytes,
        ctx->fileName,
        UploadProgressBridge,
        ctx->targetHwnd,
        done->result,
        done->errorUtf8);

    HWND target = ctx->targetHwnd;
    delete ctx;
    if (target && IsWindow(target)) {
        PostMessageW(target, WM_APP_UPLOAD_DONE, 0, reinterpret_cast<LPARAM>(done));
    } else {
        delete done;
    }
    return 0;
}

void App::OpenSettings(int initialTab) {
    settingsDlg_.Open(hInst_, hwnd_, config_, OnSettingsSaved, this, initialTab);
}

unsigned __stdcall App::DirectOAuthWorkerProc(void* param) {
    auto* ctx = static_cast<DirectOAuthThreadCtx*>(param);
    auto* res = new DirectOAuthDonePayload();
    res->updatedConfig = ctx->config;
    res->success = StartGoogleOAuthFlow(
        res->updatedConfig,
        nullptr,
        UploadProgressBridge,
        ctx->targetHwnd,
        res->errorUtf8);
    HWND target = ctx->targetHwnd;
    delete ctx;
    if (target && IsWindow(target)) {
        PostMessageW(target, WM_APP_DIRECT_OAUTH_DONE, 0, reinterpret_cast<LPARAM>(res));
    } else {
        delete res;
    }
    return 0;
}

void App::StartDirectBrowserOAuth() {
    if (!config_.HasOAuthClient()) {
        OpenSettings(1);
        return;
    }
    if (directOAuthRunning_) return;

    toast_.ShowProgress(
        hInst_, hwnd_,
        config_.language == "en"
            ? "Opening default browser for Google sign-in..."
            : "Google oturumu için varsayılan tarayıcı açılıyor...",
        config_.language);

    auto* ctx = new DirectOAuthThreadCtx();
    ctx->targetHwnd = hwnd_;
    ctx->config = config_;
    directOAuthRunning_ = true;
    directOAuthThread_ = StartWorkerThread(DirectOAuthWorkerProc, ctx);
    if (!directOAuthThread_) {
        delete ctx;
        directOAuthRunning_ = false;
        toast_.ShowError(hInst_, hwnd_, "OAuth iş parçacığı başlatılamadı.", OnToastOpenSettings, this, config_.language);
    }
}

void App::OpenHistory() {
    historyDlg_.Open(hInst_, hwnd_, config_.language);
}

void App::OnSettingsSaved(const AppConfig& newConfig, void* userData) {
    auto* self = static_cast<App*>(userData);
    if (!self) return;
    self->config_ = newConfig;
    self->ApplyProxySettings();
    self->RegisterHotkeys();

    if (!self->pendingPng_.empty() && self->config_.IsConnected()) {
        std::vector<uint8_t> queued = std::move(self->pendingPng_);
        int w = self->pendingW_;
        int h = self->pendingH_;
        bool pub = self->pendingSharePublic_;
        UploadAction act = self->pendingAction_;
        self->pendingPng_.clear();
        self->pendingW_ = 0;
        self->pendingH_ = 0;
        self->BeginUploadPng(queued, w, h, pub, act);
    }
}

void App::OnToastOpenSettings(void* userData) {
    auto* self = static_cast<App*>(userData);
    if (self) self->OpenSettings();
}

LRESULT CALLBACK App::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    App* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<App*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMessage(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT App::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (taskbarCreatedMsg_ != 0 && msg == taskbarCreatedMsg_) {
        AddTrayIcon();
        return 0;
    }

    switch (msg) {
    case WM_HOTKEY:
        if (wParam == HOTKEY_PRIMARY_ID || wParam == HOTKEY_SECONDARY_ID) {
            StartCapture();
        } else if (wParam == HOTKEY_INSTANT_SAVE_ID) {
            InstantFullScreenSave();
        } else if (wParam == HOTKEY_INSTANT_UPLOAD_ID) {
            InstantFullScreenUpload();
        }
        return 0;

    case WM_APP_ACTIVATE_CAPTURE:
        StartCapture();
        return 0;

    case WM_APP_TRAY:
        if (LOWORD(lParam) == WM_LBUTTONUP || LOWORD(lParam) == WM_LBUTTONDBLCLK) {
            StartCapture();
        } else if (LOWORD(lParam) == WM_RBUTTONUP || LOWORD(lParam) == WM_CONTEXTMENU) {
            ShowTrayMenu();
        }
        return 0;

    case WM_APP_UPLOAD_PROGRESS: {
        auto* s = reinterpret_cast<std::string*>(lParam);
        if (s) {
            toast_.UpdateProgress(*s);
            delete s;
        }
        return 0;
    }

    case WM_APP_UPLOAD_DONE: {
        auto* payload = reinterpret_cast<UploadDonePayload*>(lParam);
        if (uploadThread_) {
            WaitForSingleObject(uploadThread_, 1000);
            CloseHandle(uploadThread_);
            uploadThread_ = nullptr;
        }
        uploadRunning_ = false;

        if (payload) {
            if (payload->success) {
                // Keep user's configured default shareMode; preserve refreshed tokens & folder cache
                std::string configuredShareMode = config_.shareMode;
                config_ = payload->updatedConfig;
                config_.shareMode = configuredShareMode;
                SaveConfig(config_);

                HistoryEntry he;
                he.id = payload->result.fileId;
                he.fileName = payload->result.fileName;
                he.url = payload->result.publicUrl;
                he.timestampIso = CurrentTimestampIso();
                he.shareMode = payload->result.isPublic ? "public" : "private";
                he.width = payload->width;
                he.height = payload->height;
                AppendHistoryEntry(he);

                if (payload->action == UploadAction::GoogleLens) {
                    std::string directImg = "https://lh3.googleusercontent.com/d/" + payload->result.fileId;
                    std::string lensUrl = "https://lens.google.com/uploadbyurl?url=" + UrlEncode(directImg);
                    ShellExecuteW(nullptr, L"open", Utf8ToWide(lensUrl).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    toast_.Close();
                } else if (payload->action != UploadAction::NormalLink) {
                    std::string encUrl = UrlEncode(payload->result.publicUrl);
                    std::string shareUrl;
                    switch (payload->action) {
                    case UploadAction::ShareTwitter:
                        shareUrl = "https://twitter.com/intent/tweet?url=" + encUrl;
                        break;
                    case UploadAction::ShareWhatsApp:
                        shareUrl = "https://wa.me/?text=" + encUrl;
                        break;
                    case UploadAction::ShareTelegram:
                        shareUrl = "https://t.me/share/url?url=" + encUrl;
                        break;
                    case UploadAction::ShareFacebook:
                        shareUrl = "https://www.facebook.com/sharer/sharer.php?u=" + encUrl;
                        break;
                    case UploadAction::ShareEmail:
                        shareUrl = "mailto:?subject=OpenLightshot&body=" + encUrl;
                        break;
                    default:
                        break;
                    }
                    if (!shareUrl.empty()) {
                        ShellExecuteW(nullptr, L"open", Utf8ToWide(shareUrl).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    }
                    if (config_.autoCopyLink) {
                        SetClipboardTextUtf8(hwnd_, payload->result.publicUrl);
                    }
                    toast_.ShowSuccess(hInst_, hwnd_, payload->result.publicUrl, config_.autoCopyLink, payload->result.isPublic, config_.language);
                } else {
                    if (config_.autoCopyLink) {
                        SetClipboardTextUtf8(hwnd_, payload->result.publicUrl);
                    }
                    if (config_.openBrowserAfterUpload) {
                        ShellExecuteW(nullptr, L"open", Utf8ToWide(payload->result.publicUrl).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    }
                    if (config_.autoCopyLink && config_.autoCloseUploadWindow) {
                        toast_.Close();
                        if (config_.showCopyNotification) {
                            ShowTrayBalloon(
                                L"OpenLightshot",
                                LText(config_.language, L"Bağlantı panoya kopyalandı.", L"Link copied to clipboard."));
                        }
                    } else {
                        toast_.ShowSuccess(hInst_, hwnd_, payload->result.publicUrl, config_.autoCopyLink, payload->result.isPublic, config_.language);
                    }
                }
            } else {
                toast_.ShowError(hInst_, hwnd_, payload->errorUtf8, OnToastOpenSettings, this, config_.language);
            }
            delete payload;
        }
        return 0;
    }

    case WM_APP_DIRECT_OAUTH_DONE: {
        auto* payload = reinterpret_cast<DirectOAuthDonePayload*>(lParam);
        if (directOAuthThread_) {
            WaitForSingleObject(directOAuthThread_, 1000);
            CloseHandle(directOAuthThread_);
            directOAuthThread_ = nullptr;
        }
        directOAuthRunning_ = false;
        if (payload) {
            if (payload->success) {
                config_ = payload->updatedConfig;
                SaveConfig(config_);
                if (!pendingPng_.empty()) {
                    std::vector<uint8_t> queued = std::move(pendingPng_);
                    int w = pendingW_;
                    int h = pendingH_;
                    bool pub = pendingSharePublic_;
                    UploadAction act = pendingAction_;
                    pendingPng_.clear();
                    pendingW_ = 0;
                    pendingH_ = 0;
                    BeginUploadPng(queued, w, h, pub, act);
                } else {
                    toast_.Close();
                    ShowTrayBalloon(
                        L"OpenLightshot",
                        LText(config_.language, L"Google Drive hesabı bağlandı!", L"Google Drive account connected!"));
                }
            } else {
                pendingPng_.clear();
                toast_.ShowError(hInst_, hwnd_, payload->errorUtf8, OnToastOpenSettings, this, config_.language);
            }
            delete payload;
        }
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDM_CAPTURE) { StartCapture(); return 0; }
        if (id == IDM_CONNECT_GOOGLE) { StartDirectBrowserOAuth(); return 0; }
        if (id == IDM_SETUP_SCRIPT) { OpenSettings(1); return 0; }
        if (id == IDM_HISTORY) { OpenHistory(); return 0; }
        if (id == IDM_SETTINGS) { OpenSettings(0); return 0; }
        if (id == IDM_AUTOSTART) {
            bool wantEnable = !IsAutoStartEnabled();
            if (SetAutoStartEnabled(wantEnable)) {
                ShowTrayBalloon(
                    L"OpenLightshot",
                    wantEnable
                        ? LText(config_.language, L"Windows yeniden başladığında otomatik çalışacak.", L"Will start automatically with Windows.")
                        : LText(config_.language, L"Windows başlangıcında otomatik çalışma kapatıldı.", L"Automatic start with Windows disabled."));
            } else {
                ShowTrayBalloon(
                    L"OpenLightshot",
                    LText(config_.language, L"Başlangıç ayarı kayıt defterine yazılamadı.", L"Could not update Windows startup setting."));
            }
            return 0;
        }
        if (id == IDM_EXIT) {
            PostQuitMessage(0);
            return 0;
        }
        break;
    }

    case WM_DESTROY:
        hwnd_ = nullptr;
        return 0;
    }

    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace ols
