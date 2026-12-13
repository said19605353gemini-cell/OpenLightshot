#include "upload_toast.h"
#include "crypto_util.h"
#include "i18n.h"
#include "win7_compat.h"
#include <commctrl.h>
#include <shellapi.h>

#ifndef PBM_SETMARQUEE
#define PBM_SETMARQUEE (WM_USER + 10)
#endif
#ifndef PBS_MARQUEE
#define PBS_MARQUEE 0x08
#endif

namespace ols {

namespace {
constexpr wchar_t kToastClassName[] = L"OpenLightshotUploadToastWnd";
constexpr int IDC_TOAST_COPY = 1001;
constexpr int IDC_TOAST_OPEN = 1002;
constexpr int IDC_TOAST_SETTINGS = 1003;
constexpr int IDC_TOAST_CLOSE = 1004;
constexpr UINT_PTR kToastAutoCloseTimer = 1;
} // namespace

UploadToast::~UploadToast() {
    Close();
}

void UploadToast::Close() {
    if (hwnd_) {
        KillTimer(hwnd_, kToastAutoCloseTimer);
        HWND h = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(h);
    }
    if (fontTitle_) { DeleteObject(fontTitle_); fontTitle_ = nullptr; }
    if (fontBody_) { DeleteObject(fontBody_); fontBody_ = nullptr; }
    lblTitle_ = lblStatus_ = progressBar_ = editUrl_ = nullptr;
    btnCopy_ = btnOpen_ = btnSettings_ = btnClose_ = nullptr;
}

void UploadToast::EnsureCreated(HINSTANCE hInst, HWND ownerHwnd) {
    ownerHwnd_ = ownerHwnd;
    if (hwnd_) {
        KillTimer(hwnd_, kToastAutoCloseTimer);
        return;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kToastClassName;
    RegisterClassExW(&wc);

    dpi_ = GetSystemDpiCompat();
    int w = ScaleDpi(380, dpi_);
    int h = ScaleDpi(136, dpi_);

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int x = wa.right - w - ScaleDpi(14, dpi_);
    int y = wa.bottom - h - ScaleDpi(14, dpi_);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kToastClassName,
        L"OpenLightshot",
        WS_POPUP | WS_BORDER,
        x, y, w, h,
        ownerHwnd,
        nullptr,
        hInst,
        this);

    if (!hwnd_) return;

    fontTitle_ = CreateUiFont(dpi_, 10, true);
    fontBody_ = CreateUiFont(dpi_, 9, false);

    lblTitle_ = CreateWindowExW(0, L"STATIC", L"OpenLightshot — Google Drive",
        WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd_, nullptr, hInst, nullptr);
    lblStatus_ = CreateWindowExW(0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, hwnd_, nullptr, hInst, nullptr);
    progressBar_ = CreateWindowExW(0, PROGRESS_CLASSW, L"",
        WS_CHILD | PBS_MARQUEE, 0, 0, 0, 0, hwnd_, nullptr, hInst, nullptr);
    editUrl_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | ES_AUTOHSCROLL | ES_READONLY, 0, 0, 0, 0, hwnd_, nullptr, hInst, nullptr);
    btnCopy_ = CreateWindowExW(0, L"BUTTON", L"Kopyala",
        WS_CHILD | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_TOAST_COPY)), hInst, nullptr);
    btnOpen_ = CreateWindowExW(0, L"BUTTON", L"Aç",
        WS_CHILD | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_TOAST_OPEN)), hInst, nullptr);
    btnSettings_ = CreateWindowExW(0, L"BUTTON", L"Ayarlar",
        WS_CHILD | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_TOAST_SETTINGS)), hInst, nullptr);
    btnClose_ = CreateWindowExW(0, L"BUTTON", L"Kapat",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_TOAST_CLOSE)), hInst, nullptr);

    SendMessageW(lblTitle_, WM_SETFONT, reinterpret_cast<WPARAM>(fontTitle_), TRUE);
    HWND bodyCtrls[] = { lblStatus_, editUrl_, btnCopy_, btnOpen_, btnSettings_, btnClose_ };
    for (HWND c : bodyCtrls) {
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(fontBody_), TRUE);
    }
    SendMessageW(progressBar_, PBM_SETMARQUEE, TRUE, 30);

    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
}

