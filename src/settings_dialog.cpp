#include "settings_dialog.h"
#include "apps_script_template.h"
#include "crypto_util.h"
#include "gdrive.h"
#include "i18n.h"
#include "resource.h"
#include "win7_compat.h"
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace ols {

namespace {

constexpr wchar_t kSettingsClassName[] = L"OpenLightshotSettingsWnd";

constexpr int IDC_SET_TAB = 2000;
constexpr int IDC_SET_CLIENT_ID = 2001;
constexpr int IDC_SET_CLIENT_SECRET = 2002;
constexpr int IDC_SET_IMPORT_JSON = 2003;
constexpr int IDC_SET_GUIDE = 2004;
constexpr int IDC_SET_CONNECT = 2005;
constexpr int IDC_SET_DISCONNECT = 2006;
constexpr int IDC_SET_FOLDER = 2007;
constexpr int IDC_SET_LINK_MODE = 2008;
constexpr int IDC_SET_AUTOCOPY = 2009;
constexpr int IDC_SET_OPENBROWSER = 2010;
constexpr int IDC_SET_HOTKEY = 2011;
constexpr int IDC_SET_SECOND_HOTKEY = 2012;
constexpr int IDC_SET_AUTOSTART = 2013;
constexpr int IDC_SET_SAVE = 2014;
constexpr int IDC_SET_CANCEL = 2015;
constexpr int IDC_SET_SHARE_MODE = 2016;
constexpr int IDC_SET_AUTOCLOSE = 2017;
constexpr int IDC_SET_COPY_NOTIF = 2018;
constexpr int IDC_SET_REMEMBER_SEL = 2019;
constexpr int IDC_SET_CAPTURE_CURSOR = 2020;
constexpr int IDC_SET_LANG = 2021;
constexpr int IDC_SET_PRIMARY_HK_CHK = 2022;
constexpr int IDC_SET_INSTANT_FULL = 2023;
constexpr int IDC_SET_INSTANT_UPLOAD = 2024;
constexpr int IDC_SET_FORMAT = 2025;
constexpr int IDC_SET_QUALITY = 2026;
constexpr int IDC_SET_DEFAULT_DIR = 2027;
constexpr int IDC_SET_BROWSE_DIR = 2028;
constexpr int IDC_SET_PROXY_NONE = 2029;
constexpr int IDC_SET_PROXY_SYSTEM = 2030;
constexpr int IDC_SET_PROXY_MANUAL = 2031;
constexpr int IDC_SET_PROXY_HOST = 2032;
constexpr int IDC_SET_PROXY_PORT = 2033;
constexpr int IDC_SET_PROXY_AUTH = 2034;
constexpr int IDC_SET_PROXY_USER = 2035;
constexpr int IDC_SET_PROXY_PASS = 2036;
constexpr int IDC_SET_MODE_OAUTH = 2037;
constexpr int IDC_SET_MODE_SCRIPT = 2038;
constexpr int IDC_SET_SCRIPT_URL = 2039;
constexpr int IDC_SET_SCRIPT_TOKEN = 2040;
constexpr int IDC_SET_COPY_SCRIPT = 2041;
constexpr int IDC_SET_OPEN_SCRIPT = 2042;
constexpr int IDC_SET_TEST_SCRIPT = 2043;

constexpr UINT WM_APP_OAUTH_STATUS = WM_APP + 50;
constexpr UINT WM_APP_OAUTH_FINISHED = WM_APP + 51;
constexpr UINT WM_APP_SCRIPT_TEST_DONE = WM_APP + 52;

struct ScriptTestPayload {
    bool ok = false;
    std::string errorUtf8;
};

struct ScriptTestCtx {
    HWND targetHwnd = nullptr;
    std::string url;
};

static unsigned __stdcall ScriptTestWorkerProc(void* param) {
    auto* ctx = static_cast<ScriptTestCtx*>(param);
    auto* res = new ScriptTestPayload();
    res->ok = ols::TestAppsScriptBridge(ctx->url, res->errorUtf8);
    HWND target = ctx->targetHwnd;
    delete ctx;
    if (target && IsWindow(target)) {
        PostMessageW(target, WM_APP_SCRIPT_TEST_DONE, 0, reinterpret_cast<LPARAM>(res));
    } else {
        delete res;
    }
    return 0;
}

struct OAuthFinishedPayload {
    bool success = false;
    AppConfig updatedConfig;
    std::string errorUtf8;
};

std::wstring GetWindowTextStr(HWND h) {
    int len = GetWindowTextLengthW(h);
    if (len <= 0) return std::wstring();
    std::wstring s(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(h, &s[0], len + 1);
    s.resize(static_cast<size_t>(len));
    return s;
}

std::wstring FormatHotkeyW(uint32_t mods, uint32_t vk) {
    std::wstring s;
    if (mods & MOD_CONTROL) s += L"Ctrl + ";
    if (mods & MOD_SHIFT)   s += L"Shift + ";
    if (mods & MOD_ALT)     s += L"Alt + ";

    if (vk == VK_SNAPSHOT) {
        s += L"Prnt Scrn";
    } else if (vk >= VK_F1 && vk <= VK_F24) {
        wchar_t buf[16];
        swprintf(buf, 16, L"F%u", static_cast<unsigned>(vk - VK_F1 + 1));
        s += buf;
    } else if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) {
        s.push_back(static_cast<wchar_t>(vk));
    } else if (vk == VK_SPACE) {
        s += L"Space";
    } else if (vk == VK_RETURN) {
        s += L"Enter";
    } else if (vk == VK_INSERT) {
        s += L"Insert";
    } else if (vk == VK_DELETE) {
        s += L"Delete";
    } else if (vk == VK_HOME) {
        s += L"Home";
    } else if (vk == VK_END) {
        s += L"End";
    } else if (vk == VK_PRIOR) {
        s += L"PgUp";
    } else if (vk == VK_NEXT) {
        s += L"PgDn";
    } else {
        UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
        wchar_t nameBuf[64] = {};
        if (sc && GetKeyNameTextW(static_cast<LONG>(sc << 16), nameBuf, 64) > 0) {
            s += nameBuf;
        } else {
            wchar_t hexBuf[16];
            swprintf(hexBuf, 16, L"0x%02X", static_cast<unsigned>(vk));
            s += hexBuf;
        }
    }
    return s;
}

SettingsDialog* g_hotkeyDlg = nullptr;

} // namespace

SettingsDialog::~SettingsDialog() {
    Close();
}

void SettingsDialog::Open(
    HINSTANCE hInst,
    HWND ownerHwnd,
    const AppConfig& config,
    void(*onSaved)(const AppConfig&, void*),
    void* userData,
    int initialTab) {

    if (hwnd_) {
        if (initialTab >= 0 && initialTab < 5 && tabCtrl_) {
            TabCtrl_SetCurSel(tabCtrl_, initialTab);
            SwitchTab(initialTab);
        }
        SetForegroundWindow(hwnd_);
        return;
    }

    hInst_ = hInst;
    ownerHwnd_ = ownerHwnd;
    workingCfg_ = config;
    onSaved_ = onSaved;
    userData_ = userData;
    activeTab_ = (initialTab >= 0 && initialTab < 5) ? initialTab : 0;
    for (int i = 0; i < 5; ++i) tabCtrls_[i].clear();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst_;
    wc.hIcon = LoadIconW(hInst_, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kSettingsClassName;
    RegisterClassExW(&wc);

    dpi_ = GetSystemDpiCompat();
    int w = ScaleDpi(540, dpi_);
    int h = ScaleDpi(465, dpi_);

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int x = (wa.left + wa.right - w) / 2;
    int y = (wa.top + wa.bottom - h) / 2;

    hwnd_ = CreateWindowExW(
        0,
        kSettingsClassName,
        LText(workingCfg_.language, L"Ayarlar", L"Settings"),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
        x, y, w, h,
        ownerHwnd,
        nullptr,
        hInst_,
        this);

    if (hwnd_) {
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
    }
}

void SettingsDialog::Close() {
    CancelOAuthIfRunning();
    if (scriptTestThread_) {
        WaitForSingleObject(scriptTestThread_, 2000);
        CloseHandle(scriptTestThread_);
        scriptTestThread_ = nullptr;
    }
    if (hwnd_) {
        HWND h = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(h);
    }
    if (font_) { DeleteObject(font_); font_ = nullptr; }
    if (fontBold_) { DeleteObject(fontBold_); fontBold_ = nullptr; }
    for (int i = 0; i < 5; ++i) tabCtrls_[i].clear();
    oauthCtrls_.clear();
    scriptCtrls_.clear();
}

void SettingsDialog::CancelOAuthIfRunning() {
    if (oauthCancelEvent_) {
        SetEvent(oauthCancelEvent_);
    }
    if (oauthThread_) {
        WaitForSingleObject(oauthThread_, 2000);
        CloseHandle(oauthThread_);
        oauthThread_ = nullptr;
    }
    if (oauthCancelEvent_) {
        CloseHandle(oauthCancelEvent_);
        oauthCancelEvent_ = nullptr;
    }
    oauthRunning_ = false;
}

void SettingsDialog::CreateControls() {
    dpi_ = GetWindowDpiCompat(hwnd_);
    font_ = CreateUiFont(dpi_, 9, false);
    fontBold_ = CreateUiFont(dpi_, 9, true);

    const std::string& lang = workingCfg_.language;
    auto S = [&](int v) { return ScaleDpi(v, dpi_); };
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    int m = S(12);
    int btnW = S(88);
    int btnH = S(28);
    int tabH = ch - m * 3 - btnH;

    tabCtrl_ = CreateWindowExW(
        0, WC_TABCONTROLW, L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP,
        m, m, cw - m * 2, tabH,
        hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SET_TAB)), hInst_, nullptr);
    SendMessageW(tabCtrl_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);

    const wchar_t* tabTitles[5] = {
        LText(lang, L"Genel", L"General"),
        L"Google Drive",
        LText(lang, L"Klavye Kısayolları", L"Hotkeys"),
        LText(lang, L"Dosya Türü", L"Formats"),
        LText(lang, L"Vekil Sunucu", L"Proxy")
    };
    for (int i = 0; i < 5; ++i) {
        TCITEMW ti{};
        ti.mask = TCIF_TEXT;
        ti.pszText = const_cast<LPWSTR>(tabTitles[i]);
        TabCtrl_InsertItem(tabCtrl_, i, &ti);
    }

    RECT pageRc{ m, m, cw - m, m + tabH };
    TabCtrl_AdjustRect(tabCtrl_, FALSE, &pageRc);
    int px = pageRc.left + S(14);
    int py = pageRc.top + S(14);
    int pw = (pageRc.right - pageRc.left) - S(28);

    auto mkCtrl = [&](int tabIdx, const wchar_t* cls, const wchar_t* txt, DWORD style, DWORD exStyle,
                      int x, int y, int w, int h, int id, bool bold = false) -> HWND {
        HWND c = CreateWindowExW(exStyle, cls, txt, WS_CHILD | style,
            x, y, w, h, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hInst_, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(bold ? fontBold_ : font_), TRUE);
        if (tabIdx >= 0 && tabIdx < 5) {
            tabCtrls_[tabIdx].push_back(c);
        }
        return c;
    };

    // ================= TAB 0: Genel (Classic Lightshot layout) =================
    chkAutoCopy_ = mkCtrl(0, L"BUTTON",
        LText(lang, L"Yüklemeden sonra bağlantıyı otomatik olarak kopyala", L"Automatically copy a link after uploading"),
        WS_TABSTOP | BS_AUTOCHECKBOX, 0, px, py, pw, S(22), IDC_SET_AUTOCOPY);
    SendMessageW(chkAutoCopy_, BM_SETCHECK, workingCfg_.autoCopyLink ? BST_CHECKED : BST_UNCHECKED, 0);

    chkAutoCloseUpload_ = mkCtrl(0, L"BUTTON",
        LText(lang, L"Yükleme penceresini otomatik kapat", L"Auto-close upload window"),
        WS_TABSTOP | BS_AUTOCHECKBOX, 0, px + S(20), py + S(28), pw - S(20), S(22), IDC_SET_AUTOCLOSE);
    SendMessageW(chkAutoCloseUpload_, BM_SETCHECK, workingCfg_.autoCloseUploadWindow ? BST_CHECKED : BST_UNCHECKED, 0);

    chkShowCopyNotif_ = mkCtrl(0, L"BUTTON",
        LText(lang, L"Kopyalama ya da yapıştırma işleminde bildirim göster", L"Show notifications about copying and saving"),
        WS_TABSTOP | BS_AUTOCHECKBOX, 0, px, py + S(60), pw, S(22), IDC_SET_COPY_NOTIF);
    SendMessageW(chkShowCopyNotif_, BM_SETCHECK, workingCfg_.showCopyNotification ? BST_CHECKED : BST_UNCHECKED, 0);

    chkRememberSel_ = mkCtrl(0, L"BUTTON",
        LText(lang, L"Seçilen alanı hatırla", L"Keep selected area position"),
        WS_TABSTOP | BS_AUTOCHECKBOX, 0, px, py + S(90), pw, S(22), IDC_SET_REMEMBER_SEL);
    SendMessageW(chkRememberSel_, BM_SETCHECK, workingCfg_.rememberSelection ? BST_CHECKED : BST_UNCHECKED, 0);

    chkCaptureCursor_ = mkCtrl(0, L"BUTTON",
        LText(lang, L"İmleci ekran görüntüsünde göster", L"Capture cursor on a screenshot"),
        WS_TABSTOP | BS_AUTOCHECKBOX, 0, px, py + S(120), pw, S(22), IDC_SET_CAPTURE_CURSOR);
    SendMessageW(chkCaptureCursor_, BM_SETCHECK, workingCfg_.captureCursor ? BST_CHECKED : BST_UNCHECKED, 0);

    chkAutoStart_ = mkCtrl(0, L"BUTTON",
        LText(lang, L"Windows yeniden başladığında otomatik çalıştır", L"Run automatically when Windows starts"),
        WS_TABSTOP | BS_AUTOCHECKBOX, 0, px, py + S(150), pw, S(22), IDC_SET_AUTOSTART);
    SendMessageW(chkAutoStart_, BM_SETCHECK, IsAutoStartEnabled() ? BST_CHECKED : BST_UNCHECKED, 0);

    mkCtrl(0, L"STATIC", LText(lang, L"Dil Seçimi", L"Language"), 0, 0, px, py + S(190), pw, S(18), 0);
    comboLang_ = mkCtrl(0, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, 0,
        px, py + S(212), S(260), S(100), IDC_SET_LANG);
    SendMessageW(comboLang_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Turkish - Türkçe"));
    SendMessageW(comboLang_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"English"));
    SendMessageW(comboLang_, CB_SETCURSEL, (lang == "en") ? 1 : 0, 0);

    // ================= TAB 1: Google Drive =================
    oauthCtrls_.clear();
    scriptCtrls_.clear();

    radioModeOAuth_ = mkCtrl(1, L"BUTTON",
        LText(lang, L"Yöntem 1: Google OAuth (Tarayıcı)", L"Method 1: Google OAuth (Browser)"),
        WS_GROUP | WS_TABSTOP | BS_AUTORADIOBUTTON, 0, px, py, S(225), S(22), IDC_SET_MODE_OAUTH, true);
    radioModeScript_ = mkCtrl(1, L"BUTTON",
        LText(lang, L"Yöntem 2: Apps Script (Console'suz)", L"Method 2: Apps Script (No Console)"),
        WS_TABSTOP | BS_AUTORADIOBUTTON, 0, px + S(232), py, pw - S(232), S(22), IDC_SET_MODE_SCRIPT, true);

    if (workingCfg_.driveAuthMode == "apps_script") SendMessageW(radioModeScript_, BM_SETCHECK, BST_CHECKED, 0);
    else SendMessageW(radioModeOAuth_, BM_SETCHECK, BST_CHECKED, 0);

    auto addOAuth = [&](HWND c) { oauthCtrls_.push_back(c); return c; };
    auto addScript = [&](HWND c) { scriptCtrls_.push_back(c); return c; };

    // Panel 1: OAuth
    lblConnStatus_ = addOAuth(mkCtrl(1, L"STATIC", L"", 0, 0, px, py + S(28), pw, S(20), 0, true));

    addOAuth(mkCtrl(1, L"STATIC", L"Client ID:", 0, 0, px, py + S(54), S(95), S(20), 0));
    editClientId_ = addOAuth(mkCtrl(1, L"EDIT", Utf8ToWide(workingCfg_.clientId).c_str(),
        WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, px + S(100), py + S(51), pw - S(100), S(22), IDC_SET_CLIENT_ID));

    addOAuth(mkCtrl(1, L"STATIC", L"Client Secret:", 0, 0, px, py + S(82), S(95), S(20), 0));
    editClientSecret_ = addOAuth(mkCtrl(1, L"EDIT", Utf8ToWide(workingCfg_.clientSecret).c_str(),
        WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, px + S(100), py + S(79), pw - S(100), S(22), IDC_SET_CLIENT_SECRET));

    btnImportJson_ = addOAuth(mkCtrl(1, L"BUTTON", LText(lang, L"OAuth JSON Yükle...", L"Import OAuth JSON..."),
        WS_TABSTOP | BS_PUSHBUTTON, 0, px, py + S(111), S(150), S(26), IDC_SET_IMPORT_JSON));
    btnGuide_ = addOAuth(mkCtrl(1, L"BUTTON", LText(lang, L"Kurulum Rehberi", L"Setup Guide"),
        WS_TABSTOP | BS_PUSHBUTTON, 0, px + S(158), py + S(111), S(125), S(26), IDC_SET_GUIDE));

    btnConnect_ = addOAuth(mkCtrl(1, L"BUTTON", L"", WS_TABSTOP | BS_PUSHBUTTON, 0,
        px, py + S(142), S(245), S(27), IDC_SET_CONNECT, true));
    btnDisconnect_ = addOAuth(mkCtrl(1, L"BUTTON", LText(lang, L"Bağlantıyı Kes", L"Disconnect"),
        WS_TABSTOP | BS_PUSHBUTTON, 0, px + S(253), py + S(142), S(120), S(27), IDC_SET_DISCONNECT));

    // Panel 2: Apps Script (Console'suz)
    addScript(mkCtrl(1, L"STATIC",
        LText(lang,
            L"Cloud Console gerektirmez: 1. Kodu kopyalayın  2. script.google.com'da Web App olarak dağıtın (Herkes/Anyone)  3. /exec URL'sini yapıştırın.",
            L"No Cloud Console needed: 1. Copy code  2. Deploy as Web App (Anyone) on script.google.com  3. Paste /exec URL below."),
        0, 0, px, py + S(28), pw, S(34), 0));

    addScript(mkCtrl(1, L"STATIC", L"Web App URL:", 0, 0, px, py + S(69), S(112), S(20), 0));
    editScriptUrl_ = addScript(mkCtrl(1, L"EDIT", Utf8ToWide(workingCfg_.appsScriptUrl).c_str(),
        WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, px + S(116), py + S(66), pw - S(116), S(22), IDC_SET_SCRIPT_URL));

    addScript(mkCtrl(1, L"STATIC", LText(lang, L"Token (Opsiyonel):", L"Token (Optional):"), 0, 0, px, py + S(98), S(112), S(20), 0));
    editScriptToken_ = addScript(mkCtrl(1, L"EDIT", Utf8ToWide(workingCfg_.appsScriptToken).c_str(),
        WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, px + S(116), py + S(95), pw - S(116), S(22), IDC_SET_SCRIPT_TOKEN));

    btnCopyScript_ = addScript(mkCtrl(1, L"BUTTON", LText(lang, L"1. Kodu Kopyala", L"1. Copy Code"),
        WS_TABSTOP | BS_PUSHBUTTON, 0, px, py + S(130), S(132), S(28), IDC_SET_COPY_SCRIPT, true));
    btnOpenScript_ = addScript(mkCtrl(1, L"BUTTON", L"2. script.google.com Aç",
        WS_TABSTOP | BS_PUSHBUTTON, 0, px + S(138), py + S(130), S(162), S(28), IDC_SET_OPEN_SCRIPT));
    btnTestScript_ = addScript(mkCtrl(1, L"BUTTON", LText(lang, L"3. Bağlantıyı Test Et", L"3. Test Connection"),
        WS_TABSTOP | BS_PUSHBUTTON, 0, px + S(306), py + S(130), S(156), S(28), IDC_SET_TEST_SCRIPT));

    // Shared lower settings in Tab 1
    mkCtrl(1, L"STATIC", LText(lang, L"Drive Klasörü:", L"Drive Folder:"), 0, 0, px, py + S(182), S(95), S(20), 0);
    editFolder_ = mkCtrl(1, L"EDIT", Utf8ToWide(workingCfg_.driveFolderName).c_str(),
        WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, px + S(100), py + S(179), pw - S(100), S(22), IDC_SET_FOLDER);

    mkCtrl(1, L"STATIC", LText(lang, L"Paylaşım İzni:", L"Sharing:"), 0, 0, px, py + S(211), S(95), S(20), 0);
    comboShareMode_ = mkCtrl(1, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, 0,
        px + S(100), py + S(208), pw - S(100), S(120), IDC_SET_SHARE_MODE);
    SendMessageW(comboShareMode_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(
        LText(lang, L"Kilitsiz — Herkese Açık (Linke sahip herkes görebilir)", L"Unlocked — Public (Anyone with the link)")));
    SendMessageW(comboShareMode_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(
        LText(lang, L"Kilitli — Özel (Sadece Drive hesabınız / izin verdikleriniz)", L"Locked — Private (Only your Drive account)")));
    SendMessageW(comboShareMode_, CB_SETCURSEL, (workingCfg_.shareMode == "private") ? 1 : 0, 0);

    mkCtrl(1, L"STATIC", LText(lang, L"Link Formatı:", L"Link Format:"), 0, 0, px, py + S(240), S(95), S(20), 0);
    comboLinkMode_ = mkCtrl(1, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, 0,
        px + S(100), py + S(237), pw - S(100), S(120), IDC_SET_LINK_MODE);
    SendMessageW(comboLinkMode_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(
        LText(lang, L"Google Drive Önizleme Linki (drive.google.com/file/d/...)", L"Google Drive View Link (drive.google.com/file/d/...)")));
    SendMessageW(comboLinkMode_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(
        LText(lang, L"Doğrudan Görsel Linki (lh3.googleusercontent.com/d/...)", L"Direct Image Link (lh3.googleusercontent.com/d/...)")));
    SendMessageW(comboLinkMode_, CB_SETCURSEL, (workingCfg_.linkMode == "direct") ? 1 : 0, 0);

    chkOpenBrowser_ = mkCtrl(1, L"BUTTON",
        LText(lang, L"Yüklemeden sonra linki tarayıcıda otomatik aç", L"Open link in browser after uploading"),
        WS_TABSTOP | BS_AUTOCHECKBOX, 0, px, py + S(268), pw, S(22), IDC_SET_OPENBROWSER);
    SendMessageW(chkOpenBrowser_, BM_SETCHECK, workingCfg_.openBrowserAfterUpload ? BST_CHECKED : BST_UNCHECKED, 0);

    // ================= TAB 2: Klavye Kısayolları =================
    recPrimaryVk_ = workingCfg_.hotkeyVk;
    recPrimaryMods_ = workingCfg_.hotkeyMods;
    recInstantSaveVk_ = workingCfg_.instantSaveVk;
    recInstantSaveMods_ = workingCfg_.instantSaveMods;
    recInstantUploadVk_ = workingCfg_.instantUploadVk;
    recInstantUploadMods_ = workingCfg_.instantUploadMods;

    int hkChkW = S(265);
    int hkBoxX = px + hkChkW + S(10);
    int hkBoxW = pw - hkChkW - S(10);

    chkPrimaryHotkey_ = mkCtrl(2, L"BUTTON",
        LText(lang, L"Genel klavye kısayolu", L"General hotkey"),
        WS_TABSTOP | BS_AUTOCHECKBOX, 0, px, py + S(6), hkChkW, S(22), IDC_SET_PRIMARY_HK_CHK);
    SendMessageW(chkPrimaryHotkey_, BM_SETCHECK, workingCfg_.primaryHotkeyEnabled ? BST_CHECKED : BST_UNCHECKED, 0);

    editPrimaryHotkey_ = mkCtrl(2, L"EDIT", FormatHotkeyW(recPrimaryMods_, recPrimaryVk_).c_str(),
        WS_TABSTOP | ES_AUTOHSCROLL | ES_READONLY, WS_EX_CLIENTEDGE, hkBoxX, py + S(4), hkBoxW, S(24), IDC_SET_HOTKEY);

    chkInstantFull_ = mkCtrl(2, L"BUTTON",
        LText(lang, L"Tam ekran görüntüsünü anında kaydet", L"Instant save of the fullscreen"),
        WS_TABSTOP | BS_AUTOCHECKBOX, 0, px, py + S(42), hkChkW, S(22), IDC_SET_INSTANT_FULL);
    SendMessageW(chkInstantFull_, BM_SETCHECK, workingCfg_.instantFullScreenEnabled ? BST_CHECKED : BST_UNCHECKED, 0);

    editInstantFull_ = mkCtrl(2, L"EDIT", FormatHotkeyW(recInstantSaveMods_, recInstantSaveVk_).c_str(),
        WS_TABSTOP | ES_AUTOHSCROLL | ES_READONLY, WS_EX_CLIENTEDGE, hkBoxX, py + S(40), hkBoxW, S(24), IDC_SET_HOTKEY + 100);

    chkInstantUpload_ = mkCtrl(2, L"BUTTON",
        LText(lang, L"Tam ekran görüntüsünü anında yükle", L"Instant upload of the fullscreen"),
        WS_TABSTOP | BS_AUTOCHECKBOX, 0, px, py + S(78), hkChkW, S(22), IDC_SET_INSTANT_UPLOAD);
    SendMessageW(chkInstantUpload_, BM_SETCHECK, workingCfg_.instantUploadEnabled ? BST_CHECKED : BST_UNCHECKED, 0);

    editInstantUpload_ = mkCtrl(2, L"EDIT", FormatHotkeyW(recInstantUploadMods_, recInstantUploadVk_).c_str(),
        WS_TABSTOP | ES_AUTOHSCROLL | ES_READONLY, WS_EX_CLIENTEDGE, hkBoxX, py + S(76), hkBoxW, S(24), IDC_SET_HOTKEY + 101);

    chkSecondaryHotkey_ = mkCtrl(2, L"BUTTON",
        LText(lang, L"Yedek kısayol (Ctrl + Shift + S) aktif", L"Secondary hotkey (Ctrl + Shift + S) enabled"),
        WS_TABSTOP | BS_AUTOCHECKBOX, 0, px, py + S(122), pw, S(22), IDC_SET_SECOND_HOTKEY);
    SendMessageW(chkSecondaryHotkey_, BM_SETCHECK, workingCfg_.secondaryHotkeyEnabled ? BST_CHECKED : BST_UNCHECKED, 0);

    mkCtrl(2, L"STATIC",
        LText(lang,
            L"İpucu: Kısayolu değiştirmek için sağdaki kutuya tıklayıp istediğiniz tuş kombinasyonuna basın.",
            L"Tip: Click a hotkey box and press any key combination to assign it."),
        0, 0, px, py + S(156), pw, S(34), 0);

    g_hotkeyDlg = this;
    origHotkeyEditProc_ = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(editPrimaryHotkey_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(HotkeyEditSubclassProc)));
    SetWindowLongPtrW(editInstantFull_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(HotkeyEditSubclassProc));
    SetWindowLongPtrW(editInstantUpload_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(HotkeyEditSubclassProc));

    // ================= TAB 3: Dosya Türü =================
    mkCtrl(3, L"STATIC", LText(lang, L"Varsayılan dosya formatı:", L"Default file format:"), 0, 0, px, py + S(6), S(165), S(20), 0);
    comboFormat_ = mkCtrl(3, L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, 0,
        px + S(175), py + S(3), S(180), S(120), IDC_SET_FORMAT);
    SendMessageW(comboFormat_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"PNG (.png)"));
    SendMessageW(comboFormat_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"JPEG (.jpg)"));
    SendMessageW(comboFormat_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"BMP (.bmp)"));
    int fmtIdx = (workingCfg_.defaultFormat == "jpg") ? 1 : (workingCfg_.defaultFormat == "bmp" ? 2 : 0);
    SendMessageW(comboFormat_, CB_SETCURSEL, fmtIdx, 0);

    mkCtrl(3, L"STATIC", LText(lang, L"JPEG kalitesi:", L"JPEG quality:"), 0, 0, px, py + S(50), S(165), S(20), 0);
    sliderQuality_ = mkCtrl(3, TRACKBAR_CLASSW, L"", WS_TABSTOP | TBS_AUTOTICKS, 0,
        px + S(170), py + S(44), S(205), S(30), IDC_SET_QUALITY);
    SendMessageW(sliderQuality_, TBM_SETRANGE, TRUE, MAKELPARAM(10, 100));
    SendMessageW(sliderQuality_, TBM_SETTICFREQ, 10, 0);
    SendMessageW(sliderQuality_, TBM_SETPOS, TRUE, std::max(10, std::min(100, workingCfg_.jpegQuality)));
    lblQualityVal_ = mkCtrl(3, L"STATIC", L"", 0, 0, px + S(382), py + S(50), S(55), S(20), 0, true);

    mkCtrl(3, L"STATIC", LText(lang, L"Varsayılan kayıt klasörü:", L"Default save folder:"), 0, 0, px, py + S(98), pw, S(20), 0);
    editDefaultDir_ = mkCtrl(3, L"EDIT", workingCfg_.defaultSaveDir.c_str(),
        WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, px, py + S(122), pw - S(96), S(23), IDC_SET_DEFAULT_DIR);
    btnBrowseDir_ = mkCtrl(3, L"BUTTON", LText(lang, L"Gözat...", L"Browse..."),
        WS_TABSTOP | BS_PUSHBUTTON, 0, px + pw - S(88), py + S(121), S(88), S(25), IDC_SET_BROWSE_DIR);

    // ================= TAB 4: Vekil Sunucu =================
    radioProxyNone_ = mkCtrl(4, L"BUTTON",
        LText(lang, L"Vekil sunucu yok", L"No proxy"),
        WS_GROUP | WS_TABSTOP | BS_AUTORADIOBUTTON, 0, px, py + S(4), pw, S(22), IDC_SET_PROXY_NONE);
    radioProxySystem_ = mkCtrl(4, L"BUTTON",
        LText(lang, L"Sistem vekil sunucu ayarlarını kullan", L"Use system proxy settings"),
        WS_TABSTOP | BS_AUTORADIOBUTTON, 0, px, py + S(32), pw, S(22), IDC_SET_PROXY_SYSTEM);
    radioProxyManual_ = mkCtrl(4, L"BUTTON",
        LText(lang, L"Manuel HTTP/HTTPS vekil sunucu", L"Manual HTTP/HTTPS proxy"),
        WS_TABSTOP | BS_AUTORADIOBUTTON, 0, px, py + S(60), pw, S(22), IDC_SET_PROXY_MANUAL);

    if (workingCfg_.proxyMode == "none") SendMessageW(radioProxyNone_, BM_SETCHECK, BST_CHECKED, 0);
    else if (workingCfg_.proxyMode == "manual") SendMessageW(radioProxyManual_, BM_SETCHECK, BST_CHECKED, 0);
    else SendMessageW(radioProxySystem_, BM_SETCHECK, BST_CHECKED, 0);

    mkCtrl(4, L"STATIC", LText(lang, L"Sunucu:", L"Host:"), 0, 0, px + S(20), py + S(94), S(65), S(20), 0);
    editProxyHost_ = mkCtrl(4, L"EDIT", Utf8ToWide(workingCfg_.proxyHost).c_str(),
        WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, px + S(90), py + S(91), S(230), S(22), IDC_SET_PROXY_HOST);

    mkCtrl(4, L"STATIC", L"Port:", 0, 0, px + S(332), py + S(94), S(38), S(20), 0);
    wchar_t portBuf[16];
    swprintf(portBuf, 16, L"%d", workingCfg_.proxyPort);
    editProxyPort_ = mkCtrl(4, L"EDIT", portBuf,
        WS_TABSTOP | ES_NUMBER, WS_EX_CLIENTEDGE, px + S(374), py + S(91), S(70), S(22), IDC_SET_PROXY_PORT);

    chkProxyAuth_ = mkCtrl(4, L"BUTTON",
        LText(lang, L"Kimlik doğrulama kullan", L"Use proxy authentication"),
        WS_TABSTOP | BS_AUTOCHECKBOX, 0, px + S(20), py + S(128), pw - S(20), S(22), IDC_SET_PROXY_AUTH);
    SendMessageW(chkProxyAuth_, BM_SETCHECK, workingCfg_.proxyUseAuth ? BST_CHECKED : BST_UNCHECKED, 0);

    mkCtrl(4, L"STATIC", LText(lang, L"Kullanıcı Adı:", L"Username:"), 0, 0, px + S(20), py + S(162), S(95), S(20), 0);
    editProxyUser_ = mkCtrl(4, L"EDIT", Utf8ToWide(workingCfg_.proxyUser).c_str(),
        WS_TABSTOP | ES_AUTOHSCROLL, WS_EX_CLIENTEDGE, px + S(120), py + S(159), S(230), S(22), IDC_SET_PROXY_USER);

    mkCtrl(4, L"STATIC", LText(lang, L"Parola:", L"Password:"), 0, 0, px + S(20), py + S(194), S(95), S(20), 0);
    editProxyPass_ = mkCtrl(4, L"EDIT", Utf8ToWide(workingCfg_.proxyPass).c_str(),
        WS_TABSTOP | ES_AUTOHSCROLL | ES_PASSWORD, WS_EX_CLIENTEDGE, px + S(120), py + S(191), S(230), S(22), IDC_SET_PROXY_PASS);

    // Bottom Tamam / İptal buttons (always visible)
    int by = ch - m - btnH;
    btnCancel_ = mkCtrl(-1, L"BUTTON", LText(lang, L"İptal", L"Cancel"),
        WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, cw - m - btnW, by, btnW, btnH, IDC_SET_CANCEL);
    btnSave_ = mkCtrl(-1, L"BUTTON", LText(lang, L"Tamam", L"OK"),
        WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 0, cw - m - btnW * 2 - S(8), by, btnW, btnH, IDC_SET_SAVE, true);

    SetWindowPos(tabCtrl_, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);

    TabCtrl_SetCurSel(tabCtrl_, activeTab_);
    SwitchTab(activeTab_);
    RefreshConnectionUi();
    RefreshLinkModeUi();
    RefreshGeneralUi();
    RefreshHotkeyUi();
    RefreshProxyUi();
    UpdateQualityLabel();
}

