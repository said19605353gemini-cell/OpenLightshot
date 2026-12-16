#include "config.h"
#include "crypto_util.h"
#include "json_util.h"
#include "win7_compat.h"
#include <windows.h>
#include <cstdio>

namespace ols {

namespace {
constexpr wchar_t kRunRegKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kStartupApprovedRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
constexpr wchar_t kRunValueName[] = L"OpenLightshot";
} // namespace

std::wstring GetConfigFilePathW() {
    return GetAppDataDirW() + L"\\config.json";
}

std::wstring GetHistoryFilePathW() {
    return GetAppDataDirW() + L"\\history.json";
}

bool LoadConfig(AppConfig& outConfig) {
    outConfig = AppConfig();

#ifdef OPENLIGHTSHOT_DEFAULT_CLIENT_ID
    outConfig.clientId = OPENLIGHTSHOT_DEFAULT_CLIENT_ID;
#endif
#ifdef OPENLIGHTSHOT_DEFAULT_CLIENT_SECRET
    outConfig.clientSecret = OPENLIGHTSHOT_DEFAULT_CLIENT_SECRET;
#endif

    std::string raw;
    if (!ReadAllBytesW(GetConfigFilePathW(), raw) || raw.empty()) {
        return false;
    }

    JsonValue root;
    if (!JsonValue::Parse(raw, root) || !root.IsObject()) {
        return false;
    }

    if (root.Has("client_id")) {
        std::string cid = root.Get("client_id").AsString();
        if (!cid.empty()) outConfig.clientId = cid;
    }
    if (root.Has("client_secret")) {
        std::string sec = DpapiUnprotectString(root.Get("client_secret").AsString());
        if (!sec.empty()) outConfig.clientSecret = sec;
    }
    if (root.Has("access_token")) {
        outConfig.accessToken = DpapiUnprotectString(root.Get("access_token").AsString());
    }
    if (root.Has("refresh_token")) {
        outConfig.refreshToken = DpapiUnprotectString(root.Get("refresh_token").AsString());
    }
    if (root.Has("token_expiry_epoch")) {
        outConfig.tokenExpiryEpoch = root.Get("token_expiry_epoch").AsInt64(0);
    }
    if (root.Has("account_email")) {
        outConfig.accountEmail = root.Get("account_email").AsString();
    }
    if (root.Has("drive_auth_mode")) {
        std::string dm = root.Get("drive_auth_mode").AsString();
        if (dm == "oauth" || dm == "apps_script") outConfig.driveAuthMode = dm;
    }
    if (root.Has("apps_script_url")) {
        outConfig.appsScriptUrl = root.Get("apps_script_url").AsString();
    }
    if (root.Has("apps_script_token")) {
        outConfig.appsScriptToken = DpapiUnprotectString(root.Get("apps_script_token").AsString());
    }
    if (root.Has("drive_folder_name")) {
        std::string fn = root.Get("drive_folder_name").AsString();
        if (!fn.empty()) outConfig.driveFolderName = fn;
    }
    if (root.Has("drive_folder_id")) {
        outConfig.driveFolderId = root.Get("drive_folder_id").AsString();
    }
    if (root.Has("share_mode")) {
        std::string sm = root.Get("share_mode").AsString();
        if (sm == "public" || sm == "private") outConfig.shareMode = sm;
    }
    if (root.Has("link_mode")) {
        std::string lm = root.Get("link_mode").AsString();
        if (lm == "view" || lm == "direct") outConfig.linkMode = lm;
    }
    if (root.Has("hotkey_vk")) {
        int vk = root.Get("hotkey_vk").AsInt(VK_SNAPSHOT);
        if (vk > 0 && vk < 256) outConfig.hotkeyVk = static_cast<uint32_t>(vk);
    }
    if (root.Has("hotkey_mods")) {
        outConfig.hotkeyMods = static_cast<uint32_t>(root.Get("hotkey_mods").AsInt(0));
    }
    if (root.Has("primary_hotkey_enabled")) {
        outConfig.primaryHotkeyEnabled = root.Get("primary_hotkey_enabled").AsBool(true);
    }
    if (root.Has("secondary_hotkey_enabled")) {
        outConfig.secondaryHotkeyEnabled = root.Get("secondary_hotkey_enabled").AsBool(true);
    }
    if (root.Has("instant_fullscreen_enabled")) {
        outConfig.instantFullScreenEnabled = root.Get("instant_fullscreen_enabled").AsBool(false);
    }
    if (root.Has("instant_save_vk")) {
        int vk = root.Get("instant_save_vk").AsInt(VK_SNAPSHOT);
        if (vk > 0 && vk < 256) outConfig.instantSaveVk = static_cast<uint32_t>(vk);
    }
    if (root.Has("instant_save_mods")) {
        outConfig.instantSaveMods = static_cast<uint32_t>(root.Get("instant_save_mods").AsInt(MOD_SHIFT));
    }
    if (root.Has("instant_upload_enabled")) {
        outConfig.instantUploadEnabled = root.Get("instant_upload_enabled").AsBool(false);
    }
    if (root.Has("instant_upload_vk")) {
        int vk = root.Get("instant_upload_vk").AsInt(VK_SNAPSHOT);
        if (vk > 0 && vk < 256) outConfig.instantUploadVk = static_cast<uint32_t>(vk);
    }
    if (root.Has("instant_upload_mods")) {
        outConfig.instantUploadMods = static_cast<uint32_t>(root.Get("instant_upload_mods").AsInt(MOD_CONTROL));
    }
    if (root.Has("last_save_dir")) {
        outConfig.lastSaveDir = Utf8ToWide(root.Get("last_save_dir").AsString());
    }
    if (root.Has("default_save_dir")) {
        outConfig.defaultSaveDir = Utf8ToWide(root.Get("default_save_dir").AsString());
    }
    if (root.Has("default_format")) {
        std::string fmt = root.Get("default_format").AsString();
        if (fmt == "png" || fmt == "jpg" || fmt == "bmp") outConfig.defaultFormat = fmt;
    }
    if (root.Has("jpeg_quality")) {
        int q = root.Get("jpeg_quality").AsInt(92);
        if (q < 10) q = 10;
        if (q > 100) q = 100;
        outConfig.jpegQuality = q;
    }
    if (root.Has("last_color")) {
        std::string hex = root.Get("last_color").AsString();
        if (hex.size() == 7 && hex[0] == '#') {
            unsigned int rgb = 0;
            if (sscanf(hex.c_str() + 1, "%x", &rgb) == 1) {
                outConfig.lastColor = 0xFF000000U | rgb;
            }
        }
    }
    if (root.Has("last_stroke_width")) {
        int sw = root.Get("last_stroke_width").AsInt(3);
        if (sw >= 1 && sw <= 24) outConfig.lastStrokeWidth = sw;
    }
    if (root.Has("auto_copy_link")) {
        outConfig.autoCopyLink = root.Get("auto_copy_link").AsBool(true);
    }
    if (root.Has("auto_close_upload_window")) {
        outConfig.autoCloseUploadWindow = root.Get("auto_close_upload_window").AsBool(false);
    }
    if (root.Has("show_copy_notification")) {
        outConfig.showCopyNotification = root.Get("show_copy_notification").AsBool(true);
    }
    if (root.Has("remember_selection")) {
        outConfig.rememberSelection = root.Get("remember_selection").AsBool(false);
    }
    if (root.Has("capture_cursor")) {
        outConfig.captureCursor = root.Get("capture_cursor").AsBool(false);
    }
    if (root.Has("language")) {
        std::string lg = root.Get("language").AsString();
        if (lg == "tr" || lg == "en") outConfig.language = lg;
    }
    if (root.Has("last_sel_left")) outConfig.lastSelLeft = root.Get("last_sel_left").AsInt(0);
    if (root.Has("last_sel_top")) outConfig.lastSelTop = root.Get("last_sel_top").AsInt(0);
    if (root.Has("last_sel_right")) outConfig.lastSelRight = root.Get("last_sel_right").AsInt(0);
    if (root.Has("last_sel_bottom")) outConfig.lastSelBottom = root.Get("last_sel_bottom").AsInt(0);
    if (root.Has("open_browser_after_upload")) {
        outConfig.openBrowserAfterUpload = root.Get("open_browser_after_upload").AsBool(false);
    }
    if (root.Has("proxy_mode")) {
        std::string pm = root.Get("proxy_mode").AsString();
        if (pm == "none" || pm == "system" || pm == "manual") outConfig.proxyMode = pm;
    }
    if (root.Has("proxy_host")) outConfig.proxyHost = root.Get("proxy_host").AsString();
    if (root.Has("proxy_port")) {
        int pp = root.Get("proxy_port").AsInt(8080);
        if (pp > 0 && pp <= 65535) outConfig.proxyPort = pp;
    }
    if (root.Has("proxy_use_auth")) outConfig.proxyUseAuth = root.Get("proxy_use_auth").AsBool(false);
    if (root.Has("proxy_user")) outConfig.proxyUser = root.Get("proxy_user").AsString();
    if (root.Has("proxy_pass")) outConfig.proxyPass = DpapiUnprotectString(root.Get("proxy_pass").AsString());
    return true;
}

bool SaveConfig(const AppConfig& config) {
    JsonValue root = JsonValue::MakeObject();
    root.Set("client_id", JsonValue(config.clientId));
    root.Set("client_secret", JsonValue(DpapiProtectString(config.clientSecret)));
    root.Set("access_token", JsonValue(DpapiProtectString(config.accessToken)));
    root.Set("refresh_token", JsonValue(DpapiProtectString(config.refreshToken)));
    root.Set("token_expiry_epoch", JsonValue(config.tokenExpiryEpoch));
    root.Set("account_email", JsonValue(config.accountEmail));
    root.Set("drive_auth_mode", JsonValue(config.driveAuthMode == "apps_script" ? std::string("apps_script") : std::string("oauth")));
    root.Set("apps_script_url", JsonValue(config.appsScriptUrl));
    root.Set("apps_script_token", JsonValue(DpapiProtectString(config.appsScriptToken)));
    root.Set("drive_folder_name", JsonValue(config.driveFolderName.empty() ? std::string("OpenLightshot") : config.driveFolderName));
    root.Set("drive_folder_id", JsonValue(config.driveFolderId));
    root.Set("share_mode", JsonValue(config.shareMode == "private" ? std::string("private") : std::string("public")));
    root.Set("link_mode", JsonValue(config.linkMode));
    root.Set("hotkey_vk", JsonValue(static_cast<int>(config.hotkeyVk)));
    root.Set("hotkey_mods", JsonValue(static_cast<int>(config.hotkeyMods)));
    root.Set("primary_hotkey_enabled", JsonValue(config.primaryHotkeyEnabled));
    root.Set("secondary_hotkey_enabled", JsonValue(config.secondaryHotkeyEnabled));
    root.Set("instant_fullscreen_enabled", JsonValue(config.instantFullScreenEnabled));
    root.Set("instant_save_vk", JsonValue(static_cast<int>(config.instantSaveVk)));
    root.Set("instant_save_mods", JsonValue(static_cast<int>(config.instantSaveMods)));
    root.Set("instant_upload_enabled", JsonValue(config.instantUploadEnabled));
    root.Set("instant_upload_vk", JsonValue(static_cast<int>(config.instantUploadVk)));
    root.Set("instant_upload_mods", JsonValue(static_cast<int>(config.instantUploadMods)));
    root.Set("last_save_dir", JsonValue(WideToUtf8(config.lastSaveDir)));
    root.Set("default_save_dir", JsonValue(WideToUtf8(config.defaultSaveDir)));
    root.Set("default_format", JsonValue(config.defaultFormat));
    root.Set("jpeg_quality", JsonValue(config.jpegQuality));

    char colorBuf[16];
    sprintf(colorBuf, "#%06X", config.lastColor & 0x00FFFFFFU);
    root.Set("last_color", JsonValue(colorBuf));
    root.Set("last_stroke_width", JsonValue(config.lastStrokeWidth));
    root.Set("auto_copy_link", JsonValue(config.autoCopyLink));
    root.Set("auto_close_upload_window", JsonValue(config.autoCloseUploadWindow));
    root.Set("show_copy_notification", JsonValue(config.showCopyNotification));
    root.Set("remember_selection", JsonValue(config.rememberSelection));
    root.Set("capture_cursor", JsonValue(config.captureCursor));
    root.Set("language", JsonValue(config.language));
    root.Set("last_sel_left", JsonValue(config.lastSelLeft));
    root.Set("last_sel_top", JsonValue(config.lastSelTop));
    root.Set("last_sel_right", JsonValue(config.lastSelRight));
    root.Set("last_sel_bottom", JsonValue(config.lastSelBottom));
    root.Set("open_browser_after_upload", JsonValue(config.openBrowserAfterUpload));
    root.Set("proxy_mode", JsonValue(config.proxyMode));
    root.Set("proxy_host", JsonValue(config.proxyHost));
    root.Set("proxy_port", JsonValue(config.proxyPort));
    root.Set("proxy_use_auth", JsonValue(config.proxyUseAuth));
    root.Set("proxy_user", JsonValue(config.proxyUser));
    root.Set("proxy_pass", JsonValue(DpapiProtectString(config.proxyPass)));

    std::string text = root.Dump(true) + "\n";
    return WriteAllBytesW(GetConfigFilePathW(), text.data(), text.size());
}

bool LoadHistory(std::vector<HistoryEntry>& outEntries) {
    outEntries.clear();
    std::string raw;
    if (!ReadAllBytesW(GetHistoryFilePathW(), raw) || raw.empty()) {
        return true;
    }
    JsonValue root;
    if (!JsonValue::Parse(raw, root) || !root.IsArray()) {
        return false;
    }
    for (const auto& item : root.AsArray()) {
        if (!item.IsObject()) continue;
        HistoryEntry e;
        e.id = item.Get("id").AsString();
        e.fileName = item.Get("file_name").AsString();
        e.url = item.Get("url").AsString();
        e.timestampIso = item.Get("timestamp_iso").AsString();
        std::string sm = item.Get("share_mode").AsString();
        e.shareMode = (sm == "private") ? "private" : "public";
        e.width = item.Get("width").AsInt(0);
        e.height = item.Get("height").AsInt(0);
        if (!e.url.empty()) {
            outEntries.push_back(std::move(e));
        }
    }
    return true;
}

bool SaveHistory(const std::vector<HistoryEntry>& entries) {
    JsonValue arr = JsonValue::MakeArray();
    for (const auto& e : entries) {
        JsonValue obj = JsonValue::MakeObject();
        obj.Set("id", JsonValue(e.id));
        obj.Set("file_name", JsonValue(e.fileName));
        obj.Set("url", JsonValue(e.url));
        obj.Set("timestamp_iso", JsonValue(e.timestampIso));
        obj.Set("share_mode", JsonValue(e.shareMode == "private" ? std::string("private") : std::string("public")));
        obj.Set("width", JsonValue(e.width));
        obj.Set("height", JsonValue(e.height));
        arr.Push(obj);
    }
    std::string text = arr.Dump(true) + "\n";
    return WriteAllBytesW(GetHistoryFilePathW(), text.data(), text.size());
}

bool AppendHistoryEntry(const HistoryEntry& entry) {
    std::vector<HistoryEntry> entries;
    LoadHistory(entries);
    entries.insert(entries.begin(), entry);
    if (entries.size() > 200) {
        entries.resize(200);
    }
    return SaveHistory(entries);
}

bool ClearHistory() {
    std::vector<HistoryEntry> empty;
    return SaveHistory(empty);
}

std::string CurrentTimestampIso() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    char buf[64];
    sprintf(buf, "%04d-%02d-%02d %02d:%02d:%02d",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buf;
}

std::string GenerateScreenshotFileName(const std::string& ext) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::string cleanExt = ext.empty() ? "png" : ext;
    if (cleanExt[0] == '.') cleanExt = cleanExt.substr(1);
    char buf[80];
    sprintf(buf, "Screenshot_%04d-%02d-%02d_%02d-%02d-%02d.%s",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, cleanExt.c_str());
    return buf;
}

