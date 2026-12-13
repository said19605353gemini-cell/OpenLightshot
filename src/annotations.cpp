#include "annotations.h"
#include <algorithm>
#include <cmath>

namespace ols {

RECT NormalizeRect(int x1, int y1, int x2, int y2) {
    RECT r{};
    r.left = (x1 < x2) ? x1 : x2;
    r.top = (y1 < y2) ? y1 : y2;
    r.right = (x1 > x2) ? x1 : x2;
    r.bottom = (y1 > y2) ? y1 : y2;
    return r;
}

RECT ClampRectToBounds(RECT r, int minX, int minY, int maxX, int maxY) {
    if (r.left < minX) r.left = minX;
    if (r.top < minY) r.top = minY;
    if (r.right > maxX) r.right = maxX;
    if (r.bottom > maxY) r.bottom = maxY;
    if (r.right < r.left) r.right = r.left;
    if (r.bottom < r.top) r.bottom = r.top;
    return r;
}

namespace {

Gdiplus::Color ToGdipColor(uint32_t argb, uint8_t overrideAlpha = 0, bool useOverride = false) {
    uint8_t a = useOverride ? overrideAlpha : static_cast<uint8_t>((argb >> 24) & 0xFF);
    uint8_t r = static_cast<uint8_t>((argb >> 16) & 0xFF);
    uint8_t g = static_cast<uint8_t>((argb >> 8) & 0xFF);
    uint8_t b = static_cast<uint8_t>(argb & 0xFF);
    return Gdiplus::Color(a, r, g, b);
}

void DrawBlurBlock(
    Gdiplus::Graphics& g,
    const AnnotationItem& item,
    int originX,
    int originY,
    const uint8_t* bgraPixels,
    int bgraWidth,
    int bgraHeight,
    int bgraStride) {

    RECT norm = NormalizeRect(item.rect.left, item.rect.top, item.rect.right, item.rect.bottom);
    RECT clamped = ClampRectToBounds(norm, 0, 0, bgraWidth, bgraHeight);
    int w = clamped.right - clamped.left;
    int h = clamped.bottom - clamped.top;
    if (w <= 0 || h <= 0) return;

    int block = std::max(8, item.strokeWidth * 3);
    if (!bgraPixels || bgraStride <= 0) {
        Gdiplus::SolidBrush fallback(Gdiplus::Color(220, 60, 60, 68));
        g.FillRectangle(&fallback,
            clamped.left - originX, clamped.top - originY, w, h);
        return;
    }

    for (int y = clamped.top; y < clamped.bottom; y += block) {
        int bh = std::min<int>(block, clamped.bottom - y);
        for (int x = clamped.left; x < clamped.right; x += block) {
            int bw = std::min<int>(block, clamped.right - x);
            uint64_t sumB = 0, sumG = 0, sumR = 0;
            uint64_t count = 0;
            for (int py = y; py < y + bh; ++py) {
                const uint8_t* row = bgraPixels + py * bgraStride;
                for (int px = x; px < x + bw; ++px) {
                    const uint8_t* p = row + px * 4;
                    sumB += p[0];
                    sumG += p[1];
                    sumR += p[2];
                    ++count;
                }
            }
            if (count > 0) {
                Gdiplus::Color c(255,
                    static_cast<BYTE>(sumR / count),
                    static_cast<BYTE>(sumG / count),
                    static_cast<BYTE>(sumB / count));
                Gdiplus::SolidBrush br(c);
                g.FillRectangle(&br, x - originX, y - originY, bw, bh);
            }
        }
    }
}

void DrawArrow(Gdiplus::Graphics& g, const AnnotationItem& item, int originX, int originY) {
    float x1 = static_cast<float>(item.rect.left - originX);
    float y1 = static_cast<float>(item.rect.top - originY);
    float x2 = static_cast<float>(item.rect.right - originX);
    float y2 = static_cast<float>(item.rect.bottom - originY);

    float dx = x2 - x1;
    float dy = y2 - y1;
    float len = std::sqrt(dx * dx + dy * dy);
    if (len < 1.0f) return;

    float ux = dx / len;
    float uy = dy / len;
    float headLen = std::max(12.0f, static_cast<float>(item.strokeWidth) * 4.2f);
    if (headLen > len * 0.65f) headLen = len * 0.65f;
    float headHalfW = headLen * 0.48f;

    float baseX = x2 - ux * headLen * 0.78f;
    float baseY = y2 - uy * headLen * 0.78f;

    Gdiplus::Color col = ToGdipColor(item.color);
    Gdiplus::Pen pen(col, static_cast<Gdiplus::REAL>(item.strokeWidth));
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapFlat);
    g.DrawLine(&pen, x1, y1, baseX, baseY);

