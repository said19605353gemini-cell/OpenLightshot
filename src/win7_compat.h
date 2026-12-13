#pragma once

#include <windows.h>
#include <winhttp.h>
#include <process.h>
#include <string>

namespace ols {

// Win32 CRITICAL_SECTION wrapper (avoids std::mutex / WaitOnAddress on Windows 7)
class WinLock {
public:
    WinLock() { InitializeCriticalSection(&cs_); }
    ~WinLock() { DeleteCriticalSection(&cs_); }
    WinLock(const WinLock&) = delete;
    WinLock& operator=(const WinLock&) = delete;

    void Lock() { EnterCriticalSection(&cs_); }
    void Unlock() { LeaveCriticalSection(&cs_); }

private:
    CRITICAL_SECTION cs_;
};

class WinGuard {
public:
    explicit WinGuard(WinLock& lock) : lock_(lock) { lock_.Lock(); }
    ~WinGuard() { lock_.Unlock(); }
    WinGuard(const WinGuard&) = delete;
    WinGuard& operator=(const WinGuard&) = delete;

private:
    WinLock& lock_;
};

// Initialize process-wide DPI awareness using dynamic lookups (Win7 / 8.1 / 10 / 11)
void InitDpiAwareness();

// Get effective DPI for a window, falling back to monitor/system DPI on Win7
UINT GetWindowDpiCompat(HWND hwnd);

// Get system primary DPI
UINT GetSystemDpiCompat();

// Scale logical 96-DPI pixel count to target DPI
int ScaleDpi(int px96, UINT dpi);

// Create Segoe UI font scaled for DPI
HFONT CreateUiFont(UINT dpi, int pointSize = 9, bool bold = false, bool italic = false);

// Configure WinHTTP session for TLS 1.2 (plus TLS 1.1/1.0 fallback if needed)
void EnableWinHttpTls12(HINTERNET hSession);

// Launch a worker thread via _beginthreadex (returns thread handle, caller CloseHandle)
HANDLE StartWorkerThread(unsigned(__stdcall* proc)(void*), void* arg);

// Win32 directory & file helpers (no <filesystem>)
bool EnsureDirectoryExistsW(const std::wstring& dirPath);
bool ReadAllBytesW(const std::wstring& filePath, std::string& outData);
bool WriteAllBytesW(const std::wstring& filePath, const void* data, size_t size);
std::wstring GetAppDataDirW();
std::wstring GetExecutablePathW();

// Clipboard helpers
bool SetClipboardTextW(HWND owner, const std::wstring& text);
bool SetClipboardTextUtf8(HWND owner, const std::string& utf8);

// Simple OS version check helpers
bool IsWindows8OrGreaterCompat();

} // namespace ols
