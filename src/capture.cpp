#include "capture.h"
#include <commdlg.h>
#include <shlwapi.h>
#include <algorithm>
#include <cstring>

namespace ols {

void CapturedScreen::Release() {
    if (hBitmap) {
        DeleteObject(hBitmap);
        hBitmap = nullptr;
    }
    pixels = nullptr;
    vx = vy = vw = vh = 0;
}

bool CaptureVirtualScreen(CapturedScreen& outScreen, bool includeCursor) {
    outScreen.Release();

    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw <= 0 || vh <= 0) {
        vw = GetSystemMetrics(SM_CXSCREEN);
        vh = GetSystemMetrics(SM_CYSCREEN);
        vx = 0;
        vy = 0;
    }
    if (vw <= 0 || vh <= 0) {
        return false;
    }

    HDC screenDc = GetDC(nullptr);
    if (!screenDc) return false;

    HDC memDc = CreateCompatibleDC(screenDc);
    if (!memDc) {
        ReleaseDC(nullptr, screenDc);
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = vw;
    bmi.bmiHeader.biHeight = -vh; // Top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hBmp = CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hBmp || !bits) {
        if (hBmp) DeleteObject(hBmp);
        DeleteDC(memDc);
        ReleaseDC(nullptr, screenDc);
        return false;
    }

    HGDIOBJ oldObj = SelectObject(memDc, hBmp);
    BOOL bltOk = BitBlt(memDc, 0, 0, vw, vh, screenDc, vx, vy, SRCCOPY | CAPTUREBLT);
    if (bltOk && includeCursor) {
        CURSORINFO ci{};
        ci.cbSize = sizeof(ci);
        if (GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) && ci.hCursor) {
            ICONINFO ii{};
            int hotX = 0, hotY = 0;
            if (GetIconInfo(ci.hCursor, &ii)) {
                hotX = static_cast<int>(ii.xHotspot);
                hotY = static_cast<int>(ii.yHotspot);
                if (ii.hbmMask) DeleteObject(ii.hbmMask);
                if (ii.hbmColor) DeleteObject(ii.hbmColor);
            }
            DrawIconEx(
                memDc,
                ci.ptScreenPos.x - vx - hotX,
                ci.ptScreenPos.y - vy - hotY,
                ci.hCursor,
                0, 0, 0, nullptr, DI_NORMAL);
        }
    }
    SelectObject(memDc, oldObj);
    DeleteDC(memDc);
    ReleaseDC(nullptr, screenDc);

    if (!bltOk) {
        DeleteObject(hBmp);
        return false;
    }

    outScreen.vx = vx;
    outScreen.vy = vy;
    outScreen.vw = vw;
    outScreen.vh = vh;
    outScreen.hBitmap = hBmp;
    outScreen.pixels = static_cast<uint8_t*>(bits);
    return true;
}

std::unique_ptr<Gdiplus::Bitmap> RenderCroppedBitmap(
    const CapturedScreen& screen,
    const RECT& cropRectClient,
    const std::vector<AnnotationItem>& annotations) {

    RECT norm = NormalizeRect(cropRectClient.left, cropRectClient.top, cropRectClient.right, cropRectClient.bottom);
    RECT clamped = ClampRectToBounds(norm, 0, 0, screen.vw, screen.vh);
    int w = clamped.right - clamped.left;
    int h = clamped.bottom - clamped.top;
    if (w <= 0 || h <= 0 || !screen.pixels) {
        return nullptr;
    }

    auto result = std::make_unique<Gdiplus::Bitmap>(w, h, PixelFormat32bppARGB);
    if (result->GetLastStatus() != Gdiplus::Ok) {
        return nullptr;
    }

    // Wrap source top-down BGRA buffer (opaque alpha=255)
    int stride = screen.vw * 4;
    Gdiplus::BitmapData dstData{};
    Gdiplus::Rect fullRect(0, 0, w, h);
    if (result->LockBits(&fullRect, Gdiplus::ImageLockModeWrite, PixelFormat32bppARGB, &dstData) == Gdiplus::Ok) {
        uint8_t* dstBase = static_cast<uint8_t*>(dstData.Scan0);
        for (int y = 0; y < h; ++y) {
            const uint8_t* srcRow = screen.pixels + (clamped.top + y) * stride + clamped.left * 4;
            uint8_t* dstRow = dstBase + y * dstData.Stride;
            for (int x = 0; x < w; ++x) {
                dstRow[x * 4 + 0] = srcRow[x * 4 + 0];
                dstRow[x * 4 + 1] = srcRow[x * 4 + 1];
                dstRow[x * 4 + 2] = srcRow[x * 4 + 2];
                dstRow[x * 4 + 3] = 255;
            }
        }
        result->UnlockBits(&dstData);
    }

    Gdiplus::Graphics g(result.get());
    RenderAnnotations(
        g,
        annotations,
        clamped.left,
        clamped.top,
        screen.pixels,
        screen.vw,
        screen.vh,
        stride);

    return result;
}

