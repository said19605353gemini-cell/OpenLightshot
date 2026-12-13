#include "crypto_util.h"
#include "json_util.h"
#include <cstdio>
#include <string>

namespace {

int g_failures = 0;

void Check(bool cond, const char* name) {
    if (!cond) {
        printf("[FAIL] %s\n", name);
        ++g_failures;
    } else {
        printf("[PASS] %s\n", name);
    }
}

} // namespace

int main() {
    using namespace ols;

    std::string sample = R"({"id":"1AbC","name":"Ekran G\u00f6r\u00fcnt\u00fcs\u00fc.png","shared":true})";
    JsonValue doc;
    Check(JsonValue::Parse(sample, doc) && doc.Get("name").AsString() == "Ekran Görüntüsü.png", "JSON parse & unicode");

    Check(Sha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA-256 empty");
    Check(Sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 abc");

    std::string verifier = GeneratePkceCodeVerifier();
    std::string challenge = ComputePkceCodeChallengeS256(verifier);
    Check(verifier.size() >= 43 && challenge.size() == 43 && challenge.find('=') == std::string::npos, "PKCE S256");

    const uint8_t b[] = { 0xFB, 0xFF, 0xBF };
    Check(Base64UrlEncode(b, 3) == "-_-_", "Base64URL");

    printf("Total failures: %d\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
