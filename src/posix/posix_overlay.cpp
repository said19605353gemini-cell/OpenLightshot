#include "posix_overlay.h"
#include "../i18n.h"

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QColorDialog>
#include <QCursor>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPrintDialog>
#include <QPrinter>
#include <QScreen>
#include <QTimer>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace ols {

namespace {

const QColor kPresetColors[10] = {
    QColor(229, 57, 53),
    QColor(255, 152, 0),
    QColor(253, 216, 53),
    QColor(67, 160, 71),
    QColor(0, 172, 193),
    QColor(30, 136, 229),
    QColor(142, 36, 170),
    QColor(216, 27, 96),
    QColor(255, 255, 255),
    QColor(33, 33, 33)
};

QString WToQ(const wchar_t* ws) {
    return QString::fromWCharArray(ws);
}

} // namespace

QImage CapturePosixVirtualDesktop(bool includeCursor, QRect& outVirtualGeom) {
    QList<QScreen*> screens = QGuiApplication::screens();
    if (screens.isEmpty()) {
        outVirtualGeom = QRect(0, 0, 800, 600);
        QImage fallback(800, 600, QImage::Format_ARGB32);
        fallback.fill(Qt::darkGray);
        return fallback;
    }

    QRect unionRc;
    for (QScreen* sc : screens) {
        unionRc = unionRc.united(sc->geometry());
    }
    outVirtualGeom = unionRc;

    QImage canvas(unionRc.size(), QImage::Format_ARGB32);
    canvas.fill(Qt::black);
    QPainter painter(&canvas);

    for (QScreen* sc : screens) {
        QPixmap pm = sc->grabWindow(0);
        QRect g = sc->geometry();
        painter.drawPixmap(QRect(g.topLeft() - unionRc.topLeft(), g.size()), pm);
    }

    if (includeCursor) {
        QPoint cp = QCursor::pos() - unionRc.topLeft();
        if (canvas.rect().contains(cp)) {
            painter.setRenderHint(QPainter::Antialiasing);
            QPolygon arrow;
            arrow << cp
                  << cp + QPoint(0, 16)
                  << cp + QPoint(4, 12)
                  << cp + QPoint(8, 19)
                  << cp + QPoint(11, 17)
                  << cp + QPoint(7, 10)
                  << cp + QPoint(12, 10);
            painter.setPen(QPen(Qt::black, 1.5));
            painter.setBrush(Qt::white);
            painter.drawPolygon(arrow);
        }
    }
    return canvas;
}

PosixOverlay::PosixOverlay(const PosixConfig& cfg, QWidget* parent)
    : QWidget(parent, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool),
      cfg_(cfg) {

    setAttribute(Qt::WA_DeleteOnClose);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    currentColor_ = QColor::fromRgba(cfg_.lastColor);
    strokeWidth_ = std::max(1, std::min(24, cfg_.lastStrokeWidth));
    sharePublic_ = (cfg_.shareMode != "private");
}

void PosixOverlay::StartCapture() {
    desktopImg_ = CapturePosixVirtualDesktop(cfg_.captureCursor, virtualGeom_);
    setGeometry(virtualGeom_);

    if (cfg_.rememberSelection) {
        QRect saved = QRect(
            QPoint(cfg_.lastSelLeft, cfg_.lastSelTop),
            QPoint(cfg_.lastSelRight, cfg_.lastSelBottom)).normalized();
        saved = saved.intersected(QRect(QPoint(0, 0), virtualGeom_.size()));
        if (saved.width() >= 12 && saved.height() >= 12) {
            hasSelection_ = true;
            selRect_ = saved;
            RebuildToolbars();
        }
    }

    show();
    raise();
    activateWindow();
    setFocus();
    update();
}

