#pragma once

#include "posix_config.h"
#include "posix_gdrive.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QWidget>

namespace ols {

class PosixUploadToast : public QWidget {
    Q_OBJECT
public:
    explicit PosixUploadToast(QWidget* parent = nullptr);

    void ShowProgress(const QString& status, const std::string& lang);
    void UpdateProgress(const QString& status);
    void ShowSuccess(const QString& url, bool autoCopied, bool isPublic, const std::string& lang);
    void ShowError(const QString& err, const std::string& lang);

signals:
    void openSettingsRequested();

private:
    void PositionBottomRight();

    QLabel* lblTitle_ = nullptr;
    QLabel* lblStatus_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QLineEdit* editUrl_ = nullptr;
    QPushButton* btnCopy_ = nullptr;
    QPushButton* btnOpen_ = nullptr;
    QPushButton* btnSettings_ = nullptr;
    QPushButton* btnClose_ = nullptr;
    QTimer autoCloseTimer_;
    QString currentUrl_;
};

class PosixSettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit PosixSettingsDialog(const PosixConfig& cfg, QWidget* parent = nullptr);

signals:
    void configSaved(const PosixConfig& newCfg);

private:
    void BuildUi();
    void RefreshConnectionUi();
    void RefreshLinkModeUi();
    void RefreshProxyUi();
    void OnImportJson();
    void OnToggleConnect();
    void OnShowGuide();
    void OnCopyAppsScript();
    void OnTestAppsScript();
    void OnBrowseFolder();
    void OnSave();

    PosixConfig working_;
    PosixGoogleDriveClient* oauthClient_ = nullptr;
    bool oauthRunning_ = false;

    QTabWidget* tabs_ = nullptr;

    // Tab 0
    QCheckBox* chkAutoCopy_ = nullptr;
    QCheckBox* chkAutoClose_ = nullptr;
    QCheckBox* chkShowNotif_ = nullptr;
    QCheckBox* chkRememberSel_ = nullptr;
    QCheckBox* chkCaptureCursor_ = nullptr;
    QCheckBox* chkAutoStart_ = nullptr;
    QComboBox* comboLang_ = nullptr;

    // Tab 1
    QRadioButton* radModeOAuth_ = nullptr;
    QRadioButton* radModeScript_ = nullptr;
    QWidget* oauthPanel_ = nullptr;
    QWidget* scriptPanel_ = nullptr;
    QLabel* lblConnStatus_ = nullptr;
    QLineEdit* editClientId_ = nullptr;
    QLineEdit* editClientSecret_ = nullptr;
    QPushButton* btnConnect_ = nullptr;
    QPushButton* btnDisconnect_ = nullptr;
    QLineEdit* editScriptUrl_ = nullptr;
    QLineEdit* editScriptToken_ = nullptr;
    QPushButton* btnTestScript_ = nullptr;
    QLineEdit* editFolder_ = nullptr;
    QComboBox* comboShareMode_ = nullptr;
    QComboBox* comboLinkMode_ = nullptr;
    QCheckBox* chkOpenBrowser_ = nullptr;

    // Tab 2
    QCheckBox* chkPrimaryHk_ = nullptr;
    QKeySequenceEdit* keyPrimary_ = nullptr;
    QCheckBox* chkInstantSave_ = nullptr;
    QKeySequenceEdit* keyInstantSave_ = nullptr;
    QCheckBox* chkInstantUpload_ = nullptr;
    QKeySequenceEdit* keyInstantUpload_ = nullptr;
    QCheckBox* chkSecondaryHk_ = nullptr;

    // Tab 3
    QComboBox* comboFormat_ = nullptr;
    QSlider* sliderQuality_ = nullptr;
    QLabel* lblQualityVal_ = nullptr;
    QLineEdit* editDefaultDir_ = nullptr;

    // Tab 4
    QRadioButton* radProxyNone_ = nullptr;
    QRadioButton* radProxySystem_ = nullptr;
    QRadioButton* radProxyManual_ = nullptr;
    QLineEdit* editProxyHost_ = nullptr;
    QLineEdit* editProxyPort_ = nullptr;
    QCheckBox* chkProxyAuth_ = nullptr;
    QLineEdit* editProxyUser_ = nullptr;
    QLineEdit* editProxyPass_ = nullptr;

    QPushButton* btnOk_ = nullptr;
};

class PosixHistoryDialog : public QDialog {
    Q_OBJECT
public:
    explicit PosixHistoryDialog(const std::string& lang, QWidget* parent = nullptr);
    void Reload();

private:
    std::string lang_;
    QTableWidget* table_ = nullptr;
    std::vector<PosixHistoryEntry> entries_;
};

} // namespace ols
