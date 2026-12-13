#include "crypto_util.h"
#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#else
#include <cstdio>
#include <ctime>
#endif
#include <cstring>

namespace ols {

#ifdef _WIN32
std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) return std::wstring();
    std::wstring wide(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), &wide[0], len);
    return wide;
}

std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return std::string();
    std::string utf8(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), &utf8[0], len, nullptr, nullptr);
    return utf8;
}
#endif

namespace {

inline uint32_t Rotr(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32 - n));
}

static const uint32_t kSha256K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

} // namespace

std::vector<uint8_t> Sha256Bytes(const uint8_t* data, size_t len) {
    uint32_t h[8] = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19
    };

    // Pad message: data + 0x80 + zeros + 64-bit big-endian bit length
    uint64_t bitLen = static_cast<uint64_t>(len) * 8ULL;
    size_t paddedLen = ((len + 9 + 63) / 64) * 64;
    std::vector<uint8_t> buf(paddedLen, 0);
    if (len > 0 && data) {
        memcpy(buf.data(), data, len);
    }
    buf[len] = 0x80;
    for (int i = 0; i < 8; ++i) {
        buf[paddedLen - 1 - i] = static_cast<uint8_t>((bitLen >> (i * 8)) & 0xFF);
    }

    uint32_t w[64] = {};
    for (size_t offset = 0; offset < paddedLen; offset += 64) {
        for (int i = 0; i < 16; ++i) {
            const uint8_t* p = &buf[offset + i * 4];
            w[i] = (static_cast<uint32_t>(p[0]) << 24) |
                   (static_cast<uint32_t>(p[1]) << 16) |
                   (static_cast<uint32_t>(p[2]) << 8) |
                   static_cast<uint32_t>(p[3]);
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }

        uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];

        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t temp1 = hh + S1 + ch + kSha256K[i] + w[i];
            uint32_t S0 = Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t temp2 = S0 + maj;

            hh = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }

        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    std::vector<uint8_t> digest(32);
    for (int i = 0; i < 8; ++i) {
        digest[i * 4 + 0] = static_cast<uint8_t>((h[i] >> 24) & 0xFF);
        digest[i * 4 + 1] = static_cast<uint8_t>((h[i] >> 16) & 0xFF);
        digest[i * 4 + 2] = static_cast<uint8_t>((h[i] >> 8) & 0xFF);
        digest[i * 4 + 3] = static_cast<uint8_t>(h[i] & 0xFF);
    }
    return digest;
}

std::vector<uint8_t> Sha256Bytes(const std::string& str) {
    return Sha256Bytes(reinterpret_cast<const uint8_t*>(str.data()), str.size());
}

std::string Sha256Hex(const std::string& str) {
    static const char kHex[] = "0123456789abcdef";
    std::vector<uint8_t> d = Sha256Bytes(str);
    std::string out;
    out.reserve(64);
    for (uint8_t b : d) {
        out.push_back(kHex[(b >> 4) & 0x0F]);
        out.push_back(kHex[b & 0x0F]);
    }
    return out;
}

namespace {
std::string Base64EncodeInternal(const uint8_t* data, size_t len, const char* alphabet, bool pad) {
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    size_t i = 0;
    while (i + 3 <= len) {
        uint32_t v = (static_cast<uint32_t>(data[i]) << 16) |
                     (static_cast<uint32_t>(data[i + 1]) << 8) |
                     static_cast<uint32_t>(data[i + 2]);
        out.push_back(alphabet[(v >> 18) & 0x3F]);
        out.push_back(alphabet[(v >> 12) & 0x3F]);
        out.push_back(alphabet[(v >> 6) & 0x3F]);
        out.push_back(alphabet[v & 0x3F]);
        i += 3;
    }
    size_t rem = len - i;
    if (rem == 1) {
        uint32_t v = static_cast<uint32_t>(data[i]) << 16;
        out.push_back(alphabet[(v >> 18) & 0x3F]);
        out.push_back(alphabet[(v >> 12) & 0x3F]);
        if (pad) {
            out.push_back('=');
            out.push_back('=');
        }
    } else if (rem == 2) {
        uint32_t v = (static_cast<uint32_t>(data[i]) << 16) |
                     (static_cast<uint32_t>(data[i + 1]) << 8);
        out.push_back(alphabet[(v >> 18) & 0x3F]);
        out.push_back(alphabet[(v >> 12) & 0x3F]);
        out.push_back(alphabet[(v >> 6) & 0x3F]);
        if (pad) {
            out.push_back('=');
        }
    }
    return out;
}
} // namespace

