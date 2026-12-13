#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ols {

struct PosixHistoryEntry {
    std::string id;
    std::string fileName;
    std::string url;
    std::string timestampIso;
    std::string shareMode = "public";
    int width = 0;
    int height = 0;
};

struct PosixConfig {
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
    std::string shareMode = "public"; // "public" or "private"
    std::string linkMode = "view";    // "view" or "direct"

    bool primaryHotkeyEnabled = true;
    std::string primaryHotkey = "Print";
    bool instantFullScreenEnabled = false;
    std::string instantSaveHotkey = "Shift+Print";
    bool instantUploadEnabled = false;
    std::string instantUploadHotkey = "Ctrl+Print";
    bool secondaryHotkeyEnabled = true;

    std::string defaultFormat = "png";
    int jpegQuality = 92;
    std::string defaultSaveDir;
    std::string lastSaveDir;

    uint32_t lastColor = 0xFFE53935;
    int lastStrokeWidth = 3;
    bool autoCopyLink = true;
    bool autoCloseUploadWindow = false;
    bool showCopyNotification = true;
    bool rememberSelection = false;
    bool captureCursor = false;
    std::string language = "tr";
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
};

std::string GetPosixConfigDir();
bool LoadPosixConfig(PosixConfig& outCfg);
bool SavePosixConfig(const PosixConfig& cfg);

bool LoadPosixHistory(std::vector<PosixHistoryEntry>& outEntries);
bool AppendPosixHistory(const PosixHistoryEntry& entry);
bool ClearPosixHistory();

std::string PosixTimestampIso();
std::string PosixScreenshotFileName(const std::string& ext = "png");

bool IsPosixAutoStartEnabled();
bool SetPosixAutoStartEnabled(bool enable, const std::string& execPath);

} // namespace ols