void PosixOverlay::DrawAnnotations(QPainter& p, const QVector<Annotation>& list, const QPoint& origin) const {
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    for (const Annotation& item : list) {
        switch (item.tool) {
        case Tool::Pen:
        case Tool::Highlighter: {
            if (item.points.isEmpty()) break;
            bool hl = (item.tool == Tool::Highlighter);
            QColor col = item.color;
            if (hl) col.setAlpha(95);
            int width = hl ? std::max(12, item.strokeWidth * 4) : item.strokeWidth;
            QPen pen(col, width, Qt::SolidLine, hl ? Qt::SquareCap : Qt::RoundCap, Qt::RoundJoin);
            p.setPen(pen);
            if (item.points.size() == 1) {
                p.setBrush(col);
                p.setPen(Qt::NoPen);
                p.drawEllipse(item.points[0] - origin, width / 2, width / 2);
            } else {
                QPolygon poly;
                for (const QPoint& pt : item.points) poly << (pt - origin);
                p.drawPolyline(poly);
            }
            break;
        }
        case Tool::Line: {
            QPen pen(item.color, item.strokeWidth, Qt::SolidLine, Qt::RoundCap);
            p.setPen(pen);
            p.drawLine(item.rect.topLeft() - origin, item.rect.bottomRight() - origin);
            break;
        }
        case Tool::Arrow: {
            QPointF a(item.rect.topLeft() - origin);
            QPointF b(item.rect.bottomRight() - origin);
            QPointF d = b - a;
            double len = std::hypot(d.x(), d.y());
            if (len < 1.0) break;
            double ux = d.x() / len;
            double uy = d.y() / len;
            double headLen = std::min(len * 0.65, std::max(12.0, item.strokeWidth * 4.2));
            double headHalfW = headLen * 0.48;
            QPointF base(b.x() - ux * headLen * 0.78, b.y() - uy * headLen * 0.78);
            QPen pen(item.color, item.strokeWidth, Qt::SolidLine, Qt::RoundCap);
            p.setPen(pen);
            p.drawLine(a, base);
            QPointF perp(-uy, ux);
            QPolygonF tri;
            tri << b
                << QPointF(b.x() - ux * headLen + perp.x() * headHalfW, b.y() - uy * headLen + perp.y() * headHalfW)
                << QPointF(b.x() - ux * headLen - perp.x() * headHalfW, b.y() - uy * headLen - perp.y() * headHalfW);
            p.setPen(Qt::NoPen);
            p.setBrush(item.color);
            p.drawPolygon(tri);
            break;
        }
        case Tool::Rect: {
            QRect r = item.rect.normalized().translated(-origin);
            if (r.width() > 0 && r.height() > 0) {
                p.setPen(QPen(item.color, item.strokeWidth, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
                p.setBrush(Qt::NoBrush);
                p.drawRect(r);
            }
            break;
        }
        case Tool::Text: {
            if (item.text.isEmpty()) break;
            QFont f(QStringLiteral("Sans"), std::max(10, item.fontSize), QFont::Bold);
            p.setFont(f);
            QPoint pos = item.rect.topLeft() - origin + QPoint(0, item.fontSize);
            p.setPen(QColor(0, 0, 0, 175));
            p.drawText(pos + QPoint(1, 1), item.text);
            p.setPen(item.color);
            p.drawText(pos, item.text);
            break;
        }
        case Tool::Blur: {
            QRect nr = item.rect.normalized().intersected(desktopImg_.rect());
            if (nr.width() <= 0 || nr.height() <= 0) break;
            int block = std::max(8, item.strokeWidth * 3);
            p.setPen(Qt::NoPen);
            for (int y = nr.top(); y <= nr.bottom(); y += block) {
                int bh = std::min(block, nr.bottom() - y + 1);
                for (int x = nr.left(); x <= nr.right(); x += block) {
                    int bw = std::min(block, nr.right() - x + 1);
                    uint64_t sr = 0, sg = 0, sb = 0, cnt = 0;
                    for (int py = y; py < y + bh; ++py) {
                        const QRgb* row = reinterpret_cast<const QRgb*>(desktopImg_.constScanLine(py));
                        for (int px = x; px < x + bw; ++px) {
                            sr += qRed(row[px]);
                            sg += qGreen(row[px]);
                            sb += qBlue(row[px]);
                            ++cnt;
                        }
                    }
                    if (cnt > 0) {
                        p.setBrush(QColor(static_cast<int>(sr / cnt), static_cast<int>(sg / cnt), static_cast<int>(sb / cnt)));
                        p.drawRect(x - origin.x(), y - origin.y(), bw, bh);
                    }
                }
            }
            break;
        }
        case Tool::None:
            break;
        }
    }
}

void PosixOverlay::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.drawImage(0, 0, desktopImg_);

    if (hasSelection_) {
        p.save();
        p.setClipRect(selRect_);
        QVector<Annotation> all = annotations_;
        if (hasActiveAnn_) all.push_back(activeAnn_);
        DrawAnnotations(p, all, QPoint(0, 0));
        p.restore();
    }

    QColor dimCol(10, 12, 18, 125);
    if (!hasSelection_) {
        p.fillRect(rect(), dimCol);
        QRect primary = rect();
        if (!QGuiApplication::screens().isEmpty()) {
            primary = QGuiApplication::screens().first()->geometry().translated(-virtualGeom_.topLeft());
        }
        QRect pill(0, 0, 340, 44);
        pill.moveCenter(primary.center());
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setBrush(QColor(28, 28, 36, 220));
        p.setPen(QPen(QColor(140, 175, 245, 160), 1.5));
        p.drawRoundedRect(pill, 10, 10);
        p.setPen(QColor(245, 245, 250));
        p.drawText(pill, Qt::AlignCenter,
            WToQ(LText(cfg_.language, L"Alan seçin  •  Ctrl+A Tam Ekran  •  ESC İptal", L"Select area  •  Ctrl+A Full Screen  •  ESC Cancel")));
        return;
    }

    // Dim outside selection
    int sl = selRect_.left(), st = selRect_.top(), sr = selRect_.right(), sb = selRect_.bottom();
    int w = width(), h = height();
    if (st > 0) p.fillRect(0, 0, w, st, dimCol);
    if (sb + 1 < h) p.fillRect(0, sb + 1, w, h - sb - 1, dimCol);
    if (sl > 0) p.fillRect(0, st, sl, selRect_.height(), dimCol);
    if (sr + 1 < w) p.fillRect(sr + 1, st, w - sr - 1, selRect_.height(), dimCol);

    // Marching border
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(0, 0, 0, 220), 1));
    p.drawRect(selRect_);
    QPen dashPen(Qt::white, 1, Qt::DashLine);
    p.setPen(dashPen);
    p.drawRect(selRect_);

    // 8 black handles with white border
    int mx = (sl + sr) / 2, my = (st + sb) / 2;
    QPoint handles[8] = {
        { sl, st }, { mx, st }, { sr, st },
        { sr, my }, { sr, sb }, { mx, sb },
        { sl, sb }, { sl, my }
    };
    p.setBrush(QColor(18, 18, 22));
    p.setPen(QPen(Qt::white, 1));
    for (int i = 0; i < 8; ++i) {
        p.drawRect(handles[i].x() - 3, handles[i].y() - 3, 7, 7);
    }

    // Dimension badge
    QString dimTxt = QStringLiteral("%1x%2").arg(selRect_.width()).arg(selRect_.height());
    QRect badge(sl, st - 26, 82, 21);
    if (badge.top() < 4) badge.moveTop(st + 5);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(16, 16, 20, 225));
    p.drawRoundedRect(badge, 4, 4);
    p.setPen(Qt::white);
    QFont bf = font();
    bf.setBold(true);
    p.setFont(bf);
    p.drawText(badge, Qt::AlignCenter, dimTxt);

    if (selRect_.width() >= 12 && selRect_.height() >= 12) {
        auto drawBar = [&](const QRect& barRc, const QVector<ToolBtn>& btns, bool isHoriz) {
            if (btns.isEmpty()) return;
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 24));
            p.drawRoundedRect(barRc.translated(2, 3), 8, 8);
            p.setBrush(QColor(0, 0, 0, 32));
            p.drawRoundedRect(barRc.translated(1, 1), 8, 8);

            QLinearGradient grad(barRc.topLeft(), barRc.bottomLeft());
            grad.setColorAt(0.0, QColor(252, 253, 255, 250));
            grad.setColorAt(1.0, QColor(234, 237, 243, 248));
            p.setBrush(grad);
            p.setPen(QPen(QColor(182, 188, 200, 235), 1));
            p.drawRoundedRect(barRc, 8, 8);

            for (int i = 0; i < btns.size(); ++i) {
                const ToolBtn& b = btns[i];
                bool isActive =
                    (b.id == BtnId::ToolPen && activeTool_ == Tool::Pen) ||
                    (b.id == BtnId::ToolLine && activeTool_ == Tool::Line) ||
                    (b.id == BtnId::ToolArrow && activeTool_ == Tool::Arrow) ||
                    (b.id == BtnId::ToolRect && activeTool_ == Tool::Rect) ||
                    (b.id == BtnId::ToolHighlighter && activeTool_ == Tool::Highlighter) ||
                    (b.id == BtnId::ToolText && activeTool_ == Tool::Text) ||
                    (b.id == BtnId::ToolBlur && activeTool_ == Tool::Blur) ||
                    (b.id == BtnId::ToolColor && colorPopupOpen_) ||
                    (b.id == BtnId::ActionShare && sharePopupOpen_);
                bool isHover = (b.id == hoveredBtn_);

                if (isHoriz && b.id == BtnId::ActionClose && i > 0) {
                    p.setPen(QPen(QColor(195, 200, 212, 180), 1));
                    int sx = b.rect.left() - 3;
                    p.drawLine(sx, barRc.top() + 6, sx, barRc.bottom() - 6);
                }

                if (isActive) {
                    p.setBrush(QColor(208, 226, 255));
                    p.setPen(QPen(QColor(78, 132, 226), 1.2));
                    p.drawRoundedRect(b.rect, 6, 6);
                } else if (isHover) {
                    QColor hFill = (b.id == BtnId::ActionClose) ? QColor(253, 232, 232) : QColor(228, 238, 254);
                    QColor hEdge = (b.id == BtnId::ActionClose) ? QColor(226, 120, 120) : QColor(140, 178, 240);
                    p.setBrush(hFill);
                    p.setPen(QPen(hEdge, 1));
                    p.drawRoundedRect(b.rect, 6, 6);
                }
                DrawIcon(p, b.id, b.rect);
            }
        };

        drawBar(vBarRect_, vBtns_, false);
        drawBar(hBarRect_, hBtns_, true);

        if (colorPopupOpen_) {
            p.setBrush(QColor(246, 247, 250, 250));
            p.setPen(QPen(QColor(170, 176, 190), 1));
            p.drawRoundedRect(colorPopupRect_, 7, 7);
            for (int i = 0; i < swatchRects_.size() && i < 10; ++i) {
                p.setBrush(kPresetColors[i]);
                p.setPen(QPen(kPresetColors[i] == currentColor_ ? QColor(45, 115, 220) : QColor(120, 124, 134),
                              kPresetColors[i] == currentColor_ ? 2 : 1));
                p.drawRoundedRect(swatchRects_[i], 3, 3);
            }
            p.setBrush(QColor(225, 228, 235));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(customColorRect_, 4, 4);
            p.setPen(QColor(45, 46, 52));
            p.drawText(customColorRect_, Qt::AlignCenter, WToQ(LText(cfg_.language, L"Diğer Renk...", L"More Colors...")));
        }

        if (sharePopupOpen_) {
            p.setBrush(QColor(246, 247, 250, 250));
            p.setPen(QPen(QColor(170, 176, 190), 1));
            p.drawRoundedRect(sharePopupRect_, 7, 7);
            for (int i = 0; i < shareItems_.size(); ++i) {
                if (i == hoveredShareIdx_) {
                    p.setBrush(QColor(210, 224, 248));
                    p.setPen(Qt::NoPen);
                    p.drawRoundedRect(shareItems_[i].rect, 4, 4);
                }
                p.setPen(QColor(40, 42, 48));
                p.drawText(shareItems_[i].rect.adjusted(10, 0, -6, 0), Qt::AlignVCenter | Qt::AlignLeft, shareItems_[i].label);
            }
        }

        // Tooltip pill
        if (hoveredBtn_ != BtnId::None) {
            const ToolBtn* hov = nullptr;
            for (const auto& b : vBtns_) if (b.id == hoveredBtn_) hov = &b;
            for (const auto& b : hBtns_) if (b.id == hoveredBtn_) hov = &b;
            if (hov && !hov->tip.isEmpty()) {
                QRect textRc = p.fontMetrics().boundingRect(hov->tip);
                int tw = textRc.width() + 16;
                int th = 24;
                int tx = hov->rect.left() - tw - 8;
                int ty = hov->rect.center().y() - th / 2;
                for (const auto& b : hBtns_) {
                    if (b.id == hoveredBtn_) {
                        tx = hov->rect.center().x() - tw / 2;
                        ty = hov->rect.bottom() + 7;
                        if (ty + th > height() - 4) ty = hov->rect.top() - th - 7;
                    }
                }
                if (tx < 4) tx = hov->rect.right() + 8;
                if (tx + tw > width() - 4) tx = width() - tw - 4;
                QRect tipRc(tx, ty, tw, th);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(20, 20, 26, 235));
                p.drawRoundedRect(tipRc, 4, 4);
                p.setPen(Qt::white);
                p.drawText(tipRc, Qt::AlignCenter, hov->tip);
            }
        }
    }

    if (showStrokeBadge_) {
        QRect sbRc(width() / 2 - 55, 18, 110, 26);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(24, 24, 30, 220));
        p.drawRoundedRect(sbRc, 6, 6);
        p.setPen(Qt::white);
        p.drawText(sbRc, Qt::AlignCenter, QStringLiteral("%1 px").arg(strokeWidth_));
    }
}

