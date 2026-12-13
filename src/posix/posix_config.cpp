#include "posix_config.h"
#include "../json_util.h"
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>
#include <sys/stat.h>

namespace ols {

namespace {

bool EnsureDirRecursive(const std::string& path) {
    if (path.empty()) return false;
    struct stat st{};
    if (stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
        return true;
    }
    size_t pos = path.find_last_of('/');
    if (pos != std::string::npos && pos > 0) {
        EnsureDirRecursive(path.substr(0, pos));
    }
    if (mkdir(path.c_str(), 0700) == 0) return true;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool ReadFileStr(const std::string& path, std::string& out) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    out = oss.str();
    return true;
}

bool WriteFileStr(const std::string& path, const std::string& data, mode_t mode) {
    size_t pos = path.find_last_of('/');
    if (pos != std::string::npos) {
        EnsureDirRecursive(path.substr(0, pos));
    }
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;
    ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
    ofs.close();
    chmod(path.c_str(), mode);
    return ofs.good();
}

} // namespace

std::string GetPosixConfigDir() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    std::string base;
    if (xdg && xdg[0] != '\0') {
        base = xdg;
    } else {
        const char* home = std::getenv("HOME");
        base = (home && home[0] != '\0') ? (std::string(home) + "/.config") : ".";
    }
    std::string dir = base + "/OpenLightshot";
    EnsureDirRecursive(dir);
    return dir;
}

