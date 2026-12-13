#pragma once

#include "annotations.h"
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ols {

struct CapturedScreen {
    int vx = 0;
    int vy = 0;
    int vw = 0;
    int vh = 0;
    HBITMAP hBitmap = nullptr;
    uint8_t* pixels = nullptr; // Top-down 32-bit BGRA, stride = vw * 4

    CapturedScreen() = default;
    ~CapturedScreen() { Release(); }
    CapturedScreen(const CapturedScreen&) = delete;
    CapturedScreen& operator=(const CapturedScreen&) = delete;

    void Release();
};

// Capture full virtual desktop across all monitors
bool CaptureVirtualScreen(CapturedScreen& outScreen, bool includeCursor = false);

// Render cropped selection + annotations into a 32-bit ARGB GDI+ Bitmap
std::unique_ptr<Gdiplus::Bitmap> RenderCroppedBitmap(
    const CapturedScreen& screen,
    const RECT& cropRectClient,
    const std::vector<AnnotationItem>& annotations);

// Encode GDI+ Bitmap to PNG bytes in memory
bool EncodePngToMemory(Gdiplus::Bitmap* bitmap, std::vector<uint8_t>& outBytes);

// Save GDI+ Bitmap to PNG, JPG, or BMP based on file extension
bool SaveBitmapToFile(Gdiplus::Bitmap* bitmap, const std::wstring& filePath, int jpegQuality = 92);

// Copy bitmap to Windows clipboard (CF_DIB + PNG format)
bool CopyBitmapToClipboard(HWND owner, Gdiplus::Bitmap* bitmap);

// Open standard Windows Print dialog and print bitmap scaled to page
bool PrintBitmap(HWND owner, Gdiplus::Bitmap* bitmap);

} // namespace ols