void PosixOverlay::DrawIcon(QPainter& p, BtnId id, const QRect& r) const {
    double cx = r.center().x();
    double cy = r.center().y();
    double s = r.width() * 0.30;
    QColor fg(68, 70, 78);
    QPen pen(fg, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    switch (id) {
    case BtnId::ToolPen: {
        QPainterPath path;
        path.moveTo(cx - s, cy + s * 0.4);
        path.cubicTo(cx - s * 0.3, cy - s * 0.6, cx + s * 0.3, cy + s * 0.5, cx + s, cy - s * 0.5);
        p.drawPath(path);
        break;
    }
    case BtnId::ToolLine:
        p.drawLine(QPointF(cx - s, cy + s), QPointF(cx + s, cy - s));
        break;
    case BtnId::ToolArrow:
        p.drawLine(QPointF(cx - s, cy + s), QPointF(cx + s * 0.75, cy - s * 0.75));
        p.drawLine(QPointF(cx + s * 0.85, cy - s * 0.85), QPointF(cx + s * 0.1, cy - s * 0.85));
        p.drawLine(QPointF(cx + s * 0.85, cy - s * 0.85), QPointF(cx + s * 0.85, cy - s * 0.1));
        break;
    case BtnId::ToolRect:
        p.drawRect(QRectF(cx - s, cy - s * 0.75, s * 2.0, s * 1.5));
        break;
    case BtnId::ToolHighlighter:
        p.setPen(QPen(QColor(245, 210, 50, 220), s * 0.85, Qt::SolidLine, Qt::SquareCap));
        p.drawLine(QPointF(cx - s * 0.8, cy + s * 0.6), QPointF(cx + s * 0.8, cy - s * 0.6));
        break;
    case BtnId::ToolText: {
        QFont tf = font();
        tf.setBold(true);
        tf.setPixelSize(static_cast<int>(s * 1.9));
        p.setFont(tf);
        p.drawText(r, Qt::AlignCenter, QStringLiteral("T"));
        break;
    }
    case BtnId::ToolBlur: {
        double cell = s * 0.6;
        p.setPen(Qt::NoPen);
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                p.setBrush(QColor(68, 70, 78, ((row + col) % 2 == 0) ? 235 : 85));
                p.drawRect(QRectF(cx - s * 0.9 + col * cell, cy - s * 0.9 + row * cell, cell - 1, cell - 1));
            }
        }
        break;
    }
    case BtnId::ToolColor:
        p.setBrush(currentColor_);
        p.setPen(QPen(QColor(95, 102, 116), 1.1));
        p.drawRoundedRect(QRectF(cx - s, cy - s, s * 2.0, s * 2.0), 3, 3);
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawRect(QRectF(cx + s * 0.45, cy + s * 0.45, s * 0.45, s * 0.45));
        break;
    case BtnId::ToolUndo: {
        QPainterPath path;
        path.arcMoveTo(cx - s * 0.8, cy - s * 0.5, s * 1.6, s * 1.4, 0);
        path.arcTo(cx - s * 0.8, cy - s * 0.5, s * 1.6, s * 1.4, 0, 180);
        p.drawPath(path);
        p.drawLine(QPointF(cx - s * 0.8, cy + s * 0.2), QPointF(cx - s * 1.15, cy - s * 0.25));
        p.drawLine(QPointF(cx - s * 0.8, cy + s * 0.2), QPointF(cx - s * 0.35, cy - s * 0.15));
        break;
    }
    case BtnId::ActionUpload: {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(66, 133, 244));
        QPainterPath cloud;
        cloud.addEllipse(QRectF(cx - s * 1.1, cy - s * 0.15, s * 0.95, s * 0.9));
        cloud.addEllipse(QRectF(cx - s * 0.6, cy - s * 0.8, s * 1.2, s * 1.15));
        cloud.addEllipse(QRectF(cx + s * 0.15, cy - s * 0.25, s * 0.95, s * 1.0));
        cloud.addRect(QRectF(cx - s * 0.65, cy + s * 0.15, s * 1.3, s * 0.6));
        p.drawPath(cloud);
        p.setPen(QPen(Qt::white, 1.9, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(cx, cy + s * 0.5), QPointF(cx, cy - s * 0.25));
        p.drawLine(QPointF(cx, cy - s * 0.25), QPointF(cx - s * 0.35, cy + s * 0.1));
        p.drawLine(QPointF(cx, cy - s * 0.25), QPointF(cx + s * 0.35, cy + s * 0.1));
        break;
    }
    case BtnId::ActionToggleLock: {
        QColor lc = sharePublic_ ? QColor(31, 157, 85) : QColor(224, 134, 0);
        p.setPen(Qt::NoPen);
        p.setBrush(lc);
        p.drawRoundedRect(QRectF(cx - s * 0.72, cy - s * 0.08, s * 1.44, s * 0.98), 2.5, 2.5);
        p.setPen(QPen(lc, 1.8, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        QPainterPath sh;
        sh.arcMoveTo(cx - s * 0.45, cy - s * 0.95, s * 0.9, s * 0.9, 180);
        sh.arcTo(cx - s * 0.45, cy - s * 0.95, s * 0.9, s * 0.9, 180, sharePublic_ ? -145 : -180);
        p.drawPath(sh);
        p.drawLine(QPointF(cx - s * 0.45, cy - s * 0.5), QPointF(cx - s * 0.45, cy - s * 0.05));
        if (!sharePublic_) {
            p.drawLine(QPointF(cx + s * 0.45, cy - s * 0.5), QPointF(cx + s * 0.45, cy - s * 0.05));
        }
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawEllipse(QPointF(cx, cy + s * 0.4), s * 0.16, s * 0.16);
        break;
    }
    case BtnId::ActionShare: {
        QColor sc(92, 107, 192);
        p.setPen(QPen(sc, 1.7));
        p.setBrush(sc);
        QPointF l(cx - s * 0.65, cy), t(cx + s * 0.6, cy - s * 0.65), b(cx + s * 0.6, cy + s * 0.65);
        p.drawLine(l, t);
        p.drawLine(l, b);
        p.drawEllipse(l, s * 0.25, s * 0.25);
        p.drawEllipse(t, s * 0.25, s * 0.25);
        p.drawEllipse(b, s * 0.25, s * 0.25);
        break;
    }
    case BtnId::ActionGoogleSearch: {
        QFont gf(QStringLiteral("Serif"), 10, QFont::Bold);
        gf.setPixelSize(static_cast<int>(s * 2.15));
        p.setFont(gf);
        p.setPen(QColor(66, 133, 244));
        p.drawText(r.adjusted(0, -1, 0, -1), Qt::AlignCenter, QStringLiteral("g"));
        break;
    }
    case BtnId::ActionSave:
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(76, 136, 218));
        p.drawRoundedRect(QRectF(cx - s, cy - s, s * 2.0, s * 2.0), 2.5, 2.5);
        p.setBrush(Qt::white);
        p.drawRect(QRectF(cx - s * 0.55, cy - s + 1, s * 1.1, s * 0.6));
        p.drawRect(QRectF(cx - s * 0.58, cy + s * 0.12, s * 1.16, s * 0.78));
        break;
    case BtnId::ActionCopy:
        p.drawRect(QRectF(cx - s * 0.35, cy - s * 0.95, s * 1.25, s * 1.45));
        p.setBrush(QColor(244, 246, 250));
        p.drawRect(QRectF(cx - s * 0.9, cy - s * 0.45, s * 1.25, s * 1.45));
        break;
    case BtnId::ActionPrint:
        p.drawRect(QRectF(cx - s * 0.95, cy - s * 0.35, s * 1.9, s * 0.95));
        p.drawRect(QRectF(cx - s * 0.55, cy - s * 0.95, s * 1.1, s * 0.6));
        p.setBrush(Qt::white);
        p.drawRect(QRectF(cx - s * 0.55, cy + s * 0.25, s * 1.1, s * 0.7));
        break;
    case BtnId::ActionClose:
        p.setPen(QPen(QColor(214, 69, 69), 2.0, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(cx - s * 0.68, cy - s * 0.68), QPointF(cx + s * 0.68, cy + s * 0.68));
        p.drawLine(QPointF(cx + s * 0.68, cy - s * 0.68), QPointF(cx - s * 0.68, cy + s * 0.68));
        break;
    default:
        break;
    }
}

void PosixOverlay::RebuildToolbars() {
    vBtns_.clear();
    hBtns_.clear();
    swatchRects_.clear();
    shareItems_.clear();
    if (!hasSelection_) return;

    const int btnSize = 32;
    const int gap = 4;
    const int pad = 6;
    const int sepExtra = 6;
    const int margin = 8;

    QRect mon = rect();
    if (QScreen* sc = QGuiApplication::screenAt(selRect_.bottomRight() + virtualGeom_.topLeft())) {
        mon = sc->geometry().translated(-virtualGeom_.topLeft());
    }

    struct Def { BtnId id; QString tip; };
    const Def vDefs[] = {
        { BtnId::ToolPen,         WToQ(LText(cfg_.language, L"Kalem", L"Pen")) },
        { BtnId::ToolLine,        WToQ(LText(cfg_.language, L"Çizgi", L"Line")) },
        { BtnId::ToolArrow,       WToQ(LText(cfg_.language, L"Ok", L"Arrow")) },
        { BtnId::ToolRect,        WToQ(LText(cfg_.language, L"Dikdörtgen", L"Rectangle")) },
        { BtnId::ToolHighlighter, WToQ(LText(cfg_.language, L"Fosforlu Kalem", L"Marker")) },
        { BtnId::ToolText,        WToQ(LText(cfg_.language, L"Metin", L"Text")) },
        { BtnId::ToolBlur,        WToQ(LText(cfg_.language, L"Bulanıklaştır", L"Blur")) },
        { BtnId::ToolColor,       WToQ(LText(cfg_.language, L"Renk Seç", L"Color")) },
        { BtnId::ToolUndo,        WToQ(LText(cfg_.language, L"Geri Al (Ctrl+Z)", L"Undo (Ctrl+Z)")) },
    };
    QString upTip = sharePublic_
        ? WToQ(LText(cfg_.language, L"Google Drive'a Yükle — Kilitsiz (Ctrl+D)", L"Upload to Drive — Public (Ctrl+D)"))
        : WToQ(LText(cfg_.language, L"Google Drive'a Yükle — Kilitli (Ctrl+D)", L"Upload to Drive — Private (Ctrl+D)"));
    QString lkTip = sharePublic_
        ? WToQ(LText(cfg_.language, L"Paylaşım: Kilitsiz (Herkese Açık)", L"Sharing: Unlocked (Public)"))
        : WToQ(LText(cfg_.language, L"Paylaşım: Kilitli (Özel)", L"Sharing: Locked (Private)"));
    const Def hDefs[] = {
        { BtnId::ActionUpload,       upTip },
        { BtnId::ActionToggleLock,   lkTip },
        { BtnId::ActionShare,        WToQ(LText(cfg_.language, L"Paylaş", L"Share")) },
        { BtnId::ActionGoogleSearch, WToQ(LText(cfg_.language, L"Google'da Benzer Görsel Ara", L"Search similar images on Google")) },
        { BtnId::ActionPrint,        WToQ(LText(cfg_.language, L"Yazdır (Ctrl+P)", L"Print (Ctrl+P)")) },
        { BtnId::ActionCopy,         WToQ(LText(cfg_.language, L"Panoya Kopyala (Ctrl+C)", L"Copy (Ctrl+C)")) },
        { BtnId::ActionSave,         WToQ(LText(cfg_.language, L"Kaydet (Ctrl+S)", L"Save (Ctrl+S)")) },
        { BtnId::ActionClose,        WToQ(LText(cfg_.language, L"Kapat (ESC)", L"Close (ESC)")) },
    };

    int vCount = static_cast<int>(sizeof(vDefs) / sizeof(vDefs[0]));
    int vBarW = pad * 2 + btnSize;
    int vBarH = pad * 2 + vCount * btnSize + (vCount - 1) * gap;

    int hCount = static_cast<int>(sizeof(hDefs) / sizeof(hDefs[0]));
    int hBarW = pad * 2 + hCount * btnSize + (hCount - 1) * gap + sepExtra;
    int hBarH = pad * 2 + btnSize;

    int hx = selRect_.right() - hBarW + 1;
    int hy = selRect_.bottom() + margin;
    if (hy + hBarH > mon.bottom() - 4) hy = selRect_.top() - hBarH - margin;
    if (hy < mon.top() + 4) hy = mon.bottom() - hBarH - 4;
    if (hx < mon.left() + 4) hx = mon.left() + 4;
    if (hx + hBarW > mon.right() - 4) hx = mon.right() - hBarW - 4;
    hBarRect_ = QRect(hx, hy, hBarW, hBarH);

    QRect shareBtnRc;
    int curBx = hx + pad;
    for (int i = 0; i < hCount; ++i) {
        if (hDefs[i].id == BtnId::ActionClose) curBx += sepExtra;
        QRect br(curBx, hy + pad, btnSize, btnSize);
        hBtns_.push_back(ToolBtn{ hDefs[i].id, br, hDefs[i].tip });
        if (hDefs[i].id == BtnId::ActionShare) shareBtnRc = br;
        curBx += btnSize + gap;
    }

    struct SDef { PosixUploadAction act; QString label; };
    const SDef sDefs[] = {
        { PosixUploadAction::ShareTwitter,  QStringLiteral("X (Twitter)") },
        { PosixUploadAction::ShareWhatsApp, QStringLiteral("WhatsApp") },
        { PosixUploadAction::ShareTelegram, QStringLiteral("Telegram") },
        { PosixUploadAction::ShareFacebook, QStringLiteral("Facebook") },
        { PosixUploadAction::ShareEmail,    WToQ(LText(cfg_.language, L"E-posta", L"Email")) },
    };
    int sPopW = 140;
    int sPopH = 10 + 5 * 26;
    int spx = std::max(mon.left() + 4, std::min(mon.right() - sPopW - 4, shareBtnRc.left()));
    int spy = hBarRect_.bottom() + 5;
    if (spy + sPopH > mon.bottom() - 4) spy = hBarRect_.top() - sPopH - 5;
    sharePopupRect_ = QRect(spx, spy, sPopW, sPopH);
    for (int i = 0; i < 5; ++i) {
        shareItems_.push_back(ShareItem{ sDefs[i].act, QRect(spx + 5, spy + 5 + i * 26, 130, 26), sDefs[i].label });
    }

    int vx = selRect_.right() + margin;
    int vy = selRect_.bottom() - vBarH + 1;
    if (vx + vBarW > mon.right() - 4) vx = selRect_.left() - vBarW - margin;
    if (vx < mon.left() + 4) vx = selRect_.right() - vBarW - margin;
    if (vy < mon.top() + 4) vy = mon.top() + 4;
    if (vy + vBarH > mon.bottom() - 4) vy = mon.bottom() - vBarH - 4;
    vBarRect_ = QRect(vx, vy, vBarW, vBarH);

    QRect colorBtnRc;
    for (int i = 0; i < vCount; ++i) {
        QRect br(vx + pad, vy + pad + i * (btnSize + gap), btnSize, btnSize);
        vBtns_.push_back(ToolBtn{ vDefs[i].id, br, vDefs[i].tip });
        if (vDefs[i].id == BtnId::ToolColor) colorBtnRc = br;
    }

    int popW = 16 + 5 * 22 + 4 * 5;
    int popH = 16 + 2 * 22 + 5 + 7 + 24;
    int px = vBarRect_.left() - popW - 6;
    if (px < mon.left() + 4) px = vBarRect_.right() + 6;
    int py = std::max(mon.top() + 4, std::min(mon.bottom() - popH - 4, colorBtnRc.center().y() - popH / 2));
    colorPopupRect_ = QRect(px, py, popW, popH);
    for (int i = 0; i < 10; ++i) {
        swatchRects_.push_back(QRect(px + 8 + (i % 5) * 27, py + 8 + (i / 5) * 27, 22, 22));
    }
    customColorRect_ = QRect(px + 8, py + 8 + 54, popW - 16, 24);
}

int PosixOverlay::HitTestHandle(const QPoint& p) const {
    if (!hasSelection_) return -1;
    int sl = selRect_.left(), st = selRect_.top(), sr = selRect_.right(), sb = selRect_.bottom();
    int mx = (sl + sr) / 2, my = (st + sb) / 2;
    QPoint hs[8] = { {sl, st}, {mx, st}, {sr, st}, {sr, my}, {sr, sb}, {mx, sb}, {sl, sb}, {sl, my} };
    for (int i = 0; i < 8; ++i) {
        if (std::abs(p.x() - hs[i].x()) <= 7 && std::abs(p.y() - hs[i].y()) <= 7) return i;
    }
    return -1;
}

PosixOverlay::BtnId PosixOverlay::HitTestButton(const QPoint& p) const {
    for (const auto& b : vBtns_) if (b.rect.contains(p)) return b.id;
    for (const auto& b : hBtns_) if (b.rect.contains(p)) return b.id;
    return BtnId::None;
}

int PosixOverlay::HitTestSwatch(const QPoint& p) const {
    if (!colorPopupOpen_) return -1;
    for (int i = 0; i < swatchRects_.size(); ++i) if (swatchRects_[i].contains(p)) return i;
    if (customColorRect_.contains(p)) return 10;
    return -1;
}

int PosixOverlay::HitTestShareItem(const QPoint& p) const {
    if (!sharePopupOpen_) return -1;
    for (int i = 0; i < shareItems_.size(); ++i) if (shareItems_[i].rect.contains(p)) return i;
    return -1;
}

void PosixOverlay::UpdateCursorShape(const QPoint& p) {
    if ((sharePopupOpen_ && sharePopupRect_.contains(p)) ||
        (colorPopupOpen_ && colorPopupRect_.contains(p)) ||
        (hasSelection_ && HitTestButton(p) != BtnId::None)) {
        setCursor(Qt::PointingHandCursor);
        return;
    }
    int h = HitTestHandle(p);
    if (h >= 0) {
        if (h == 0 || h == 4) setCursor(Qt::SizeFDiagCursor);
        else if (h == 2 || h == 6) setCursor(Qt::SizeBDiagCursor);
        else if (h == 1 || h == 5) setCursor(Qt::SizeVerCursor);
        else setCursor(Qt::SizeHorCursor);
        return;
    }
    if (hasSelection_ && selRect_.contains(p)) {
        setCursor(activeTool_ == Tool::None ? Qt::SizeAllCursor : Qt::CrossCursor);
        return;
    }
    setCursor(Qt::CrossCursor);
}

void PosixOverlay::StartTextEditor(const QPoint& p) {
    CommitTextEditor();
    textEditPos_ = p;
    textEdit_ = new QLineEdit(this);
    textEdit_->setGeometry(p.x(), p.y(), std::min(260, std::max(120, selRect_.right() - p.x())), 30);
    textEdit_->show();
    textEdit_->setFocus();
    connect(textEdit_, &QLineEdit::returnPressed, this, &PosixOverlay::CommitTextEditor);
}

void PosixOverlay::CommitTextEditor() {
    if (!textEdit_) return;
    QString t = textEdit_->text().trimmed();
    if (!t.isEmpty()) {
        Annotation a;
        a.tool = Tool::Text;
        a.rect = QRect(textEditPos_, textEditPos_);
        a.color = currentColor_;
        a.strokeWidth = strokeWidth_;
        a.fontSize = std::max(14, strokeWidth_ * 4 + 8);
        a.text = t;
        annotations_.push_back(a);
    }
    CancelTextEditor();
}

void PosixOverlay::CancelTextEditor() {
    if (textEdit_) {
        textEdit_->deleteLater();
        textEdit_ = nullptr;
        setFocus();
        update();
    }
}

void PosixOverlay::mousePressEvent(QMouseEvent* event) {
    QPoint p = event->pos();
    if (event->button() == Qt::RightButton) {
        if (sharePopupOpen_) { sharePopupOpen_ = false; update(); return; }
        if (colorPopupOpen_) { colorPopupOpen_ = false; update(); return; }
        if (hasSelection_) {
            CancelTextEditor();
            hasSelection_ = false;
            annotations_.clear();
            activeTool_ = Tool::None;
            update();
        } else {
            close();
        }
        return;
    }
    if (event->button() != Qt::LeftButton) return;
    if (textEdit_) CommitTextEditor();

    if (sharePopupOpen_) {
        int si = HitTestShareItem(p);
        if (si >= 0 && si < shareItems_.size()) {
            PosixUploadAction act = shareItems_[si].action;
            sharePopupOpen_ = false;
            TriggerUpload(act, true);
            return;
        }
        if (!sharePopupRect_.contains(p)) sharePopupOpen_ = false;
        else return;
    }

    if (colorPopupOpen_) {
        int sw = HitTestSwatch(p);
        if (sw >= 0 && sw < 10) {
            currentColor_ = kPresetColors[sw];
            colorPopupOpen_ = false;
            update();
            return;
        }
        if (sw == 10) {
            colorPopupOpen_ = false;
            QColor chosen = QColorDialog::getColor(currentColor_, this);
            if (chosen.isValid()) currentColor_ = chosen;
            update();
            return;
        }
        if (!colorPopupRect_.contains(p)) colorPopupOpen_ = false;
    }

    if (hasSelection_) {
        BtnId bid = HitTestButton(p);
        if (bid != BtnId::None) {
            ExecuteBtn(bid);
            return;
        }
        int h = HitTestHandle(p);
        if (h >= 0) {
            dragMode_ = DragMode::ResizingSel;
            resizeHandle_ = h;
            dragStart_ = p;
            dragOrig_ = selRect_;
            return;
        }
        if (selRect_.contains(p)) {
            if (activeTool_ == Tool::Text) {
                StartTextEditor(p);
                return;
            }
            if (activeTool_ != Tool::None) {
                dragMode_ = DragMode::Drawing;
                activeAnn_ = Annotation();
                activeAnn_.tool = activeTool_;
                activeAnn_.color = currentColor_;
                activeAnn_.strokeWidth = strokeWidth_;
                activeAnn_.rect = QRect(p, p);
                if (activeTool_ == Tool::Pen || activeTool_ == Tool::Highlighter) {
                    activeAnn_.points.push_back(p);
                }
                hasActiveAnn_ = true;
                update();
                return;
            }
            dragMode_ = DragMode::MovingSel;
            dragStart_ = p;
            dragOrig_ = selRect_;
            return;
        }
    }

    hasSelection_ = true;
    annotations_.clear();
    activeTool_ = Tool::None;
    dragMode_ = DragMode::CreatingSel;
    dragStart_ = p;
    selRect_ = QRect(p, p);
    update();
}

void PosixOverlay::mouseMoveEvent(QMouseEvent* event) {
    QPoint p = event->pos();
    if (dragMode_ == DragMode::CreatingSel) {
        selRect_ = QRect(dragStart_, p).normalized().intersected(rect());
        if (selRect_.width() >= 12 && selRect_.height() >= 12) RebuildToolbars();
        else { vBtns_.clear(); hBtns_.clear(); }
        update();
        return;
    }
    if (dragMode_ == DragMode::MovingSel) {
        QPoint delta = p - dragStart_;
        QRect moved = dragOrig_.translated(delta);
        if (moved.left() < 0) moved.moveLeft(0);
        if (moved.top() < 0) moved.moveTop(0);
        if (moved.right() >= width()) moved.moveRight(width() - 1);
        if (moved.bottom() >= height()) moved.moveBottom(height() - 1);
        selRect_ = moved;
        RebuildToolbars();
        update();
        return;
    }
    if (dragMode_ == DragMode::ResizingSel) {
        int l = dragOrig_.left(), t = dragOrig_.top(), r = dragOrig_.right(), b = dragOrig_.bottom();
        if (resizeHandle_ == 0 || resizeHandle_ == 6 || resizeHandle_ == 7) l = p.x();
        if (resizeHandle_ == 2 || resizeHandle_ == 3 || resizeHandle_ == 4) r = p.x();
        if (resizeHandle_ == 0 || resizeHandle_ == 1 || resizeHandle_ == 2) t = p.y();
        if (resizeHandle_ == 4 || resizeHandle_ == 5 || resizeHandle_ == 6) b = p.y();
        selRect_ = QRect(QPoint(l, t), QPoint(r, b)).normalized().intersected(rect());
        RebuildToolbars();
        update();
        return;
    }
    if (dragMode_ == DragMode::Drawing && hasActiveAnn_) {
        QPoint cp(std::max(selRect_.left(), std::min(selRect_.right(), p.x())),
                  std::max(selRect_.top(), std::min(selRect_.bottom(), p.y())));
        if (activeAnn_.tool == Tool::Pen || activeAnn_.tool == Tool::Highlighter) {
            if (activeAnn_.points.isEmpty() || (activeAnn_.points.last() - cp).manhattanLength() >= 2) {
                activeAnn_.points.push_back(cp);
            }
        } else {
            activeAnn_.rect.setBottomRight(cp);
        }
        update();
        return;
    }

    if (sharePopupOpen_) {
        int nh = HitTestShareItem(p);
        if (nh != hoveredShareIdx_) { hoveredShareIdx_ = nh; update(); }
    }
    BtnId newHov = hasSelection_ ? HitTestButton(p) : BtnId::None;
    if (newHov != hoveredBtn_) { hoveredBtn_ = newHov; update(); }
    UpdateCursorShape(p);
}

void PosixOverlay::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || dragMode_ == DragMode::None) return;
    DragMode m = dragMode_;
    dragMode_ = DragMode::None;

    if (m == DragMode::CreatingSel) {
        selRect_ = QRect(dragStart_, event->pos()).normalized().intersected(rect());
        if (selRect_.width() < 6 || selRect_.height() < 6) {
            hasSelection_ = false;
            selRect_ = QRect();
            vBtns_.clear();
            hBtns_.clear();
        } else {
            RebuildToolbars();
        }
    } else if (m == DragMode::MovingSel || m == DragMode::ResizingSel) {
        RebuildToolbars();
    } else if (m == DragMode::Drawing && hasActiveAnn_) {
        annotations_.push_back(activeAnn_);
        hasActiveAnn_ = false;
    }
    update();
}

