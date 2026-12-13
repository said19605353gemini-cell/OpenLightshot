#pragma once

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <cstdint>
#include <string>
#include <vector>

namespace ols {

enum class ToolType {
    None = 0,
    Pen,
    Line,
    Arrow,
    Rect,
    Highlighter,
    Text,
    Blur
};

struct AnnotationPoint {
    int x = 0;
    int y = 0;
};

struct AnnotationItem {
    ToolType tool = ToolType::None;
    std::vector<AnnotationPoint> points;
    // For Line/Arrow: (left,top) is start, (right,bottom) is end (not normalized).
    // For Rect/Blur: normalized or unnormalized corners.
    RECT rect{};
    uint32_t color = 0xFFE53935; // ARGB
    int strokeWidth = 3;
    std::wstring text;
    int fontSize = 18;
};

RECT NormalizeRect(int x1, int y1, int x2, int y2);
RECT ClampRectToBounds(RECT r, int minX, int minY, int maxX, int maxY);

void RenderAnnotations(
    Gdiplus::Graphics& graphics,
    const std::vector<AnnotationItem>& items,
    int originX,
    int originY,
    const uint8_t* bgraPixels,
    int bgraWidth,
    int bgraHeight,
    int bgraStride);

} // namespace ols
