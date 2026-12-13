#pragma once

#include "annotations.h"
#include "capture.h"
#include "config.h"
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace ols {

enum class UploadAction {
    NormalLink = 0,
    GoogleLens,
    ShareTwitter,
    ShareWhatsApp,
    ShareTelegram,
    ShareFacebook,
    ShareEmail
};

struct OverlayCallbacks {
    void* userData = nullptr;
    void (*onUploadPng)(
        const std::vector<uint8_t>& pngBytes,
        int width,
        int height,
        bool sharePublic,
        UploadAction action,
        const RECT& selRect,
        uint32_t lastColor,
        int lastStrokeWidth,
        void* userData) = nullptr;
    void (*onCopiedOrSaved)(
        bool wasCopy,
        const std::wstring& savedPath,
        const RECT& selRect,
        uint32_t lastColor,
        int lastStrokeWidth,
        void* userData) = nullptr;
};

class CaptureOverlay {
public:
    CaptureOverlay() = default;
    ~CaptureOverlay();

    bool IsOpen() const { return hwnd_ != nullptr; }
    bool Open(HINSTANCE hInst, HWND ownerHwnd, const AppConfig& cfg, const OverlayCallbacks& callbacks);
    void Close();

private:
    enum class DragMode {
        None = 0,
        CreatingSelection,
        MovingSelection,
        ResizingSelection,
        DrawingAnnotation
    };

    enum class ButtonId {
        None = 0,
        ToolPen,
        ToolLine,
        ToolArrow,
        ToolRect,
        ToolHighlighter,
        ToolText,
        ToolBlur,
        ToolColor,
        ToolUndo,
        ActionUpload,
        ActionToggleLock,
        ActionShare,
        ActionGoogleSearch,
        ActionPrint,
        ActionCopy,
        ActionSave,
        ActionClose
    };

    struct ToolbarButton {
        ButtonId id = ButtonId::None;
        RECT rect{};
        std::wstring tooltip;
        bool isAccent = false;
    };

    struct ShareMenuItem {
        UploadAction action = UploadAction::ShareTwitter;
        RECT rect{};
        std::wstring label;
    };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK TextEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    void OnPaint();
    void OnLButtonDown(int x, int y);
    void OnMouseMove(int x, int y);
    void OnLButtonUp(int x, int y);
    void OnRButtonDown(int x, int y);
    void OnMouseWheel(int delta);
    void OnKeyDown(WPARAM vk);

    void RebuildToolbars();
    int HitTestHandle(int x, int y) const; // -1 none, 0..7 handles
    ButtonId HitTestButton(int x, int y, const ToolbarButton** outBtn = nullptr) const;
    int HitTestColorSwatch(int x, int y) const; // -1 none, 0..9 preset, 10 custom
    int HitTestShareItem(int x, int y) const;
    void UpdateCursor(int x, int y);

    void StartTextEditor(int x, int y);
    void CommitTextEditor();
    void CancelTextEditor();

    void ExecuteButton(ButtonId id);
    void TriggerUploadWithAction(UploadAction action, bool forcePublic);
    void TriggerCopy();
    void TriggerSave();
    void TriggerPrint();
    void TriggerUndo();
    void SelectAllScreen();

    void DrawToolbarIcon(Gdiplus::Graphics& g, ButtonId id, const RECT& r, bool active, bool hover) const;
    void EnsureBackBuffer(int w, int h);
    void ReleaseBackBuffer();

    HINSTANCE hInst_ = nullptr;
    HWND ownerHwnd_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND textEdit_ = nullptr;
    WNDPROC origTextEditProc_ = nullptr;
    HFONT textEditFont_ = nullptr;
    POINT textEditPos_{};

    CapturedScreen screen_;
    OverlayCallbacks callbacks_;
    UINT dpi_ = 96;

    // Double buffer
    HDC backDc_ = nullptr;
    HBITMAP backBmp_ = nullptr;
    HGDIOBJ backOld_ = nullptr;
    int backW_ = 0;
    int backH_ = 0;

    // Selection & drawing state (in overlay client coordinates 0..vw, 0..vh)
    bool hasSelection_ = false;
    RECT selRect_{};
    DragMode dragMode_ = DragMode::None;
    int resizeHandle_ = -1;
    POINT dragStart_{};
    RECT dragOrigRect_{};

    ToolType activeTool_ = ToolType::None;
    uint32_t currentColor_ = 0xFFE53935;
    int strokeWidth_ = 3;
    std::vector<AnnotationItem> annotations_;
    AnnotationItem activeItem_;
    bool hasActiveItem_ = false;

    std::vector<ToolbarButton> verticalBtns_;
    std::vector<ToolbarButton> horizontalBtns_;
    RECT verticalBarRect_{};
    RECT horizontalBarRect_{};
    ButtonId hoveredBtn_ = ButtonId::None;

    bool colorPopupOpen_ = false;
    RECT colorPopupRect_{};
    std::vector<RECT> swatchRects_;
    RECT customColorBtnRect_{};

    bool sharePopupOpen_ = false;
    RECT sharePopupRect_{};
    std::vector<ShareMenuItem> shareItems_;
    int hoveredShareIdx_ = -1;

    DWORD strokeBadgeUntilTick_ = 0;
    bool sharePublic_ = true;
    std::string language_ = "tr";
    std::string defaultFormat_ = "png";
    int jpegQuality_ = 92;
    std::wstring defaultSaveDir_;
    std::wstring lastSaveDir_;
};

} // namespace ols