void PosixOverlay::wheelEvent(QWheelEvent* event) {
    int delta = event->angleDelta().y();
    if (delta > 0) strokeWidth_ = std::min(24, strokeWidth_ + 1);
    else if (delta < 0) strokeWidth_ = std::max(1, strokeWidth_ - 1);
    showStrokeBadge_ = true;
    QTimer::singleShot(1100, this, [this]() { showStrokeBadge_ = false; update(); });
    update();
}

void PosixOverlay::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        if (sharePopupOpen_) { sharePopupOpen_ = false; update(); }
        else if (colorPopupOpen_) { colorPopupOpen_ = false; update(); }
        else close();
        return;
    }
    bool ctrl = (event->modifiers() & Qt::ControlModifier) != 0;
    if (ctrl && event->key() == Qt::Key_A) {
        hasSelection_ = true;
        selRect_ = rect();
        RebuildToolbars();
        update();
    } else if (ctrl && event->key() == Qt::Key_Z) {
        if (!annotations_.isEmpty()) { annotations_.pop_back(); update(); }
    } else if (ctrl && event->key() == Qt::Key_C) {
        TriggerCopy();
    } else if (ctrl && event->key() == Qt::Key_S) {
        TriggerSave();
    } else if (ctrl && event->key() == Qt::Key_D) {
        TriggerUpload(PosixUploadAction::NormalLink, sharePublic_);
    } else if (ctrl && event->key() == Qt::Key_P) {
        TriggerPrint();
    }
}

