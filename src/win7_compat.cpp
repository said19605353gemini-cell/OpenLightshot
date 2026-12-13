#include "win7_compat.h"
#include "crypto_util.h"
#include <shlobj.h>

#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_1
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_1 0x00000200
#endif
#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 0x00000800
#endif
#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3 0x00002000
#endif

namespace ols {

void InitDpiAwareness() {
    // 1. Windows 10 1703+: SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        typedef BOOL(WINAPI* PFN_SetProcessDpiAwarenessContext)(HANDLE);
        auto pSetCtx = reinterpret_cast<PFN_SetProcessDpiAwarenessContext>(
            GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (pSetCtx) {
            // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 == (HANDLE)-4
            if (pSetCtx(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)))) {
                return;
            }
            // Fallback to Per-Monitor v1 == (HANDLE)-3
            if (pSetCtx(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-3)))) {
                return;
            }
        }
    }

    // 2. Windows 8.1+: Shcore.dll SetProcessDpiAwareness(PROCESS_PER_MONITOR_DPI_AWARE = 2)
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    if (shcore) {
        typedef HRESULT(WINAPI* PFN_SetProcessDpiAwareness)(int);
        auto pSetAware = reinterpret_cast<PFN_SetProcessDpiAwareness>(
            GetProcAddress(shcore, "SetProcessDpiAwareness"));
        if (pSetAware && SUCCEEDED(pSetAware(2))) {
            return;
        }
    }

    // 3. Windows 7 / Vista: user32.dll SetProcessDPIAware()
    if (user32) {
        typedef BOOL(WINAPI* PFN_SetProcessDPIAware)();
        auto pSetLegacy = reinterpret_cast<PFN_SetProcessDPIAware>(
            GetProcAddress(user32, "SetProcessDPIAware"));
        if (pSetLegacy) {
            pSetLegacy();
        }
    }
}

UINT GetSystemDpiCompat() {
    HDC hdc = GetDC(nullptr);
    UINT dpi = 96;
    if (hdc) {
        int x = GetDeviceCaps(hdc, LOGPIXELSX);
        if (x > 0) dpi = static_cast<UINT>(x);
        ReleaseDC(nullptr, hdc);
    }
    return dpi;
}

UINT GetWindowDpiCompat(HWND hwnd) {
    if (hwnd) {
        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (user32) {
            typedef UINT(WINAPI* PFN_GetDpiForWindow)(HWND);
            auto pGetDpi = reinterpret_cast<PFN_GetDpiForWindow>(
                GetProcAddress(user32, "GetDpiForWindow"));
            if (pGetDpi) {
                UINT dpi = pGetDpi(hwnd);
                if (dpi >= 72) return dpi;
            }
        }

        HMODULE shcore = GetModuleHandleW(L"shcore.dll");
        if (!shcore) shcore = LoadLibraryW(L"shcore.dll");
        if (shcore) {
            typedef HRESULT(WINAPI* PFN_GetDpiForMonitor)(HMONITOR, int, UINT*, UINT*);
            auto pGetMonDpi = reinterpret_cast<PFN_GetDpiForMonitor>(
                GetProcAddress(shcore, "GetDpiForMonitor"));
            if (pGetMonDpi) {
                HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                UINT dx = 96, dy = 96;
                if (hMon && SUCCEEDED(pGetMonDpi(hMon, 0 /*MDT_EFFECTIVE_DPI*/, &dx, &dy)) && dx >= 72) {
                    return dx;
                }
            }
        }
    }
    return GetSystemDpiCompat();
}

int ScaleDpi(int px96, UINT dpi) {
    return MulDiv(px96, static_cast<int>(dpi), 96);
}

HFONT CreateUiFont(UINT dpi, int pointSize, bool bold, bool italic) {
    int height = -MulDiv(pointSize, static_cast<int>(dpi), 72);
    return CreateFontW(
        height, 0, 0, 0,
        bold ? FW_SEMIBOLD : FW_NORMAL,
        italic ? TRUE : FALSE,
        FALSE, FALSE,
        DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE,
        L"Segoe UI");
}

void EnableWinHttpTls12(HINTERNET hSession) {
    if (!hSession) return;
    // Try TLS 1.3 + 1.2 first (works on Win11/10); fall back to TLS 1.2 + 1.1 (Win7 SP1 + KB3140245 / Win8.1)
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
        return;
    }
    protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
    if (WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols))) {
        return;
    }
    protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_1 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1;
    WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
}

