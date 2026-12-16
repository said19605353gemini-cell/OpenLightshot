#include "posix_config.h"
#include "posix_dialogs.h"
#include "posix_gdrive.h"
#include "posix_overlay.h"
#include "../crypto_util.h"
#include "../i18n.h"

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QSystemTrayIcon>
#include <QUrl>

namespace {

QIcon CreateFallbackAppIcon() {
    QIcon ic(QStringLiteral(":/assets/openlightshot.png"));
    if (!ic.isNull()) return ic;
    QPixmap pm(64, 64);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(QColor(136, 62, 188));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(4, 4, 56, 56, 14, 14);
    p.setPen(QPen(Qt::white, 5, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(18, 46, 46, 18);
    p.drawLine(24, 24, 42, 24);
    return QIcon(pm);
}

int RunSelfTest() {
    ols::PosixConfig cfg;
    ols::LoadPosixConfig(cfg);

    QImage img(64, 64, QImage::Format_ARGB32);
    img.fill(QColor(120, 60, 190));
    QByteArray png;
    QBuffer buf(&png);
    if (!buf.open(QIODevice::WriteOnly) || !img.save(&buf, "PNG")) {
        return 2;
    }
    if (png.size() < 8 ||
        static_cast<unsigned char>(png[0]) != 0x89 ||
        png[1] != 'P' || png[2] != 'N' || png[3] != 'G') {
        return 3;
    }
    return 0;
}

} // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("OpenLightshot"));
    app.setApplicationVersion(QStringLiteral("1.1.1"));

    for (int i = 1; i < argc; ++i) {
        if (QString::fromLocal8Bit(argv[i]) == QStringLiteral("--self-test")) {
            return RunSelfTest();
        }
    }

    app.setQuitOnLastWindowClosed(false);
    QIcon appIcon = CreateFallbackAppIcon();
    app.setWindowIcon(appIcon);

    ols::PosixConfig cfg;
    ols::LoadPosixConfig(cfg);
    ols::ApplyPosixProxy(cfg);

    ols::PosixGoogleDriveClient drive;
    ols::PosixUploadToast toast;
    QSystemTrayIcon tray(appIcon, &app);
    tray.setToolTip(QStringLiteral("OpenLightshot — Ekran Görüntüsü & Google Drive"));

    QObject::connect(&drive, &ols::PosixGoogleDriveClient::statusChanged, &toast, &ols::PosixUploadToast::UpdateProgress);

    auto startUpload = [&](const QByteArray& png, int w, int h, bool pub, ols::PosixUploadAction act) {
        if (!cfg.IsConnected()) {
            if (!cfg.clientId.empty()) {
                toast.ShowProgress(QString::fromWCharArray(ols::LText(cfg.language,
                    L"Google oturumu için varsayılan tarayıcı açılıyor...",
                    L"Opening default browser for Google sign-in...")), cfg.language);
                QString oauthErr;
                if (!drive.StartOAuthFlow(cfg, oauthErr)) {
                    toast.ShowError(oauthErr, cfg.language);
                    return;
                }
            } else {
                QMessageBox::information(nullptr, QStringLiteral("OpenLightshot"),
                    QString::fromWCharArray(ols::LText(cfg.language,
                        L"Google Drive hesabınız henüz bağlı değil. Seçenekler -> Google Drive sekmesinden OAuth JSON yükleyip bağlayabilirsiniz.",
                        L"Your Google Drive account is not connected yet. Import OAuth JSON and connect in Options -> Google Drive.")));
                return;
            }
        }
        toast.ShowProgress(QString::fromWCharArray(ols::LText(cfg.language, L"Google Drive'a yükleniyor...", L"Uploading to Google Drive...")), cfg.language);

        ols::PosixConfig callCfg = cfg;
        callCfg.shareMode = pub ? "public" : "private";
        ols::PosixDriveResult res;
        QString err;
        if (drive.UploadScreenshot(callCfg, png, ols::PosixScreenshotFileName("png"), res, err)) {
            std::string origShare = cfg.shareMode;
            cfg = callCfg;
            cfg.shareMode = origShare;
            ols::SavePosixConfig(cfg);

            ols::PosixHistoryEntry he;
            he.id = res.fileId;
            he.fileName = res.fileName;
            he.url = res.publicUrl;
            he.timestampIso = ols::PosixTimestampIso();
            he.shareMode = res.isPublic ? "public" : "private";
            he.width = w;
            he.height = h;
            ols::AppendPosixHistory(he);

            QString qUrl = QString::fromStdString(res.publicUrl);
            if (act == ols::PosixUploadAction::GoogleLens) {
                std::string imgUrl = "https://lh3.googleusercontent.com/d/" + res.fileId;
                QDesktopServices::openUrl(QUrl(QString::fromStdString("https://lens.google.com/uploadbyurl?url=" + ols::UrlEncode(imgUrl))));
                toast.hide();
            } else {
                if (act != ols::PosixUploadAction::NormalLink) {
                    std::string enc = ols::UrlEncode(res.publicUrl);
                    std::string su;
                    if (act == ols::PosixUploadAction::ShareTwitter) su = "https://twitter.com/intent/tweet?url=" + enc;
                    else if (act == ols::PosixUploadAction::ShareWhatsApp) su = "https://wa.me/?text=" + enc;
                    else if (act == ols::PosixUploadAction::ShareTelegram) su = "https://t.me/share/url?url=" + enc;
                    else if (act == ols::PosixUploadAction::ShareFacebook) su = "https://www.facebook.com/sharer/sharer.php?u=" + enc;
                    else if (act == ols::PosixUploadAction::ShareEmail) su = "mailto:?subject=OpenLightshot&body=" + enc;
                    if (!su.empty()) QDesktopServices::openUrl(QUrl(QString::fromStdString(su)));
                }
                if (cfg.autoCopyLink) QGuiApplication::clipboard()->setText(qUrl);
                if (cfg.openBrowserAfterUpload) QDesktopServices::openUrl(QUrl(qUrl));
                if (cfg.autoCopyLink && cfg.autoCloseUploadWindow) {
                    toast.hide();
                    if (cfg.showCopyNotification) {
                        tray.showMessage(QStringLiteral("OpenLightshot"),
                            QString::fromWCharArray(ols::LText(cfg.language, L"Bağlantı panoya kopyalandı.", L"Link copied.")));
                    }
                } else {
                    toast.ShowSuccess(qUrl, cfg.autoCopyLink, res.isPublic, cfg.language);
                }
            }
        } else {
            toast.ShowError(err, cfg.language);
        }
    };

    QAction* actAutoStart = nullptr;
    auto openSettings = [&]() {
        auto* dlg = new ols::PosixSettingsDialog(cfg);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        QObject::connect(dlg, &ols::PosixSettingsDialog::configSaved, [&](const ols::PosixConfig& nc) {
            cfg = nc;
            ols::ApplyPosixProxy(cfg);
            if (actAutoStart) {
                const bool prevBlock = actAutoStart->blockSignals(true);
                actAutoStart->setChecked(ols::IsPosixAutoStartEnabled());
                actAutoStart->blockSignals(prevBlock);
            }
        });
        dlg->show();
        dlg->raise();
        dlg->activateWindow();
    };
    QObject::connect(&toast, &ols::PosixUploadToast::openSettingsRequested, openSettings);

    auto startCapture = [&]() {
        auto* ov = new ols::PosixOverlay(cfg);
        QObject::connect(ov, &ols::PosixOverlay::uploadRequested,
            [&](const QByteArray& png, int w, int h, bool pub, ols::PosixUploadAction act, const QRect& sr, uint32_t col, int sw) {
                cfg.lastSelLeft = sr.left();
                cfg.lastSelTop = sr.top();
                cfg.lastSelRight = sr.right();
                cfg.lastSelBottom = sr.bottom();
                cfg.lastColor = col;
                cfg.lastStrokeWidth = sw;
                ols::SavePosixConfig(cfg);
                startUpload(png, w, h, pub, act);
            });
        QObject::connect(ov, &ols::PosixOverlay::copiedOrSaved,
            [&](bool wasCopy, const QString& savedPath, const QRect& sr, uint32_t col, int sw) {
                cfg.lastSelLeft = sr.left();
                cfg.lastSelTop = sr.top();
                cfg.lastSelRight = sr.right();
                cfg.lastSelBottom = sr.bottom();
                cfg.lastColor = col;
                cfg.lastStrokeWidth = sw;
                ols::SavePosixConfig(cfg);
                if (cfg.showCopyNotification && (wasCopy || !savedPath.isEmpty())) {
                    tray.showMessage(QStringLiteral("OpenLightshot"),
                        wasCopy
                            ? QString::fromWCharArray(ols::LText(cfg.language, L"Panoya kopyalandı.", L"Copied to clipboard."))
                            : QString::fromWCharArray(ols::LText(cfg.language, L"Kaydedildi: ", L"Saved: ")) + savedPath);
                }
            });
        ov->StartCapture();
    };

    auto* menu = new QMenu();
    QAction* actCap = menu->addAction(QString::fromWCharArray(ols::LText(cfg.language, L"Ekran Görüntüsü Al", L"Take a screenshot")));
    QAction* actHist = menu->addAction(QString::fromWCharArray(ols::LText(cfg.language, L"Yükleme Geçmişi...", L"Upload History...")));
    QAction* actOpt = menu->addAction(QString::fromWCharArray(ols::LText(cfg.language, L"Seçenekler...", L"Options...")));
    actAutoStart = menu->addAction(QString::fromWCharArray(ols::LText(cfg.language, L"Sistem yeniden başladığında çalıştır", L"Run automatically at login")));
    actAutoStart->setCheckable(true);
    actAutoStart->setChecked(ols::IsPosixAutoStartEnabled());
    menu->addSeparator();
    QAction* actExit = menu->addAction(QString::fromWCharArray(ols::LText(cfg.language, L"Çıkış", L"Exit")));

    QObject::connect(actCap, &QAction::triggered, startCapture);
    QObject::connect(actHist, &QAction::triggered, [&]() {
        auto* hd = new ols::PosixHistoryDialog(cfg.language);
        hd->setAttribute(Qt::WA_DeleteOnClose);
        hd->show();
    });
    QObject::connect(actOpt, &QAction::triggered, openSettings);
    QObject::connect(actAutoStart, &QAction::toggled, [&](bool on) {
        ols::SetPosixAutoStartEnabled(on, QCoreApplication::applicationFilePath().toStdString());
    });
    QObject::connect(actExit, &QAction::triggered, &app, &QCoreApplication::quit);
    QObject::connect(&tray, &QSystemTrayIcon::activated, [&](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) startCapture();
    });

    tray.setContextMenu(menu);
    tray.show();

    for (int i = 1; i < argc; ++i) {
        QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QStringLiteral("--capture")) startCapture();
        else if (arg == QStringLiteral("--settings")) openSettings();
    }

    return app.exec();
}