void PosixOverlay::ExecuteBtn(BtnId id) {
    auto toggle = [&](Tool t) {
        activeTool_ = (activeTool_ == t) ? Tool::None : t;
        colorPopupOpen_ = false;
        sharePopupOpen_ = false;
        update();
    };
    switch (id) {
    case BtnId::ToolPen: toggle(Tool::Pen); break;
    case BtnId::ToolLine: toggle(Tool::Line); break;
    case BtnId::ToolArrow: toggle(Tool::Arrow); break;
    case BtnId::ToolRect: toggle(Tool::Rect); break;
    case BtnId::ToolHighlighter: toggle(Tool::Highlighter); break;
    case BtnId::ToolText: toggle(Tool::Text); break;
    case BtnId::ToolBlur: toggle(Tool::Blur); break;
    case BtnId::ToolColor: sharePopupOpen_ = false; colorPopupOpen_ = !colorPopupOpen_; update(); break;
    case BtnId::ToolUndo: if (!annotations_.isEmpty()) { annotations_.pop_back(); update(); } break;
    case BtnId::ActionUpload: TriggerUpload(PosixUploadAction::NormalLink, sharePublic_); break;
    case BtnId::ActionToggleLock: sharePublic_ = !sharePublic_; RebuildToolbars(); update(); break;
    case BtnId::ActionShare: colorPopupOpen_ = false; sharePopupOpen_ = !sharePopupOpen_; update(); break;
    case BtnId::ActionGoogleSearch: TriggerUpload(PosixUploadAction::GoogleLens, true); break;
    case BtnId::ActionSave: TriggerSave(); break;
    case BtnId::ActionCopy: TriggerCopy(); break;
    case BtnId::ActionPrint: TriggerPrint(); break;
    case BtnId::ActionClose: close(); break;
    default: break;
    }
}

