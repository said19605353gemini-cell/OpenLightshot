#pragma once

#include "config.h"
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace ols {

struct DriveUploadResult {
    std::string fileId;
    std::string fileName;
    std::string publicUrl;
    std::string viewUrl;
    bool isPublic = true;
};

using StatusCallback = void(*)(const std::string& statusUtf8, void* userData);

// Parse Google Cloud Console downloaded client_secret_*.json (supports "installed" or "web")
bool ImportClientSecretJsonText(
    const std::string& jsonText,
    std::string& outClientId,
    std::string& outClientSecret,
    std::string& outError);

bool ImportClientSecretJsonFile(
    const std::wstring& filePath,
    std::string& outClientId,
    std::string& outClientSecret,
    std::string& outError);

// Interactive Loopback OAuth 2.0 + PKCE flow
bool StartGoogleOAuthFlow(
    AppConfig& config,
    HANDLE cancelEvent,
    StatusCallback statusCb,
    void* statusUserData,
    std::string& outError);

// Refresh access token if expired or forceRefresh is true
bool EnsureValidAccessToken(AppConfig& config, bool forceRefresh, std::string& outError);

// Upload PNG bytes to Google Drive, create "anyone/reader" permission, and return shareable link
bool UploadScreenshotAndCreatePublicLink(
    AppConfig& config,
    const std::vector<uint8_t>& pngBytes,
    const std::string& fileName,
    StatusCallback progressCb,
    void* progressUserData,
    DriveUploadResult& outResult,
    std::string& outError);

} // namespace ols
