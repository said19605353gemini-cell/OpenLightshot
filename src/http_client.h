#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ols {

struct HttpResponse {
    int statusCode = 0;
    std::string body;
    std::string errorMessage;

    bool Is2xx() const { return statusCode >= 200 && statusCode < 300; }
};

struct ProxyConfig {
    std::string mode = "system"; // "none", "system", "manual"
    std::string host;
    int port = 8080;
    bool useAuth = false;
    std::string user;
    std::string pass;
};

using HttpHeaders = std::vector<std::pair<std::string, std::string>>;

class HttpClient {
public:
    static void SetProxyConfig(const ProxyConfig& proxy);
    static HttpResponse Get(const std::string& url, const HttpHeaders& headers = {});
    static HttpResponse PostForm(const std::string& url, const std::string& formBody, const HttpHeaders& headers = {});
    static HttpResponse PostJson(const std::string& url, const std::string& jsonBody, const HttpHeaders& headers = {});
    static HttpResponse PostMultipartRelated(
        const std::string& url,
        const std::string& metadataJson,
        const std::vector<uint8_t>& binaryData,
        const std::string& mimeType,
        const HttpHeaders& headers = {});
};

} // namespace ols