HANDLE StartWorkerThread(unsigned(__stdcall* proc)(void*), void* arg) {
    uintptr_t h = _beginthreadex(nullptr, 0, proc, arg, 0, nullptr);
    return reinterpret_cast<HANDLE>(h);
}

bool EnsureDirectoryExistsW(const std::wstring& dirPath) {
    if (dirPath.empty()) return false;
    DWORD attrs = GetFileAttributesW(dirPath.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        return true;
    }
    // Create parent recursively
    size_t pos = dirPath.find_last_of(L"\\/");
    if (pos != std::wstring::npos && pos > 2) {
        std::wstring parent = dirPath.substr(0, pos);
        if (!parent.empty() && parent.back() != L':') {
            EnsureDirectoryExistsW(parent);
        }
    }
    if (CreateDirectoryW(dirPath.c_str(), nullptr)) {
        return true;
    }
    DWORD err = GetLastError();
    return err == ERROR_ALREADY_EXISTS;
}

bool ReadAllBytesW(const std::wstring& filePath, std::string& outData) {
    outData.clear();
    HANDLE hFile = CreateFileW(
        filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    LARGE_INTEGER fileSize{};
    if (!GetFileSizeEx(hFile, &fileSize) || fileSize.QuadPart < 0 || fileSize.QuadPart > 128LL * 1024 * 1024) {
        CloseHandle(hFile);
        return false;
    }

    size_t total = static_cast<size_t>(fileSize.QuadPart);
    outData.resize(total);
    size_t offset = 0;
    while (offset < total) {
        DWORD chunk = static_cast<DWORD>((total - offset) > 65536 ? 65536 : (total - offset));
        DWORD readBytes = 0;
        if (!ReadFile(hFile, &outData[offset], chunk, &readBytes, nullptr)) {
            CloseHandle(hFile);
            outData.clear();
            return false;
        }
        if (readBytes == 0) break;
        offset += readBytes;
    }
    outData.resize(offset);
    CloseHandle(hFile);
    return true;
}

bool WriteAllBytesW(const std::wstring& filePath, const void* data, size_t size) {
    size_t slash = filePath.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        EnsureDirectoryExistsW(filePath.substr(0, slash));
    }

    HANDLE hFile = CreateFileW(
        filePath.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) {
        return false;
    }

    const char* ptr = static_cast<const char*>(data);
    size_t offset = 0;
    bool ok = true;
    while (offset < size) {
        DWORD chunk = static_cast<DWORD>((size - offset) > 65536 ? 65536 : (size - offset));
        DWORD written = 0;
        if (!WriteFile(hFile, ptr + offset, chunk, &written, nullptr) || written != chunk) {
            ok = false;
            break;
        }
        offset += written;
    }
    CloseHandle(hFile);
    return ok;
}

std::wstring GetAppDataDirW() {
    wchar_t path[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, path))) {
        std::wstring dir(path);
        if (!dir.empty() && dir.back() != L'\\') dir += L'\\';
        dir += L"OpenLightshot";
        EnsureDirectoryExistsW(dir);
        return dir;
    }
    return L".";
}

std::wstring GetExecutablePathW() {
    wchar_t buf[MAX_PATH] = {};
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return std::wstring(buf, len);
}

bool SetClipboardTextW(HWND owner, const std::wstring& text) {
    if (!OpenClipboard(owner)) {
        return false;
    }
    EmptyClipboard();
    size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hMem) {
        CloseClipboard();
        return false;
    }
    void* dst = GlobalLock(hMem);
    if (!dst) {
        GlobalFree(hMem);
        CloseClipboard();
        return false;
    }
    memcpy(dst, text.c_str(), bytes);
    GlobalUnlock(hMem);
    if (!SetClipboardData(CF_UNICODETEXT, hMem)) {
        GlobalFree(hMem);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

bool SetClipboardTextUtf8(HWND owner, const std::string& utf8) {
    return SetClipboardTextW(owner, Utf8ToWide(utf8));
}

bool IsWindows8OrGreaterCompat() {
    // Check via GetProcAddress of SetProcessDpiAwareness in shcore.dll (introduced in Win 8.1)
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    if (shcore) {
        bool has81 = GetProcAddress(shcore, "SetProcessDpiAwareness") != nullptr;
        FreeLibrary(shcore);
        return has81;
    }
    return false;
}

} // namespace ols
