#pragma once

#include "posix_config.h"
#include <QColor>
#include <QImage>
#include <QLineEdit>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QVector>
#include <QWidget>
#include <cstdint>
#include <functional>
#include <vector>

namespace ols {

enum class PosixUploadAction {
    NormalLink = 0,
    GoogleLens,
    ShareTwitter,
    ShareWhatsApp,
    ShareTelegram,
    ShareFacebook,
    ShareEmail
};

QImage CapturePosixVirtualDesktop(bool includeCursor, QRect& outVirtualGeom);

class PosixOverlay : public QWidget {
    Q_OBJECT
public:
    explicit PosixOverlay(const PosixConfig& cfg, QWidget* parent = nullptr);

    void StartCapture();

signals:
    void uploadRequested(
        const QByteArray& pngBytes,
        int width,
        int height,
        bool sharePublic,
        PosixUploadAction action,
        const QRect& selRect,
        uint32_t lastColor,
        int lastStrokeWidth);
    void copiedOrSaved(
        bool wasCopy,
        const QString& savedPath,
        const QRect& selRect,
        uint32_t lastColor,
        int lastStrokeWidth);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    enum class Tool { None = 0, Pen, Line, Arrow, Rect, Highlighter, Text, Blur };
    enum class DragMode { None = 0, CreatingSel, MovingSel, ResizingSel, Drawing };
    enum class BtnId {
        None = 0,
        ToolPen, ToolLine, ToolArrow, ToolRect, ToolHighlighter, ToolText, ToolBlur, ToolColor, ToolUndo,
        ActionUpload, ActionToggleLock, ActionShare, ActionGoogleSearch, ActionPrint, ActionCopy, ActionSave, ActionClose
    };

    struct Annotation {
        Tool tool = Tool::None;
        QVector<QPoint> points;
        QRect rect;
        QColor color = QColor(229, 57, 53);
        int strokeWidth = 3;
        QString text;
        int fontSize = 18;
    };

    struct ToolBtn {
        BtnId id = BtnId::None;
        QRect rect;
        QString tip;
    };

    struct ShareItem {
        PosixUploadAction action = PosixUploadAction::ShareTwitter;
        QRect rect;
        QString label;
    };

    void RebuildToolbars();
    int HitTestHandle(const QPoint& p) const;
    BtnId HitTestButton(const QPoint& p) const;
    int HitTestSwatch(const QPoint& p) const;
    int HitTestShareItem(const QPoint& p) const;
    void UpdateCursorShape(const QPoint& p);

    void StartTextEditor(const QPoint& p);
    void CommitTextEditor();
    void CancelTextEditor();

    void ExecuteBtn(BtnId id);
    void TriggerUpload(PosixUploadAction action, bool forcePublic);
    void TriggerCopy();
    void TriggerSave();
    void TriggerPrint();

    QImage RenderCropped() const;
    void DrawAnnotations(QPainter& p, const QVector<Annotation>& list, const QPoint& origin) const;
    void DrawIcon(QPainter& p, BtnId id, const QRect& r) const;

    PosixConfig cfg_;
    QImage desktopImg_;
    QRect virtualGeom_;

    bool hasSelection_ = false;
    QRect selRect_;
    DragMode dragMode_ = DragMode::None;
    int resizeHandle_ = -1;
    QPoint dragStart_;
    QRect dragOrig_;

    Tool activeTool_ = Tool::None;
    QColor currentColor_;
    int strokeWidth_ = 3;
    bool sharePublic_ = true;
    QVector<Annotation> annotations_;
    Annotation activeAnn_;
    bool hasActiveAnn_ = false;

    QVector<ToolBtn> vBtns_;
    QVector<ToolBtn> hBtns_;
    QRect vBarRect_;
    QRect hBarRect_;
    BtnId hoveredBtn_ = BtnId::None;

    bool colorPopupOpen_ = false;
    QRect colorPopupRect_;
    QVector<QRect> swatchRects_;
    QRect customColorRect_;

    bool sharePopupOpen_ = false;
    QRect sharePopupRect_;
    QVector<ShareItem> shareItems_;
    int hoveredShareIdx_ = -1;

    QLineEdit* textEdit_ = nullptr;
    QPoint textEditPos_;
    bool showStrokeBadge_ = false;
};

} // namespace ols