void UploadToast::LayoutControls(bool showProgress, bool showUrl, bool showSettingsBtn) {
    if (!hwnd_) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int w = rc.right - rc.left;
    int pad = ScaleDpi(12, dpi_);
    int innerW = w - pad * 2;

    MoveWindow(lblTitle_, pad, pad, innerW, ScaleDpi(20, dpi_), TRUE);
    MoveWindow(lblStatus_, pad, ScaleDpi(36, dpi_), innerW, ScaleDpi(32, dpi_), TRUE);

    ShowWindow(progressBar_, showProgress ? SW_SHOW : SW_HIDE);
    if (showProgress) {
        MoveWindow(progressBar_, pad, ScaleDpi(72, dpi_), innerW, ScaleDpi(16, dpi_), TRUE);
    }

    ShowWindow(editUrl_, showUrl ? SW_SHOW : SW_HIDE);
    if (showUrl) {
        MoveWindow(editUrl_, pad, ScaleDpi(68, dpi_), innerW, ScaleDpi(24, dpi_), TRUE);
    }

    int btnW = ScaleDpi(76, dpi_);
    int btnH = ScaleDpi(26, dpi_);
    int btnY = rc.bottom - pad - btnH;
    int closeX = w - pad - btnW;
    MoveWindow(btnClose_, closeX, btnY, btnW, btnH, TRUE);

    ShowWindow(btnOpen_, showUrl ? SW_SHOW : SW_HIDE);
    ShowWindow(btnCopy_, showUrl ? SW_SHOW : SW_HIDE);
    ShowWindow(btnSettings_, showSettingsBtn ? SW_SHOW : SW_HIDE);

    if (showUrl) {
        MoveWindow(btnOpen_, closeX - btnW - ScaleDpi(6, dpi_), btnY, btnW, btnH, TRUE);
        MoveWindow(btnCopy_, closeX - (btnW + ScaleDpi(6, dpi_)) * 2, btnY, btnW, btnH, TRUE);
    } else if (showSettingsBtn) {
        MoveWindow(btnSettings_, closeX - btnW - ScaleDpi(6, dpi_), btnY, btnW, btnH, TRUE);
    }
}

void UploadToast::ShowProgress(HINSTANCE hInst, HWND ownerHwnd, const std::string& statusUtf8, const std::string& lang) {
    currentUrl_.clear();
    onOpenSettings_ = nullptr;
    EnsureCreated(hInst, ownerHwnd);
    if (!hwnd_) return;
    SetWindowTextW(btnCopy_, LText(lang, L"Kopyala", L"Copy"));
    SetWindowTextW(btnOpen_, LText(lang, L"Aç", L"Open"));
    SetWindowTextW(btnSettings_, LText(lang, L"Ayarlar", L"Settings"));
    SetWindowTextW(btnClose_, LText(lang, L"Kapat", L"Close"));
    SetWindowTextW(lblTitle_, L"OpenLightshot — Google Drive");
    SetWindowTextW(lblStatus_, Utf8ToWide(statusUtf8).c_str());
    LayoutControls(true, false, false);
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
}

void UploadToast::UpdateProgress(const std::string& statusUtf8) {
    if (!hwnd_ || !lblStatus_) return;
    SetWindowTextW(lblStatus_, Utf8ToWide(statusUtf8).c_str());
}