QImage PosixOverlay::RenderCropped() const {
    QRect r = selRect_.normalized().intersected(desktopImg_.rect());
    if (r.width() <= 0 || r.height() <= 0) return QImage();
    QImage out = desktopImg_.copy(r);
    QPainter p(&out);
    DrawAnnotations(p, annotations_, r.topLeft());
    return out;
}

void PosixOverlay::TriggerUpload(PosixUploadAction action, bool forcePublic) {
    if (!hasSelection_) return;
    CommitTextEditor();
    QImage img = RenderCropped();
    if (img.isNull()) return;
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    QRect savedSel = selRect_;
    uint32_t col = static_cast<uint32_t>(currentColor_.rgba());
    int sw = strokeWidth_;
    close();
    emit uploadRequested(bytes, img.width(), img.height(), forcePublic, action, savedSel, col, sw);
}

void PosixOverlay::TriggerCopy() {
    if (!hasSelection_) return;
    CommitTextEditor();
    QImage img = RenderCropped();
    if (img.isNull()) return;
    QGuiApplication::clipboard()->setImage(img);
    QRect savedSel = selRect_;
    uint32_t col = static_cast<uint32_t>(currentColor_.rgba());
    int sw = strokeWidth_;
    close();
    emit copiedOrSaved(true, QString(), savedSel, col, sw);
}