namespace {

bool GetEncoderClsid(const wchar_t* mimeType, CLSID& outClsid) {
    UINT num = 0;
    UINT size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return false;

    std::vector<uint8_t> buf(size);
    auto* encoders = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    if (Gdiplus::GetImageEncoders(num, size, encoders) != Gdiplus::Ok) {
        return false;
    }

    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(encoders[i].MimeType, mimeType) == 0) {
            outClsid = encoders[i].Clsid;
            return true;
        }
    }
    return false;
}

} // namespace

bool EncodePngToMemory(Gdiplus::Bitmap* bitmap, std::vector<uint8_t>& outBytes) {
    outBytes.clear();
    if (!bitmap) return false;

    CLSID pngClsid{};
    if (!GetEncoderClsid(L"image/png", pngClsid)) {
        return false;
    }

    IStream* stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) || !stream) {
        return false;
    }

    Gdiplus::Status st = bitmap->Save(stream, &pngClsid, nullptr);
    if (st != Gdiplus::Ok) {
        stream->Release();
        return false;
    }

    HGLOBAL hMem = nullptr;
    if (FAILED(GetHGlobalFromStream(stream, &hMem)) || !hMem) {
        stream->Release();
        return false;
    }

    SIZE_T size = GlobalSize(hMem);
    void* ptr = GlobalLock(hMem);
    if (ptr && size > 0) {
        outBytes.resize(size);
        memcpy(outBytes.data(), ptr, size);
        GlobalUnlock(hMem);
    }
    stream->Release();
    return !outBytes.empty();
}

bool SaveBitmapToFile(Gdiplus::Bitmap* bitmap, const std::wstring& filePath, int jpegQuality) {
    if (!bitmap || filePath.empty()) return false;

    const wchar_t* ext = PathFindExtensionW(filePath.c_str());
    const wchar_t* mime = L"image/png";
    bool isJpeg = false;
    if (ext) {
        if (_wcsicmp(ext, L".jpg") == 0 || _wcsicmp(ext, L".jpeg") == 0) {
            mime = L"image/jpeg";
            isJpeg = true;
        } else if (_wcsicmp(ext, L".bmp") == 0) {
            mime = L"image/bmp";
        }
    }

    CLSID clsid{};
    if (!GetEncoderClsid(mime, clsid)) return false;

    if (isJpeg) {
        ULONG quality = static_cast<ULONG>(std::max(10, std::min(100, jpegQuality)));
        Gdiplus::EncoderParameters params{};
        params.Count = 1;
        params.Parameter[0].Guid = Gdiplus::EncoderQuality;
        params.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
        params.Parameter[0].NumberOfValues = 1;
        params.Parameter[0].Value = &quality;
        return bitmap->Save(filePath.c_str(), &clsid, &params) == Gdiplus::Ok;
    }
    return bitmap->Save(filePath.c_str(), &clsid, nullptr) == Gdiplus::Ok;
}