    float perpX = -uy;
    float perpY = ux;
    Gdiplus::PointF tri[3] = {
        Gdiplus::PointF(x2, y2),
        Gdiplus::PointF(x2 - ux * headLen + perpX * headHalfW, y2 - uy * headLen + perpY * headHalfW),
        Gdiplus::PointF(x2 - ux * headLen - perpX * headHalfW, y2 - uy * headLen - perpY * headHalfW)
    };
    Gdiplus::SolidBrush brush(col);
    g.FillPolygon(&brush, tri, 3);
}

void DrawPolyline(Gdiplus::Graphics& g, const AnnotationItem& item, int originX, int originY, bool highlighter) {
    if (item.points.empty()) return;

    Gdiplus::Color col = highlighter
        ? ToGdipColor(item.color, 95, true)
        : ToGdipColor(item.color);
    float width = highlighter
        ? static_cast<float>(std::max(12, item.strokeWidth * 4))
        : static_cast<float>(item.strokeWidth);

    Gdiplus::Pen pen(col, width);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    pen.SetStartCap(highlighter ? Gdiplus::LineCapSquare : Gdiplus::LineCapRound);
    pen.SetEndCap(highlighter ? Gdiplus::LineCapSquare : Gdiplus::LineCapRound);

    if (item.points.size() == 1) {
        Gdiplus::SolidBrush br(col);
        float r = width * 0.5f;
        g.FillEllipse(&br,
            static_cast<float>(item.points[0].x - originX) - r,
            static_cast<float>(item.points[0].y - originY) - r,
            width, width);
        return;
    }

    std::vector<Gdiplus::PointF> pts;
    pts.reserve(item.points.size());
    for (const auto& pt : item.points) {
        pts.push_back(Gdiplus::PointF(
            static_cast<float>(pt.x - originX),
            static_cast<float>(pt.y - originY)));
    }
    g.DrawLines(&pen, pts.data(), static_cast<INT>(pts.size()));
}

void DrawTextAnnotation(Gdiplus::Graphics& g, const AnnotationItem& item, int originX, int originY) {
    if (item.text.empty()) return;

    Gdiplus::FontFamily family(L"Segoe UI");
    Gdiplus::Font font(&family, static_cast<Gdiplus::REAL>(std::max(10, item.fontSize)), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::PointF pt(
        static_cast<Gdiplus::REAL>(item.rect.left - originX),
        static_cast<Gdiplus::REAL>(item.rect.top - originY));

    // Subtle dark drop shadow for legibility on bright backgrounds
    Gdiplus::SolidBrush shadow(Gdiplus::Color(170, 0, 0, 0));
    g.DrawString(item.text.c_str(), -1, &font, Gdiplus::PointF(pt.X + 1.5f, pt.Y + 1.5f), &shadow);

    Gdiplus::SolidBrush brush(ToGdipColor(item.color));
    g.DrawString(item.text.c_str(), -1, &font, pt, &brush);
}

} // namespace

void RenderAnnotations(
    Gdiplus::Graphics& graphics,
    const std::vector<AnnotationItem>& items,
    int originX,
    int originY,
    const uint8_t* bgraPixels,
    int bgraWidth,
    int bgraHeight,
    int bgraStride) {

    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

    for (const auto& item : items) {
        switch (item.tool) {
        case ToolType::Pen:
            DrawPolyline(graphics, item, originX, originY, false);
            break;
        case ToolType::Highlighter:
            DrawPolyline(graphics, item, originX, originY, true);
            break;
        case ToolType::Line: {
            Gdiplus::Pen pen(ToGdipColor(item.color), static_cast<Gdiplus::REAL>(item.strokeWidth));
            pen.SetStartCap(Gdiplus::LineCapRound);
            pen.SetEndCap(Gdiplus::LineCapRound);
            graphics.DrawLine(&pen,
                static_cast<INT>(item.rect.left - originX),
                static_cast<INT>(item.rect.top - originY),
                static_cast<INT>(item.rect.right - originX),
                static_cast<INT>(item.rect.bottom - originY));
            break;
        }
        case ToolType::Arrow:
            DrawArrow(graphics, item, originX, originY);
            break;
        case ToolType::Rect: {
            RECT r = NormalizeRect(item.rect.left, item.rect.top, item.rect.right, item.rect.bottom);
            int w = r.right - r.left;
            int h = r.bottom - r.top;
            if (w > 0 && h > 0) {
                Gdiplus::Pen pen(ToGdipColor(item.color), static_cast<Gdiplus::REAL>(item.strokeWidth));
                pen.SetLineJoin(Gdiplus::LineJoinMiter);
                graphics.DrawRectangle(&pen, r.left - originX, r.top - originY, w, h);
            }
            break;
        }
        case ToolType::Text:
            DrawTextAnnotation(graphics, item, originX, originY);
            break;
        case ToolType::Blur:
            DrawBlurBlock(graphics, item, originX, originY, bgraPixels, bgraWidth, bgraHeight, bgraStride);
            break;
        case ToolType::None:
            break;
        }
    }
}

} // namespace ols
