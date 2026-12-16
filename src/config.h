#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ols {

struct HistoryEntry {
    std::string id;
    std::string fileName;
    std::string url;
    std::string timestampIso;
    std::string shareMode = "public"; // "public" or "private"
    int width = 0;
    int height = 0;
};

struct AppConfig {
    std::string clientId;
    std::string clientSecret;
    std::string accessToken;
    std::string refreshToken;
    int64_t tokenExpiryEpoch = 0;
    std::string accountEmail;

    std::string driveAuthMode = "oauth"; // "oauth" or "apps_script"
    std::string appsScriptUrl;
    std::string appsScriptToken;

    std::string driveFolderName = "OpenLightshot";
    std::string driveFolderId;
    std::string shareMode = "public"; // "public" (Kilitsiz) or "private" (Kilitli)
    std::string linkMode = "view"; // "view" or "direct"

    uint32_t hotkeyVk = 0x2C;   // VK_SNAPSHOT (PrintScreen)
    uint32_t hotkeyMods = 0;    // MOD_ALT, MOD_CONTROL, MOD_SHIFT
    bool primaryHotkeyEnabled = true;
    bool secondaryHotkeyEnabled = true; // Ctrl+Shift+S
    bool instantFullScreenEnabled = false; // default Shift+PrintScreen
    uint32_t instantSaveVk = 0x2C;
    uint32_t instantSaveMods = 0x0004; // MOD_SHIFT
    bool instantUploadEnabled = false;     // default Ctrl+PrintScreen
    uint32_t instantUploadVk = 0x2C;
    uint32_t instantUploadMods = 0x0002; // MOD_CONTROL

    std::wstring lastSaveDir;
    std::wstring defaultSaveDir;
    std::string defaultFormat = "png"; // "png", "jpg", "bmp"
    int jpegQuality = 92;

    uint32_t lastColor = 0xFFE53935; // ARGB red
    int lastStrokeWidth = 3;
    bool autoCopyLink = true;
    bool autoCloseUploadWindow = false;
    bool showCopyNotification = true;
    bool rememberSelection = false;
    bool captureCursor = false;
    std::string language = "tr"; // "tr" or "en"
    int lastSelLeft = 0;
    int lastSelTop = 0;
    int lastSelRight = 0;
    int lastSelBottom = 0;
    bool openBrowserAfterUpload = false;

    std::string proxyMode = "system"; // "none", "system", "manual"
    std::string proxyHost;
    int proxyPort = 8080;
    bool proxyUseAuth = false;
    std::string proxyUser;
    std::string proxyPass;

    bool IsConnected() const {
        if (driveAuthMode == "apps_script") {
            return !appsScriptUrl.empty();
        }
        return !refreshToken.empty() || !accessToken.empty();
    }

    bool HasOAuthClient() const {
        return !clientId.empty();
    }
};

std::wstring GetConfigFilePathW();
std::wstring GetHistoryFilePathW();

bool LoadConfig(AppConfig& outConfig);
bool SaveConfig(const AppConfig& config);

bool LoadHistory(std::vector<HistoryEntry>& outEntries);
bool SaveHistory(const std::vector<HistoryEntry>& entries);
bool AppendHistoryEntry(const HistoryEntry& entry);
bool ClearHistory();

std::string CurrentTimestampIso();
std::string GenerateScreenshotFileName(const std::string& ext = "png");

// Startup shortcut in HKCU\Software\Microsoft\Windows\CurrentVersion\Run
bool IsAutoStartEnabled();
bool SetAutoStartEnabled(bool enable);
void RefreshAutoStartPathIfEnabled();

} // namespace ols
