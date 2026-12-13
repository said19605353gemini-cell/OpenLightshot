#include "http_client.h"
#include "crypto_util.h"
#include "win7_compat.h"
#include <windows.h>
#include <winhttp.h>
#include <cstdio>
#include <cstring>

namespace ols {

namespace {

WinLock& ProxyLock() {
    static WinLock lock;
    return lock;
}

ProxyConfig& StoredProxy() {
    static ProxyConfig cfg;
    return cfg;
}

ProxyConfig GetProxyCopy() {
    WinGuard g(ProxyLock());
    return StoredProxy();
}

std::string FormatWinHttpError(DWORD err) {
    wchar_t* msgBuf = nullptr;
    HMODULE hWinHttp = GetModuleHandleW(L"winhttp.dll");
    DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    if (hWinHttp) flags |= FORMAT_MESSAGE_FROM_HMODULE;

    FormatMessageW(
        flags, hWinHttp, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&msgBuf), 0, nullptr);

    std::string result;
    char codeBuf[32];
    sprintf(codeBuf, "WinHTTP hata %lu", static_cast<unsigned long>(err));
    result = codeBuf;
    if (msgBuf) {
        std::string msg = WideToUtf8(msgBuf);
        while (!msg.empty() && (msg.back() == '\r' || msg.back() == '\n')) msg.pop_back();
        if (!msg.empty()) {
            result += ": " + msg;
        }
        LocalFree(msgBuf);
    }

    if (err == ERROR_WINHTTP_SECURE_FAILURE) {
        result += " (TLS 1.2 hatası: Windows 7 kullanıyorsanız KB3140245 güncellemesinin yüklü olduğundan emin olun.)";
    }
    return result;
}

HttpResponse ExecuteRequest(
    const std::string& method,
    const std::string& url,
    const HttpHeaders& headers,
    const void* bodyData,
    size_t bodySize) {

    HttpResponse resp;
    std::wstring wUrl = Utf8ToWide(url);

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[512] = {};
    wchar_t pathBuf[4096] = {};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = _countof(hostBuf);
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = _countof(pathBuf);

    if (!WinHttpCrackUrl(wUrl.c_str(), static_cast<DWORD>(wUrl.size()), 0, &uc)) {
        resp.errorMessage = "Geçersiz URL: " + url;
        return resp;
    }

    std::wstring wHost(uc.lpszHostName, uc.dwHostNameLength);
    std::wstring wPath(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (wPath.empty()) wPath = L"/";

    ProxyConfig proxy = GetProxyCopy();
    HINTERNET hSession = nullptr;
    if (proxy.mode == "none") {
        hSession = WinHttpOpen(
            L"OpenLightshot/1.0",
            WINHTTP_ACCESS_TYPE_NO_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0);
    } else if (proxy.mode == "manual" && !proxy.host.empty() && proxy.port > 0) {
        std::wstring wProxy = Utf8ToWide(proxy.host + ":" + std::to_string(proxy.port));
        hSession = WinHttpOpen(
            L"OpenLightshot/1.0",
            WINHTTP_ACCESS_TYPE_NAMED_PROXY,
            wProxy.c_str(),
            L"<local>",
            0);
    } else {
        hSession = WinHttpOpen(
            L"OpenLightshot/1.0",
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0);
        if (!hSession) {
            hSession = WinHttpOpen(
                L"OpenLightshot/1.0",
                WINHTTP_ACCESS_TYPE_NO_PROXY,
                WINHTTP_NO_PROXY_NAME,
                WINHTTP_NO_PROXY_BYPASS,
                0);
        }
    }
    if (!hSession) {
        resp.errorMessage = FormatWinHttpError(GetLastError());
        return resp;
    }

    EnableWinHttpTls12(hSession);
    WinHttpSetTimeouts(hSession, 10000, 15000, 30000, 60000);

    HINTERNET hConnect = WinHttpConnect(hSession, wHost.c_str(), uc.nPort, 0);
    if (!hConnect) {
        resp.errorMessage = FormatWinHttpError(GetLastError());
        WinHttpCloseHandle(hSession);
        return resp;
    }

    DWORD reqFlags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    std::wstring wMethod = Utf8ToWide(method);
    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect,
        wMethod.c_str(),
        wPath.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        reqFlags);
    if (!hRequest) {
        resp.errorMessage = FormatWinHttpError(GetLastError());
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return resp;
    }

    DWORD redirectPolicy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(hRequest, WINHTTP_OPTION_REDIRECT_POLICY, &redirectPolicy, sizeof(redirectPolicy));

    if (proxy.mode == "manual" && proxy.useAuth && !proxy.user.empty()) {
        std::wstring wUser = Utf8ToWide(proxy.user);
        std::wstring wPass = Utf8ToWide(proxy.pass);
        WinHttpSetCredentials(
            hRequest,
            WINHTTP_AUTH_TARGET_PROXY,
            WINHTTP_AUTH_SCHEME_BASIC,
            wUser.c_str(),
            wPass.c_str(),
            nullptr);
    }

    std::wstring allHeaders;
    for (const auto& kv : headers) {
        allHeaders += Utf8ToWide(kv.first + ": " + kv.second + "\r\n");
    }

    BOOL sent = WinHttpSendRequest(
        hRequest,
        allHeaders.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : allHeaders.c_str(),
        allHeaders.empty() ? 0 : static_cast<DWORD>(allHeaders.size()),
        bodySize > 0 ? const_cast<void*>(bodyData) : WINHTTP_NO_REQUEST_DATA,
        static_cast<DWORD>(bodySize),
        static_cast<DWORD>(bodySize),
        0);

    if (!sent) {
        resp.errorMessage = FormatWinHttpError(GetLastError());
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return resp;
    }

    if (!WinHttpReceiveResponse(hRequest, nullptr)) {
        resp.errorMessage = FormatWinHttpError(GetLastError());
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return resp;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    if (WinHttpQueryHeaders(
            hRequest,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &statusCode,
            &statusSize,
            WINHTTP_NO_HEADER_INDEX)) {
        resp.statusCode = static_cast<int>(statusCode);
    }

    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &avail)) {
            resp.errorMessage = FormatWinHttpError(GetLastError());
            break;
        }
        if (avail == 0) break;

