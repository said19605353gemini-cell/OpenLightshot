#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ols {

#ifdef _WIN32
// UTF-8 <-> UTF-16 conversion
std::wstring Utf8ToWide(const std::string& utf8);
std::string WideToUtf8(const std::wstring& wide);
#endif

// SHA-256 (FIPS 180-4)
std::vector<uint8_t> Sha256Bytes(const uint8_t* data, size_t len);
std::vector<uint8_t> Sha256Bytes(const std::string& str);
std::string Sha256Hex(const std::string& str);

// Base64 & Base64URL (RFC 4648)
std::string Base64Encode(const uint8_t* data, size_t len);
bool Base64Decode(const std::string& b64, std::vector<uint8_t>& out);
std::string Base64UrlEncode(const uint8_t* data, size_t len);

// CSPRNG via CryptGenRandom (advapi32)
bool RandomBytes(uint8_t* out, size_t len);
std::string GeneratePkceCodeVerifier();
std::string ComputePkceCodeChallengeS256(const std::string& verifier);
std::string GenerateOAuthState();

#ifdef _WIN32
// Windows DPAPI protect/unprotect (crypt32) stored as Base64 string
std::string DpapiProtectString(const std::string& plainUtf8);
std::string DpapiUnprotectString(const std::string& protectedB64);
#endif

// URL percent-encoding (RFC 3986)
std::string UrlEncode(const std::string& input);

// Current Unix timestamp in seconds
int64_t CurrentUnixSeconds();

} // namespace ols