bool LoadPosixConfig(PosixConfig& outCfg) {
    outCfg = PosixConfig();
#ifdef OPENLIGHTSHOT_DEFAULT_CLIENT_ID
    outCfg.clientId = OPENLIGHTSHOT_DEFAULT_CLIENT_ID;
#endif
#ifdef OPENLIGHTSHOT_DEFAULT_CLIENT_SECRET
    outCfg.clientSecret = OPENLIGHTSHOT_DEFAULT_CLIENT_SECRET;
#endif

    std::string raw;
    if (!ReadFileStr(GetPosixConfigDir() + "/config.json", raw) || raw.empty()) {
        return false;
    }
    JsonValue root;
    if (!JsonValue::Parse(raw, root) || !root.IsObject()) {
        return false;
    }

    if (root.Has("client_id")) {
        std::string cid = root.Get("client_id").AsString();
        if (!cid.empty()) outCfg.clientId = cid;
    }
    if (root.Has("client_secret")) {
        std::string sec = root.Get("client_secret").AsString();
        if (!sec.empty()) outCfg.clientSecret = sec;
    }
    if (root.Has("access_token")) outCfg.accessToken = root.Get("access_token").AsString();
    if (root.Has("refresh_token")) outCfg.refreshToken = root.Get("refresh_token").AsString();
    if (root.Has("token_expiry_epoch")) outCfg.tokenExpiryEpoch = root.Get("token_expiry_epoch").AsInt64(0);
    if (root.Has("account_email")) outCfg.accountEmail = root.Get("account_email").AsString();
    if (root.Has("drive_auth_mode")) {
        std::string dm = root.Get("drive_auth_mode").AsString();
        if (dm == "oauth" || dm == "apps_script") outCfg.driveAuthMode = dm;
    }
    if (root.Has("apps_script_url")) outCfg.appsScriptUrl = root.Get("apps_script_url").AsString();
    if (root.Has("apps_script_token")) outCfg.appsScriptToken = root.Get("apps_script_token").AsString();
    if (root.Has("drive_folder_name")) {
        std::string f = root.Get("drive_folder_name").AsString();
        if (!f.empty()) outCfg.driveFolderName = f;
    }
    if (root.Has("drive_folder_id")) outCfg.driveFolderId = root.Get("drive_folder_id").AsString();
    if (root.Has("share_mode")) {
        std::string sm = root.Get("share_mode").AsString();
        if (sm == "public" || sm == "private") outCfg.shareMode = sm;
    }
    if (root.Has("link_mode")) {
        std::string lm = root.Get("link_mode").AsString();
        if (lm == "view" || lm == "direct") outCfg.linkMode = lm;
    }
    if (root.Has("primary_hotkey_enabled")) outCfg.primaryHotkeyEnabled = root.Get("primary_hotkey_enabled").AsBool(true);
    if (root.Has("primary_hotkey")) outCfg.primaryHotkey = root.Get("primary_hotkey").AsString();
    if (root.Has("instant_fullscreen_enabled")) outCfg.instantFullScreenEnabled = root.Get("instant_fullscreen_enabled").AsBool(false);
    if (root.Has("instant_save_hotkey")) outCfg.instantSaveHotkey = root.Get("instant_save_hotkey").AsString();
    if (root.Has("instant_upload_enabled")) outCfg.instantUploadEnabled = root.Get("instant_upload_enabled").AsBool(false);
    if (root.Has("instant_upload_hotkey")) outCfg.instantUploadHotkey = root.Get("instant_upload_hotkey").AsString();
    if (root.Has("secondary_hotkey_enabled")) outCfg.secondaryHotkeyEnabled = root.Get("secondary_hotkey_enabled").AsBool(true);

    if (root.Has("default_format")) {
        std::string fmt = root.Get("default_format").AsString();
        if (fmt == "png" || fmt == "jpg" || fmt == "bmp") outCfg.defaultFormat = fmt;
    }
    if (root.Has("jpeg_quality")) {
        int q = root.Get("jpeg_quality").AsInt(92);
        if (q < 10) q = 10;
        if (q > 100) q = 100;
        outCfg.jpegQuality = q;
    }
    if (root.Has("default_save_dir")) outCfg.defaultSaveDir = root.Get("default_save_dir").AsString();
    if (root.Has("last_save_dir")) outCfg.lastSaveDir = root.Get("last_save_dir").AsString();
    if (root.Has("last_color")) {
        std::string hex = root.Get("last_color").AsString();
        if (hex.size() == 7 && hex[0] == '#') {
            unsigned int rgb = 0;
            if (sscanf(hex.c_str() + 1, "%x", &rgb) == 1) {
                outCfg.lastColor = 0xFF000000U | rgb;
            }
        }
    }
    if (root.Has("last_stroke_width")) {
        int sw = root.Get("last_stroke_width").AsInt(3);
        if (sw >= 1 && sw <= 24) outCfg.lastStrokeWidth = sw;
    }
    if (root.Has("auto_copy_link")) outCfg.autoCopyLink = root.Get("auto_copy_link").AsBool(true);
    if (root.Has("auto_close_upload_window")) outCfg.autoCloseUploadWindow = root.Get("auto_close_upload_window").AsBool(false);
    if (root.Has("show_copy_notification")) outCfg.showCopyNotification = root.Get("show_copy_notification").AsBool(true);
    if (root.Has("remember_selection")) outCfg.rememberSelection = root.Get("remember_selection").AsBool(false);
    if (root.Has("capture_cursor")) outCfg.captureCursor = root.Get("capture_cursor").AsBool(false);
    if (root.Has("language")) {
        std::string lg = root.Get("language").AsString();
        if (lg == "tr" || lg == "en") outCfg.language = lg;
    }
    if (root.Has("last_sel_left")) outCfg.lastSelLeft = root.Get("last_sel_left").AsInt(0);
    if (root.Has("last_sel_top")) outCfg.lastSelTop = root.Get("last_sel_top").AsInt(0);
    if (root.Has("last_sel_right")) outCfg.lastSelRight = root.Get("last_sel_right").AsInt(0);
    if (root.Has("last_sel_bottom")) outCfg.lastSelBottom = root.Get("last_sel_bottom").AsInt(0);
    if (root.Has("open_browser_after_upload")) outCfg.openBrowserAfterUpload = root.Get("open_browser_after_upload").AsBool(false);

    if (root.Has("proxy_mode")) {
        std::string pm = root.Get("proxy_mode").AsString();
        if (pm == "none" || pm == "system" || pm == "manual") outCfg.proxyMode = pm;
    }
    if (root.Has("proxy_host")) outCfg.proxyHost = root.Get("proxy_host").AsString();
    if (root.Has("proxy_port")) {
        int pp = root.Get("proxy_port").AsInt(8080);
        if (pp > 0 && pp <= 65535) outCfg.proxyPort = pp;
    }
    if (root.Has("proxy_use_auth")) outCfg.proxyUseAuth = root.Get("proxy_use_auth").AsBool(false);
    if (root.Has("proxy_user")) outCfg.proxyUser = root.Get("proxy_user").AsString();
    if (root.Has("proxy_pass")) outCfg.proxyPass = root.Get("proxy_pass").AsString();

    return true;
}