void UploadToast::ShowSuccess(HINSTANCE hInst, HWND ownerHwnd, const std::string& urlUtf8, bool autoCopied, bool isPublic, const std::string& lang) {
    currentUrl_ = urlUtf8;
    onOpenSettings_ = nullptr;
    EnsureCreated(hInst, ownerHwnd);
    if (!hwnd_) return;

    SetWindowTextW(btnCopy_, LText(lang, L"Kopyala", L"Copy"));
    SetWindowTextW(btnOpen_, LText(lang, L"Aç", L"Open"));
    SetWindowTextW(btnClose_, LText(lang, L"Kapat", L"Close"));
    SetWindowTextW(lblTitle_, isPublic
        ? LText(lang, L"OpenLightshot — Kilitsiz (Herkese Açık) Link", L"OpenLightshot — Unlocked (Public) Link")
        : LText(lang, L"OpenLightshot — Kilitli (Özel) Link", L"OpenLightshot — Locked (Private) Link"));
    if (isPublic) {
        SetWindowTextW(lblStatus_, autoCopied
            ? LText(lang, L"Kilitsiz (herkese açık) Drive linki oluşturuldu ve panoya kopyalandı:", L"Public Drive link created and copied to clipboard:")
            : LText(lang, L"Kilitsiz (herkese açık) Drive linki oluşturuldu:", L"Public Drive link created:"));
    } else {
        SetWindowTextW(lblStatus_, autoCopied
            ? LText(lang, L"Kilitli (özel) Drive linki oluşturuldu ve panoya kopyalandı:", L"Private Drive link created and copied to clipboard:")
            : LText(lang, L"Kilitli (özel) Drive linki oluşturuldu:", L"Private Drive link created:"));
    }
    SetWindowTextW(editUrl_, Utf8ToWide(urlUtf8).c_str());
    LayoutControls(false, true, false);
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    SetTimer(hwnd_, kToastAutoCloseTimer, 18000, nullptr);
}

void UploadToast::ShowError(HINSTANCE hInst, HWND ownerHwnd, const std::string& errorUtf8, void(*onOpenSettings)(void*), void* userData, const std::string& lang) {
    currentUrl_.clear();
    onOpenSettings_ = onOpenSettings;
    settingsUserData_ = userData;
    EnsureCreated(hInst, ownerHwnd);
    if (!hwnd_) return;

    SetWindowTextW(btnSettings_, LText(lang, L"Ayarlar", L"Settings"));
    SetWindowTextW(btnClose_, LText(lang, L"Kapat", L"Close"));
    SetWindowTextW(lblTitle_, LText(lang, L"OpenLightshot — Yükleme Hatası", L"OpenLightshot — Upload Error"));
    SetWindowTextW(lblStatus_, Utf8ToWide(errorUtf8).c_str());
    LayoutControls(false, false, onOpenSettings != nullptr);
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
}

LRESULT CALLBACK UploadToast::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    UploadToast* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<UploadToast*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<UploadToast*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMessage(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT UploadToast::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CTLCOLORSTATIC: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        SetBkMode(hdc, TRANSPARENT);
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
    }
    case WM_TIMER:
        if (wParam == kToastAutoCloseTimer) {
            Close();
        }
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        KillTimer(hwnd_, kToastAutoCloseTimer);
        if (id == IDC_TOAST_COPY) {
            if (!currentUrl_.empty()) {
                SetClipboardTextUtf8(hwnd_, currentUrl_);
                SetWindowTextW(lblStatus_, L"Link panoya kopyalandı!");
            }
            return 0;
        }
        if (id == IDC_TOAST_OPEN) {
            if (!currentUrl_.empty()) {
                ShellExecuteW(nullptr, L"open", Utf8ToWide(currentUrl_).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            return 0;
        }
        if (id == IDC_TOAST_SETTINGS) {
            auto cb = onOpenSettings_;
            void* ud = settingsUserData_;
            Close();
            if (cb) cb(ud);
            return 0;
        }
        if (id == IDC_TOAST_CLOSE) {
            Close();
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
