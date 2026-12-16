#include "annotations.h"
#include "capture.h"
#include "config.h"
#include "crypto_util.h"
#include "gdrive.h"
#include "json_util.h"
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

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

void TestJson() {
    using namespace ols;
    std::string sample = R"({
        "id": "1AbCdEfG",
        "name": "Ekran G\u00f6r\u00fcnt\u00fcs\u00fc.png",
        "size": 12345,
        "shared": true,
        "parents": ["folder123"],
        "user": { "emailAddress": "test@gmail.com" }
    })";

    JsonValue doc;
    std::string err;
    Check(JsonValue::Parse(sample, doc, &err), "JSON parse Drive response");
    Check(doc.IsObject(), "JSON root is object");
    Check(doc.Get("id").AsString() == "1AbCdEfG", "JSON string field");
    Check(doc.Get("name").AsString() == "Ekran Görüntüsü.png", "JSON unicode \\uXXXX decoding");
    Check(doc.Get("size").AsInt() == 12345, "JSON integer field");
    Check(doc.Get("shared").AsBool() == true, "JSON bool field");
    Check(doc.Get("parents").AsArray().size() == 1 && doc.Get("parents").AsArray()[0].AsString() == "folder123", "JSON array field");
    Check(doc.Get("user").Get("emailAddress").AsString() == "test@gmail.com", "JSON nested object");

    std::string dumped = doc.Dump(true);
    JsonValue roundtrip;
    Check(JsonValue::Parse(dumped, roundtrip), "JSON roundtrip re-parse");
    Check(roundtrip.Get("name").AsString() == "Ekran Görüntüsü.png", "JSON roundtrip UTF-8 preserved");
}

void TestSha256AndPkce() {
    using namespace ols;
    // NIST SHA-256 vectors
    Check(Sha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "SHA-256 empty string");
    Check(Sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 'abc'");
    Check(Sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
          "SHA-256 448-bit NIST vector");

    // Base64URL without padding
    const uint8_t b[] = { 0xFB, 0xFF, 0xBF };
    Check(Base64UrlEncode(b, 3) == "-_-_", "Base64URL charset");

    std::string verifier = GeneratePkceCodeVerifier();
    Check(verifier.size() >= 43 && verifier.size() <= 128, "PKCE verifier length in [43,128]");
    std::string challenge = ComputePkceCodeChallengeS256(verifier);
    Check(challenge.size() == 43 && challenge.find('=') == std::string::npos, "PKCE S256 challenge 43 unpadded chars");
}

void TestDpapi() {
    using namespace ols;
    std::string secret = "ya29.a0AfH6SM_test_refresh_token_Türkçe_12345";
    std::string enc = DpapiProtectString(secret);
    Check(enc.compare(0, 6, "dpapi:") == 0, "DPAPI prefix present");
    std::string dec = DpapiUnprotectString(enc);
    Check(dec == secret, "DPAPI roundtrip");
}

void TestClientSecretImport() {
    using namespace ols;
    std::string installedJson = R"({
        "installed": {
            "client_id": "12345.apps.googleusercontent.com",
            "client_secret": "GOCSPX-abc123",
            "redirect_uris": ["http://localhost"]
        }
    })";
    std::string cid, csec, err;
    Check(ImportClientSecretJsonText(installedJson, cid, csec, err), "Import installed OAuth JSON");
    Check(cid == "12345.apps.googleusercontent.com" && csec == "GOCSPX-abc123", "Extracted installed client_id & secret");

    std::string webJson = R"({
        "web": {
            "client_id": "web999.apps.googleusercontent.com",
            "client_secret": "GOCSPX-web"
        }
    })";
    Check(ImportClientSecretJsonText(webJson, cid, csec, err), "Import web OAuth JSON");
    Check(cid == "web999.apps.googleusercontent.com" && csec == "GOCSPX-web", "Extracted web client_id & secret");
}

void TestGeometryAndPngRender() {
    using namespace ols;
    RECT r = NormalizeRect(100, 200, 40, 80);
    Check(r.left == 40 && r.top == 80 && r.right == 100 && r.bottom == 200, "NormalizeRect reverses swapped corners");

    RECT c = ClampRectToBounds(RECT{ -10, -5, 500, 400 }, 0, 0, 320, 240);
    Check(c.left == 0 && c.top == 0 && c.right == 320 && c.bottom == 240, "ClampRectToBounds clamps cleanly");

    // Synthetic 64x64 CapturedScreen + annotations -> PNG memory encoding
    CapturedScreen scr;
    scr.vw = 64;
    scr.vh = 64;
    std::vector<uint8_t> backing(64 * 64 * 4, 0xCC);
    scr.pixels = backing.data();

    std::vector<AnnotationItem> items;
    AnnotationItem arrow;
    arrow.tool = ToolType::Arrow;
    arrow.rect = RECT{ 8, 8, 56, 56 };
    arrow.color = 0xFFE53935;
    arrow.strokeWidth = 3;
    items.push_back(arrow);

    AnnotationItem blur;
    blur.tool = ToolType::Blur;
    blur.rect = RECT{ 10, 10, 30, 30 };
    blur.strokeWidth = 3;
    items.push_back(blur);

    auto bmp = RenderCroppedBitmap(scr, RECT{ 4, 4, 60, 60 }, items);
    scr.pixels = nullptr; // Do not let Release() touch vector memory
    Check(bmp != nullptr && bmp->GetWidth() == 56 && bmp->GetHeight() == 56, "RenderCroppedBitmap produces 56x56 bitmap");

    std::vector<uint8_t> png;
    Check(EncodePngToMemory(bmp.get(), png), "EncodePngToMemory succeeds");
    Check(png.size() > 32 && png[0] == 0x89 && png[1] == 0x50 && png[2] == 0x4E && png[3] == 0x47, "PNG magic bytes valid");
}

