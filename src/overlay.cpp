#include "overlay.h"
#include "crypto_util.h"
#include "i18n.h"
#include "win7_compat.h"
#include <commdlg.h>
#include <windowsx.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace ols {

namespace {

constexpr wchar_t kOverlayClassName[] = L"OpenLightshotOverlayWnd";
constexpr UINT_PTR kTimerBadgeId = 1;

const uint32_t kPresetColors[10] = {
    0xFFE53935, // Red
    0xFFFF9800, // Orange
    0xFFFDD835, // Yellow
    0xFF43A047, // Green
    0xFF00ACC1, // Cyan
    0xFF1E88E5, // Blue
    0xFF8E24AA, // Purple
    0xFFD81B60, // Pink
    0xFFFFFFFF, // White
    0xFF212121  // Dark Gray / Black
};

CaptureOverlay* g_activeTextOverlay = nullptr;

bool PointInRectI(const RECT& r, int x, int y) {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

void FillRoundRect(Gdiplus::Graphics& g, const Gdiplus::Brush& brush, float x, float y, float w, float h, float rad) {
    Gdiplus::GraphicsPath path;
    float d = rad * 2.0f;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
    g.FillPath(&brush, &path);
}

void DrawRoundRect(Gdiplus::Graphics& g, const Gdiplus::Pen& pen, float x, float y, float w, float h, float rad) {
    Gdiplus::GraphicsPath path;
    float d = rad * 2.0f;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
    g.DrawPath(&pen, &path);
}

} // namespace

CaptureOverlay::~CaptureOverlay() {
    Close();
}

bool CaptureOverlay::Open(HINSTANCE hInst, HWND ownerHwnd, const AppConfig& cfg, const OverlayCallbacks& callbacks) {
    if (hwnd_) {
        SetForegroundWindow(hwnd_);
        return true;
    }

    if (!CaptureVirtualScreen(screen_, cfg.captureCursor)) {
        return false;
    }

    hInst_ = hInst;
    ownerHwnd_ = ownerHwnd;
    callbacks_ = callbacks;
    currentColor_ = cfg.lastColor;
    strokeWidth_ = std::max(1, std::min(24, cfg.lastStrokeWidth));
    sharePublic_ = (cfg.shareMode != "private");
    language_ = cfg.language;
    defaultFormat_ = cfg.defaultFormat;
    jpegQuality_ = cfg.jpegQuality;
    defaultSaveDir_ = cfg.defaultSaveDir;
    lastSaveDir_ = cfg.lastSaveDir;
    hasSelection_ = false;
    selRect_ = {};
    dragMode_ = DragMode::None;
    activeTool_ = ToolType::None;
    annotations_.clear();
    verticalBtns_.clear();
    horizontalBtns_.clear();
    swatchRects_.clear();
    shareItems_.clear();
    hasActiveItem_ = false;
    hoveredBtn_ = ButtonId::None;
    colorPopupOpen_ = false;
    sharePopupOpen_ = false;
    hoveredShareIdx_ = -1;
    strokeBadgeUntilTick_ = 0;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = 0;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst_;
    wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
    wc.lpszClassName = kOverlayClassName;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kOverlayClassName,
        L"OpenLightshot Capture",
        WS_POPUP,
        screen_.vx,
        screen_.vy,
        screen_.vw,
        screen_.vh,
        ownerHwnd_,
        nullptr,
        hInst_,
        this);

    if (!hwnd_) {
        screen_.Release();
        return false;
    }

