#include "app.h"
#include "capture.h"
#include "config.h"
#include "win7_compat.h"

#include <winsock2.h>
#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <vector>

namespace {

int RunSelfTest() {
    ols::AppConfig cfg;
    ols::LoadConfig(cfg);

    ols::CapturedScreen screen;
    if (!ols::CaptureVirtualScreen(screen)) {
        return 2;
    }

    RECT crop{ 0, 0, (screen.vw > 16) ? 16 : screen.vw, (screen.vh > 16) ? 16 : screen.vh };
    std::vector<ols::AnnotationItem> items;
    auto bmp = ols::RenderCroppedBitmap(screen, crop, items);
    if (!bmp) {
        return 3;
    }

    std::vector<uint8_t> png;
    if (!ols::EncodePngToMemory(bmp.get(), png) || png.size() < 8) {
        return 4;
    }
    // Check PNG magic bytes: 89 50 4E 47
    if (png[0] != 0x89 || png[1] != 0x50 || png[2] != 0x4E || png[3] != 0x47) {
        return 5;
    }
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR lpCmdLine, int) {
    ols::InitDpiAwareness();

    bool isSelfTest = false;
    if (lpCmdLine && wcsstr(lpCmdLine, L"--self-test") != nullptr) {
        isSelfTest = true;
    }

    HANDLE singleInstanceMutex = nullptr;
    if (!isSelfTest) {
        singleInstanceMutex = CreateMutexW(nullptr, TRUE, L"Local\\OpenLightshot_SingleInstance_Mutex");
        if (singleInstanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
            HWND existing = FindWindowW(ols::App::OwnerWindowClassName(), nullptr);
            if (existing) {
                PostMessageW(existing, ols::App::WM_APP_ACTIVATE_CAPTURE, 0, 0);
            }
            CloseHandle(singleInstanceMutex);
            return 0;
        }
    }

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_WIN95_CLASSES | ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS | ICC_BAR_CLASSES | ICC_TAB_CLASSES;
    InitCommonControlsEx(&icc);

    HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    WSADATA wsaData{};
    WSAStartup(MAKEWORD(2, 2), &wsaData);

    ULONG_PTR gdipToken = 0;
    Gdiplus::GdiplusStartupInput gdipInput{};
    Gdiplus::GdiplusStartup(&gdipToken, &gdipInput, nullptr);

    int exitCode = 0;
    if (isSelfTest) {
        exitCode = RunSelfTest();
    } else {
        ols::App app;
        if (app.Initialize(hInstance)) {
            exitCode = app.Run();
            app.Shutdown();
        } else {
            exitCode = 1;
        }
    }

    if (gdipToken) {
        Gdiplus::GdiplusShutdown(gdipToken);
    }
    WSACleanup();
    if (SUCCEEDED(comHr)) {
        CoUninitialize();
    }
    if (singleInstanceMutex) {
        ReleaseMutex(singleInstanceMutex);
        CloseHandle(singleInstanceMutex);
    }
    return exitCode;
}