void TestConfigDefaultsAndCaptureWithCursor() {
    using namespace ols;
    AppConfig cfg;
    Check(cfg.shareMode == "public", "AppConfig default shareMode is public");
    Check(cfg.defaultFormat == "png", "AppConfig defaultFormat is png");
    Check(cfg.jpegQuality == 92, "AppConfig jpegQuality is 92");
    Check(cfg.proxyMode == "system", "AppConfig proxyMode is system");
    Check(cfg.language == "tr", "AppConfig language is tr");

    HistoryEntry he;
    Check(he.shareMode == "public", "HistoryEntry default shareMode is public");

    CapturedScreen scr;
    Check(CaptureVirtualScreen(scr, true), "CaptureVirtualScreen with cursor succeeds");
    Check(scr.vw > 0 && scr.vh > 0, "Captured virtual screen has positive dimensions");
}

void TestDriveAuthModesAndAppsScriptParser() {
    using namespace ols;

    AppConfig cfg;
    Check(cfg.driveAuthMode == "oauth", "AppConfig default driveAuthMode is oauth");
    Check(!cfg.IsConnected(), "Disconnected by default");

    cfg.refreshToken = "1//test-refresh";
    Check(cfg.IsConnected(), "OAuth mode connected when refreshToken present");

    cfg.driveAuthMode = "apps_script";
    Check(!cfg.IsConnected(), "Apps Script mode disconnected when URL empty");

    cfg.appsScriptUrl = "https://script.google.com/macros/s/AKfycbTest/exec";
    Check(cfg.IsConnected(), "Apps Script mode connected when URL present");

    DriveUploadResult res;
    std::string err;
    const std::string pubJson =
        R"({"ok":true,"id":"1FileIdPub","name":"shot.png",)"
        R"("viewUrl":"https://drive.google.com/file/d/1FileIdPub/view?usp=sharing",)"
        R"("publicUrl":"https://drive.google.com/file/d/1FileIdPub/view?usp=sharing",)"
        R"("isPublic":true})";
    Check(ParseAppsScriptUploadResponse(pubJson, "fallback.png", false, res, err),
          "ParseAppsScriptUploadResponse parses public response");
    Check(res.fileId == "1FileIdPub" && res.fileName == "shot.png" && res.isPublic,
          "Apps Script public result fields match");

    DriveUploadResult privRes;
    const std::string privJson = R"({"ok":true,"id":"1FileIdPriv","isPublic":false})";
    Check(ParseAppsScriptUploadResponse(privJson, "fallback.png", true, privRes, err),
          "ParseAppsScriptUploadResponse parses minimal private response");
    Check(privRes.fileId == "1FileIdPriv" && privRes.fileName == "fallback.png" &&
              !privRes.isPublic &&
              privRes.publicUrl == "https://drive.google.com/file/d/1FileIdPriv/view?usp=sharing",
          "Apps Script fallback URL and private flag applied");

    DriveUploadResult errRes;
    const std::string failJson = R"({"ok":false,"error":"Token uyusmuyor"})";
    Check(!ParseAppsScriptUploadResponse(failJson, "fallback.png", true, errRes, err) &&
              err.find("Token uyusmuyor") != std::string::npos,
          "ParseAppsScriptUploadResponse rejects ok:false with error message");
}

void TestWindowsAutoStartRoundtrip() {
    using namespace ols;
    const bool originalState = IsAutoStartEnabled();
    struct RestoreGuard {
        bool orig;
        ~RestoreGuard() { SetAutoStartEnabled(orig); }
    } restore{ originalState };

    Check(SetAutoStartEnabled(true), "SetAutoStartEnabled(true) succeeds");
    Check(IsAutoStartEnabled(), "IsAutoStartEnabled() returns true after enabling");
    Check(SetAutoStartEnabled(false), "SetAutoStartEnabled(false) succeeds");
    Check(!IsAutoStartEnabled(), "IsAutoStartEnabled() returns false after disabling");
}

} // namespace

int main() {
    ULONG_PTR gdipToken = 0;
    Gdiplus::GdiplusStartupInput gdipInput{};
    Gdiplus::GdiplusStartup(&gdipToken, &gdipInput, nullptr);

    TestJson();
    TestSha256AndPkce();
    TestDpapi();
    TestClientSecretImport();
    TestGeometryAndPngRender();
    TestConfigDefaultsAndCaptureWithCursor();
    TestDriveAuthModesAndAppsScriptParser();
    TestWindowsAutoStartRoundtrip();

    if (gdipToken) {
        Gdiplus::GdiplusShutdown(gdipToken);
    }

    printf("\nTotal failures: %d\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