void SettingsDialog::SwitchTab(int tabIdx) {
    if (tabIdx < 0 || tabIdx >= 5) return;
    activeTab_ = tabIdx;
    for (int i = 0; i < 5; ++i) {
        int cmd = (i == tabIdx) ? SW_SHOW : SW_HIDE;
        for (HWND h : tabCtrls_[i]) {
            ShowWindow(h, cmd);
        }
    }
    if (tabIdx == 1) {
        RefreshDriveModeUi();
    }
    InvalidateRect(hwnd_, nullptr, TRUE);
}

void SettingsDialog::RefreshDriveModeUi() {
    if (activeTab_ != 1 || !radioModeScript_) return;
    bool useScript = (SendMessageW(radioModeScript_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    for (HWND h : oauthCtrls_) ShowWindow(h, useScript ? SW_HIDE : SW_SHOW);
    for (HWND h : scriptCtrls_) ShowWindow(h, useScript ? SW_SHOW : SW_HIDE);
}

void SettingsDialog::OnCopyAppsScript() {
    SetClipboardTextUtf8(hwnd_, kAppsScriptCode);
    MessageBoxW(hwnd_,
        LText(workingCfg_.language,
            L"Apps Script kodu panoya kopyalandı!\n\n"
            L"Şimdi '2. script.google.com Aç' butonuna tıklayıp Yeni Proje açın, kodu yapıştırın ve 'Dağıtım -> Yeni dağıtım -> Web uygulaması (Erişim: Herkes/Anyone)' ile yayınlayıp verilen /exec URL'sini yapıştırın.",
            L"Apps Script code copied to clipboard!\n\n"
            L"Click '2. script.google.com Aç', create a New Project, paste the code, deploy as Web App (Anyone), and paste the /exec URL here."),
        L"OpenLightshot — Apps Script", MB_ICONINFORMATION | MB_OK);
}

void SettingsDialog::OnTestAppsScript() {
    std::string url = WideToUtf8(GetWindowTextStr(editScriptUrl_));
    if (url.empty()) {
        MessageBoxW(hwnd_,
            LText(workingCfg_.language, L"Önce Web App (/exec) URL'sini yapıştırın.", L"Paste your Web App (/exec) URL first."),
            L"OpenLightshot", MB_ICONWARNING | MB_OK);
        return;
    }
    if (scriptTestThread_) {
        WaitForSingleObject(scriptTestThread_, 1000);
        CloseHandle(scriptTestThread_);
        scriptTestThread_ = nullptr;
    }
    EnableWindow(btnTestScript_, FALSE);
    SetWindowTextW(btnTestScript_, LText(workingCfg_.language, L"Test ediliyor...", L"Testing..."));

    auto* ctx = new ScriptTestCtx();
    ctx->targetHwnd = hwnd_;
    ctx->url = url;
    scriptTestThread_ = StartWorkerThread(ScriptTestWorkerProc, ctx);
    if (!scriptTestThread_) {
        delete ctx;
        EnableWindow(btnTestScript_, TRUE);
        SetWindowTextW(btnTestScript_, LText(workingCfg_.language, L"3. Bağlantıyı Test Et", L"3. Test Connection"));
    }
}

void SettingsDialog::RefreshGeneralUi() {
    if (!chkAutoCopy_ || !chkAutoCloseUpload_) return;
    bool copyOn = (SendMessageW(chkAutoCopy_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    EnableWindow(chkAutoCloseUpload_, copyOn ? TRUE : FALSE);
}

void SettingsDialog::RefreshHotkeyUi() {
    if (!chkPrimaryHotkey_) return;
    EnableWindow(editPrimaryHotkey_, (SendMessageW(chkPrimaryHotkey_, BM_GETCHECK, 0, 0) == BST_CHECKED) ? TRUE : FALSE);
    EnableWindow(editInstantFull_, (SendMessageW(chkInstantFull_, BM_GETCHECK, 0, 0) == BST_CHECKED) ? TRUE : FALSE);
    EnableWindow(editInstantUpload_, (SendMessageW(chkInstantUpload_, BM_GETCHECK, 0, 0) == BST_CHECKED) ? TRUE : FALSE);
}

LRESULT CALLBACK SettingsDialog::HotkeyEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsDialog* dlg = g_hotkeyDlg;
    if (msg == WM_GETDLGCODE) {
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    }
    if (msg == WM_CHAR || msg == WM_SYSCHAR) {
        return 0;
    }
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        if (wParam == VK_TAB) {
            if (dlg && dlg->origHotkeyEditProc_) {
                return CallWindowProcW(dlg->origHotkeyEditProc_, hwnd, msg, wParam, lParam);
            }
        }
        if (wParam == VK_CONTROL || wParam == VK_SHIFT || wParam == VK_MENU ||
            wParam == VK_LWIN || wParam == VK_RWIN || wParam == VK_ESCAPE) {
            return 0;
        }
        uint32_t mods = 0;
        if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
        if (GetKeyState(VK_SHIFT) & 0x8000)   mods |= MOD_SHIFT;
        if (GetKeyState(VK_MENU) & 0x8000)    mods |= MOD_ALT;
        uint32_t vk = static_cast<uint32_t>(wParam);

        if (dlg) {
            if (hwnd == dlg->editPrimaryHotkey_) {
                dlg->recPrimaryMods_ = mods;
                dlg->recPrimaryVk_ = vk;
            } else if (hwnd == dlg->editInstantFull_) {
                dlg->recInstantSaveMods_ = mods;
                dlg->recInstantSaveVk_ = vk;
            } else if (hwnd == dlg->editInstantUpload_) {
                dlg->recInstantUploadMods_ = mods;
                dlg->recInstantUploadVk_ = vk;
            }
        }
        SetWindowTextW(hwnd, FormatHotkeyW(mods, vk).c_str());
        return 0;
    }
    if (dlg && dlg->origHotkeyEditProc_) {
        return CallWindowProcW(dlg->origHotkeyEditProc_, hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void SettingsDialog::RefreshProxyUi() {
    if (!radioProxyManual_) return;
    bool manual = (SendMessageW(radioProxyManual_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    bool auth = manual && (SendMessageW(chkProxyAuth_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    EnableWindow(editProxyHost_, manual ? TRUE : FALSE);
    EnableWindow(editProxyPort_, manual ? TRUE : FALSE);
    EnableWindow(chkProxyAuth_, manual ? TRUE : FALSE);
    EnableWindow(editProxyUser_, auth ? TRUE : FALSE);
    EnableWindow(editProxyPass_, auth ? TRUE : FALSE);
}

void SettingsDialog::UpdateQualityLabel() {
    if (!sliderQuality_ || !lblQualityVal_) return;
    int pos = static_cast<int>(SendMessageW(sliderQuality_, TBM_GETPOS, 0, 0));
    wchar_t buf[16];
    swprintf(buf, 16, L"%d%%", pos);
    SetWindowTextW(lblQualityVal_, buf);
}

void SettingsDialog::RefreshConnectionUi() {
    if (!hwnd_) return;
    const std::string& lang = workingCfg_.language;
    if (oauthRunning_) {
        SetWindowTextW(btnConnect_, LText(lang, L"İptal Et", L"Cancel"));
        EnableWindow(btnDisconnect_, FALSE);
        EnableWindow(btnSave_, FALSE);
    } else {
        SetWindowTextW(btnConnect_, workingCfg_.IsConnected()
            ? LText(lang, L"Hesabı Yeniden Bağla (Tarayıcıda Aç)", L"Reconnect Account (Open Browser)")
            : LText(lang, L"Google Hesabını Bağla (Tarayıcıda Aç)", L"Connect Google Account (Open Browser)"));
        EnableWindow(btnDisconnect_, workingCfg_.IsConnected() ? TRUE : FALSE);
        EnableWindow(btnSave_, TRUE);
    }

    if (!oauthRunning_) {
        if (workingCfg_.IsConnected()) {
            std::wstring status = LText(lang, L"Durum: Bağlı", L"Status: Connected");
            if (!workingCfg_.accountEmail.empty()) {
                status += L" (" + Utf8ToWide(workingCfg_.accountEmail) + L")";
            }
            SetWindowTextW(lblConnStatus_, status.c_str());
        } else {
            SetWindowTextW(lblConnStatus_, LText(lang, L"Durum: Bağlı değil", L"Status: Not connected"));
        }
    }
}

void SettingsDialog::RefreshLinkModeUi() {
    if (!comboShareMode_ || !comboLinkMode_) return;
    int smSel = static_cast<int>(SendMessageW(comboShareMode_, CB_GETCURSEL, 0, 0));
    if (smSel == 1) {
        SendMessageW(comboLinkMode_, CB_SETCURSEL, 0, 0);
        EnableWindow(comboLinkMode_, FALSE);
    } else {
        EnableWindow(comboLinkMode_, TRUE);
    }
}

void SettingsDialog::OnImportJson() {
    wchar_t fileBuf[MAX_PATH] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"Google OAuth JSON (*.json)\0*.json\0Tüm Dosyalar (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) return;

    std::string cid, csec, err;
    if (!ImportClientSecretJsonFile(fileBuf, cid, csec, err)) {
        MessageBoxW(hwnd_, Utf8ToWide(err).c_str(), L"OpenLightshot", MB_ICONERROR | MB_OK);
        return;
    }

    workingCfg_.clientId = cid;
    workingCfg_.clientSecret = csec;
    SetWindowTextW(editClientId_, Utf8ToWide(cid).c_str());
    SetWindowTextW(editClientSecret_, Utf8ToWide(csec).c_str());
    MessageBoxW(hwnd_,
        LText(workingCfg_.language,
            L"OAuth istemci bilgileri yüklendi. Şimdi 'Google Hesabını Bağla' butonuna tıklayabilirsiniz.",
            L"OAuth client credentials imported. You can now click 'Connect Google Account'."),
        L"OpenLightshot", MB_ICONINFORMATION | MB_OK);
}

void SettingsDialog::OnBrowseDefaultFolder() {
    BROWSEINFOW bi{};
    bi.hwndOwner = hwnd_;
    bi.lpszTitle = LText(workingCfg_.language, L"Varsayılan kayıt klasörünü seçin:", L"Select default save folder:");
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        wchar_t path[MAX_PATH] = {};
        if (SHGetPathFromIDListW(pidl, path)) {
            SetWindowTextW(editDefaultDir_, path);
        }
        CoTaskMemFree(pidl);
    }
}

void SettingsDialog::OnShowGuide() {
    MessageBoxW(hwnd_,
        L"Google Drive Bağlantı Kurulumu (Ücretsiz & Açık Kaynak):\n\n"
        L"1. console.cloud.google.com adresine gidin ve yeni bir proje oluşturun.\n"
        L"2. 'APIs & Services -> Library' menüsünden 'Google Drive API'yi etkinleştirin.\n"
        L"3. 'OAuth consent screen' bölümünü 'External' olarak yapılandırın ve kendi Gmail adresinizi 'Test users' listesine ekleyin.\n"
        L"4. 'Credentials -> Create Credentials -> OAuth client ID' seçip uygulama türünü 'Desktop app' yapın.\n"
        L"5. İndirdiğiniz client_secret_*.json dosyasını buradaki 'OAuth JSON Yükle...' butonuyla seçin ve 'Google Hesabını Bağla'ya tıklayın.",
        L"Google Drive OAuth Kurulum Rehberi",
        MB_ICONINFORMATION | MB_OK);
}

void SettingsDialog::OAuthStatusBridge(const std::string& statusUtf8, void* userData) {
    HWND target = static_cast<HWND>(userData);
    if (target && IsWindow(target)) {
        auto* copy = new std::string(statusUtf8);
        PostMessageW(target, WM_APP_OAUTH_STATUS, 0, reinterpret_cast<LPARAM>(copy));
    }
}

unsigned __stdcall SettingsDialog::OAuthWorkerProc(void* param) {
    auto* ctx = static_cast<OAuthThreadCtx*>(param);
    auto* res = new OAuthFinishedPayload();
    res->updatedConfig = ctx->config;
    res->success = StartGoogleOAuthFlow(
        res->updatedConfig,
        ctx->cancelEvent,
        OAuthStatusBridge,
        ctx->targetHwnd,
        res->errorUtf8);
    HWND target = ctx->targetHwnd;
    delete ctx;
    if (target && IsWindow(target)) {
        PostMessageW(target, WM_APP_OAUTH_FINISHED, 0, reinterpret_cast<LPARAM>(res));
    } else {
        delete res;
    }
    return 0;
}

void SettingsDialog::OnToggleConnect() {
    if (oauthRunning_) {
        if (oauthCancelEvent_) SetEvent(oauthCancelEvent_);
        SetWindowTextW(lblConnStatus_, L"Durum: İptal ediliyor...");
        return;
    }

    workingCfg_.clientId = WideToUtf8(GetWindowTextStr(editClientId_));
    workingCfg_.clientSecret = WideToUtf8(GetWindowTextStr(editClientSecret_));
    if (workingCfg_.clientId.empty()) {
        int ans = MessageBoxW(hwnd_,
            LText(workingCfg_.language,
                L"Tarayıcıdan Google oturumu açmak için önce bir Google OAuth Client ID gerekir (tek seferlik, ücretsiz).\n\n"
                L"1. Google Cloud Console'da 'Desktop app' OAuth Client ID oluşturun ve JSON'u 'OAuth JSON Yükle...' ile seçin.\n\n"
                L"Google Cloud Console tarayıcıda açılsın mı?",
                L"A Google OAuth Client ID is required once to open Google sign-in in your browser.\n\n"
                L"Open Google Cloud Console in your default browser now?"),
            L"OpenLightshot — Google Drive", MB_ICONINFORMATION | MB_YESNO);
        if (ans == IDYES) {
            ShellExecuteW(nullptr, L"open", L"https://console.cloud.google.com/apis/credentials", nullptr, nullptr, SW_SHOWNORMAL);
        }
        return;
    }

    oauthCancelEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    auto* ctx = new OAuthThreadCtx();
    ctx->targetHwnd = hwnd_;
    ctx->config = workingCfg_;
    ctx->cancelEvent = oauthCancelEvent_;

    oauthRunning_ = true;
    RefreshConnectionUi();
    SetWindowTextW(lblConnStatus_, LText(workingCfg_.language,
        L"Durum: Tarayıcıda Google girişi başlatılıyor...",
        L"Status: Starting Google sign-in in browser..."));

    oauthThread_ = StartWorkerThread(OAuthWorkerProc, ctx);
    if (!oauthThread_) {
        delete ctx;
        oauthRunning_ = false;
        CloseHandle(oauthCancelEvent_);
        oauthCancelEvent_ = nullptr;
        RefreshConnectionUi();
        MessageBoxW(hwnd_, L"Arka plan iş parçacığı başlatılamadı.", L"OpenLightshot", MB_ICONERROR | MB_OK);
    }
}

void SettingsDialog::OnSave() {
    // Tab 0: Genel
    workingCfg_.autoCopyLink = (SendMessageW(chkAutoCopy_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    workingCfg_.autoCloseUploadWindow = (SendMessageW(chkAutoCloseUpload_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    workingCfg_.showCopyNotification = (SendMessageW(chkShowCopyNotif_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    workingCfg_.rememberSelection = (SendMessageW(chkRememberSel_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    workingCfg_.captureCursor = (SendMessageW(chkCaptureCursor_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    bool autoStart = (SendMessageW(chkAutoStart_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    int langSel = static_cast<int>(SendMessageW(comboLang_, CB_GETCURSEL, 0, 0));
    workingCfg_.language = (langSel == 1) ? "en" : "tr";

    // Tab 1: Google Drive
    workingCfg_.driveAuthMode = (SendMessageW(radioModeScript_, BM_GETCHECK, 0, 0) == BST_CHECKED) ? "apps_script" : "oauth";
    workingCfg_.appsScriptUrl = WideToUtf8(GetWindowTextStr(editScriptUrl_));
    workingCfg_.appsScriptToken = WideToUtf8(GetWindowTextStr(editScriptToken_));
    workingCfg_.clientId = WideToUtf8(GetWindowTextStr(editClientId_));
    workingCfg_.clientSecret = WideToUtf8(GetWindowTextStr(editClientSecret_));
    std::string newFolder = WideToUtf8(GetWindowTextStr(editFolder_));
    if (newFolder.empty()) newFolder = "OpenLightshot";
    if (newFolder != workingCfg_.driveFolderName) {
        workingCfg_.driveFolderName = newFolder;
        workingCfg_.driveFolderId.clear();
    }
    int smSel = static_cast<int>(SendMessageW(comboShareMode_, CB_GETCURSEL, 0, 0));
    workingCfg_.shareMode = (smSel == 1) ? "private" : "public";
    int lmSel = static_cast<int>(SendMessageW(comboLinkMode_, CB_GETCURSEL, 0, 0));
    workingCfg_.linkMode = (lmSel == 1) ? "direct" : "view";
    workingCfg_.openBrowserAfterUpload = (SendMessageW(chkOpenBrowser_, BM_GETCHECK, 0, 0) == BST_CHECKED);

    // Tab 2: Klavye Kısayolları
    workingCfg_.primaryHotkeyEnabled = (SendMessageW(chkPrimaryHotkey_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    workingCfg_.hotkeyVk = recPrimaryVk_;
    workingCfg_.hotkeyMods = recPrimaryMods_;
    workingCfg_.secondaryHotkeyEnabled = (SendMessageW(chkSecondaryHotkey_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    workingCfg_.instantFullScreenEnabled = (SendMessageW(chkInstantFull_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    workingCfg_.instantSaveVk = recInstantSaveVk_;
    workingCfg_.instantSaveMods = recInstantSaveMods_;
    workingCfg_.instantUploadEnabled = (SendMessageW(chkInstantUpload_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    workingCfg_.instantUploadVk = recInstantUploadVk_;
    workingCfg_.instantUploadMods = recInstantUploadMods_;

    // Tab 3: Dosya Türü
    int fmtSel = static_cast<int>(SendMessageW(comboFormat_, CB_GETCURSEL, 0, 0));
    workingCfg_.defaultFormat = (fmtSel == 1) ? "jpg" : (fmtSel == 2 ? "bmp" : "png");
    workingCfg_.jpegQuality = std::max(10, std::min(100, static_cast<int>(SendMessageW(sliderQuality_, TBM_GETPOS, 0, 0))));
    workingCfg_.defaultSaveDir = GetWindowTextStr(editDefaultDir_);

    // Tab 4: Vekil Sunucu
    if (SendMessageW(radioProxyNone_, BM_GETCHECK, 0, 0) == BST_CHECKED) workingCfg_.proxyMode = "none";
    else if (SendMessageW(radioProxyManual_, BM_GETCHECK, 0, 0) == BST_CHECKED) workingCfg_.proxyMode = "manual";
    else workingCfg_.proxyMode = "system";
    workingCfg_.proxyHost = WideToUtf8(GetWindowTextStr(editProxyHost_));
    int portVal = _wtoi(GetWindowTextStr(editProxyPort_).c_str());
    workingCfg_.proxyPort = (portVal > 0 && portVal <= 65535) ? portVal : 8080;
    workingCfg_.proxyUseAuth = (SendMessageW(chkProxyAuth_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    workingCfg_.proxyUser = WideToUtf8(GetWindowTextStr(editProxyUser_));
    workingCfg_.proxyPass = WideToUtf8(GetWindowTextStr(editProxyPass_));

    if (!SetAutoStartEnabled(autoStart)) {
        MessageBoxW(hwnd_,
            LText(workingCfg_.language,
                L"Windows başlangıç ayarı kayıt defterine yazılamadı.",
                L"Could not update the Windows startup registry setting."),
            L"OpenLightshot", MB_ICONWARNING | MB_OK);
    }
    SaveConfig(workingCfg_);

    auto cb = onSaved_;
    void* ud = userData_;
    AppConfig saved = workingCfg_;
    Close();
    if (cb) cb(saved, ud);
}

LRESULT CALLBACK SettingsDialog::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsDialog* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<SettingsDialog*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<SettingsDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->HandleMessage(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT SettingsDialog::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        CreateControls();
        return 0;
    case WM_CTLCOLORSTATIC: {
        HWND ctrl = reinterpret_cast<HWND>(lParam);
        if (ctrl != btnSave_ && ctrl != btnCancel_) {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
            return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
        }
        break;
    }
    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(lParam);
        if (nm && nm->idFrom == IDC_SET_TAB && nm->code == TCN_SELCHANGE) {
            int sel = TabCtrl_GetCurSel(tabCtrl_);
            SwitchTab(sel);
            return 0;
        }
        break;
    }
    case WM_HSCROLL:
        if (reinterpret_cast<HWND>(lParam) == sliderQuality_) {
            UpdateQualityLabel();
            return 0;
        }
        break;
    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDC_SET_AUTOCOPY) { RefreshGeneralUi(); return 0; }
        if (id == IDC_SET_PRIMARY_HK_CHK || id == IDC_SET_INSTANT_FULL || id == IDC_SET_INSTANT_UPLOAD) {
            RefreshHotkeyUi();
            return 0;
        }
        if (id == IDC_SET_PROXY_NONE || id == IDC_SET_PROXY_SYSTEM ||
            id == IDC_SET_PROXY_MANUAL || id == IDC_SET_PROXY_AUTH) {
            RefreshProxyUi();
            return 0;
        }
        if (id == IDC_SET_SHARE_MODE && HIWORD(wParam) == CBN_SELCHANGE) {
            RefreshLinkModeUi();
            return 0;
        }
        if (id == IDC_SET_MODE_OAUTH || id == IDC_SET_MODE_SCRIPT) {
            RefreshDriveModeUi();
            return 0;
        }
        if (id == IDC_SET_COPY_SCRIPT) { OnCopyAppsScript(); return 0; }
        if (id == IDC_SET_OPEN_SCRIPT) {
            ShellExecuteW(nullptr, L"open", L"https://script.google.com/home/start", nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if (id == IDC_SET_TEST_SCRIPT) { OnTestAppsScript(); return 0; }
        if (id == IDC_SET_BROWSE_DIR) { OnBrowseDefaultFolder(); return 0; }
        if (id == IDC_SET_IMPORT_JSON) { OnImportJson(); return 0; }
        if (id == IDC_SET_GUIDE) { OnShowGuide(); return 0; }
        if (id == IDC_SET_CONNECT) { OnToggleConnect(); return 0; }
        if (id == IDC_SET_DISCONNECT) {
            workingCfg_.accessToken.clear();
            workingCfg_.refreshToken.clear();
            workingCfg_.tokenExpiryEpoch = 0;
            workingCfg_.accountEmail.clear();
            workingCfg_.driveFolderId.clear();
            SaveConfig(workingCfg_);
            RefreshConnectionUi();
            return 0;
        }
        if (id == IDC_SET_SAVE) { OnSave(); return 0; }
        if (id == IDC_SET_CANCEL) { Close(); return 0; }
        break;
    }
    case WM_APP_OAUTH_STATUS: {
        auto* s = reinterpret_cast<std::string*>(lParam);
        if (s) {
            std::wstring ws = L"Durum: " + Utf8ToWide(*s);
            SetWindowTextW(lblConnStatus_, ws.c_str());
            delete s;
        }
        return 0;
    }
    case WM_APP_OAUTH_FINISHED: {
        auto* payload = reinterpret_cast<OAuthFinishedPayload*>(lParam);
        if (oauthThread_) {
            WaitForSingleObject(oauthThread_, 1000);
            CloseHandle(oauthThread_);
            oauthThread_ = nullptr;
        }
        if (oauthCancelEvent_) {
            CloseHandle(oauthCancelEvent_);
            oauthCancelEvent_ = nullptr;
        }
        oauthRunning_ = false;
        if (payload) {
            if (payload->success) {
                workingCfg_ = payload->updatedConfig;
                RefreshConnectionUi();
                MessageBoxW(hwnd_,
                    LText(workingCfg_.language, L"Google Drive hesabı başarıyla bağlandı!", L"Google Drive account connected!"),
                    L"OpenLightshot", MB_ICONINFORMATION | MB_OK);
            } else {
                RefreshConnectionUi();
                MessageBoxW(hwnd_, Utf8ToWide(payload->errorUtf8).c_str(), L"Google Drive Bağlantı Hatası", MB_ICONERROR | MB_OK);
            }
            delete payload;
        }
        return 0;
    }
    case WM_APP_SCRIPT_TEST_DONE: {
        auto* payload = reinterpret_cast<ScriptTestPayload*>(lParam);
        if (scriptTestThread_) {
            WaitForSingleObject(scriptTestThread_, 1000);
            CloseHandle(scriptTestThread_);
            scriptTestThread_ = nullptr;
        }
        EnableWindow(btnTestScript_, TRUE);
        SetWindowTextW(btnTestScript_, LText(workingCfg_.language, L"3. Bağlantıyı Test Et", L"3. Test Connection"));
        if (payload) {
            if (payload->ok) {
                MessageBoxW(hwnd_,
                    LText(workingCfg_.language,
                        L"Apps Script bağlantısı başarılı! Artık Tamam'a basıp doğrudan Google Drive'a yükleyebilirsiniz.",
                        L"Apps Script connection succeeded! Click OK and start uploading to Google Drive."),
                    L"OpenLightshot", MB_ICONINFORMATION | MB_OK);
            } else {
                MessageBoxW(hwnd_, Utf8ToWide(payload->errorUtf8).c_str(), L"Apps Script Test", MB_ICONERROR | MB_OK);
            }
            delete payload;
        }
        return 0;
    }
    case WM_CLOSE:
        Close();
        return 0;
    case WM_DESTROY:
        hwnd_ = nullptr;
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

} // namespace ols