bool CopyBitmapToClipboard(HWND owner, Gdiplus::Bitmap* bitmap) {
    if (!bitmap) return false;
    UINT w = bitmap->GetWidth();
    UINT h = bitmap->GetHeight();
    if (w == 0 || h == 0) return false;

    // 1. Prepare CF_DIB (bottom-up 32-bit BI_RGB)
    size_t pixelBytes = static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
    size_t dibBytes = sizeof(BITMAPINFOHEADER) + pixelBytes;
    HGLOBAL hDib = GlobalAlloc(GMEM_MOVEABLE, dibBytes);
    if (!hDib) return false;

    void* dibPtr = GlobalLock(hDib);
    if (!dibPtr) {
        GlobalFree(hDib);
        return false;
    }

    BITMAPINFOHEADER* bih = static_cast<BITMAPINFOHEADER*>(dibPtr);
    memset(bih, 0, sizeof(BITMAPINFOHEADER));
    bih->biSize = sizeof(BITMAPINFOHEADER);
    bih->biWidth = static_cast<LONG>(w);
    bih->biHeight = static_cast<LONG>(h); // Positive = bottom-up DIB
    bih->biPlanes = 1;
    bih->biBitCount = 32;
    bih->biCompression = BI_RGB;
    bih->biSizeImage = static_cast<DWORD>(pixelBytes);

    uint8_t* dstPixels = static_cast<uint8_t*>(dibPtr) + sizeof(BITMAPINFOHEADER);
    Gdiplus::BitmapData srcData{};
    Gdiplus::Rect rc(0, 0, static_cast<INT>(w), static_cast<INT>(h));
    if (bitmap->LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &srcData) == Gdiplus::Ok) {
        const uint8_t* srcBase = static_cast<const uint8_t*>(srcData.Scan0);
        size_t rowBytes = static_cast<size_t>(w) * 4;
        for (UINT y = 0; y < h; ++y) {
            const uint8_t* srcRow = srcBase + (h - 1 - y) * srcData.Stride;
            memcpy(dstPixels + y * rowBytes, srcRow, rowBytes);
        }
        bitmap->UnlockBits(&srcData);
    }
    GlobalUnlock(hDib);

    // 2. Also prepare PNG clipboard format for browsers/Discord/Slack
    std::vector<uint8_t> pngBytes;
    HGLOBAL hPng = nullptr;
    if (EncodePngToMemory(bitmap, pngBytes) && !pngBytes.empty()) {
        hPng = GlobalAlloc(GMEM_MOVEABLE, pngBytes.size());
        if (hPng) {
            void* p = GlobalLock(hPng);
            if (p) {
                memcpy(p, pngBytes.data(), pngBytes.size());
                GlobalUnlock(hPng);
            } else {
                GlobalFree(hPng);
                hPng = nullptr;
            }
        }
    }

    if (!OpenClipboard(owner)) {
        GlobalFree(hDib);
        if (hPng) GlobalFree(hPng);
        return false;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_DIB, hDib)) {
        GlobalFree(hDib);
    }
    if (hPng) {
        UINT cfPng = RegisterClipboardFormatW(L"PNG");
        if (!cfPng || !SetClipboardData(cfPng, hPng)) {
            GlobalFree(hPng);
        }
    }
    CloseClipboard();
    return true;
}

bool PrintBitmap(HWND owner, Gdiplus::Bitmap* bitmap) {
    if (!bitmap) return false;

    PRINTDLGW pd{};
    pd.lStructSize = sizeof(pd);
    pd.hwndOwner = owner;
    pd.Flags = PD_RETURNDC | PD_NOPAGENUMS | PD_NOSELECTION;
    if (!PrintDlgW(&pd) || !pd.hDC) {
        return false;
    }

    DOCINFOW di{};
    di.cbSize = sizeof(di);
    di.lpszDocName = L"OpenLightshot Screenshot";
    if (StartDocW(pd.hDC, &di) > 0) {
        if (StartPage(pd.hDC) > 0) {
            int pageW = GetDeviceCaps(pd.hDC, HORZRES);
            int pageH = GetDeviceCaps(pd.hDC, VERTRES);
            int marginX = pageW / 20;
            int marginY = pageH / 20;
            int availW = std::max(1, pageW - marginX * 2);
            int availH = std::max(1, pageH - marginY * 2);

            float bw = static_cast<float>(bitmap->GetWidth());
            float bh = static_cast<float>(bitmap->GetHeight());
            float scale = std::min(static_cast<float>(availW) / bw, static_cast<float>(availH) / bh);
            if (scale > 1.0f) scale = 1.0f;

            float drawW = bw * scale;
            float drawH = bh * scale;
            float drawX = static_cast<float>(marginX) + (availW - drawW) * 0.5f;
            float drawY = static_cast<float>(marginY);

            Gdiplus::Graphics g(pd.hDC);
            g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            g.DrawImage(bitmap, drawX, drawY, drawW, drawH);

            EndPage(pd.hDC);
        }
        EndDoc(pd.hDC);
    }

    DeleteDC(pd.hDC);
    if (pd.hDevMode) GlobalFree(pd.hDevMode);
    if (pd.hDevNames) GlobalFree(pd.hDevNames);
    return true;
}

} // namespace ols