        size_t curSize = resp.body.size();
        resp.body.resize(curSize + avail);
        DWORD readBytes = 0;
        if (!WinHttpReadData(hRequest, &resp.body[curSize], avail, &readBytes)) {
            resp.errorMessage = FormatWinHttpError(GetLastError());
            break;
        }
        resp.body.resize(curSize + readBytes);
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return resp;
}

} // namespace

void HttpClient::SetProxyConfig(const ProxyConfig& proxy) {
    WinGuard g(ProxyLock());
    StoredProxy() = proxy;
}

HttpResponse HttpClient::Get(const std::string& url, const HttpHeaders& headers) {
    return ExecuteRequest("GET", url, headers, nullptr, 0);
}

HttpResponse HttpClient::PostForm(const std::string& url, const std::string& formBody, const HttpHeaders& headers) {
    HttpHeaders h = headers;
    h.push_back({ "Content-Type", "application/x-www-form-urlencoded; charset=utf-8" });
    return ExecuteRequest("POST", url, h, formBody.data(), formBody.size());
}

HttpResponse HttpClient::PostJson(const std::string& url, const std::string& jsonBody, const HttpHeaders& headers) {
    HttpHeaders h = headers;
    h.push_back({ "Content-Type", "application/json; charset=utf-8" });
    return ExecuteRequest("POST", url, h, jsonBody.data(), jsonBody.size());
}

HttpResponse HttpClient::PostMultipartRelated(
    const std::string& url,
    const std::string& metadataJson,
    const std::vector<uint8_t>& binaryData,
    const std::string& mimeType,
    const HttpHeaders& headers) {

    std::string boundary = "openlightshot_boundary_" + GenerateOAuthState();

    std::string part1;
    part1 += "--" + boundary + "\r\n";
    part1 += "Content-Type: application/json; charset=UTF-8\r\n\r\n";
    part1 += metadataJson + "\r\n";
    part1 += "--" + boundary + "\r\n";
    part1 += "Content-Type: " + mimeType + "\r\n\r\n";

    std::string closing = "\r\n--" + boundary + "--\r\n";

    std::vector<uint8_t> payload;
    payload.reserve(part1.size() + binaryData.size() + closing.size());
    payload.insert(payload.end(), part1.begin(), part1.end());
    payload.insert(payload.end(), binaryData.begin(), binaryData.end());
    payload.insert(payload.end(), closing.begin(), closing.end());

    HttpHeaders h = headers;
    h.push_back({ "Content-Type", "multipart/related; boundary=" + boundary });

    return ExecuteRequest("POST", url, h, payload.data(), payload.size());
}

} // namespace ols