    dpi_ = GetWindowDpiCompat(hwnd_);
    if (cfg.rememberSelection) {
        RECT saved{ cfg.lastSelLeft, cfg.lastSelTop, cfg.lastSelRight, cfg.lastSelBottom };
        RECT norm = NormalizeRect(saved.left, saved.top, saved.right, saved.bottom);
        RECT clamped = ClampRectToBounds(norm, 0, 0, screen_.vw, screen_.vh);
        if ((clamped.right - clamped.left) >= 12 && (clamped.bottom - clamped.top) >= 12) {
            hasSelection_ = true;
            selRect_ = clamped;
            RebuildToolbars();
        }
    }
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void CaptureOverlay::Close() {
    CancelTextEditor();
    if (hwnd_) {
        KillTimer(hwnd_, kTimerBadgeId);
        HWND h = hwnd_;
        hwnd_ = nullptr;
        DestroyWindow(h);
    }
    ReleaseBackBuffer();
    screen_.Release();
}

void CaptureOverlay::ReleaseBackBuffer() {
    if (backDc_) {
        if (backOld_) {
            SelectObject(backDc_, backOld_);
            backOld_ = nullptr;
        }
        DeleteDC(backDc_);
        backDc_ = nullptr;
    }
    if (backBmp_) {
        DeleteObject(backBmp_);
        backBmp_ = nullptr;
    }
    backW_ = 0;
    backH_ = 0;
}

void CaptureOverlay::EnsureBackBuffer(int w, int h) {
    if (backDc_ && backW_ == w && backH_ == h) return;
    ReleaseBackBuffer();
    HDC hdc = GetDC(hwnd_);
    backDc_ = CreateCompatibleDC(hdc);
    backBmp_ = CreateCompatibleBitmap(hdc, w, h);
    backOld_ = SelectObject(backDc_, backBmp_);
    backW_ = w;
    backH_ = h;
    ReleaseDC(hwnd_, hdc);
}

LRESULT CALLBACK CaptureOverlay::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    CaptureOverlay* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<CaptureOverlay*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        if (self) self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<CaptureOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK CaptureOverlay::TextEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    CaptureOverlay* ov = g_activeTextOverlay;
    if (msg == WM_KEYDOWN) {
        if (wParam == VK_RETURN && !(GetKeyState(VK_SHIFT) & 0x8000)) {
            if (ov) ov->CommitTextEditor();
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            if (ov) ov->CancelTextEditor();
            return 0;
        }
    }
    if (ov && ov->origTextEditProc_) {
        return CallWindowProcW(ov->origTextEditProc_, hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CaptureOverlay::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        OnPaint();
        return 0;
    case WM_LBUTTONDOWN:
        OnLButtonDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        return 0;
    case WM_MOUSEMOVE:
        OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        return 0;
    case WM_LBUTTONUP:
        OnLButtonUp(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        return 0;
    case WM_RBUTTONDOWN:
        OnRButtonDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        return 0;
    case WM_MOUSEWHEEL:
        OnMouseWheel(GET_WHEEL_DELTA_WPARAM(wParam));
        return 0;
    case WM_KEYDOWN:
        OnKeyDown(wParam);
        return 0;
    case WM_TIMER:
        if (wParam == kTimerBadgeId) {
            if (GetTickCount() >= strokeBadgeUntilTick_) {
                KillTimer(hwnd_, kTimerBadgeId);
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd_, &pt);
            UpdateCursor(pt.x, pt.y);
            return TRUE;
        }
        break;
    case WM_CAPTURECHANGED:
        if (dragMode_ != DragMode::None) {
            dragMode_ = DragMode::None;
            hasActiveItem_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    case WM_DESTROY:
        if (hwnd_ == nullptr) return 0;
        hwnd_ = nullptr;
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

void CaptureOverlay::OnPaint() {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd_, &ps);
    int w = screen_.vw;
    int h = screen_.vh;
    if (w <= 0 || h <= 0 || !screen_.hBitmap) {
        EndPaint(hwnd_, &ps);
        return;
    }

    EnsureBackBuffer(w, h);

    // 1. Copy captured desktop into back buffer
    HDC srcDc = CreateCompatibleDC(hdc);
    HGDIOBJ oldSrc = SelectObject(srcDc, screen_.hBitmap);
    BitBlt(backDc_, 0, 0, w, h, srcDc, 0, 0, SRCCOPY);
    SelectObject(srcDc, oldSrc);
    DeleteDC(srcDc);

    Gdiplus::Graphics g(backDc_);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

    // 2. Render annotations (clipped to selection if selection exists)
    if (hasSelection_) {
        Gdiplus::GraphicsState st = g.Save();
        g.SetClip(Gdiplus::Rect(
            selRect_.left, selRect_.top,
            selRect_.right - selRect_.left,
            selRect_.bottom - selRect_.top));

        std::vector<AnnotationItem> all = annotations_;
        if (hasActiveItem_) all.push_back(activeItem_);
        RenderAnnotations(
            g, all, 0, 0,
            screen_.pixels, screen_.vw, screen_.vh, screen_.vw * 4);
        g.Restore(st);
    }

    // 3. Dim regions outside selection (or whole screen if no selection)
    Gdiplus::SolidBrush dimBrush(Gdiplus::Color(125, 10, 12, 18));
    if (!hasSelection_) {
        g.FillRectangle(&dimBrush, 0, 0, w, h);

        // Centered prompt pill on primary monitor
        HMONITOR hMon = MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        RECT monRect{ 0, 0, w, h };
        if (GetMonitorInfoW(hMon, &mi)) {
            monRect.left = mi.rcMonitor.left - screen_.vx;
            monRect.top = mi.rcMonitor.top - screen_.vy;
            monRect.right = mi.rcMonitor.right - screen_.vx;
            monRect.bottom = mi.rcMonitor.bottom - screen_.vy;
        }
        int cx = (monRect.left + monRect.right) / 2;
        int cy = (monRect.top + monRect.bottom) / 2;
        float pillW = static_cast<float>(ScaleDpi(320, dpi_));
        float pillH = static_cast<float>(ScaleDpi(44, dpi_));
        Gdiplus::SolidBrush pillBg(Gdiplus::Color(215, 28, 28, 36));
        FillRoundRect(g, pillBg, cx - pillW * 0.5f, cy - pillH * 0.5f, pillW, pillH, 10.0f);
        Gdiplus::Pen pillBorder(Gdiplus::Color(120, 180, 120, 240), 1.5f);
        DrawRoundRect(g, pillBorder, cx - pillW * 0.5f, cy - pillH * 0.5f, pillW, pillH, 10.0f);

        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font font(&ff, static_cast<Gdiplus::REAL>(ScaleDpi(14, dpi_)), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush textBr(Gdiplus::Color(255, 245, 245, 250));
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        Gdiplus::RectF rf(cx - pillW * 0.5f, cy - pillH * 0.5f, pillW, pillH);
        g.DrawString(LText(language_, L"Alan seçin  •  Ctrl+A Tam Ekran  •  ESC İptal", L"Select area  •  Ctrl+A Full Screen  •  ESC Cancel"),
            -1, &font, rf, &sf, &textBr);
    } else {
        int sl = selRect_.left;
        int st = selRect_.top;
        int sr = selRect_.right;
        int sb = selRect_.bottom;
        if (st > 0) g.FillRectangle(&dimBrush, 0, 0, w, st);
        if (sb < h) g.FillRectangle(&dimBrush, 0, sb, w, h - sb);
        if (sl > 0) g.FillRectangle(&dimBrush, 0, st, sl, sb - st);
        if (sr < w) g.FillRectangle(&dimBrush, sr, st, w - sr, sb - st);

        // Selection dashed border (black underlayer + white dashed top)
        int sw = sr - sl;
        int sh = sb - st;
        if (sw > 0 && sh > 0) {
            Gdiplus::Pen blackPen(Gdiplus::Color(220, 0, 0, 0), 1.0f);
            g.DrawRectangle(&blackPen, sl, st, sw - 1, sh - 1);

            Gdiplus::Pen whiteDash(Gdiplus::Color(255, 255, 255, 255), 1.0f);
            whiteDash.SetDashStyle(Gdiplus::DashStyleDash);
            g.DrawRectangle(&whiteDash, sl, st, sw - 1, sh - 1);
        }

        // 8 Resize handles (black squares with white outline like classic Lightshot)
        int hs = ScaleDpi(7, dpi_);
        int half = hs / 2;
        int mx = (sl + sr) / 2;
        int my = (st + sb) / 2;
        POINT handles[8] = {
            { sl, st }, { mx, st }, { sr, st },
            { sr, my }, { sr, sb }, { mx, sb },
            { sl, sb }, { sl, my }
        };
        Gdiplus::SolidBrush hFill(Gdiplus::Color(255, 18, 18, 22));
        Gdiplus::Pen hPen(Gdiplus::Color(255, 255, 255, 255), 1.0f);
        for (int i = 0; i < 8; ++i) {
            g.FillRectangle(&hFill, handles[i].x - half, handles[i].y - half, hs, hs);
            g.DrawRectangle(&hPen, handles[i].x - half, handles[i].y - half, hs, hs);
        }

        // Dimension badge (WxH)
        wchar_t dimBuf[64];
        swprintf(dimBuf, 64, L"%dx%d", sw, sh);
        int badgeW = ScaleDpi(78, dpi_);
        int badgeH = ScaleDpi(21, dpi_);
        int bx = sl;
        int by = st - badgeH - ScaleDpi(5, dpi_);
        if (by < 4) by = st + ScaleDpi(5, dpi_);
        Gdiplus::SolidBrush badgeBg(Gdiplus::Color(225, 16, 16, 20));
        FillRoundRect(g, badgeBg, static_cast<float>(bx), static_cast<float>(by),
            static_cast<float>(badgeW), static_cast<float>(badgeH), 4.0f);

        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font font(&ff, static_cast<Gdiplus::REAL>(ScaleDpi(11, dpi_)), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush whiteBr(Gdiplus::Color(255, 255, 255, 255));
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(dimBuf, -1, &font,
            Gdiplus::RectF(static_cast<float>(bx), static_cast<float>(by),
                static_cast<float>(badgeW), static_cast<float>(badgeH)),
            &sf, &whiteBr);

        // Draw toolbars (polished soft-gradient Lightshot look)
        if (sw >= 12 && sh >= 12) {
            auto drawBar = [&](const RECT& barRect, const std::vector<ToolbarButton>& btns, bool isHorizontal) {
                if (btns.empty()) return;
                float bx0 = static_cast<float>(barRect.left);
                float by0 = static_cast<float>(barRect.top);
                float bw0 = static_cast<float>(barRect.right - barRect.left);
                float bh0 = static_cast<float>(barRect.bottom - barRect.top);

                // Soft 2-layer drop shadow
                Gdiplus::SolidBrush shadowOuter(Gdiplus::Color(22, 0, 0, 0));
                FillRoundRect(g, shadowOuter, bx0 + 2.0f, by0 + 3.0f, bw0, bh0, 8.0f);
                Gdiplus::SolidBrush shadowInner(Gdiplus::Color(32, 0, 0, 0));
                FillRoundRect(g, shadowInner, bx0 + 1.0f, by0 + 1.5f, bw0, bh0, 8.0f);

                // Smooth vertical white-to-silver gradient pill
                Gdiplus::LinearGradientBrush barGrad(
                    Gdiplus::PointF(bx0, by0),
                    Gdiplus::PointF(bx0, by0 + bh0),
                    Gdiplus::Color(250, 252, 253, 255),
                    Gdiplus::Color(248, 234, 237, 243));
                FillRoundRect(g, barGrad, bx0, by0, bw0, bh0, 8.0f);
                Gdiplus::Pen barBorder(Gdiplus::Color(235, 182, 188, 200), 1.0f);
                DrawRoundRect(g, barBorder, bx0, by0, bw0, bh0, 8.0f);

                for (size_t idx = 0; idx < btns.size(); ++idx) {
                    const auto& b = btns[idx];
                    bool isActive =
                        (b.id == ButtonId::ToolPen && activeTool_ == ToolType::Pen) ||
                        (b.id == ButtonId::ToolLine && activeTool_ == ToolType::Line) ||
                        (b.id == ButtonId::ToolArrow && activeTool_ == ToolType::Arrow) ||
                        (b.id == ButtonId::ToolRect && activeTool_ == ToolType::Rect) ||
                        (b.id == ButtonId::ToolHighlighter && activeTool_ == ToolType::Highlighter) ||
                        (b.id == ButtonId::ToolText && activeTool_ == ToolType::Text) ||
                        (b.id == ButtonId::ToolBlur && activeTool_ == ToolType::Blur) ||
                        (b.id == ButtonId::ToolColor && colorPopupOpen_) ||
                        (b.id == ButtonId::ActionShare && sharePopupOpen_);
                    bool isHover = (b.id == hoveredBtn_);

                    // Thin separator before Close (X) button
                    if (isHorizontal && b.id == ButtonId::ActionClose && idx > 0) {
                        Gdiplus::Pen sepPen(Gdiplus::Color(170, 195, 200, 212), 1.0f);
                        float sx = static_cast<float>(b.rect.left - ScaleDpi(3, dpi_));
                        g.DrawLine(&sepPen, sx, by0 + 6.0f, sx, by0 + bh0 - 6.0f);
                    }

                    float rx = static_cast<float>(b.rect.left);
                    float ry = static_cast<float>(b.rect.top);
                    float rw = static_cast<float>(b.rect.right - b.rect.left);
                    float rh = static_cast<float>(b.rect.bottom - b.rect.top);

                    if (isActive) {
                        Gdiplus::SolidBrush actBr(Gdiplus::Color(255, 208, 226, 255));
                        FillRoundRect(g, actBr, rx, ry, rw, rh, 6.0f);
                        Gdiplus::Pen actBorder(Gdiplus::Color(235, 78, 132, 226), 1.2f);
                        DrawRoundRect(g, actBorder, rx, ry, rw, rh, 6.0f);
                    } else if (isHover) {
                        Gdiplus::Color hFillCol = (b.id == ButtonId::ActionClose)
                            ? Gdiplus::Color(255, 253, 232, 232)
                            : Gdiplus::Color(255, 228, 238, 254);
                        Gdiplus::Color hEdgeCol = (b.id == ButtonId::ActionClose)
                            ? Gdiplus::Color(220, 226, 120, 120)
                            : Gdiplus::Color(220, 140, 178, 240);
                        Gdiplus::SolidBrush hovBr(hFillCol);
                        FillRoundRect(g, hovBr, rx, ry, rw, rh, 6.0f);
                        Gdiplus::Pen hovBorder(hEdgeCol, 1.0f);
                        DrawRoundRect(g, hovBorder, rx, ry, rw, rh, 6.0f);
                    }

                    DrawToolbarIcon(g, b.id, b.rect, isActive, isHover);
                }
            };

            drawBar(verticalBarRect_, verticalBtns_, false);
            drawBar(horizontalBarRect_, horizontalBtns_, true);

            // Color palette popup
            if (colorPopupOpen_) {
                Gdiplus::SolidBrush popBg(Gdiplus::Color(250, 240, 240, 243));
                FillRoundRect(g, popBg,
                    static_cast<float>(colorPopupRect_.left), static_cast<float>(colorPopupRect_.top),
                    static_cast<float>(colorPopupRect_.right - colorPopupRect_.left),
                    static_cast<float>(colorPopupRect_.bottom - colorPopupRect_.top), 6.0f);
                Gdiplus::Pen popBorder(Gdiplus::Color(230, 145, 145, 154), 1.0f);
                DrawRoundRect(g, popBorder,
                    static_cast<float>(colorPopupRect_.left), static_cast<float>(colorPopupRect_.top),
                    static_cast<float>(colorPopupRect_.right - colorPopupRect_.left),
                    static_cast<float>(colorPopupRect_.bottom - colorPopupRect_.top), 6.0f);

                for (size_t i = 0; i < swatchRects_.size() && i < 10; ++i) {
                    const RECT& srRect = swatchRects_[i];
                    uint32_t c = kPresetColors[i];
                    Gdiplus::SolidBrush swBr(Gdiplus::Color(
                        255,
                        static_cast<BYTE>((c >> 16) & 0xFF),
                        static_cast<BYTE>((c >> 8) & 0xFF),
                        static_cast<BYTE>(c & 0xFF)));
                    FillRoundRect(g, swBr,
                        static_cast<float>(srRect.left), static_cast<float>(srRect.top),
                        static_cast<float>(srRect.right - srRect.left),
                        static_cast<float>(srRect.bottom - srRect.top), 3.0f);
                    Gdiplus::Pen swEdge(Gdiplus::Color(150, 90, 90, 96), 1.0f);
                    DrawRoundRect(g, swEdge,
                        static_cast<float>(srRect.left), static_cast<float>(srRect.top),
                        static_cast<float>(srRect.right - srRect.left),
                        static_cast<float>(srRect.bottom - srRect.top), 3.0f);
                    if (c == currentColor_) {
                        Gdiplus::Pen selPen(Gdiplus::Color(255, 40, 110, 210), 2.0f);
                        DrawRoundRect(g, selPen,
                            static_cast<float>(srRect.left - 1), static_cast<float>(srRect.top - 1),
                            static_cast<float>(srRect.right - srRect.left + 2),
                            static_cast<float>(srRect.bottom - srRect.top + 2), 3.0f);
                    }
                }

                Gdiplus::SolidBrush customBg(Gdiplus::Color(255, 220, 222, 228));
                FillRoundRect(g, customBg,
                    static_cast<float>(customColorBtnRect_.left), static_cast<float>(customColorBtnRect_.top),
                    static_cast<float>(customColorBtnRect_.right - customColorBtnRect_.left),
                    static_cast<float>(customColorBtnRect_.bottom - customColorBtnRect_.top), 4.0f);
                Gdiplus::Font cFont(&ff, static_cast<Gdiplus::REAL>(ScaleDpi(11, dpi_)), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                Gdiplus::SolidBrush darkBr(Gdiplus::Color(255, 45, 46, 52));
                g.DrawString(LText(language_, L"Diğer Renk...", L"More Colors..."), -1, &cFont,
                    Gdiplus::RectF(
                        static_cast<float>(customColorBtnRect_.left),
                        static_cast<float>(customColorBtnRect_.top),
                        static_cast<float>(customColorBtnRect_.right - customColorBtnRect_.left),
                        static_cast<float>(customColorBtnRect_.bottom - customColorBtnRect_.top)),
                    &sf, &darkBr);
            }

            // Share popup menu
            if (sharePopupOpen_) {
                Gdiplus::SolidBrush shBg(Gdiplus::Color(250, 244, 244, 247));
                FillRoundRect(g, shBg,
                    static_cast<float>(sharePopupRect_.left), static_cast<float>(sharePopupRect_.top),
                    static_cast<float>(sharePopupRect_.right - sharePopupRect_.left),
                    static_cast<float>(sharePopupRect_.bottom - sharePopupRect_.top), 6.0f);
                Gdiplus::Pen shBorder(Gdiplus::Color(230, 145, 145, 154), 1.0f);
                DrawRoundRect(g, shBorder,
                    static_cast<float>(sharePopupRect_.left), static_cast<float>(sharePopupRect_.top),
                    static_cast<float>(sharePopupRect_.right - sharePopupRect_.left),
                    static_cast<float>(sharePopupRect_.bottom - sharePopupRect_.top), 6.0f);

                Gdiplus::Font shFont(&ff, static_cast<Gdiplus::REAL>(ScaleDpi(12, dpi_)), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                Gdiplus::SolidBrush shText(Gdiplus::Color(255, 40, 42, 48));
                Gdiplus::StringFormat sfLeft;
                sfLeft.SetAlignment(Gdiplus::StringAlignmentNear);
                sfLeft.SetLineAlignment(Gdiplus::StringAlignmentCenter);

                for (size_t i = 0; i < shareItems_.size(); ++i) {
                    const auto& si = shareItems_[i];
                    if (static_cast<int>(i) == hoveredShareIdx_) {
                        Gdiplus::SolidBrush shHov(Gdiplus::Color(255, 206, 218, 236));
                        FillRoundRect(g, shHov,
                            static_cast<float>(si.rect.left), static_cast<float>(si.rect.top),
                            static_cast<float>(si.rect.right - si.rect.left),
                            static_cast<float>(si.rect.bottom - si.rect.top), 4.0f);
                    }
                    g.DrawString(si.label.c_str(), -1, &shFont,
                        Gdiplus::RectF(
                            static_cast<float>(si.rect.left + ScaleDpi(10, dpi_)),
                            static_cast<float>(si.rect.top),
                            static_cast<float>(si.rect.right - si.rect.left - ScaleDpi(12, dpi_)),
                            static_cast<float>(si.rect.bottom - si.rect.top)),
                        &sfLeft, &shText);
                }
            }

            // Hover tooltip pill
            if (hoveredBtn_ != ButtonId::None) {
                const ToolbarButton* hov = nullptr;
                for (const auto& b : verticalBtns_) if (b.id == hoveredBtn_) hov = &b;
                for (const auto& b : horizontalBtns_) if (b.id == hoveredBtn_) hov = &b;
                if (hov && !hov->tooltip.empty()) {
                    Gdiplus::Font tipFont(&ff, static_cast<Gdiplus::REAL>(ScaleDpi(11, dpi_)), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                    Gdiplus::RectF measured{};
                    g.MeasureString(hov->tooltip.c_str(), -1, &tipFont, Gdiplus::PointF(0, 0), &measured);
                    float tw = measured.Width + static_cast<float>(ScaleDpi(14, dpi_));
                    float th = static_cast<float>(ScaleDpi(24, dpi_));
                    float tx = static_cast<float>(hov->rect.left) - tw - static_cast<float>(ScaleDpi(8, dpi_));
                    float ty = static_cast<float>((hov->rect.top + hov->rect.bottom) / 2) - th * 0.5f;
                    // For horizontal bar buttons, place tooltip below or above
                    bool isHoriz = false;
                    for (const auto& b : horizontalBtns_) if (b.id == hoveredBtn_) isHoriz = true;
                    if (isHoriz) {
                        tx = static_cast<float>((hov->rect.left + hov->rect.right) / 2) - tw * 0.5f;
                        ty = static_cast<float>(hov->rect.bottom + ScaleDpi(6, dpi_));
                        if (ty + th > h - 4) ty = static_cast<float>(hov->rect.top) - th - ScaleDpi(6, dpi_);
                    }
                    if (tx < 4.0f) tx = static_cast<float>(hov->rect.right + ScaleDpi(8, dpi_));
                    if (tx + tw > w - 4) tx = static_cast<float>(w) - tw - 4.0f;

                    Gdiplus::SolidBrush tipBg(Gdiplus::Color(235, 20, 20, 26));
                    FillRoundRect(g, tipBg, tx, ty, tw, th, 4.0f);
                    g.DrawString(hov->tooltip.c_str(), -1, &tipFont, Gdiplus::RectF(tx, ty, tw, th), &sf, &whiteBr);
                }
            }
        }
    }

    // Stroke width badge after mouse wheel change
    if (GetTickCount() < strokeBadgeUntilTick_) {
        wchar_t sBuf[48];
        swprintf(sBuf, 48, L"Kalınlık: %d px", strokeWidth_);
        float bw = static_cast<float>(ScaleDpi(110, dpi_));
        float bh = static_cast<float>(ScaleDpi(26, dpi_));
        float bx = static_cast<float>(w) * 0.5f - bw * 0.5f;
        float by = static_cast<float>(ScaleDpi(18, dpi_));
        Gdiplus::SolidBrush bg(Gdiplus::Color(220, 24, 24, 30));
        FillRoundRect(g, bg, bx, by, bw, bh, 6.0f);
        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font font(&ff, static_cast<Gdiplus::REAL>(ScaleDpi(12, dpi_)), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush wb(Gdiplus::Color(255, 255, 255, 255));
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(sBuf, -1, &font, Gdiplus::RectF(bx, by, bw, bh), &sf, &wb);
    }

    BitBlt(hdc, 0, 0, w, h, backDc_, 0, 0, SRCCOPY);
    EndPaint(hwnd_, &ps);
}

void CaptureOverlay::DrawToolbarIcon(Gdiplus::Graphics& g, ButtonId id, const RECT& r, bool /*active*/, bool /*accent*/) const {
    float cx = static_cast<float>(r.left + r.right) * 0.5f;
    float cy = static_cast<float>(r.top + r.bottom) * 0.5f;
    float s = static_cast<float>(r.right - r.left) * 0.30f;

    Gdiplus::Color fg(255, 68, 70, 78);
    Gdiplus::Pen pen(fg, std::max(1.6f, static_cast<float>(ScaleDpi(18, dpi_)) / 10.0f));
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    Gdiplus::SolidBrush br(fg);

    switch (id) {
    case ButtonId::ToolPen: {
        Gdiplus::PointF pts[4] = {
            { cx - s, cy + s * 0.4f },
            { cx - s * 0.3f, cy - s * 0.6f },
            { cx + s * 0.3f, cy + s * 0.5f },
            { cx + s, cy - s * 0.5f }
        };
        g.DrawCurve(&pen, pts, 4);
        break;
    }
    case ButtonId::ToolLine:
        g.DrawLine(&pen, cx - s, cy + s, cx + s, cy - s);
        break;
    case ButtonId::ToolArrow: {
        g.DrawLine(&pen, cx - s, cy + s, cx + s * 0.7f, cy - s * 0.7f);
        g.DrawLine(&pen, cx + s * 0.85f, cy - s * 0.85f, cx + s * 0.1f, cy - s * 0.85f);
        g.DrawLine(&pen, cx + s * 0.85f, cy - s * 0.85f, cx + s * 0.85f, cy - s * 0.1f);
        break;
    }
    case ButtonId::ToolRect:
        g.DrawRectangle(&pen, cx - s, cy - s * 0.75f, s * 2.0f, s * 1.5f);
        break;
    case ButtonId::ToolHighlighter: {
        Gdiplus::Pen hp(Gdiplus::Color(210, 255, 230, 80), s * 0.85f);
        hp.SetStartCap(Gdiplus::LineCapSquare);
        hp.SetEndCap(Gdiplus::LineCapSquare);
        g.DrawLine(&hp, cx - s * 0.8f, cy + s * 0.6f, cx + s * 0.8f, cy - s * 0.6f);
        break;
    }
    case ButtonId::ToolText: {
        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font tf(&ff, s * 1.9f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(L"T", -1, &tf, Gdiplus::RectF(
            static_cast<float>(r.left), static_cast<float>(r.top),
            static_cast<float>(r.right - r.left), static_cast<float>(r.bottom - r.top)),
            &sf, &br);
        break;
    }
    case ButtonId::ToolBlur: {
        float cell = s * 0.6f;
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                BYTE alpha = ((row + col) % 2 == 0) ? 235 : 85;
                Gdiplus::SolidBrush cb(Gdiplus::Color(alpha, 68, 70, 78));
                g.FillRectangle(&cb, cx - s * 0.9f + col * cell, cy - s * 0.9f + row * cell, cell - 1.0f, cell - 1.0f);
            }
        }
        break;
    }
    case ButtonId::ToolColor: {
        Gdiplus::SolidBrush cBr(Gdiplus::Color(
            255,
            static_cast<BYTE>((currentColor_ >> 16) & 0xFF),
            static_cast<BYTE>((currentColor_ >> 8) & 0xFF),
            static_cast<BYTE>(currentColor_ & 0xFF)));
        FillRoundRect(g, cBr, cx - s, cy - s, s * 2.0f, s * 2.0f, 3.5f);
        Gdiplus::Pen edge(Gdiplus::Color(255, 95, 102, 116), 1.1f);
        DrawRoundRect(g, edge, cx - s, cy - s, s * 2.0f, s * 2.0f, 3.5f);
        Gdiplus::SolidBrush dot(Gdiplus::Color(240, 255, 255, 255));
        float dw = s * 0.45f;
        FillRoundRect(g, dot, cx + s - dw - 2.0f, cy + s - dw - 2.0f, dw, dw, 1.2f);
        break;
    }
    case ButtonId::ToolUndo: {
        Gdiplus::GraphicsPath p;
        p.AddArc(cx - s * 0.8f, cy - s * 0.5f, s * 1.6f, s * 1.4f, 180.0f, 180.0f);
        g.DrawPath(&pen, &p);
        g.DrawLine(&pen, cx - s * 0.8f, cy + s * 0.2f, cx - s * 1.15f, cy - s * 0.25f);
        g.DrawLine(&pen, cx - s * 0.8f, cy + s * 0.2f, cx - s * 0.35f, cy - s * 0.15f);
        break;
    }
    case ButtonId::ActionUpload: {
        // Vibrant sky-blue filled cloud + crisp white upload arrow
        Gdiplus::GraphicsPath cloud;
        cloud.AddArc(cx - s * 1.15f, cy - s * 0.15f, s * 0.9f, s * 0.95f, 90.0f, 180.0f);
        cloud.AddArc(cx - s * 0.58f, cy - s * 0.85f, s * 1.16f, s * 1.05f, 180.0f, 180.0f);
        cloud.AddArc(cx + s * 0.22f, cy - s * 0.25f, s * 0.92f, s * 1.05f, 270.0f, 180.0f);
        cloud.CloseFigure();
        Gdiplus::SolidBrush cloudBr(Gdiplus::Color(255, 66, 133, 244));
        g.FillPath(&cloudBr, &cloud);
        Gdiplus::Pen arrowPen(Gdiplus::Color(255, 255, 255, 255), std::max(1.8f, pen.GetWidth()));
        arrowPen.SetStartCap(Gdiplus::LineCapRound);
        arrowPen.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLine(&arrowPen, cx, cy + s * 0.52f, cx, cy - s * 0.22f);
        g.DrawLine(&arrowPen, cx, cy - s * 0.22f, cx - s * 0.35f, cy + s * 0.12f);
        g.DrawLine(&arrowPen, cx, cy - s * 0.22f, cx + s * 0.35f, cy + s * 0.12f);
        break;
    }
    case ButtonId::ActionToggleLock: {
        Gdiplus::Color lc = sharePublic_
            ? Gdiplus::Color(255, 31, 157, 85)
            : Gdiplus::Color(255, 224, 134, 0);
        Gdiplus::SolidBrush bodyBr(lc);
        FillRoundRect(g, bodyBr, cx - s * 0.72f, cy - s * 0.08f, s * 1.44f, s * 0.98f, 2.5f);
        Gdiplus::Pen lp(lc, std::max(1.8f, pen.GetWidth()));
        lp.SetStartCap(Gdiplus::LineCapRound);
        lp.SetEndCap(Gdiplus::LineCapRound);
        if (sharePublic_) {
            Gdiplus::GraphicsPath shackle;
            shackle.AddArc(cx - s * 0.45f, cy - s * 1.02f, s * 0.9f, s * 0.9f, 180.0f, 165.0f);
            g.DrawPath(&lp, &shackle);
            g.DrawLine(&lp, cx - s * 0.45f, cy - s * 0.55f, cx - s * 0.45f, cy - s * 0.05f);
        } else {
            Gdiplus::GraphicsPath shackle;
            shackle.AddArc(cx - s * 0.45f, cy - s * 0.92f, s * 0.9f, s * 0.9f, 180.0f, 180.0f);
            g.DrawPath(&lp, &shackle);
            g.DrawLine(&lp, cx - s * 0.45f, cy - s * 0.45f, cx - s * 0.45f, cy - s * 0.05f);
            g.DrawLine(&lp, cx + s * 0.45f, cy - s * 0.45f, cx + s * 0.45f, cy - s * 0.05f);
        }
        Gdiplus::SolidBrush keyhole(Gdiplus::Color(255, 255, 255, 255));
        g.FillEllipse(&keyhole, cx - s * 0.16f, cy + s * 0.25f, s * 0.32f, s * 0.32f);
        break;
    }
    case ButtonId::ActionShare: {
        Gdiplus::Color sc(255, 92, 107, 192);
        Gdiplus::Pen sp(sc, std::max(1.6f, pen.GetWidth()));
        Gdiplus::SolidBrush sb(sc);
        float nr = s * 0.26f;
        float xL = cx - s * 0.65f, yM = cy;
        float xR = cx + s * 0.60f, yT = cy - s * 0.65f, yB = cy + s * 0.65f;
        g.DrawLine(&sp, xL, yM, xR, yT);
        g.DrawLine(&sp, xL, yM, xR, yB);
        g.FillEllipse(&sb, xL - nr, yM - nr, nr * 2.0f, nr * 2.0f);
        g.FillEllipse(&sb, xR - nr, yT - nr, nr * 2.0f, nr * 2.0f);
        g.FillEllipse(&sb, xR - nr, yB - nr, nr * 2.0f, nr * 2.0f);
        break;
    }
    case ButtonId::ActionGoogleSearch: {
        Gdiplus::FontFamily ff(L"Georgia");
        Gdiplus::Font gf(&ff, s * 2.15f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush gBr(Gdiplus::Color(255, 66, 133, 244));
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(L"g", -1, &gf, Gdiplus::RectF(
            static_cast<float>(r.left), static_cast<float>(r.top) - 1.0f,
            static_cast<float>(r.right - r.left), static_cast<float>(r.bottom - r.top)),
            &sf, &gBr);
        break;
    }
    case ButtonId::ActionSave: {
        Gdiplus::SolidBrush flBr(Gdiplus::Color(255, 76, 136, 218));
        FillRoundRect(g, flBr, cx - s, cy - s, s * 2.0f, s * 2.0f, 2.5f);
        Gdiplus::SolidBrush wBr(Gdiplus::Color(255, 255, 255, 255));
        g.FillRectangle(&wBr, cx - s * 0.55f, cy - s + 1.0f, s * 1.1f, s * 0.62f);
        g.FillRectangle(&wBr, cx - s * 0.58f, cy + s * 0.12f, s * 1.16f, s * 0.78f);
        break;
    }
    case ButtonId::ActionCopy: {
        g.DrawRectangle(&pen, cx - s * 0.35f, cy - s * 0.95f, s * 1.25f, s * 1.45f);
        Gdiplus::SolidBrush paper(Gdiplus::Color(255, 244, 246, 250));
        g.FillRectangle(&paper, cx - s * 0.9f, cy - s * 0.45f, s * 1.25f, s * 1.45f);
        g.DrawRectangle(&pen, cx - s * 0.9f, cy - s * 0.45f, s * 1.25f, s * 1.45f);
        break;
    }
    case ButtonId::ActionPrint: {
        g.DrawRectangle(&pen, cx - s * 0.95f, cy - s * 0.35f, s * 1.9f, s * 0.95f);
        g.DrawRectangle(&pen, cx - s * 0.55f, cy - s * 0.95f, s * 1.1f, s * 0.6f);
        Gdiplus::SolidBrush paper(Gdiplus::Color(255, 255, 255, 255));
        g.FillRectangle(&paper, cx - s * 0.55f, cy + s * 0.25f, s * 1.1f, s * 0.7f);
        g.DrawRectangle(&pen, cx - s * 0.55f, cy + s * 0.25f, s * 1.1f, s * 0.7f);
        break;
    }
    case ButtonId::ActionClose: {
        Gdiplus::Pen xp(Gdiplus::Color(255, 214, 69, 69), std::max(2.0f, pen.GetWidth()));
        xp.SetStartCap(Gdiplus::LineCapRound);
        xp.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLine(&xp, cx - s * 0.68f, cy - s * 0.68f, cx + s * 0.68f, cy + s * 0.68f);
        g.DrawLine(&xp, cx + s * 0.68f, cy - s * 0.68f, cx - s * 0.68f, cy + s * 0.68f);
        break;
    }
    default:
        break;
    }
}

void CaptureOverlay::RebuildToolbars() {
    verticalBtns_.clear();
    horizontalBtns_.clear();
    swatchRects_.clear();
    shareItems_.clear();
    if (!hasSelection_) return;

    int btnSize = ScaleDpi(32, dpi_);
    int gap = ScaleDpi(4, dpi_);
    int pad = ScaleDpi(6, dpi_);

    POINT ptScreen{ selRect_.right + screen_.vx, selRect_.bottom + screen_.vy };
    HMONITOR hMon = MonitorFromPoint(ptScreen, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT mon{ 0, 0, screen_.vw, screen_.vh };
    if (GetMonitorInfoW(hMon, &mi)) {
        mon.left = mi.rcMonitor.left - screen_.vx;
        mon.top = mi.rcMonitor.top - screen_.vy;
        mon.right = mi.rcMonitor.right - screen_.vx;
        mon.bottom = mi.rcMonitor.bottom - screen_.vy;
    }

    struct BtnDef { ButtonId id; const wchar_t* tip; bool accent; };
    const BtnDef vDefs[] = {
        { ButtonId::ToolPen,         LText(language_, L"Kalem", L"Pen"),                        false },
        { ButtonId::ToolLine,        LText(language_, L"Çizgi", L"Line"),                       false },
        { ButtonId::ToolArrow,       LText(language_, L"Ok", L"Arrow"),                         false },
        { ButtonId::ToolRect,        LText(language_, L"Dikdörtgen", L"Rectangle"),             false },
        { ButtonId::ToolHighlighter, LText(language_, L"Fosforlu Kalem", L"Marker"),            false },
        { ButtonId::ToolText,        LText(language_, L"Metin", L"Text"),                       false },
        { ButtonId::ToolBlur,        LText(language_, L"Bulanıklaştır", L"Blur"),               false },
        { ButtonId::ToolColor,       LText(language_, L"Renk Seç", L"Color"),                   false },
        { ButtonId::ToolUndo,        LText(language_, L"Geri Al (Ctrl+Z)", L"Undo (Ctrl+Z)"),   false },
    };
    const wchar_t* uploadTip = sharePublic_
        ? LText(language_, L"Google Drive'a Yükle — Kilitsiz / Herkese Açık (Ctrl+D)", L"Upload to Google Drive — Unlocked / Public (Ctrl+D)")
        : LText(language_, L"Google Drive'a Yükle — Kilitli / Özel (Ctrl+D)", L"Upload to Google Drive — Locked / Private (Ctrl+D)");
    const wchar_t* lockTip = sharePublic_
        ? LText(language_, L"Paylaşım: Kilitsiz (Herkese Açık) — Kilitli yapmak için tıkla", L"Sharing: Unlocked (Public) — Click to lock")
        : LText(language_, L"Paylaşım: Kilitli (Özel) — Kilitsiz yapmak için tıkla", L"Sharing: Locked (Private) — Click to unlock");
    const BtnDef hDefs[] = {
        { ButtonId::ActionUpload,       uploadTip, true },
        { ButtonId::ActionToggleLock,   lockTip, false },
        { ButtonId::ActionShare,        LText(language_, L"Paylaş (X, WhatsApp, Telegram...)", L"Share (X, WhatsApp, Telegram...)"), false },
        { ButtonId::ActionGoogleSearch, LText(language_, L"Google'da Benzer Görsel Ara", L"Search similar images on Google"), false },
        { ButtonId::ActionPrint,        LText(language_, L"Yazdır (Ctrl+P)", L"Print (Ctrl+P)"), false },
        { ButtonId::ActionCopy,         LText(language_, L"Panoya Kopyala (Ctrl+C)", L"Copy (Ctrl+C)"), false },
        { ButtonId::ActionSave,         LText(language_, L"Kaydet (Ctrl+S)", L"Save (Ctrl+S)"), false },
        { ButtonId::ActionClose,        LText(language_, L"Kapat (ESC)", L"Close (ESC)"), false },
    };

    int vCount = static_cast<int>(_countof(vDefs));
    int vBarW = pad * 2 + btnSize;
    int vBarH = pad * 2 + vCount * btnSize + (vCount - 1) * gap;

    int sepExtra = ScaleDpi(6, dpi_);
    int hCount = static_cast<int>(_countof(hDefs));
    int hBarW = pad * 2 + hCount * btnSize + (hCount - 1) * gap + sepExtra;
    int hBarH = pad * 2 + btnSize;

    int margin = ScaleDpi(8, dpi_);

    // Horizontal bar below bottom-right of selection
    int hx = selRect_.right - hBarW;
    int hy = selRect_.bottom + margin;
    if (hy + hBarH > mon.bottom - 4) {
        hy = selRect_.top - hBarH - margin;
    }
    if (hy < mon.top + 4) {
        hy = mon.bottom - hBarH - 4;
    }
    if (hx < mon.left + 4) hx = mon.left + 4;
    if (hx + hBarW > mon.right - 4) hx = mon.right - hBarW - 4;
    horizontalBarRect_ = RECT{ hx, hy, hx + hBarW, hy + hBarH };

    RECT shareBtnRect{};
    int curBx = hx + pad;
    for (int i = 0; i < hCount; ++i) {
        if (hDefs[i].id == ButtonId::ActionClose) {
            curBx += sepExtra;
        }
        int by = hy + pad;
        RECT br{ curBx, by, curBx + btnSize, by + btnSize };
        horizontalBtns_.push_back(ToolbarButton{
            hDefs[i].id, br, hDefs[i].tip, hDefs[i].accent
        });
        if (hDefs[i].id == ButtonId::ActionShare) {
            shareBtnRect = br;
        }
        curBx += btnSize + gap;
    }

    // Share popup menu layout anchored to ActionShare button
    struct ShareDef { UploadAction act; const wchar_t* label; };
    const ShareDef sDefs[] = {
        { UploadAction::ShareTwitter,  L"X (Twitter)" },
        { UploadAction::ShareWhatsApp, L"WhatsApp" },
        { UploadAction::ShareTelegram, L"Telegram" },
        { UploadAction::ShareFacebook, L"Facebook" },
        { UploadAction::ShareEmail,    LText(language_, L"E-posta", L"Email") },
    };
    int sItemW = ScaleDpi(130, dpi_);
    int sItemH = ScaleDpi(26, dpi_);
    int sPad = ScaleDpi(5, dpi_);
    int sCount = static_cast<int>(_countof(sDefs));
    int sPopW = sPad * 2 + sItemW;
    int sPopH = sPad * 2 + sCount * sItemH;
    int spx = shareBtnRect.left;
    if (spx + sPopW > mon.right - 4) spx = mon.right - sPopW - 4;
    if (spx < mon.left + 4) spx = mon.left + 4;
    int spy = horizontalBarRect_.bottom + ScaleDpi(5, dpi_);
    if (spy + sPopH > mon.bottom - 4) spy = horizontalBarRect_.top - sPopH - ScaleDpi(5, dpi_);
    sharePopupRect_ = RECT{ spx, spy, spx + sPopW, spy + sPopH };
    for (int i = 0; i < sCount; ++i) {
        int iy = spy + sPad + i * sItemH;
        shareItems_.push_back(ShareMenuItem{
            sDefs[i].act,
            RECT{ spx + sPad, iy, spx + sPad + sItemW, iy + sItemH },
            sDefs[i].label
        });
    }

    // Vertical bar right of selection (aligned to bottom)
    int vx = selRect_.right + margin;
    int vy = selRect_.bottom - vBarH;
    if (vx + vBarW > mon.right - 4) {
        vx = selRect_.left - vBarW - margin;
    }
    if (vx < mon.left + 4) {
        vx = selRect_.right - vBarW - margin;
    }
    if (vy < mon.top + 4) vy = mon.top + 4;
    if (vy + vBarH > mon.bottom - 4) vy = mon.bottom - vBarH - 4;
    verticalBarRect_ = RECT{ vx, vy, vx + vBarW, vy + vBarH };

    RECT colorBtnRect{};
    for (int i = 0; i < vCount; ++i) {
        int bx = vx + pad;
        int by = vy + pad + i * (btnSize + gap);
        RECT br{ bx, by, bx + btnSize, by + btnSize };
        verticalBtns_.push_back(ToolbarButton{
            vDefs[i].id, br, vDefs[i].tip, vDefs[i].accent
        });
        if (vDefs[i].id == ButtonId::ToolColor) {
            colorBtnRect = br;
        }
    }

    // Color popup layout beside ToolColor button
    int swSize = ScaleDpi(22, dpi_);
    int swGap = ScaleDpi(5, dpi_);
    int popPad = ScaleDpi(8, dpi_);
    int cols = 5;
    int rows = 2;
    int popW = popPad * 2 + cols * swSize + (cols - 1) * swGap;
    int customH = ScaleDpi(24, dpi_);
    int popH = popPad * 2 + rows * swSize + swGap + ScaleDpi(7, dpi_) + customH;

    int px = verticalBarRect_.left - popW - ScaleDpi(6, dpi_);
    if (px < mon.left + 4) px = verticalBarRect_.right + ScaleDpi(6, dpi_);
    int py = colorBtnRect.top - popH / 2 + btnSize / 2;
    if (py < mon.top + 4) py = mon.top + 4;
    if (py + popH > mon.bottom - 4) py = mon.bottom - popH - 4;

    colorPopupRect_ = RECT{ px, py, px + popW, py + popH };
    for (int i = 0; i < 10; ++i) {
        int rIdx = i / cols;
        int cIdx = i % cols;
        int sx = px + popPad + cIdx * (swSize + swGap);
        int sy = py + popPad + rIdx * (swSize + swGap);
        swatchRects_.push_back(RECT{ sx, sy, sx + swSize, sy + swSize });
    }
    int cy = py + popPad + rows * swSize + swGap + ScaleDpi(5, dpi_);
    customColorBtnRect_ = RECT{ px + popPad, cy, px + popW - popPad, cy + customH };
}

int CaptureOverlay::HitTestHandle(int x, int y) const {
    if (!hasSelection_) return -1;
    int sl = selRect_.left, st = selRect_.top, sr = selRect_.right, sb = selRect_.bottom;
    int mx = (sl + sr) / 2, my = (st + sb) / 2;
    POINT handles[8] = {
        { sl, st }, { mx, st }, { sr, st },
        { sr, my }, { sr, sb }, { mx, sb },
        { sl, sb }, { sl, my }
    };
    int tol = ScaleDpi(7, dpi_);
    for (int i = 0; i < 8; ++i) {
        if (abs(x - handles[i].x) <= tol && abs(y - handles[i].y) <= tol) {
            return i;
        }
    }
    return -1;
}

CaptureOverlay::ButtonId CaptureOverlay::HitTestButton(int x, int y, const ToolbarButton** outBtn) const {
    for (const auto& b : verticalBtns_) {
        if (PointInRectI(b.rect, x, y)) {
            if (outBtn) *outBtn = &b;
            return b.id;
        }
    }
    for (const auto& b : horizontalBtns_) {
        if (PointInRectI(b.rect, x, y)) {
            if (outBtn) *outBtn = &b;
            return b.id;
        }
    }
    return ButtonId::None;
}

int CaptureOverlay::HitTestColorSwatch(int x, int y) const {
    if (!colorPopupOpen_) return -1;
    for (size_t i = 0; i < swatchRects_.size(); ++i) {
        if (PointInRectI(swatchRects_[i], x, y)) return static_cast<int>(i);
    }
    if (PointInRectI(customColorBtnRect_, x, y)) return 10;
    return -1;
}

int CaptureOverlay::HitTestShareItem(int x, int y) const {
    if (!sharePopupOpen_) return -1;
    for (size_t i = 0; i < shareItems_.size(); ++i) {
        if (PointInRectI(shareItems_[i].rect, x, y)) return static_cast<int>(i);
    }
    return -1;
}

void CaptureOverlay::UpdateCursor(int x, int y) {
    if (sharePopupOpen_ && PointInRectI(sharePopupRect_, x, y)) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return;
    }
    if (colorPopupOpen_ && PointInRectI(colorPopupRect_, x, y)) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return;
    }
    if (hasSelection_ && HitTestButton(x, y) != ButtonId::None) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return;
    }
    int h = HitTestHandle(x, y);
    if (h >= 0) {
        LPCWSTR cid = IDC_ARROW;
        if (h == 0 || h == 4) cid = IDC_SIZENWSE;
        else if (h == 2 || h == 6) cid = IDC_SIZENESW;
        else if (h == 1 || h == 5) cid = IDC_SIZENS;
        else if (h == 3 || h == 7) cid = IDC_SIZEWE;
        SetCursor(LoadCursorW(nullptr, cid));
        return;
    }
    if (hasSelection_ && PointInRectI(selRect_, x, y)) {
        SetCursor(LoadCursorW(nullptr, activeTool_ == ToolType::None ? IDC_SIZEALL : IDC_CROSS));
        return;
    }
    SetCursor(LoadCursorW(nullptr, IDC_CROSS));
}

void CaptureOverlay::StartTextEditor(int x, int y) {
    CommitTextEditor();

    int fontSize = std::max(14, strokeWidth_ * 4 + 8);
    int w = std::min<int>(ScaleDpi(260, dpi_), std::max<int>(ScaleDpi(120, dpi_), static_cast<int>(selRect_.right) - x - 4));
    int h = std::max(ScaleDpi(32, dpi_), fontSize + 12);

    textEditPos_ = POINT{ x, y };
    textEditFont_ = CreateFontW(
        -fontSize, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

    textEdit_ = CreateWindowExW(
        WS_EX_TOPMOST,
        L"EDIT",
        L"",
        WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
        x, y, w, h,
        hwnd_,
        nullptr,
        hInst_,
        nullptr);

    if (textEdit_) {
        SendMessageW(textEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(textEditFont_), TRUE);
        g_activeTextOverlay = this;
        origTextEditProc_ = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(textEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(TextEditSubclassProc)));
        SetFocus(textEdit_);
    }
}

void CaptureOverlay::CommitTextEditor() {
    if (!textEdit_) return;
    int len = GetWindowTextLengthW(textEdit_);
    if (len > 0) {
        std::wstring txt(static_cast<size_t>(len) + 1, L'\0');
        GetWindowTextW(textEdit_, &txt[0], len + 1);
        txt.resize(static_cast<size_t>(len));
        if (!txt.empty()) {
            AnnotationItem item;
            item.tool = ToolType::Text;
            item.rect = RECT{ textEditPos_.x, textEditPos_.y, textEditPos_.x, textEditPos_.y };
            item.color = currentColor_;
            item.strokeWidth = strokeWidth_;
            item.fontSize = std::max(14, strokeWidth_ * 4 + 8);
            item.text = txt;
            annotations_.push_back(std::move(item));
        }
    }
    CancelTextEditor();
}

void CaptureOverlay::CancelTextEditor() {
    if (textEdit_) {
        if (origTextEditProc_) {
            SetWindowLongPtrW(textEdit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(origTextEditProc_));
            origTextEditProc_ = nullptr;
        }
        g_activeTextOverlay = nullptr;
        DestroyWindow(textEdit_);
        textEdit_ = nullptr;
    }
    if (textEditFont_) {
        DeleteObject(textEditFont_);
        textEditFont_ = nullptr;
    }
    if (hwnd_) {
        SetFocus(hwnd_);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void CaptureOverlay::OnLButtonDown(int x, int y) {
    if (textEdit_) {
        CommitTextEditor();
    }

    if (sharePopupOpen_) {
        int si = HitTestShareItem(x, y);
        if (si >= 0 && static_cast<size_t>(si) < shareItems_.size()) {
            UploadAction act = shareItems_[si].action;
            sharePopupOpen_ = false;
            TriggerUploadWithAction(act, true);
            return;
        }
        if (!PointInRectI(sharePopupRect_, x, y)) {
            sharePopupOpen_ = false;
            hoveredShareIdx_ = -1;
        } else {
            return;
        }
    }

    if (colorPopupOpen_) {
        int sw = HitTestColorSwatch(x, y);
        if (sw >= 0 && sw < 10) {
            currentColor_ = kPresetColors[sw];
            colorPopupOpen_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (sw == 10) {
            colorPopupOpen_ = false;
            CHOOSECOLORW cc{};
            static COLORREF customColors[16] = {};
            cc.lStructSize = sizeof(cc);
            cc.hwndOwner = hwnd_;
            cc.lpCustColors = customColors;
            cc.rgbResult = RGB(
                (currentColor_ >> 16) & 0xFF,
                (currentColor_ >> 8) & 0xFF,
                currentColor_ & 0xFF);
            cc.Flags = CC_FULLOPEN | CC_RGBINIT;
            SetWindowPos(hwnd_, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            if (ChooseColorW(&cc)) {
                currentColor_ = 0xFF000000U |
                    (static_cast<uint32_t>(GetRValue(cc.rgbResult)) << 16) |
                    (static_cast<uint32_t>(GetGValue(cc.rgbResult)) << 8) |
                    static_cast<uint32_t>(GetBValue(cc.rgbResult));
            }
            SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            SetForegroundWindow(hwnd_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (!PointInRectI(colorPopupRect_, x, y)) {
            colorPopupOpen_ = false;
        }
    }

    if (hasSelection_) {
        ButtonId btn = HitTestButton(x, y);
        if (btn != ButtonId::None) {
            ExecuteButton(btn);
            return;
        }

        int h = HitTestHandle(x, y);
        if (h >= 0) {
            dragMode_ = DragMode::ResizingSelection;
            resizeHandle_ = h;
            dragStart_ = POINT{ x, y };
            dragOrigRect_ = selRect_;
            SetCapture(hwnd_);
            return;
        }

        if (PointInRectI(selRect_, x, y)) {
            if (activeTool_ == ToolType::Text) {
                StartTextEditor(x, y);
                return;
            }
            if (activeTool_ != ToolType::None) {
                dragMode_ = DragMode::DrawingAnnotation;
                activeItem_ = AnnotationItem();
                activeItem_.tool = activeTool_;
                activeItem_.color = currentColor_;
                activeItem_.strokeWidth = strokeWidth_;
                activeItem_.rect = RECT{ x, y, x, y };
                if (activeTool_ == ToolType::Pen || activeTool_ == ToolType::Highlighter) {
                    activeItem_.points.push_back(AnnotationPoint{ x, y });
                }
                hasActiveItem_ = true;
                SetCapture(hwnd_);
                InvalidateRect(hwnd_, nullptr, FALSE);
                return;
            }
            // Move selection
            dragMode_ = DragMode::MovingSelection;
            dragStart_ = POINT{ x, y };
            dragOrigRect_ = selRect_;
            SetCapture(hwnd_);
            return;
        }
    }

    // Start new selection
    hasSelection_ = true;
    annotations_.clear();
    activeTool_ = ToolType::None;
    dragMode_ = DragMode::CreatingSelection;
    dragStart_ = POINT{ x, y };
    selRect_ = RECT{ x, y, x, y };
    SetCapture(hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void CaptureOverlay::OnMouseMove(int x, int y) {
    if (dragMode_ == DragMode::CreatingSelection) {
        selRect_ = ClampRectToBounds(NormalizeRect(dragStart_.x, dragStart_.y, x, y), 0, 0, screen_.vw, screen_.vh);
        if ((selRect_.right - selRect_.left) >= 12 && (selRect_.bottom - selRect_.top) >= 12) {
            RebuildToolbars();
        } else {
            verticalBtns_.clear();
            horizontalBtns_.clear();
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (dragMode_ == DragMode::MovingSelection) {
        int dx = x - dragStart_.x;
        int dy = y - dragStart_.y;
        int sw = dragOrigRect_.right - dragOrigRect_.left;
        int sh = dragOrigRect_.bottom - dragOrigRect_.top;
        int nl = std::max(0, std::min(screen_.vw - sw, static_cast<int>(dragOrigRect_.left + dx)));
        int nt = std::max(0, std::min(screen_.vh - sh, static_cast<int>(dragOrigRect_.top + dy)));
        selRect_ = RECT{ nl, nt, nl + sw, nt + sh };
        RebuildToolbars();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (dragMode_ == DragMode::ResizingSelection) {
        RECT r = dragOrigRect_;
        if (resizeHandle_ == 0 || resizeHandle_ == 6 || resizeHandle_ == 7) r.left = x;
        if (resizeHandle_ == 2 || resizeHandle_ == 3 || resizeHandle_ == 4) r.right = x;
        if (resizeHandle_ == 0 || resizeHandle_ == 1 || resizeHandle_ == 2) r.top = y;
        if (resizeHandle_ == 4 || resizeHandle_ == 5 || resizeHandle_ == 6) r.bottom = y;
        selRect_ = ClampRectToBounds(NormalizeRect(r.left, r.top, r.right, r.bottom), 0, 0, screen_.vw, screen_.vh);
        RebuildToolbars();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (dragMode_ == DragMode::DrawingAnnotation && hasActiveItem_) {
        int cx = std::max(static_cast<int>(selRect_.left), std::min(static_cast<int>(selRect_.right), x));
        int cy = std::max(static_cast<int>(selRect_.top), std::min(static_cast<int>(selRect_.bottom), y));
        if (activeItem_.tool == ToolType::Pen || activeItem_.tool == ToolType::Highlighter) {
            if (activeItem_.points.empty() ||
                abs(activeItem_.points.back().x - cx) >= 2 ||
                abs(activeItem_.points.back().y - cy) >= 2) {
                activeItem_.points.push_back(AnnotationPoint{ cx, cy });
            }
        } else {
            activeItem_.rect.right = cx;
            activeItem_.rect.bottom = cy;
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (sharePopupOpen_) {
        int newShareHover = HitTestShareItem(x, y);
        if (newShareHover != hoveredShareIdx_) {
            hoveredShareIdx_ = newShareHover;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }

    ButtonId newHover = hasSelection_ ? HitTestButton(x, y) : ButtonId::None;
    if (newHover != hoveredBtn_) {
        hoveredBtn_ = newHover;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    UpdateCursor(x, y);
}

void CaptureOverlay::OnLButtonUp(int x, int y) {
    if (dragMode_ == DragMode::None) return;
    DragMode mode = dragMode_;
    dragMode_ = DragMode::None;
    ReleaseCapture();

    if (mode == DragMode::CreatingSelection) {
        selRect_ = ClampRectToBounds(NormalizeRect(dragStart_.x, dragStart_.y, x, y), 0, 0, screen_.vw, screen_.vh);
        if ((selRect_.right - selRect_.left) < 6 || (selRect_.bottom - selRect_.top) < 6) {
            hasSelection_ = false;
            selRect_ = {};
            verticalBtns_.clear();
            horizontalBtns_.clear();
        } else {
            RebuildToolbars();
        }
    } else if (mode == DragMode::MovingSelection || mode == DragMode::ResizingSelection) {
        RebuildToolbars();
    } else if (mode == DragMode::DrawingAnnotation && hasActiveItem_) {
        annotations_.push_back(std::move(activeItem_));
        hasActiveItem_ = false;
    }

    InvalidateRect(hwnd_, nullptr, FALSE);
}

void CaptureOverlay::OnRButtonDown(int /*x*/, int /*y*/) {
    if (sharePopupOpen_) {
        sharePopupOpen_ = false;
        hoveredShareIdx_ = -1;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (colorPopupOpen_) {
        colorPopupOpen_ = false;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (hasSelection_) {
        CancelTextEditor();
        hasSelection_ = false;
        annotations_.clear();
        activeTool_ = ToolType::None;
        InvalidateRect(hwnd_, nullptr, FALSE);
    } else {
        Close();
    }
}

void CaptureOverlay::OnMouseWheel(int delta) {
    if (delta > 0) strokeWidth_ = std::min(24, strokeWidth_ + 1);
    else if (delta < 0) strokeWidth_ = std::max(1, strokeWidth_ - 1);
    strokeBadgeUntilTick_ = GetTickCount() + 1200;
    SetTimer(hwnd_, kTimerBadgeId, 1300, nullptr);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void CaptureOverlay::OnKeyDown(WPARAM vk) {
    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (vk == VK_ESCAPE) {
        if (sharePopupOpen_) {
            sharePopupOpen_ = false;
            hoveredShareIdx_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else if (colorPopupOpen_) {
            colorPopupOpen_ = false;
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else {
            Close();
        }
        return;
    }
    if (ctrl && vk == 'A') {
        SelectAllScreen();
        return;
    }
    if (ctrl && vk == 'Z') {
        TriggerUndo();
        return;
    }
    if (ctrl && vk == 'C') {
        TriggerCopy();
        return;
    }
    if (ctrl && vk == 'S') {
        TriggerSave();
        return;
    }
    if (ctrl && vk == 'D') {
        TriggerUploadWithAction(UploadAction::NormalLink, sharePublic_);
        return;
    }
    if (ctrl && vk == 'P') {
        TriggerPrint();
        return;
    }
}

void CaptureOverlay::SelectAllScreen() {
    hasSelection_ = true;
    selRect_ = RECT{ 0, 0, screen_.vw, screen_.vh };
    RebuildToolbars();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void CaptureOverlay::TriggerUndo() {
    if (!annotations_.empty()) {
        annotations_.pop_back();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void CaptureOverlay::ExecuteButton(ButtonId id) {
    auto toggleTool = [&](ToolType t) {
        activeTool_ = (activeTool_ == t) ? ToolType::None : t;
        colorPopupOpen_ = false;
        InvalidateRect(hwnd_, nullptr, FALSE);
    };

    switch (id) {
    case ButtonId::ToolPen: toggleTool(ToolType::Pen); break;
    case ButtonId::ToolLine: toggleTool(ToolType::Line); break;
    case ButtonId::ToolArrow: toggleTool(ToolType::Arrow); break;
    case ButtonId::ToolRect: toggleTool(ToolType::Rect); break;
    case ButtonId::ToolHighlighter: toggleTool(ToolType::Highlighter); break;
    case ButtonId::ToolText: toggleTool(ToolType::Text); break;
    case ButtonId::ToolBlur: toggleTool(ToolType::Blur); break;
    case ButtonId::ToolColor:
        sharePopupOpen_ = false;
        colorPopupOpen_ = !colorPopupOpen_;
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case ButtonId::ToolUndo: TriggerUndo(); break;
    case ButtonId::ActionUpload: TriggerUploadWithAction(UploadAction::NormalLink, sharePublic_); break;
    case ButtonId::ActionToggleLock:
        sharePublic_ = !sharePublic_;
        RebuildToolbars();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case ButtonId::ActionShare:
        colorPopupOpen_ = false;
        sharePopupOpen_ = !sharePopupOpen_;
        hoveredShareIdx_ = -1;
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case ButtonId::ActionGoogleSearch:
        TriggerUploadWithAction(UploadAction::GoogleLens, true);
        break;
    case ButtonId::ActionSave: TriggerSave(); break;
    case ButtonId::ActionCopy: TriggerCopy(); break;
    case ButtonId::ActionPrint: TriggerPrint(); break;
    case ButtonId::ActionClose: Close(); break;
    default: break;
    }
}

void CaptureOverlay::TriggerUploadWithAction(UploadAction action, bool forcePublic) {
    if (!hasSelection_) return;
    CommitTextEditor();

    auto bmp = RenderCroppedBitmap(screen_, selRect_, annotations_);
    if (!bmp) return;

    int w = static_cast<int>(bmp->GetWidth());
    int h = static_cast<int>(bmp->GetHeight());
    std::vector<uint8_t> pngBytes;
    if (!EncodePngToMemory(bmp.get(), pngBytes)) {
        return;
    }

    uint32_t col = currentColor_;
    int sw = strokeWidth_;
    RECT savedSel = selRect_;
    OverlayCallbacks cb = callbacks_;
    Close();

    if (cb.onUploadPng) {
        cb.onUploadPng(pngBytes, w, h, forcePublic, action, savedSel, col, sw, cb.userData);
    }
}

void CaptureOverlay::TriggerCopy() {
    if (!hasSelection_) return;
    CommitTextEditor();

    auto bmp = RenderCroppedBitmap(screen_, selRect_, annotations_);
    if (!bmp) return;

    CopyBitmapToClipboard(ownerHwnd_, bmp.get());
    uint32_t col = currentColor_;
    int sw = strokeWidth_;
    RECT savedSel = selRect_;
    OverlayCallbacks cb = callbacks_;
    Close();

    if (cb.onCopiedOrSaved) {
        cb.onCopiedOrSaved(true, L"", savedSel, col, sw, cb.userData);
    }
}

void CaptureOverlay::TriggerSave() {
    if (!hasSelection_) return;
    CommitTextEditor();

    auto bmp = RenderCroppedBitmap(screen_, selRect_, annotations_);
    if (!bmp) return;

    uint32_t col = currentColor_;
    int sw = strokeWidth_;
    RECT savedSel = selRect_;
    std::wstring initDir = !defaultSaveDir_.empty() ? defaultSaveDir_ : lastSaveDir_;
    std::string defFmt = defaultFormat_;
    int jpgQual = jpegQuality_;
    OverlayCallbacks cb = callbacks_;
    HWND owner = ownerHwnd_;
    Close();

    std::wstring defName = Utf8ToWide(GenerateScreenshotFileName(defFmt));
    wchar_t fileBuf[MAX_PATH] = {};
    wcsncpy(fileBuf, defName.c_str(), MAX_PATH - 1);

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"PNG (*.png)\0*.png\0JPEG (*.jpg)\0*.jpg\0BMP (*.bmp)\0*.bmp\0";
    ofn.nFilterIndex = (defFmt == "jpg") ? 2 : (defFmt == "bmp" ? 3 : 1);
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = (defFmt == "jpg") ? L"jpg" : (defFmt == "bmp" ? L"bmp" : L"png");
    ofn.lpstrInitialDir = initDir.empty() ? nullptr : initDir.c_str();
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

    std::wstring savedPath;
    if (GetSaveFileNameW(&ofn)) {
        if (SaveBitmapToFile(bmp.get(), fileBuf, jpgQual)) {
            savedPath = fileBuf;
        }
    }
    if (cb.onCopiedOrSaved) {
        cb.onCopiedOrSaved(false, savedPath, savedSel, col, sw, cb.userData);
    }
}

void CaptureOverlay::TriggerPrint() {
    if (!hasSelection_) return;
    CommitTextEditor();

    auto bmp = RenderCroppedBitmap(screen_, selRect_, annotations_);
    if (!bmp) return;

    uint32_t col = currentColor_;
    int sw = strokeWidth_;
    RECT savedSel = selRect_;
    OverlayCallbacks cb = callbacks_;
    HWND owner = ownerHwnd_;
    Close();

    PrintBitmap(owner, bmp.get());
    if (cb.onCopiedOrSaved) {
        cb.onCopiedOrSaved(false, L"", savedSel, col, sw, cb.userData);
    }
}

} // namespace ols