bool SavePosixConfig(const PosixConfig& cfg) {
    JsonValue root = JsonValue::MakeObject();
    root.Set("client_id", JsonValue(cfg.clientId));
    root.Set("client_secret", JsonValue(cfg.clientSecret));
    root.Set("access_token", JsonValue(cfg.accessToken));
    root.Set("refresh_token", JsonValue(cfg.refreshToken));
    root.Set("token_expiry_epoch", JsonValue(cfg.tokenExpiryEpoch));
    root.Set("account_email", JsonValue(cfg.accountEmail));
    root.Set("drive_auth_mode", JsonValue(cfg.driveAuthMode == "apps_script" ? std::string("apps_script") : std::string("oauth")));
    root.Set("apps_script_url", JsonValue(cfg.appsScriptUrl));
    root.Set("apps_script_token", JsonValue(cfg.appsScriptToken));
    root.Set("drive_folder_name", JsonValue(cfg.driveFolderName.empty() ? std::string("OpenLightshot") : cfg.driveFolderName));
    root.Set("drive_folder_id", JsonValue(cfg.driveFolderId));
    root.Set("share_mode", JsonValue(cfg.shareMode == "private" ? std::string("private") : std::string("public")));
    root.Set("link_mode", JsonValue(cfg.linkMode));
    root.Set("primary_hotkey_enabled", JsonValue(cfg.primaryHotkeyEnabled));
    root.Set("primary_hotkey", JsonValue(cfg.primaryHotkey));
    root.Set("instant_fullscreen_enabled", JsonValue(cfg.instantFullScreenEnabled));
    root.Set("instant_save_hotkey", JsonValue(cfg.instantSaveHotkey));
    root.Set("instant_upload_enabled", JsonValue(cfg.instantUploadEnabled));
    root.Set("instant_upload_hotkey", JsonValue(cfg.instantUploadHotkey));
    root.Set("secondary_hotkey_enabled", JsonValue(cfg.secondaryHotkeyEnabled));
    root.Set("default_format", JsonValue(cfg.defaultFormat));
    root.Set("jpeg_quality", JsonValue(cfg.jpegQuality));
    root.Set("default_save_dir", JsonValue(cfg.defaultSaveDir));
    root.Set("last_save_dir", JsonValue(cfg.lastSaveDir));

    char colorBuf[16];
    sprintf(colorBuf, "#%06X", cfg.lastColor & 0x00FFFFFFU);
    root.Set("last_color", JsonValue(colorBuf));
    root.Set("last_stroke_width", JsonValue(cfg.lastStrokeWidth));
    root.Set("auto_copy_link", JsonValue(cfg.autoCopyLink));
    root.Set("auto_close_upload_window", JsonValue(cfg.autoCloseUploadWindow));
    root.Set("show_copy_notification", JsonValue(cfg.showCopyNotification));
    root.Set("remember_selection", JsonValue(cfg.rememberSelection));
    root.Set("capture_cursor", JsonValue(cfg.captureCursor));
    root.Set("language", JsonValue(cfg.language));
    root.Set("last_sel_left", JsonValue(cfg.lastSelLeft));
    root.Set("last_sel_top", JsonValue(cfg.lastSelTop));
    root.Set("last_sel_right", JsonValue(cfg.lastSelRight));
    root.Set("last_sel_bottom", JsonValue(cfg.lastSelBottom));
    root.Set("open_browser_after_upload", JsonValue(cfg.openBrowserAfterUpload));
    root.Set("proxy_mode", JsonValue(cfg.proxyMode));
    root.Set("proxy_host", JsonValue(cfg.proxyHost));
    root.Set("proxy_port", JsonValue(cfg.proxyPort));
    root.Set("proxy_use_auth", JsonValue(cfg.proxyUseAuth));
    root.Set("proxy_user", JsonValue(cfg.proxyUser));
    root.Set("proxy_pass", JsonValue(cfg.proxyPass));

    return WriteFileStr(GetPosixConfigDir() + "/config.json", root.Dump(true) + "\n", 0600);
}