std::string Base64Encode(const uint8_t* data, size_t len) {
    static const char kStd[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    return Base64EncodeInternal(data, len, kStd, true);
}

bool Base64Decode(const std::string& b64, std::vector<uint8_t>& out) {
    out.clear();
    uint32_t val = 0;
    int valb = -8;
    for (unsigned char c : b64) {
        if (c == '=' || c == '\r' || c == '\n' || c == ' ') continue;
        int d = -1;
        if (c >= 'A' && c <= 'Z') d = c - 'A';
        else if (c >= 'a' && c <= 'z') d = c - 'a' + 26;
        else if (c >= '0' && c <= '9') d = c - '0' + 52;
        else if (c == '+' || c == '-') d = 62;
        else if (c == '/' || c == '_') d = 63;
        else return false;

        val = (val << 6) + static_cast<uint32_t>(d);
        valb += 6;
        if (valb >= 0) {
            out.push_back(static_cast<uint8_t>((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return true;
}

std::string Base64UrlEncode(const uint8_t* data, size_t len) {
    static const char kUrl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    return Base64EncodeInternal(data, len, kUrl, false);
}

bool RandomBytes(uint8_t* out, size_t len) {
    if (!out || len == 0) return false;
#ifdef _WIN32
    HCRYPTPROV hProv = 0;
    if (!CryptAcquireContextW(&hProv, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT | CRYPT_SILENT)) {
        return false;
    }
    BOOL ok = CryptGenRandom(hProv, static_cast<DWORD>(len), out);
    CryptReleaseContext(hProv, 0);
    return ok != FALSE;
#else
    FILE* f = fopen("/dev/urandom", "rb");
    if (!f) return false;
    size_t n = fread(out, 1, len, f);
    fclose(f);
    return n == len;
#endif
}

std::string GeneratePkceCodeVerifier() {
    uint8_t buf[48] = {};
    if (!RandomBytes(buf, sizeof(buf))) {
#ifdef _WIN32
        LARGE_INTEGER pc{};
        QueryPerformanceCounter(&pc);
        for (size_t i = 0; i < sizeof(buf); ++i) {
            buf[i] = static_cast<uint8_t>((pc.QuadPart >> ((i % 8) * 8)) ^ (i * 73 + GetTickCount()));
        }
#else
        std::time_t now = std::time(nullptr);
        for (size_t i = 0; i < sizeof(buf); ++i) {
            buf[i] = static_cast<uint8_t>((static_cast<uint64_t>(now) >> ((i % 8) * 8)) ^ (i * 73 + 17));
        }
#endif
    }
    // 48 bytes -> 64 Base64URL chars (valid RFC 7636 verifier length is 43..128)
    return Base64UrlEncode(buf, sizeof(buf));
}

std::string ComputePkceCodeChallengeS256(const std::string& verifier) {
    std::vector<uint8_t> hash = Sha256Bytes(verifier);
    return Base64UrlEncode(hash.data(), hash.size());
}

std::string GenerateOAuthState() {
    uint8_t buf[24] = {};
    RandomBytes(buf, sizeof(buf));
    return Base64UrlEncode(buf, sizeof(buf));
}

#ifdef _WIN32
std::string DpapiProtectString(const std::string& plainUtf8) {
    if (plainUtf8.empty()) return std::string();
    DATA_BLOB inBlob{};
    inBlob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(plainUtf8.data()));
    inBlob.cbData = static_cast<DWORD>(plainUtf8.size());

    DATA_BLOB outBlob{};
    if (!CryptProtectData(&inBlob, L"OpenLightshot", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        return std::string();
    }
    std::string encoded = Base64Encode(outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);
    return "dpapi:" + encoded;
}

std::string DpapiUnprotectString(const std::string& protectedB64) {
    if (protectedB64.empty()) return std::string();
    const std::string prefix = "dpapi:";
    if (protectedB64.compare(0, prefix.size(), prefix) != 0) {
        // Plain fallback if user manually edited JSON
        return protectedB64;
    }
    std::vector<uint8_t> cipher;
    if (!Base64Decode(protectedB64.substr(prefix.size()), cipher) || cipher.empty()) {
        return std::string();
    }
    DATA_BLOB inBlob{};
    inBlob.pbData = cipher.data();
    inBlob.cbData = static_cast<DWORD>(cipher.size());

    DATA_BLOB outBlob{};
    if (!CryptUnprotectData(&inBlob, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        return std::string();
    }
    std::string plain(reinterpret_cast<const char*>(outBlob.pbData), outBlob.cbData);
    LocalFree(outBlob.pbData);
    return plain;
}
#endif

std::string UrlEncode(const std::string& input) {
    static const char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(input.size() * 3);
    for (unsigned char c : input) {
        if ((c >= 'A' && c <= 'Z') ||
            (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0x0F]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

int64_t CurrentUnixSeconds() {
#ifdef _WIN32
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER uli{};
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    // Windows epoch (1601-01-01) to Unix epoch (1970-01-01) in 100ns intervals
    constexpr uint64_t kEpochDiff = 116444736000000000ULL;
    if (uli.QuadPart < kEpochDiff) return 0;
    return static_cast<int64_t>((uli.QuadPart - kEpochDiff) / 10000000ULL);
#else
    return static_cast<int64_t>(std::time(nullptr));
#endif
}

} // namespace ols
