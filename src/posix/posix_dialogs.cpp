#include "posix_dialogs.h"
#include "../apps_script_template.h"
#include "../i18n.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QScreen>
#include <QStackedWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace ols {

namespace {
QString WToQ(const wchar_t* ws) { return QString::fromWCharArray(ws); }
} // namespace

// ================= PosixUploadToast =================

PosixUploadToast::PosixUploadToast(QWidget* parent)
    : QWidget(parent, Qt::Tool | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus) {

    setFixedWidth(380);
    setWindowTitle(QStringLiteral("OpenLightshot"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(6);

    lblTitle_ = new QLabel(QStringLiteral("OpenLightshot — Google Drive"), this);
    QFont tf = lblTitle_->font();
    tf.setBold(true);
    lblTitle_->setFont(tf);

    lblStatus_ = new QLabel(this);
    lblStatus_->setWordWrap(true);

    progress_ = new QProgressBar(this);
    progress_->setRange(0, 0);

    editUrl_ = new QLineEdit(this);
    editUrl_->setReadOnly(true);

    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch();
    btnCopy_ = new QPushButton(QStringLiteral("Kopyala"), this);
    btnOpen_ = new QPushButton(QStringLiteral("Aç"), this);
    btnSettings_ = new QPushButton(QStringLiteral("Ayarlar"), this);
    btnClose_ = new QPushButton(QStringLiteral("Kapat"), this);
    btnRow->addWidget(btnCopy_);
    btnRow->addWidget(btnOpen_);
    btnRow->addWidget(btnSettings_);
    btnRow->addWidget(btnClose_);

    root->addWidget(lblTitle_);
    root->addWidget(lblStatus_);
    root->addWidget(progress_);
    root->addWidget(editUrl_);
    root->addLayout(btnRow);

    connect(btnCopy_, &QPushButton::clicked, this, [this]() {
        autoCloseTimer_.stop();
        if (!currentUrl_.isEmpty()) QGuiApplication::clipboard()->setText(currentUrl_);
    });
    connect(btnOpen_, &QPushButton::clicked, this, [this]() {
        autoCloseTimer_.stop();
        if (!currentUrl_.isEmpty()) QDesktopServices::openUrl(QUrl(currentUrl_));
    });
    connect(btnSettings_, &QPushButton::clicked, this, [this]() {
        autoCloseTimer_.stop();
        hide();
        emit openSettingsRequested();
    });
    connect(btnClose_, &QPushButton::clicked, this, &QWidget::hide);

    autoCloseTimer_.setSingleShot(true);
    connect(&autoCloseTimer_, &QTimer::timeout, this, &QWidget::hide);
}

void PosixUploadToast::PositionBottomRight() {
    adjustSize();
    QRect avail(0, 0, 1024, 768);
    if (QScreen* sc = QGuiApplication::primaryScreen()) {
        avail = sc->availableGeometry();
    }
    move(avail.right() - width() - 14, avail.bottom() - height() - 14);
}

void PosixUploadToast::ShowProgress(const QString& status, const std::string& lang) {
    autoCloseTimer_.stop();
    currentUrl_.clear();
    lblTitle_->setText(QStringLiteral("OpenLightshot — Google Drive"));
    lblStatus_->setText(status);
    btnCopy_->setText(WToQ(LText(lang, L"Kopyala", L"Copy")));
    btnOpen_->setText(WToQ(LText(lang, L"Aç", L"Open")));
    btnSettings_->setText(WToQ(LText(lang, L"Ayarlar", L"Settings")));
    btnClose_->setText(WToQ(LText(lang, L"Kapat", L"Close")));
    progress_->show();
    editUrl_->hide();
    btnCopy_->hide();
    btnOpen_->hide();
    btnSettings_->hide();
    PositionBottomRight();
    show();
}

void PosixUploadToast::UpdateProgress(const QString& status) {
    lblStatus_->setText(status);
}

void PosixUploadToast::ShowSuccess(const QString& url, bool autoCopied, bool isPublic, const std::string& lang) {
    currentUrl_ = url;
    lblTitle_->setText(isPublic
        ? WToQ(LText(lang, L"OpenLightshot — Kilitsiz (Herkese Açık) Link", L"OpenLightshot — Unlocked (Public) Link"))
        : WToQ(LText(lang, L"OpenLightshot — Kilitli (Özel) Link", L"OpenLightshot — Locked (Private) Link")));
    if (isPublic) {
        lblStatus_->setText(autoCopied
            ? WToQ(LText(lang, L"Kilitsiz (herkese açık) Drive linki oluşturuldu ve panoya kopyalandı:", L"Public Drive link created and copied:"))
            : WToQ(LText(lang, L"Kilitsiz (herkese açık) Drive linki oluşturuldu:", L"Public Drive link created:")));
    } else {
        lblStatus_->setText(autoCopied
            ? WToQ(LText(lang, L"Kilitli (özel) Drive linki oluşturuldu ve panoya kopyalandı:", L"Private Drive link created and copied:"))
            : WToQ(LText(lang, L"Kilitli (özel) Drive linki oluşturuldu:", L"Private Drive link created:")));
    }
    editUrl_->setText(url);
    progress_->hide();
    editUrl_->show();
    btnCopy_->show();
    btnOpen_->show();
    btnSettings_->hide();
    PositionBottomRight();
    show();
    autoCloseTimer_.start(18000);
}

void PosixUploadToast::ShowError(const QString& err, const std::string& lang) {
    autoCloseTimer_.stop();
    currentUrl_.clear();
    lblTitle_->setText(WToQ(LText(lang, L"OpenLightshot — Yükleme Hatası", L"OpenLightshot — Upload Error")));
    lblStatus_->setText(err);
    progress_->hide();
    editUrl_->hide();
    btnCopy_->hide();
    btnOpen_->hide();
    btnSettings_->show();
    PositionBottomRight();
    show();
}

// ================= PosixSettingsDialog =================

PosixSettingsDialog::PosixSettingsDialog(const PosixConfig& cfg, QWidget* parent)
    : QDialog(parent), working_(cfg) {

    oauthClient_ = new PosixGoogleDriveClient(this);
    connect(oauthClient_, &PosixGoogleDriveClient::statusChanged, this, [this](const QString& st) {
        lblConnStatus_->setText(QStringLiteral("Durum: ") + st);
    });
    BuildUi();
}

void PosixSettingsDialog::BuildUi() {
    const std::string& lang = working_.language;
    setWindowTitle(WToQ(LText(lang, L"Ayarlar", L"Settings")));
    resize(540, 430);

    auto* mainLay = new QVBoxLayout(this);
    tabs_ = new QTabWidget(this);

    // Tab 0: Genel
    auto* t0 = new QWidget(this);
    auto* l0 = new QVBoxLayout(t0);
    chkAutoCopy_ = new QCheckBox(WToQ(LText(lang, L"Yüklemeden sonra bağlantıyı otomatik olarak kopyala", L"Automatically copy a link after uploading")), t0);
    chkAutoCopy_->setChecked(working_.autoCopyLink);
    chkAutoClose_ = new QCheckBox(WToQ(LText(lang, L"Yükleme penceresini otomatik kapat", L"Auto-close upload window")), t0);
    chkAutoClose_->setChecked(working_.autoCloseUploadWindow);
    chkAutoClose_->setEnabled(working_.autoCopyLink);
    chkShowNotif_ = new QCheckBox(WToQ(LText(lang, L"Kopyalama ya da yapıştırma işleminde bildirim göster", L"Show notifications about copying and saving")), t0);
    chkShowNotif_->setChecked(working_.showCopyNotification);
    chkRememberSel_ = new QCheckBox(WToQ(LText(lang, L"Seçilen alanı hatırla", L"Keep selected area position")), t0);
    chkRememberSel_->setChecked(working_.rememberSelection);
    chkCaptureCursor_ = new QCheckBox(WToQ(LText(lang, L"İmleci ekran görüntüsünde göster", L"Capture cursor on a screenshot")), t0);
    chkCaptureCursor_->setChecked(working_.captureCursor);
    chkAutoStart_ = new QCheckBox(WToQ(LText(lang, L"Oturum başlangıcında otomatik başlat", L"Start automatically with session")), t0);
    chkAutoStart_->setChecked(IsPosixAutoStartEnabled());

    auto* langLbl = new QLabel(WToQ(LText(lang, L"Dil Seçimi", L"Language")), t0);
    comboLang_ = new QComboBox(t0);
    comboLang_->addItem(QStringLiteral("Turkish - Türkçe"), QStringLiteral("tr"));
    comboLang_->addItem(QStringLiteral("English"), QStringLiteral("en"));
    comboLang_->setCurrentIndex(lang == "en" ? 1 : 0);

    l0->addWidget(chkAutoCopy_);
    auto* indLay = new QHBoxLayout();
    indLay->addSpacing(20);
    indLay->addWidget(chkAutoClose_);
    l0->addLayout(indLay);
    l0->addWidget(chkShowNotif_);
    l0->addWidget(chkRememberSel_);
    l0->addWidget(chkCaptureCursor_);
    l0->addWidget(chkAutoStart_);
    l0->addSpacing(8);
    l0->addWidget(langLbl);
    l0->addWidget(comboLang_);
    l0->addStretch();
    connect(chkAutoCopy_, &QCheckBox::toggled, chkAutoClose_, &QWidget::setEnabled);

    // Tab 1: Google Drive (Method 1: OAuth + Method 2: Apps Script)
    auto* t1 = new QWidget(this);
    auto* l1 = new QVBoxLayout(t1);

    auto* modeRow = new QHBoxLayout();
    radModeOAuth_ = new QRadioButton(WToQ(LText(lang, L"Yöntem 1: Google OAuth (Tarayıcı)", L"Method 1: Google OAuth (Browser)")), t1);
    radModeScript_ = new QRadioButton(WToQ(LText(lang, L"Yöntem 2: Apps Script (Console'suz)", L"Method 2: Apps Script (No Console)")), t1);
    if (working_.driveAuthMode == "apps_script") radModeScript_->setChecked(true);
    else radModeOAuth_->setChecked(true);
    modeRow->addWidget(radModeOAuth_);
    modeRow->addWidget(radModeScript_);
    l1->addLayout(modeRow);

    auto* stack = new QStackedWidget(t1);

    // Panel 0: OAuth
    oauthPanel_ = new QWidget(stack);
    auto* ol = new QVBoxLayout(oauthPanel_);
    ol->setContentsMargins(0, 4, 0, 4);
    lblConnStatus_ = new QLabel(oauthPanel_);
    QFont bf = lblConnStatus_->font();
    bf.setBold(true);
    lblConnStatus_->setFont(bf);
    ol->addWidget(lblConnStatus_);

    auto* f1 = new QFormLayout();
    editClientId_ = new QLineEdit(QString::fromStdString(working_.clientId), oauthPanel_);
    editClientSecret_ = new QLineEdit(QString::fromStdString(working_.clientSecret), oauthPanel_);
    f1->addRow(QStringLiteral("Client ID:"), editClientId_);
    f1->addRow(QStringLiteral("Client Secret:"), editClientSecret_);
    ol->addLayout(f1);

    auto* jsonRow = new QHBoxLayout();
    auto* btnJson = new QPushButton(WToQ(LText(lang, L"OAuth JSON Yükle...", L"Import OAuth JSON...")), oauthPanel_);
    auto* btnGuide = new QPushButton(WToQ(LText(lang, L"Kurulum Rehberi", L"Setup Guide")), oauthPanel_);
    jsonRow->addWidget(btnJson);
    jsonRow->addWidget(btnGuide);
    jsonRow->addStretch();
    ol->addLayout(jsonRow);

    auto* connRow = new QHBoxLayout();
    btnConnect_ = new QPushButton(oauthPanel_);
    btnDisconnect_ = new QPushButton(WToQ(LText(lang, L"Bağlantıyı Kes", L"Disconnect")), oauthPanel_);
    connRow->addWidget(btnConnect_);
    connRow->addWidget(btnDisconnect_);
    connRow->addStretch();
    ol->addLayout(connRow);

    // Panel 1: Apps Script
    scriptPanel_ = new QWidget(stack);
    auto* sl = new QVBoxLayout(scriptPanel_);
    sl->setContentsMargins(0, 4, 0, 4);
    auto* lblScriptDesc = new QLabel(WToQ(LText(lang,
        L"Cloud Console gerekmez: 1. Kodu kopyalayın  2. script.google.com'da Web App (Herkes/Anyone) olarak dağıtın  3. /exec URL'sini yapıştırın.",
        L"No Cloud Console needed: 1. Copy code  2. Deploy Web App (Anyone) on script.google.com  3. Paste /exec URL below.")), scriptPanel_);
    lblScriptDesc->setWordWrap(true);
    sl->addWidget(lblScriptDesc);

    auto* f1s = new QFormLayout();
    editScriptUrl_ = new QLineEdit(QString::fromStdString(working_.appsScriptUrl), scriptPanel_);
    editScriptToken_ = new QLineEdit(QString::fromStdString(working_.appsScriptToken), scriptPanel_);
    f1s->addRow(QStringLiteral("Web App URL:"), editScriptUrl_);
    f1s->addRow(WToQ(LText(lang, L"Token (Opsiyonel):", L"Token (Optional):")), editScriptToken_);
    sl->addLayout(f1s);

    auto* scriptBtnRow = new QHBoxLayout();
    auto* btnCopyScript = new QPushButton(WToQ(LText(lang, L"1. Kodu Kopyala", L"1. Copy Code")), scriptPanel_);
    auto* btnOpenScript = new QPushButton(QStringLiteral("2. script.google.com Aç"), scriptPanel_);
    btnTestScript_ = new QPushButton(WToQ(LText(lang, L"3. Bağlantıyı Test Et", L"3. Test Connection")), scriptPanel_);
    scriptBtnRow->addWidget(btnCopyScript);
    scriptBtnRow->addWidget(btnOpenScript);
    scriptBtnRow->addWidget(btnTestScript_);
    sl->addLayout(scriptBtnRow);

    stack->addWidget(oauthPanel_);
    stack->addWidget(scriptPanel_);
    stack->setCurrentIndex(working_.driveAuthMode == "apps_script" ? 1 : 0);
    l1->addWidget(stack);

    connect(radModeOAuth_, &QRadioButton::toggled, this, [stack](bool on) { if (on) stack->setCurrentIndex(0); });
    connect(radModeScript_, &QRadioButton::toggled, this, [stack](bool on) { if (on) stack->setCurrentIndex(1); });
    connect(btnCopyScript, &QPushButton::clicked, this, &PosixSettingsDialog::OnCopyAppsScript);
    connect(btnOpenScript, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://script.google.com/home/start")));
    });
    connect(btnTestScript_, &QPushButton::clicked, this, &PosixSettingsDialog::OnTestAppsScript);

    auto* f1b = new QFormLayout();
    editFolder_ = new QLineEdit(QString::fromStdString(working_.driveFolderName), t1);
    comboShareMode_ = new QComboBox(t1);
    comboShareMode_->addItem(WToQ(LText(lang, L"Kilitsiz — Herkese Açık", L"Unlocked — Public")));
    comboShareMode_->addItem(WToQ(LText(lang, L"Kilitli — Özel", L"Locked — Private")));
    comboShareMode_->setCurrentIndex(working_.shareMode == "private" ? 1 : 0);

    comboLinkMode_ = new QComboBox(t1);
    comboLinkMode_->addItem(WToQ(LText(lang, L"Google Drive Önizleme Linki", L"Google Drive View Link")));
    comboLinkMode_->addItem(WToQ(LText(lang, L"Doğrudan Görsel Linki (lh3)", L"Direct Image Link (lh3)")));
    comboLinkMode_->setCurrentIndex(working_.linkMode == "direct" ? 1 : 0);

    f1b->addRow(WToQ(LText(lang, L"Drive Klasörü:", L"Drive Folder:")), editFolder_);
    f1b->addRow(WToQ(LText(lang, L"Paylaşım İzni:", L"Sharing:")), comboShareMode_);
    f1b->addRow(WToQ(LText(lang, L"Link Formatı:", L"Link Format:")), comboLinkMode_);
    l1->addLayout(f1b);

    chkOpenBrowser_ = new QCheckBox(WToQ(LText(lang, L"Yüklemeden sonra linki tarayıcıda aç", L"Open link in browser after upload")), t1);
    chkOpenBrowser_->setChecked(working_.openBrowserAfterUpload);
    l1->addWidget(chkOpenBrowser_);
    l1->addStretch();

    connect(btnJson, &QPushButton::clicked, this, &PosixSettingsDialog::OnImportJson);
    connect(btnGuide, &QPushButton::clicked, this, &PosixSettingsDialog::OnShowGuide);
    connect(btnConnect_, &QPushButton::clicked, this, &PosixSettingsDialog::OnToggleConnect);
    connect(btnDisconnect_, &QPushButton::clicked, this, [this]() {
        working_.accessToken.clear();
        working_.refreshToken.clear();
        working_.tokenExpiryEpoch = 0;
        working_.accountEmail.clear();
        working_.driveFolderId.clear();
        SavePosixConfig(working_);
        RefreshConnectionUi();
    });
    connect(comboShareMode_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { RefreshLinkModeUi(); });

    // Tab 2: Klavye Kısayolları (with QKeySequenceEdit matching screenshot)
    auto* t2 = new QWidget(this);
    auto* l2 = new QVBoxLayout(t2);
    auto addHkRow = [&](QCheckBox*& chk, QKeySequenceEdit*& edit, const QString& label, bool on, const std::string& seq) {
        auto* row = new QHBoxLayout();
        chk = new QCheckBox(label, t2);
        chk->setChecked(on);
        edit = new QKeySequenceEdit(QKeySequence::fromString(QString::fromStdString(seq)), t2);
        edit->setEnabled(on);
        connect(chk, &QCheckBox::toggled, edit, &QWidget::setEnabled);
        row->addWidget(chk, 1);
        row->addWidget(edit, 1);
        l2->addLayout(row);
    };
    addHkRow(chkPrimaryHk_, keyPrimary_, WToQ(LText(lang, L"Genel klavye kısayolu", L"General hotkey")),
             working_.primaryHotkeyEnabled, working_.primaryHotkey);
    addHkRow(chkInstantSave_, keyInstantSave_, WToQ(LText(lang, L"Tam ekran görüntüsünü anında kaydet", L"Instant save of the fullscreen")),
             working_.instantFullScreenEnabled, working_.instantSaveHotkey);
    addHkRow(chkInstantUpload_, keyInstantUpload_, WToQ(LText(lang, L"Tam ekran görüntüsünü anında yükle", L"Instant upload of the fullscreen")),
             working_.instantUploadEnabled, working_.instantUploadHotkey);
    chkSecondaryHk_ = new QCheckBox(WToQ(LText(lang, L"Yedek kısayol (Ctrl + Shift + S) aktif", L"Secondary hotkey (Ctrl + Shift + S)")), t2);
    chkSecondaryHk_->setChecked(working_.secondaryHotkeyEnabled);
    l2->addSpacing(8);
    l2->addWidget(chkSecondaryHk_);
    l2->addStretch();

    // Tab 3: Dosya Türü
    auto* t3 = new QWidget(this);
    auto* l3 = new QVBoxLayout(t3);
    auto* f3 = new QFormLayout();
    comboFormat_ = new QComboBox(t3);
    comboFormat_->addItem(QStringLiteral("PNG (.png)"), QStringLiteral("png"));
    comboFormat_->addItem(QStringLiteral("JPEG (.jpg)"), QStringLiteral("jpg"));
    comboFormat_->addItem(QStringLiteral("BMP (.bmp)"), QStringLiteral("bmp"));
    comboFormat_->setCurrentIndex(working_.defaultFormat == "jpg" ? 1 : (working_.defaultFormat == "bmp" ? 2 : 0));

    auto* qRow = new QHBoxLayout();
    sliderQuality_ = new QSlider(Qt::Horizontal, t3);
    sliderQuality_->setRange(10, 100);
    sliderQuality_->setValue(working_.jpegQuality);
    lblQualityVal_ = new QLabel(QStringLiteral("%1%").arg(working_.jpegQuality), t3);
    connect(sliderQuality_, &QSlider::valueChanged, this, [this](int v) { lblQualityVal_->setText(QStringLiteral("%1%").arg(v)); });
    qRow->addWidget(sliderQuality_);
    qRow->addWidget(lblQualityVal_);

    auto* dirRow = new QHBoxLayout();
    editDefaultDir_ = new QLineEdit(QString::fromStdString(working_.defaultSaveDir), t3);
    auto* btnDir = new QPushButton(WToQ(LText(lang, L"Gözat...", L"Browse...")), t3);
    connect(btnDir, &QPushButton::clicked, this, &PosixSettingsDialog::OnBrowseFolder);
    dirRow->addWidget(editDefaultDir_);
    dirRow->addWidget(btnDir);

    f3->addRow(WToQ(LText(lang, L"Varsayılan dosya formatı:", L"Default file format:")), comboFormat_);
    f3->addRow(WToQ(LText(lang, L"JPEG kalitesi:", L"JPEG quality:")), qRow);
    f3->addRow(WToQ(LText(lang, L"Varsayılan kayıt klasörü:", L"Default save folder:")), dirRow);
    l3->addLayout(f3);
    l3->addStretch();

    // Tab 4: Vekil Sunucu
    auto* t4 = new QWidget(this);
    auto* l4 = new QVBoxLayout(t4);
    radProxyNone_ = new QRadioButton(WToQ(LText(lang, L"Vekil sunucu yok", L"No proxy")), t4);
    radProxySystem_ = new QRadioButton(WToQ(LText(lang, L"Sistem vekil sunucu ayarlarını kullan", L"Use system proxy settings")), t4);
    radProxyManual_ = new QRadioButton(WToQ(LText(lang, L"Manuel HTTP/HTTPS vekil sunucu", L"Manual HTTP/HTTPS proxy")), t4);
    if (working_.proxyMode == "none") radProxyNone_->setChecked(true);
    else if (working_.proxyMode == "manual") radProxyManual_->setChecked(true);
    else radProxySystem_->setChecked(true);

    l4->addWidget(radProxyNone_);
    l4->addWidget(radProxySystem_);
    l4->addWidget(radProxyManual_);

    auto* f4 = new QFormLayout();
    editProxyHost_ = new QLineEdit(QString::fromStdString(working_.proxyHost), t4);
    editProxyPort_ = new QLineEdit(QString::number(working_.proxyPort), t4);
    chkProxyAuth_ = new QCheckBox(WToQ(LText(lang, L"Kimlik doğrulama kullan", L"Use proxy authentication")), t4);
    chkProxyAuth_->setChecked(working_.proxyUseAuth);
    editProxyUser_ = new QLineEdit(QString::fromStdString(working_.proxyUser), t4);
    editProxyPass_ = new QLineEdit(QString::fromStdString(working_.proxyPass), t4);
    editProxyPass_->setEchoMode(QLineEdit::Password);

    f4->addRow(WToQ(LText(lang, L"Sunucu:", L"Host:")), editProxyHost_);
    f4->addRow(QStringLiteral("Port:"), editProxyPort_);
    l4->addLayout(f4);
    l4->addWidget(chkProxyAuth_);
    auto* f4b = new QFormLayout();
    f4b->addRow(WToQ(LText(lang, L"Kullanıcı Adı:", L"Username:")), editProxyUser_);
    f4b->addRow(WToQ(LText(lang, L"Parola:", L"Password:")), editProxyPass_);
    l4->addLayout(f4b);
    l4->addStretch();

    connect(radProxyNone_, &QRadioButton::toggled, this, &PosixSettingsDialog::RefreshProxyUi);
    connect(radProxySystem_, &QRadioButton::toggled, this, &PosixSettingsDialog::RefreshProxyUi);
    connect(radProxyManual_, &QRadioButton::toggled, this, &PosixSettingsDialog::RefreshProxyUi);
    connect(chkProxyAuth_, &QCheckBox::toggled, this, &PosixSettingsDialog::RefreshProxyUi);

    tabs_->addTab(t0, WToQ(LText(lang, L"Genel", L"General")));
    tabs_->addTab(t1, QStringLiteral("Google Drive"));
    tabs_->addTab(t2, WToQ(LText(lang, L"Klavye Kısayolları", L"Hotkeys")));
    tabs_->addTab(t3, WToQ(LText(lang, L"Dosya Türü", L"Formats")));
    tabs_->addTab(t4, WToQ(LText(lang, L"Vekil Sunucu", L"Proxy")));

    mainLay->addWidget(tabs_);

    auto* bot = new QHBoxLayout();
    bot->addStretch();
    btnOk_ = new QPushButton(WToQ(LText(lang, L"Tamam", L"OK")), this);
    btnOk_->setDefault(true);
    auto* btnCancel = new QPushButton(WToQ(LText(lang, L"İptal", L"Cancel")), this);
    bot->addWidget(btnOk_);
    bot->addWidget(btnCancel);
    mainLay->addLayout(bot);

    connect(btnOk_, &QPushButton::clicked, this, &PosixSettingsDialog::OnSave);
    connect(btnCancel, &QPushButton::clicked, this, &QDialog::reject);

    RefreshConnectionUi();
    RefreshLinkModeUi();
    RefreshProxyUi();
}

void PosixSettingsDialog::RefreshConnectionUi() {
    const std::string& lang = working_.language;
    if (oauthRunning_) {
        btnConnect_->setText(WToQ(LText(lang, L"İptal Et", L"Cancel")));
        btnDisconnect_->setEnabled(false);
        btnOk_->setEnabled(false);
    } else {
        btnConnect_->setText(working_.IsConnected()
            ? WToQ(LText(lang, L"Hesabı Yeniden Bağla (Tarayıcıda Aç)", L"Reconnect Account (Open Browser)"))
            : WToQ(LText(lang, L"Google Hesabını Bağla (Tarayıcıda Aç)", L"Connect Google Account (Open Browser)")));
        btnDisconnect_->setEnabled(working_.IsConnected());
        btnOk_->setEnabled(true);
        if (working_.IsConnected()) {
            QString st = WToQ(LText(lang, L"Durum: Bağlı", L"Status: Connected"));
            if (!working_.accountEmail.empty()) {
                st += QStringLiteral(" (") + QString::fromStdString(working_.accountEmail) + QStringLiteral(")");
            }
            lblConnStatus_->setText(st);
        } else {
            lblConnStatus_->setText(WToQ(LText(lang, L"Durum: Bağlı değil", L"Status: Not connected")));
        }
    }
}

void PosixSettingsDialog::RefreshLinkModeUi() {
    bool priv = (comboShareMode_->currentIndex() == 1);
    if (priv) comboLinkMode_->setCurrentIndex(0);
    comboLinkMode_->setEnabled(!priv);
}

void PosixSettingsDialog::RefreshProxyUi() {
    bool man = radProxyManual_->isChecked();
    bool auth = man && chkProxyAuth_->isChecked();
    editProxyHost_->setEnabled(man);
    editProxyPort_->setEnabled(man);
    chkProxyAuth_->setEnabled(man);
    editProxyUser_->setEnabled(auth);
    editProxyPass_->setEnabled(auth);
}

void PosixSettingsDialog::OnImportJson() {
    QString path = QFileDialog::getOpenFileName(this, QStringLiteral("OAuth JSON"), QString(), QStringLiteral("JSON (*.json)"));
    if (path.isEmpty()) return;
    std::string cid, csec;
    QString err;
    if (!ImportPosixClientSecretJsonFile(path, cid, csec, err)) {
        QMessageBox::critical(this, QStringLiteral("OpenLightshot"), err);
        return;
    }
    working_.clientId = cid;
    working_.clientSecret = csec;
    editClientId_->setText(QString::fromStdString(cid));
    editClientSecret_->setText(QString::fromStdString(csec));
    QMessageBox::information(this, QStringLiteral("OpenLightshot"),
        WToQ(LText(working_.language, L"OAuth istemci bilgileri yüklendi.", L"OAuth credentials imported.")));
}

void PosixSettingsDialog::OnShowGuide() {
    QMessageBox::information(this, QStringLiteral("Google Drive OAuth"),
        QStringLiteral("1. console.cloud.google.com -> Yeni proje olusturun.\n"
                       "2. Google Drive API'yi etkinlestirin.\n"
                       "3. OAuth consent screen (External) -> Test users'a Gmail adresinizi ekleyin.\n"
                       "4. Credentials -> OAuth client ID (Desktop app) -> client_secret_*.json indirin.\n"
                       "5. 'OAuth JSON Yukle...' ile secip 'Google Hesabini Bagla'ya tiklayin."));
}

void PosixSettingsDialog::OnCopyAppsScript() {
    QGuiApplication::clipboard()->setText(QString::fromUtf8(kAppsScriptCode));
    QMessageBox::information(this, QStringLiteral("OpenLightshot — Apps Script"),
        WToQ(LText(working_.language,
            L"Apps Script kodu panoya kopyalandı! '2. script.google.com Aç' ile yeni proje oluşturup yapıştırın ve Web App (Anyone) olarak dağıtın.",
            L"Apps Script code copied! Open script.google.com, paste into a new project, and deploy as Web App (Anyone).")));
}

void PosixSettingsDialog::OnTestAppsScript() {
    QString url = editScriptUrl_->text().trimmed();
    btnTestScript_->setEnabled(false);
    QString err;
    bool ok = oauthClient_->TestAppsScriptBridge(url, err);
    btnTestScript_->setEnabled(true);
    if (ok) {
        QMessageBox::information(this, QStringLiteral("OpenLightshot"),
            WToQ(LText(working_.language, L"Apps Script bağlantısı başarılı!", L"Apps Script connection succeeded!")));
    } else {
        QMessageBox::critical(this, QStringLiteral("Apps Script Test"), err);
    }
}

void PosixSettingsDialog::OnBrowseFolder() {
    QString dir = QFileDialog::getExistingDirectory(this, WToQ(LText(working_.language, L"Klasör Seç", L"Select Folder")));
    if (!dir.isEmpty()) editDefaultDir_->setText(dir);
}

void PosixSettingsDialog::OnToggleConnect() {
    if (oauthRunning_) {
        oauthClient_->CancelOAuth();
        return;
    }
    working_.driveAuthMode = radModeScript_->isChecked() ? "apps_script" : "oauth";
    working_.appsScriptUrl = editScriptUrl_->text().trimmed().toStdString();
    working_.appsScriptToken = editScriptToken_->text().toStdString();
    working_.clientId = editClientId_->text().trimmed().toStdString();
    working_.clientSecret = editClientSecret_->text().trimmed().toStdString();
    if (working_.clientId.empty()) {
        if (QMessageBox::question(this, QStringLiteral("OpenLightshot — Google Drive"),
                WToQ(LText(working_.language,
                    L"Tarayıcıdan Google oturumu açmak için önce bir Google OAuth Client ID gerekir (tek seferlik, ücretsiz).\n\nGoogle Cloud Console varsayılan tarayıcınızda açılsın mı?",
                    L"A Google OAuth Client ID is required once to open Google sign-in in your browser.\n\nOpen Google Cloud Console now?"))) == QMessageBox::Yes) {
            QDesktopServices::openUrl(QUrl(QStringLiteral("https://console.cloud.google.com/apis/credentials")));
        }
        return;
    }
    oauthRunning_ = true;
    RefreshConnectionUi();
    QString err;
    bool ok = oauthClient_->StartOAuthFlow(working_, err);
    oauthRunning_ = false;
    RefreshConnectionUi();
    if (ok) {
        QMessageBox::information(this, QStringLiteral("OpenLightshot"),
            WToQ(LText(working_.language, L"Google Drive hesabı başarıyla bağlandı!", L"Google Drive connected!")));
    } else {
        QMessageBox::critical(this, QStringLiteral("OpenLightshot"), err);
    }
}

void PosixSettingsDialog::OnSave() {
    working_.autoCopyLink = chkAutoCopy_->isChecked();
    working_.autoCloseUploadWindow = chkAutoClose_->isChecked();
    working_.showCopyNotification = chkShowNotif_->isChecked();
    working_.rememberSelection = chkRememberSel_->isChecked();
    working_.captureCursor = chkCaptureCursor_->isChecked();
    working_.language = comboLang_->currentData().toString().toStdString();

    working_.driveAuthMode = radModeScript_->isChecked() ? "apps_script" : "oauth";
    working_.appsScriptUrl = editScriptUrl_->text().trimmed().toStdString();
    working_.appsScriptToken = editScriptToken_->text().toStdString();
    working_.clientId = editClientId_->text().trimmed().toStdString();
    working_.clientSecret = editClientSecret_->text().trimmed().toStdString();
    std::string nf = editFolder_->text().trimmed().toStdString();
    if (nf.empty()) nf = "OpenLightshot";
    if (nf != working_.driveFolderName) {
        working_.driveFolderName = nf;
        working_.driveFolderId.clear();
    }
    working_.shareMode = (comboShareMode_->currentIndex() == 1) ? "private" : "public";
    working_.linkMode = (comboLinkMode_->currentIndex() == 1) ? "direct" : "view";
    working_.openBrowserAfterUpload = chkOpenBrowser_->isChecked();

    working_.primaryHotkeyEnabled = chkPrimaryHk_->isChecked();
    working_.primaryHotkey = keyPrimary_->keySequence().toString().toStdString();
    working_.instantFullScreenEnabled = chkInstantSave_->isChecked();
    working_.instantSaveHotkey = keyInstantSave_->keySequence().toString().toStdString();
    working_.instantUploadEnabled = chkInstantUpload_->isChecked();
    working_.instantUploadHotkey = keyInstantUpload_->keySequence().toString().toStdString();
    working_.secondaryHotkeyEnabled = chkSecondaryHk_->isChecked();

    working_.defaultFormat = comboFormat_->currentData().toString().toStdString();
    working_.jpegQuality = sliderQuality_->value();
    working_.defaultSaveDir = editDefaultDir_->text().trimmed().toStdString();

    if (radProxyNone_->isChecked()) working_.proxyMode = "none";
    else if (radProxyManual_->isChecked()) working_.proxyMode = "manual";
    else working_.proxyMode = "system";
    working_.proxyHost = editProxyHost_->text().trimmed().toStdString();
    int pp = editProxyPort_->text().toInt();
    working_.proxyPort = (pp > 0 && pp <= 65535) ? pp : 8080;
    working_.proxyUseAuth = chkProxyAuth_->isChecked();
    working_.proxyUser = editProxyUser_->text().trimmed().toStdString();
    working_.proxyPass = editProxyPass_->text().toStdString();

    SetPosixAutoStartEnabled(chkAutoStart_->isChecked(), QCoreApplication::applicationFilePath().toStdString());
    SavePosixConfig(working_);
    emit configSaved(working_);
    accept();
}

// ================= PosixHistoryDialog =================

PosixHistoryDialog::PosixHistoryDialog(const std::string& lang, QWidget* parent)
    : QDialog(parent), lang_(lang) {

    setWindowTitle(WToQ(LText(lang_, L"OpenLightshot — Yükleme Geçmişi", L"OpenLightshot — Upload History")));
    resize(780, 420);

    auto* lay = new QVBoxLayout(this);
    table_ = new QTableWidget(0, 5, this);
    table_->setHorizontalHeaderLabels({
        WToQ(LText(lang_, L"Tarih", L"Date")),
        WToQ(LText(lang_, L"Dosya Adı", L"File Name")),
        WToQ(LText(lang_, L"Boyut", L"Size")),
        WToQ(LText(lang_, L"Erişim", L"Access")),
        QStringLiteral("Link")
    });
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->horizontalHeader()->setStretchLastSection(true);
    lay->addWidget(table_);

    auto* row = new QHBoxLayout();
    auto* btnCopy = new QPushButton(WToQ(LText(lang_, L"Linki Kopyala", L"Copy Link")), this);
    auto* btnOpen = new QPushButton(WToQ(LText(lang_, L"Tarayıcıda Aç", L"Open in Browser")), this);
    auto* btnClear = new QPushButton(WToQ(LText(lang_, L"Geçmişi Temizle", L"Clear History")), this);
    auto* btnClose = new QPushButton(WToQ(LText(lang_, L"Kapat", L"Close")), this);
    row->addWidget(btnCopy);
    row->addWidget(btnOpen);
    row->addWidget(btnClear);
    row->addStretch();
    row->addWidget(btnClose);
    lay->addLayout(row);

    connect(btnCopy, &QPushButton::clicked, this, [this]() {
        int r = table_->currentRow();
        if (r >= 0 && static_cast<size_t>(r) < entries_.size()) {
            QGuiApplication::clipboard()->setText(QString::fromStdString(entries_[r].url));
        }
    });
    connect(btnOpen, &QPushButton::clicked, this, [this]() {
        int r = table_->currentRow();
        if (r >= 0 && static_cast<size_t>(r) < entries_.size()) {
            QDesktopServices::openUrl(QUrl(QString::fromStdString(entries_[r].url)));
        }
    });
    connect(table_, &QTableWidget::cellDoubleClicked, this, [this](int r, int) {
        if (r >= 0 && static_cast<size_t>(r) < entries_.size()) {
            QDesktopServices::openUrl(QUrl(QString::fromStdString(entries_[r].url)));
        }
    });
    connect(btnClear, &QPushButton::clicked, this, [this]() {
        ClearPosixHistory();
        Reload();
    });
    connect(btnClose, &QPushButton::clicked, this, &QDialog::accept);

    Reload();
}

void PosixHistoryDialog::Reload() {
    LoadPosixHistory(entries_);
    table_->setRowCount(static_cast<int>(entries_.size()));
    for (size_t i = 0; i < entries_.size(); ++i) {
        const auto& e = entries_[i];
        int r = static_cast<int>(i);
        table_->setItem(r, 0, new QTableWidgetItem(QString::fromStdString(e.timestampIso)));
        table_->setItem(r, 1, new QTableWidgetItem(QString::fromStdString(e.fileName)));
        table_->setItem(r, 2, new QTableWidgetItem(QStringLiteral("%1x%2").arg(e.width).arg(e.height)));
        table_->setItem(r, 3, new QTableWidgetItem(e.shareMode == "private"
            ? WToQ(LText(lang_, L"Kilitli (Özel)", L"Locked (Private)"))
            : WToQ(LText(lang_, L"Kilitsiz (Açık)", L"Unlocked (Public)"))));
        table_->setItem(r, 4, new QTableWidgetItem(QString::fromStdString(e.url)));
    }
}

} // namespace ols
