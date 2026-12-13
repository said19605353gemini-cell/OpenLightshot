#include "gdrive.h"
#include "crypto_util.h"
#include "http_client.h"
#include "json_util.h"
#include "win7_compat.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <shellapi.h>
#include <cstdio>
#include <cstring>

namespace ols {

namespace {

std::string ExtractGoogleError(const HttpResponse& resp) {
    if (!resp.errorMessage.empty()) {
        return resp.errorMessage;
    }
    JsonValue doc;
    if (JsonValue::Parse(resp.body, doc) && doc.IsObject()) {
        if (doc.Has("error_description")) {
            return doc.Get("error_description").AsString();
        }
        const JsonValue& err = doc.Get("error");
        if (err.IsString()) return err.AsString();
        if (err.IsObject() && err.Has("message")) {
            return err.Get("message").AsString();
        }
    }
    if (!resp.body.empty()) {
        return "HTTP " + std::to_string(resp.statusCode) + ": " + resp.body.substr(0, 200);
    }
    return "HTTP " + std::to_string(resp.statusCode);
}

std::string UrlDecode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') {
            out.push_back(' ');
        } else if (s[i] == '%' && i + 2 < s.size()) {
            unsigned int v = 0;
            if (sscanf(s.substr(i + 1, 2).c_str(), "%x", &v) == 1) {
                out.push_back(static_cast<char>(v));
                i += 2;
            } else {
                out.push_back(s[i]);
            }
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

std::string GetQueryParam(const std::string& query, const std::string& key) {
    size_t start = 0;
    while (start < query.size()) {
        size_t amp = query.find('&', start);
        if (amp == std::string::npos) amp = query.size();
        size_t eq = query.find('=', start);
        if (eq != std::string::npos && eq < amp) {
            std::string k = UrlDecode(query.substr(start, eq - start));
            if (k == key) {
                return UrlDecode(query.substr(eq + 1, amp - eq - 1));
            }
        }
        start = amp + 1;
    }
    return std::string();
}

std::string EscapeDriveQueryString(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '\\' || c == '\'') out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

void SendHttpResponseAndClose(SOCKET clientSock, int status, const std::string& title, const std::string& bodyText, bool success) {
    std::string color = success ? "#2E7D32" : "#C62828";
    std::string html =
        "<!DOCTYPE html><html lang=\"tr\"><head><meta charset=\"utf-8\">"
        "<title>OpenLightshot</title>"
        "<style>body{font-family:'Segoe UI',Arial,sans-serif;background:#1e1e24;color:#f5f5f7;"
        "display:flex;align-items:center;justify-content:center;height:100vh;margin:0;}"
        ".card{background:#2a2a33;border-radius:12px;padding:32px 40px;max-width:460px;text-align:center;"
        "box-shadow:0 12px 32px rgba(0,0,0,0.45);border-top:4px solid " + color + ";}"
        "h2{margin:0 0 12px;font-size:22px;}p{color:#c9c9d4;line-height:1.5;margin:0;}</style></head>"
        "<body><div class=\"card\"><h2>" + title + "</h2><p>" + bodyText + "</p></div></body></html>";

    char header[256];
    sprintf(header,
        "HTTP/1.1 %d OK\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n\r\n",
        status, html.size());

    std::string full = std::string(header) + html;
    send(clientSock, full.data(), static_cast<int>(full.size()), 0);
    shutdown(clientSock, SD_BOTH);
    closesocket(clientSock);
}

void NotifyStatus(StatusCallback cb, void* userData, const std::string& msg) {
    if (cb) cb(msg, userData);
}

bool FindOrCreateDriveFolder(AppConfig& config, std::string& outFolderId, std::string& outError, int* outHttpStatus = nullptr) {
    if (outHttpStatus) *outHttpStatus = 0;
    std::string folderName = config.driveFolderName.empty() ? "OpenLightshot" : config.driveFolderName;
    HttpHeaders authHeaders = { { "Authorization", "Bearer " + config.accessToken } };

    // Verify cached folderId still exists and isn't trashed
    if (!config.driveFolderId.empty()) {
        std::string checkUrl = "https://www.googleapis.com/drive/v3/files/" +
                               UrlEncode(config.driveFolderId) + "?fields=id,name,trashed";
        HttpResponse checkResp = HttpClient::Get(checkUrl, authHeaders);
        if (checkResp.statusCode == 401) {
            if (outHttpStatus) *outHttpStatus = 401;
            return false;
        }
        if (checkResp.Is2xx()) {
            JsonValue doc;
            if (JsonValue::Parse(checkResp.body, doc) && !doc.Get("trashed").AsBool(false)) {
                outFolderId = config.driveFolderId;
                return true;
            }
        }
        config.driveFolderId.clear();
    }

    // Search for existing folder by name
    std::string q = "mimeType='application/vnd.google-apps.folder' and name='" +
                    EscapeDriveQueryString(folderName) + "' and trashed=false";
    std::string searchUrl = "https://www.googleapis.com/drive/v3/files?q=" + UrlEncode(q) +
                            "&fields=files(id,name)&pageSize=1";

    HttpResponse searchResp = HttpClient::Get(searchUrl, authHeaders);
    if (outHttpStatus) *outHttpStatus = searchResp.statusCode;
    if (!searchResp.Is2xx()) {
        outError = "Klasör arama hatası: " + ExtractGoogleError(searchResp);
        return false;
    }

    JsonValue searchDoc;
    if (JsonValue::Parse(searchResp.body, searchDoc)) {
        const auto& files = searchDoc.Get("files").AsArray();
        if (!files.empty()) {
            outFolderId = files[0].Get("id").AsString();
            if (!outFolderId.empty()) {
                config.driveFolderId = outFolderId;
                SaveConfig(config);
                return true;
            }
        }
    }

    // Create new folder
    JsonValue meta = JsonValue::MakeObject();
    meta.Set("name", JsonValue(folderName));
    meta.Set("mimeType", JsonValue("application/vnd.google-apps.folder"));

    HttpResponse createResp = HttpClient::PostJson(
        "https://www.googleapis.com/drive/v3/files?fields=id",
        meta.Dump(false),
        authHeaders);
    if (outHttpStatus) *outHttpStatus = createResp.statusCode;
    if (!createResp.Is2xx()) {
        outError = "Klasör oluşturma hatası: " + ExtractGoogleError(createResp);
        return false;
    }

    JsonValue createDoc;
    if (!JsonValue::Parse(createResp.body, createDoc) || createDoc.Get("id").AsString().empty()) {
        outError = "Google Drive klasör ID'si okunamadı.";
        return false;
    }

    outFolderId = createDoc.Get("id").AsString();
    config.driveFolderId = outFolderId;
    SaveConfig(config);
    return true;
}

} // namespace

bool ImportClientSecretJsonText(
    const std::string& jsonText,
    std::string& outClientId,
    std::string& outClientSecret,
    std::string& outError) {

    JsonValue root;
    std::string parseErr;
    if (!JsonValue::Parse(jsonText, root, &parseErr) || !root.IsObject()) {
        outError = "Geçersiz JSON dosyası: " + parseErr;
        return false;
    }

    const JsonValue* block = nullptr;
    if (root.Has("installed") && root.Get("installed").IsObject()) {
        block = &root.Get("installed");
    } else if (root.Has("web") && root.Get("web").IsObject()) {
        block = &root.Get("web");
    } else if (root.Has("client_id")) {
        block = &root;
    }

    if (!block) {
        outError = "JSON içinde 'installed' veya 'web' OAuth istemci bilgisi bulunamadı.";
        return false;
    }

    std::string cid = block->Get("client_id").AsString();
    std::string csec = block->Get("client_secret").AsString();
    if (cid.empty()) {
        outError = "JSON içinde client_id alanı boş.";
        return false;
    }

    outClientId = cid;
    outClientSecret = csec;
    return true;
}

bool ImportClientSecretJsonFile(
    const std::wstring& filePath,
    std::string& outClientId,
    std::string& outClientSecret,
    std::string& outError) {

    std::string content;
    if (!ReadAllBytesW(filePath, content)) {
        outError = "Seçilen JSON dosyası okunamadı.";
        return false;
    }
    return ImportClientSecretJsonText(content, outClientId, outClientSecret, outError);
}

bool StartGoogleOAuthFlow(
    AppConfig& config,
    HANDLE cancelEvent,
    StatusCallback statusCb,
    void* statusUserData,
    std::string& outError) {

    if (config.clientId.empty()) {
        outError = "Google OAuth Client ID ayarlanmamış. Önce Client ID girin veya OAuth JSON dosyasını yükleyin.";
        return false;
    }

    // Bind local loopback TCP listener on 127.0.0.1:0
    SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSock == INVALID_SOCKET) {
        outError = "Yerel OAuth sunucusu başlatılamadı (socket hatası).";
        return false;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;

    if (bind(listenSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR ||
        listen(listenSock, 4) == SOCKET_ERROR) {
        closesocket(listenSock);
        outError = "Yerel OAuth portu dinlenemedi.";
        return false;
    }

    sockaddr_in boundAddr{};
    int addrLen = sizeof(boundAddr);
    if (getsockname(listenSock, reinterpret_cast<sockaddr*>(&boundAddr), &addrLen) == SOCKET_ERROR) {
        closesocket(listenSock);
        outError = "Yerel OAuth port numarası alınamadı.";
        return false;
    }
    unsigned short port = ntohs(boundAddr.sin_port);

    char redirectBuf[128];
    sprintf(redirectBuf, "http://127.0.0.1:%u/callback", static_cast<unsigned>(port));
    std::string redirectUri(redirectBuf);

    std::string verifier = GeneratePkceCodeVerifier();
    std::string challenge = ComputePkceCodeChallengeS256(verifier);
    std::string state = GenerateOAuthState();

    std::string authUrl =
        "https://accounts.google.com/o/oauth2/v2/auth?"
        "client_id=" + UrlEncode(config.clientId) +
        "&redirect_uri=" + UrlEncode(redirectUri) +
        "&response_type=code"
        "&scope=" + UrlEncode("https://www.googleapis.com/auth/drive.file") +
        "&access_type=offline"
        "&prompt=consent"
        "&code_challenge=" + UrlEncode(challenge) +
        "&code_challenge_method=S256"
        "&state=" + UrlEncode(state);

    NotifyStatus(statusCb, statusUserData, "Tarayıcıda Google girişi bekleniyor...");

    std::wstring wAuthUrl = Utf8ToWide(authUrl);
    HINSTANCE execRes = ShellExecuteW(nullptr, L"open", wAuthUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(execRes) <= 32) {
        closesocket(listenSock);
        outError = "Tarayıcı açılamadı. Varsayılan tarayıcı ayarınızı kontrol edin.";
        return false;
    }

    // Wait up to 180 seconds for callback
    std::string authCode;
    std::string oauthErr;
    DWORD startTick = GetTickCount();
    bool gotCallback = false;

    while (!gotCallback) {
        if (cancelEvent && WaitForSingleObject(cancelEvent, 0) == WAIT_OBJECT_0) {
            closesocket(listenSock);
            outError = "Google Drive bağlantısı iptal edildi.";
            return false;
        }
        if (GetTickCount() - startTick > 180000) {
            closesocket(listenSock);
            outError = "Google girişi zaman aşımına uğradı (3 dakika).";
            return false;
        }

        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(listenSock, &readSet);
        timeval tv{};
        tv.tv_sec = 0;
        tv.tv_usec = 250000; // 250ms poll so cancelEvent stays responsive

        int sel = select(0, &readSet, nullptr, nullptr, &tv);
        if (sel <= 0) continue;

        SOCKET clientSock = accept(listenSock, nullptr, nullptr);
        if (clientSock == INVALID_SOCKET) continue;

        char reqBuf[8192] = {};
        int recvBytes = recv(clientSock, reqBuf, sizeof(reqBuf) - 1, 0);
        if (recvBytes <= 0) {
            closesocket(clientSock);
            continue;
        }
        std::string req(reqBuf, static_cast<size_t>(recvBytes));

        // Parse first line: GET /callback?code=...&state=... HTTP/1.1
        size_t sp1 = req.find(' ');
        size_t sp2 = (sp1 != std::string::npos) ? req.find(' ', sp1 + 1) : std::string::npos;
        if (sp1 == std::string::npos || sp2 == std::string::npos) {
            SendHttpResponseAndClose(clientSock, 400, "Geçersiz İstek", "OAuth yanıtı ayrıştırılamadı.", false);
            continue;
        }
        std::string target = req.substr(sp1 + 1, sp2 - sp1 - 1);

        // Ignore favicon or non-callback requests from browser
        if (target.compare(0, 9, "/callback") != 0) {
            SendHttpResponseAndClose(clientSock, 404, "Bulunamadı", "Geçersiz yol.", false);
            continue;
        }

        size_t qPos = target.find('?');
        std::string query = (qPos != std::string::npos) ? target.substr(qPos + 1) : "";
        std::string errParam = GetQueryParam(query, "error");
        std::string retState = GetQueryParam(query, "state");
        std::string codeParam = GetQueryParam(query, "code");

        if (!errParam.empty()) {
            oauthErr = "Google yetkilendirme reddedildi: " + errParam;
            SendHttpResponseAndClose(
                clientSock, 200, "Bağlantı İptal Edildi",
                "Yetkilendirme tamamlanamadı. OpenLightshot penceresine dönebilirsiniz.", false);
            gotCallback = true;
        } else if (retState != state) {
            oauthErr = "Güvenlik doğrulaması (state) uyuşmadı.";
            SendHttpResponseAndClose(
                clientSock, 400, "Güvenlik Hatası",
                "OAuth state doğrulaması başarısız oldu.", false);
            gotCallback = true;
        } else if (codeParam.empty()) {
            oauthErr = "Yetkilendirme kodu (code) alınamadı.";
            SendHttpResponseAndClose(
                clientSock, 400, "Eksik Kod",
                "Google yetkilendirme kodu bulunamadı.", false);
            gotCallback = true;
        } else {
            authCode = codeParam;
            SendHttpResponseAndClose(
                clientSock, 200, "Google Drive Bağlantısı Tamamlandı!",
                "OpenLightshot hesabınıza başarıyla bağlandı. Bu tarayıcı sekmesini kapatabilirsiniz.", true);
            gotCallback = true;
        }
    }

    closesocket(listenSock);

    if (!oauthErr.empty()) {
        outError = oauthErr;
        return false;
    }

    NotifyStatus(statusCb, statusUserData, "Erişim anahtarı alınıyor...");

    std::string form =
        "code=" + UrlEncode(authCode) +
        "&client_id=" + UrlEncode(config.clientId) +
        "&redirect_uri=" + UrlEncode(redirectUri) +
        "&grant_type=authorization_code"
        "&code_verifier=" + UrlEncode(verifier);
    if (!config.clientSecret.empty()) {
        form += "&client_secret=" + UrlEncode(config.clientSecret);
    }

    HttpResponse tokResp = HttpClient::PostForm("https://oauth2.googleapis.com/token", form);
    if (!tokResp.Is2xx()) {
        outError = "Token alma hatası: " + ExtractGoogleError(tokResp);
        return false;
    }

    JsonValue tokDoc;
    if (!JsonValue::Parse(tokResp.body, tokDoc) || tokDoc.Get("access_token").AsString().empty()) {
        outError = "Token yanıtı geçersiz.";
        return false;
    }

    config.accessToken = tokDoc.Get("access_token").AsString();
    std::string newRefresh = tokDoc.Get("refresh_token").AsString();
    if (!newRefresh.empty()) {
        config.refreshToken = newRefresh;
    }
    int64_t expiresIn = tokDoc.Get("expires_in").AsInt64(3600);
    config.tokenExpiryEpoch = CurrentUnixSeconds() + expiresIn;
    config.driveFolderId.clear();

    // Fetch user email for display
    NotifyStatus(statusCb, statusUserData, "Hesap bilgileri doğrulanıyor...");
    HttpHeaders authHeaders = { { "Authorization", "Bearer " + config.accessToken } };
    HttpResponse aboutResp = HttpClient::Get(
        "https://www.googleapis.com/drive/v3/about?fields=user(emailAddress,displayName)",
        authHeaders);
    if (aboutResp.Is2xx()) {
        JsonValue aboutDoc;
        if (JsonValue::Parse(aboutResp.body, aboutDoc)) {
            std::string email = aboutDoc.Get("user").Get("emailAddress").AsString();
            if (!email.empty()) {
                config.accountEmail = email;
            }
        }
    }

    SaveConfig(config);
    return true;
}

bool EnsureValidAccessToken(AppConfig& config, bool forceRefresh, std::string& outError) {
    if (!config.IsConnected()) {
        outError = "Google Drive hesabı bağlı değil.";
        return false;
    }

    int64_t now = CurrentUnixSeconds();
    if (!forceRefresh && !config.accessToken.empty() && config.tokenExpiryEpoch > now + 60) {
        return true;
    }

    if (config.refreshToken.empty()) {
        outError = "Oturum süresi doldu ve yenileme anahtarı (refresh_token) yok. Hesabı yeniden bağlayın.";
        return false;
    }
    if (config.clientId.empty()) {
        outError = "Client ID eksik olduğu için oturum yenilenemiyor.";
        return false;
    }

    std::string form =
        "client_id=" + UrlEncode(config.clientId) +
        "&refresh_token=" + UrlEncode(config.refreshToken) +
        "&grant_type=refresh_token";
    if (!config.clientSecret.empty()) {
        form += "&client_secret=" + UrlEncode(config.clientSecret);
    }

    HttpResponse resp = HttpClient::PostForm("https://oauth2.googleapis.com/token", form);
    if (!resp.Is2xx()) {
        outError = "Oturum yenileme hatası: " + ExtractGoogleError(resp);
        return false;
    }

    JsonValue doc;
    if (!JsonValue::Parse(resp.body, doc) || doc.Get("access_token").AsString().empty()) {
        outError = "Yenileme yanıtı geçersiz.";
        return false;
    }

    config.accessToken = doc.Get("access_token").AsString();
    int64_t expiresIn = doc.Get("expires_in").AsInt64(3600);
    config.tokenExpiryEpoch = CurrentUnixSeconds() + expiresIn;
    SaveConfig(config);
    return true;
}

bool ParseAppsScriptUploadResponse(
    const std::string& body,
    const std::string& fallbackName,
    bool fallbackPublic,
    DriveUploadResult& outResult,
    std::string& outError) {

    JsonValue doc;
    std::string parseErr;
    if (!JsonValue::Parse(body, doc, &parseErr) || !doc.IsObject()) {
        outError = "Apps Script geçersiz yanıt döndürdü. Web App erişiminin 'Herkes (Anyone)' olduğundan emin olun.";
        return false;
    }
    if (!doc.Get("ok").AsBool(false)) {
        std::string err = doc.Get("error").AsString();
        outError = !err.empty() ? ("Apps Script hatası: " + err) : "Apps Script yüklemesi başarısız.";
        return false;
    }

    std::string id = doc.Get("id").AsString();
    std::string pubUrl = doc.Get("publicUrl").AsString();
    std::string viewUrl = doc.Get("viewUrl").AsString();
    if (pubUrl.empty() && !viewUrl.empty()) pubUrl = viewUrl;
    if (pubUrl.empty() && !id.empty()) {
        pubUrl = "https://drive.google.com/file/d/" + id + "/view?usp=sharing";
    }
    if (pubUrl.empty()) {
        outError = "Apps Script yanıtında paylaşım linki bulunamadı.";
        return false;
    }

    outResult.fileId = id;
    outResult.fileName = doc.Get("name").AsStringOr(fallbackName);
    outResult.publicUrl = pubUrl;
    outResult.viewUrl = !viewUrl.empty() ? viewUrl : pubUrl;
    outResult.isPublic = doc.Has("isPublic") ? doc.Get("isPublic").AsBool(fallbackPublic) : fallbackPublic;
    return true;
}

bool TestAppsScriptBridge(const std::string& url, std::string& outError) {
    if (url.empty()) {
        outError = "Web App URL boş.";
        return false;
    }
    if (url.compare(0, 8, "https://") != 0) {
        outError = "URL 'https://' ile başlamalıdır (ör. https://script.google.com/macros/s/.../exec).";
        return false;
    }
    HttpResponse resp = HttpClient::Get(url);
    if (!resp.Is2xx()) {
        outError = !resp.errorMessage.empty() ? resp.errorMessage : ("HTTP " + std::to_string(resp.statusCode));
        return false;
    }
    JsonValue doc;
    if (!JsonValue::Parse(resp.body, doc) || !doc.IsObject() || !doc.Get("ok").AsBool(false)) {
        outError = "Geçersiz yanıt. Google Apps Script dağıtımında 'Erişimi olanlar: Herkes (Anyone)' seçili olmalıdır.";
        return false;
    }
    return true;
}

bool UploadScreenshotAndCreatePublicLink(
    AppConfig& config,
    const std::vector<uint8_t>& pngBytes,
    const std::string& fileName,
    StatusCallback progressCb,
    void* progressUserData,
    DriveUploadResult& outResult,
    std::string& outError) {

    if (pngBytes.empty()) {
        outError = "Yüklenecek görsel verisi boş.";
        return false;
    }

    if (config.driveAuthMode == "apps_script") {
        if (config.appsScriptUrl.empty()) {
            outError = "Google Apps Script Web App URL'si ayarlanmamış.";
            return false;
        }
        NotifyStatus(progressCb, progressUserData, "Apps Script üzerinden Google Drive'a yükleniyor...");
        bool makePublic = (config.shareMode != "private");

        JsonValue req = JsonValue::MakeObject();
        req.Set("fileName", JsonValue(fileName));
        req.Set("folderName", JsonValue(config.driveFolderName.empty() ? std::string("OpenLightshot") : config.driveFolderName));
        req.Set("shareMode", JsonValue(makePublic ? std::string("public") : std::string("private")));
        req.Set("linkMode", JsonValue(config.linkMode));
        req.Set("token", JsonValue(config.appsScriptToken));
        req.Set("imageBase64", JsonValue(Base64Encode(pngBytes.data(), pngBytes.size())));

        HttpResponse resp = HttpClient::PostJson(config.appsScriptUrl, req.Dump(false));
        if (!resp.Is2xx()) {
            outError = !resp.errorMessage.empty() ? resp.errorMessage : ("Apps Script HTTP " + std::to_string(resp.statusCode));
            return false;
        }
        return ParseAppsScriptUploadResponse(resp.body, fileName, makePublic, outResult, outError);
    }

    NotifyStatus(progressCb, progressUserData, "Google Drive oturumu doğrulanıyor...");
    if (!EnsureValidAccessToken(config, false, outError)) {
        return false;
    }

    auto doUploadAttempt = [&](bool& retriedAuth) -> bool {
        NotifyStatus(progressCb, progressUserData, "Hedef klasör hazırlanıyor...");
        std::string folderId;
        int folderStatus = 0;
        if (!FindOrCreateDriveFolder(config, folderId, outError, &folderStatus)) {
            if (folderStatus == 401 && !retriedAuth) {
                retriedAuth = true;
                outError.clear();
                EnsureValidAccessToken(config, true, outError);
            }
            return false;
        }

        NotifyStatus(progressCb, progressUserData, "Ekran görüntüsü Google Drive'a yükleniyor...");
        JsonValue meta = JsonValue::MakeObject();
        meta.Set("name", JsonValue(fileName));
        JsonValue parents = JsonValue::MakeArray();
        parents.Push(JsonValue(folderId));
        meta.Set("parents", parents);

        HttpHeaders authHeaders = { { "Authorization", "Bearer " + config.accessToken } };
        HttpResponse upResp = HttpClient::PostMultipartRelated(
            "https://www.googleapis.com/upload/drive/v3/files?uploadType=multipart&fields=id,name,webViewLink,webContentLink",
            meta.Dump(false),
            pngBytes,
            "image/png",
            authHeaders);

        if (upResp.statusCode == 401 && !retriedAuth) {
            retriedAuth = true;
            if (EnsureValidAccessToken(config, true, outError)) {
                return false; // signal retry
            }
            return false;
        }

        if (!upResp.Is2xx()) {
            outError = "Yükleme hatası: " + ExtractGoogleError(upResp);
            return false;
        }

        JsonValue upDoc;
        if (!JsonValue::Parse(upResp.body, upDoc) || upDoc.Get("id").AsString().empty()) {
            outError = "Yüklenen dosya ID'si Google Drive'dan alınamadı.";
            return false;
        }

        std::string fileId = upDoc.Get("id").AsString();
        std::string webViewLink = upDoc.Get("webViewLink").AsString();
        bool makePublic = (config.shareMode != "private");

        if (makePublic) {
            NotifyStatus(progressCb, progressUserData, "Herkese açık (kilitsiz) paylaşım linki oluşturuluyor...");
            JsonValue permBody = JsonValue::MakeObject();
            permBody.Set("role", JsonValue("reader"));
            permBody.Set("type", JsonValue("anyone"));

            std::string permUrl = "https://www.googleapis.com/drive/v3/files/" + UrlEncode(fileId) + "/permissions";
            HttpResponse permResp = HttpClient::PostJson(permUrl, permBody.Dump(false), authHeaders);
            if (!permResp.Is2xx()) {
                outError = "Herkese açık izin hatası: " + ExtractGoogleError(permResp);
                return false;
            }
        } else {
            NotifyStatus(progressCb, progressUserData, "Kilitli (özel) Google Drive linki hazırlanıyor...");
        }

        outResult.fileId = fileId;
        outResult.fileName = upDoc.Get("name").AsStringOr(fileName);
        outResult.isPublic = makePublic;
        outResult.viewUrl = !webViewLink.empty()
            ? webViewLink
            : ("https://drive.google.com/file/d/" + fileId + "/view?usp=sharing");

        if (makePublic && config.linkMode == "direct") {
            outResult.publicUrl = "https://lh3.googleusercontent.com/d/" + fileId;
        } else {
            outResult.publicUrl = "https://drive.google.com/file/d/" + fileId + "/view?usp=sharing";
        }
        return true;
    };

    bool retried = false;
    if (doUploadAttempt(retried)) {
        return true;
    }
    if (retried && outError.empty()) {
        return doUploadAttempt(retried);
    }
    return false;
}

} // namespace ols