bool LoadPosixHistory(std::vector<PosixHistoryEntry>& outEntries) {
    outEntries.clear();
    std::string raw;
    if (!ReadFileStr(GetPosixConfigDir() + "/history.json", raw) || raw.empty()) {
        return true;
    }
    JsonValue root;
    if (!JsonValue::Parse(raw, root) || !root.IsArray()) {
        return false;
    }
    for (const auto& item : root.AsArray()) {
        if (!item.IsObject()) continue;
        PosixHistoryEntry e;
        e.id = item.Get("id").AsString();
        e.fileName = item.Get("file_name").AsString();
        e.url = item.Get("url").AsString();
        e.timestampIso = item.Get("timestamp_iso").AsString();
        std::string sm = item.Get("share_mode").AsString();
        e.shareMode = (sm == "private") ? "private" : "public";
        e.width = item.Get("width").AsInt(0);
        e.height = item.Get("height").AsInt(0);
        if (!e.url.empty()) outEntries.push_back(std::move(e));
    }
    return true;
}

static bool SavePosixHistory(const std::vector<PosixHistoryEntry>& entries) {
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
    return WriteFileStr(GetPosixConfigDir() + "/history.json", arr.Dump(true) + "\n", 0600);
}

bool AppendPosixHistory(const PosixHistoryEntry& entry) {
    std::vector<PosixHistoryEntry> entries;
    LoadPosixHistory(entries);
    entries.insert(entries.begin(), entry);
    if (entries.size() > 200) entries.resize(200);
    return SavePosixHistory(entries);
}

bool ClearPosixHistory() {
    std::vector<PosixHistoryEntry> empty;
    return SavePosixHistory(empty);
}

std::string PosixTimestampIso() {
    std::time_t now = std::time(nullptr);
    std::tm tmBuf{};
    localtime_r(&now, &tmBuf);
    char buf[64];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tmBuf);
    return buf;
}

std::string PosixScreenshotFileName(const std::string& ext) {
    std::time_t now = std::time(nullptr);
    std::tm tmBuf{};
    localtime_r(&now, &tmBuf);
    std::string clean = ext.empty() ? "png" : ext;
    if (clean[0] == '.') clean = clean.substr(1);
    char buf[80];
    sprintf(buf, "Screenshot_%04d-%02d-%02d_%02d-%02d-%02d.%s",
        tmBuf.tm_year + 1900, tmBuf.tm_mon + 1, tmBuf.tm_mday,
        tmBuf.tm_hour, tmBuf.tm_min, tmBuf.tm_sec, clean.c_str());
    return buf;
}

static std::string GetAutoStartDesktopPath() {
    const char* home = std::getenv("HOME");
    std::string base = (home && home[0] != '\0') ? (std::string(home) + "/.config/autostart") : ".";
    return base + "/openlightshot.desktop";
}

bool IsPosixAutoStartEnabled() {
    struct stat st{};
    return stat(GetAutoStartDesktopPath().c_str(), &st) == 0;
}

bool SetPosixAutoStartEnabled(bool enable, const std::string& execPath) {
    std::string path = GetAutoStartDesktopPath();
    if (!enable) {
        remove(path.c_str());
        return true;
    }
    std::string content =
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=OpenLightshot\n"
        "Exec=" + execPath + "\n"
        "Icon=openlightshot\n"
        "Terminal=false\n"
        "X-GNOME-Autostart-enabled=true\n";
    return WriteFileStr(path, content, 0644);
}

} // namespace ols