bool IsAutoStartEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    LONG res = RegQueryValueExW(hKey, kRunValueName, nullptr, &type, nullptr, &size);
    RegCloseKey(hKey);
    if (res != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || size <= sizeof(wchar_t)) {
        return false;
    }

    // Windows 8.1/10/11 Task Manager disables Run entries via StartupApproved\Run (odd first byte = disabled)
    HKEY hAppKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kStartupApprovedRunKey, 0, KEY_READ, &hAppKey) == ERROR_SUCCESS) {
        BYTE data[32] = {};
        DWORD appType = 0;
        DWORD appSize = sizeof(data);
        LONG appRes = RegQueryValueExW(hAppKey, kRunValueName, nullptr, &appType, data, &appSize);
        RegCloseKey(hAppKey);
        if (appRes == ERROR_SUCCESS && appType == REG_BINARY && appSize >= 1 && (data[0] & 0x01) != 0) {
            return false;
        }
    }
    return true;
}

bool SetAutoStartEnabled(bool enable) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunRegKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
            KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    LONG res = ERROR_SUCCESS;
    if (enable) {
        std::wstring cmd = L"\"" + GetExecutablePathW() + L"\"";
        res = RegSetValueExW(
            hKey, kRunValueName, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(cmd.c_str()),
            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        res = RegDeleteValueW(hKey, kRunValueName);
        if (res == ERROR_FILE_NOT_FOUND) res = ERROR_SUCCESS;
    }
    RegCloseKey(hKey);

    if (res == ERROR_SUCCESS && enable) {
        HKEY hAppKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kStartupApprovedRunKey, 0, KEY_SET_VALUE, &hAppKey) == ERROR_SUCCESS) {
            LONG delRes = RegDeleteValueW(hAppKey, kRunValueName);
            (void)delRes;
            RegCloseKey(hAppKey);
        }
    }
    return res == ERROR_SUCCESS;
}

void RefreshAutoStartPathIfEnabled() {
    if (IsAutoStartEnabled()) {
        SetAutoStartEnabled(true);
    }
}

} // namespace ols