void PosixOverlay::TriggerSave() {
    if (!hasSelection_) return;
    CommitTextEditor();
    QImage img = RenderCropped();
    if (img.isNull()) return;
    QRect savedSel = selRect_;
    uint32_t col = static_cast<uint32_t>(currentColor_.rgba());
    int sw = strokeWidth_;
    close();

    QString dir = !cfg_.defaultSaveDir.empty() ? QString::fromStdString(cfg_.defaultSaveDir)
                                               : (!cfg_.lastSaveDir.empty() ? QString::fromStdString(cfg_.lastSaveDir) : QDir::homePath());
    QString defName = QString::fromStdString(PosixScreenshotFileName(cfg_.defaultFormat));
    QString path = QFileDialog::getSaveFileName(
        nullptr,
        WToQ(LText(cfg_.language, L"Ekran Görüntüsünü Kaydet", L"Save Screenshot")),
        dir + "/" + defName,
        QStringLiteral("PNG (*.png);;JPEG (*.jpg *.jpeg);;BMP (*.bmp)"));
    if (!path.isEmpty()) {
        QString ext = QFileInfo(path).suffix().toLower();
        const char* fmt = (ext == "jpg" || ext == "jpeg") ? "JPEG" : (ext == "bmp" ? "BMP" : "PNG");
        img.save(path, fmt, (fmt[0] == 'J') ? cfg_.jpegQuality : -1);
    }
    emit copiedOrSaved(false, path, savedSel, col, sw);
}

void PosixOverlay::TriggerPrint() {
    if (!hasSelection_) return;
    CommitTextEditor();
    QImage img = RenderCropped();
    if (img.isNull()) return;
    QRect savedSel = selRect_;
    uint32_t col = static_cast<uint32_t>(currentColor_.rgba());
    int sw = strokeWidth_;
    close();

    QPrinter printer(QPrinter::HighResolution);
    QPrintDialog dlg(&printer);
    if (dlg.exec() == QDialog::Accepted) {
        QPainter p(&printer);
        QRect page = p.viewport();
        QSize sz = img.size();
        sz.scale(page.size(), Qt::KeepAspectRatio);
        p.setViewport(page.x(), page.y(), sz.width(), sz.height());
        p.setWindow(img.rect());
        p.drawImage(0, 0, img);
    }
    emit copiedOrSaved(false, QString(), savedSel, col, sw);
}

} // namespace ols
