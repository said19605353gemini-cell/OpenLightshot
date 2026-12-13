#include "posix_gdrive.h"
#include "../crypto_util.h"
#include "../json_util.h"

#include <QDesktopServices>
#include <QEventLoop>
#include <QFile>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

namespace ols {

void ApplyPosixProxy(const PosixConfig& cfg) {
    if (cfg.proxyMode == "none") {
        QNetworkProxyFactory::setUseSystemConfiguration(false);
        QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    } else if (cfg.proxyMode == "manual" && !cfg.proxyHost.empty() && cfg.proxyPort > 0) {
        QNetworkProxyFactory::setUseSystemConfiguration(false);
        QNetworkProxy proxy(
            QNetworkProxy::HttpProxy,
            QString::fromStdString(cfg.proxyHost),
            static_cast<quint16>(cfg.proxyPort));
        if (cfg.proxyUseAuth && !cfg.proxyUser.empty()) {
            proxy.setUser(QString::fromStdString(cfg.proxyUser));
            proxy.setPassword(QString::fromStdString(cfg.proxyPass));
        }
        QNetworkProxy::setApplicationProxy(proxy);
    } else {
        QNetworkProxy::setApplicationProxy(QNetworkProxy());
        QNetworkProxyFactory::setUseSystemConfiguration(true);
    }
}

bool ImportPosixClientSecretJsonFile(
    const QString& filePath,
    std::string& outClientId,
    std::string& outClientSecret,
    QString& outError) {

    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        outError = QStringLiteral("Seçilen JSON dosyası okunamadı.");
        return false;
    }
    QByteArray data = f.readAll();
    JsonValue root;
    std::string err;
    if (!JsonValue::Parse(std::string(data.constData(), static_cast<size_t>(data.size())), root, &err) || !root.IsObject()) {
        outError = QStringLiteral("Geçersiz JSON dosyası: ") + QString::fromStdString(err);
        return false;
    }
    const JsonValue* block = nullptr;
    if (root.Has("installed") && root.Get("installed").IsObject()) block = &root.Get("installed");
    else if (root.Has("web") && root.Get("web").IsObject()) block = &root.Get("web");
    else if (root.Has("client_id")) block = &root;

    if (!block) {
        outError = QStringLiteral("JSON içinde 'installed' veya 'web' OAuth istemci bilgisi bulunamadı.");
        return false;
    }
    std::string cid = block->Get("client_id").AsString();
    std::string csec = block->Get("client_secret").AsString();
    if (cid.empty()) {
        outError = QStringLiteral("JSON içinde client_id alanı boş.");
        return false;
    }
    outClientId = cid;
    outClientSecret = csec;
    return true;
}

PosixGoogleDriveClient::PosixGoogleDriveClient(QObject* parent) : QObject(parent) {}

void PosixGoogleDriveClient::CancelOAuth() {
    oauthCancelled_ = true;
}

QString PosixGoogleDriveClient::ExtractError(const HttpRes& r) {
    if (!r.networkError.isEmpty() && r.status == 0) return r.networkError;
    JsonValue doc;
    if (JsonValue::Parse(std::string(r.body.constData(), static_cast<size_t>(r.body.size())), doc) && doc.IsObject()) {
        if (doc.Has("error_description")) return QString::fromStdString(doc.Get("error_description").AsString());
        const JsonValue& e = doc.Get("error");
        if (e.IsString()) return QString::fromStdString(e.AsString());
        if (e.IsObject() && e.Has("message")) return QString::fromStdString(e.Get("message").AsString());
    }
    return QStringLiteral("HTTP %1").arg(r.status);
}

PosixGoogleDriveClient::HttpRes PosixGoogleDriveClient::DoGet(const QString& url, const QString& bearerToken) {
    QNetworkAccessManager nam;
    QNetworkRequest req{ QUrl(url) };
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    if (!bearerToken.isEmpty()) {
        req.setRawHeader("Authorization", "Bearer " + bearerToken.toUtf8());
    }
    QEventLoop loop;
    QNetworkReply* rep = nam.get(req);
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, rep, &QNetworkReply::abort);
    connect(rep, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(30000);
    loop.exec();

    HttpRes res;
    res.status = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    res.body = rep->readAll();
    if (rep->error() != QNetworkReply::NoError) res.networkError = rep->errorString();
    rep->deleteLater();
    return res;
}

PosixGoogleDriveClient::HttpRes PosixGoogleDriveClient::DoPostForm(const QString& url, const QByteArray& form) {
    QNetworkAccessManager nam;
    QNetworkRequest req{ QUrl(url) };
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded; charset=utf-8");
    QEventLoop loop;
    QNetworkReply* rep = nam.post(req, form);
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, rep, &QNetworkReply::abort);
    connect(rep, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(30000);
    loop.exec();

    HttpRes res;
    res.status = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    res.body = rep->readAll();
    if (rep->error() != QNetworkReply::NoError) res.networkError = rep->errorString();
    rep->deleteLater();
    return res;
}

PosixGoogleDriveClient::HttpRes PosixGoogleDriveClient::DoPostJson(const QString& url, const QByteArray& json, const QString& bearerToken) {
    QNetworkAccessManager nam;
    QNetworkRequest req{ QUrl(url) };
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json; charset=utf-8");
    if (!bearerToken.isEmpty()) {
        req.setRawHeader("Authorization", "Bearer " + bearerToken.toUtf8());
    }
    QEventLoop loop;
    QNetworkReply* rep = nam.post(req, json);
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, rep, &QNetworkReply::abort);
    connect(rep, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(30000);
    loop.exec();

    HttpRes res;
    res.status = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    res.body = rep->readAll();
    if (rep->error() != QNetworkReply::NoError) res.networkError = rep->errorString();
    rep->deleteLater();
    return res;
}

PosixGoogleDriveClient::HttpRes PosixGoogleDriveClient::DoPostMultipart(
    const QString& url, const QByteArray& metaJson, const QByteArray& pngBytes, const QString& bearerToken) {

    QByteArray boundary = "openlightshot_boundary_" + QByteArray::fromStdString(GenerateOAuthState());
    QByteArray payload;
    payload += "--" + boundary + "\r\n";
    payload += "Content-Type: application/json; charset=UTF-8\r\n\r\n";
    payload += metaJson + "\r\n";
    payload += "--" + boundary + "\r\n";
    payload += "Content-Type: image/png\r\n\r\n";
    payload += pngBytes + "\r\n";
    payload += "--" + boundary + "--\r\n";

    QNetworkAccessManager nam;
    QNetworkRequest req{ QUrl(url) };
    req.setHeader(QNetworkRequest::ContentTypeHeader, "multipart/related; boundary=" + boundary);
    req.setRawHeader("Authorization", "Bearer " + bearerToken.toUtf8());
    QEventLoop loop;
    QNetworkReply* rep = nam.post(req, payload);
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, rep, &QNetworkReply::abort);
    connect(rep, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(60000);
    loop.exec();

    HttpRes res;
    res.status = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    res.body = rep->readAll();
    if (rep->error() != QNetworkReply::NoError) res.networkError = rep->errorString();
    rep->deleteLater();
    return res;
}

bool PosixGoogleDriveClient::StartOAuthFlow(PosixConfig& cfg, QString& outError, QObject*) {
    if (cfg.clientId.empty()) {
        outError = QStringLiteral("Google OAuth Client ID ayarlanmamış.");
        return false;
    }

    oauthCancelled_ = false;
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost, 0)) {
        outError = QStringLiteral("Yerel OAuth sunucusu başlatılamadı.");
        return false;
    }

    quint16 port = server.serverPort();
    std::string redirectUri = "http://127.0.0.1:" + std::to_string(port) + "/callback";
    std::string verifier = GeneratePkceCodeVerifier();
    std::string challenge = ComputePkceCodeChallengeS256(verifier);
    std::string state = GenerateOAuthState();

    std::string authUrl =
        "https://accounts.google.com/o/oauth2/v2/auth?"
        "client_id=" + UrlEncode(cfg.clientId) +
        "&redirect_uri=" + UrlEncode(redirectUri) +
        "&response_type=code"
        "&scope=" + UrlEncode("https://www.googleapis.com/auth/drive.file") +
        "&access_type=offline"
        "&prompt=consent"
        "&code_challenge=" + UrlEncode(challenge) +
        "&code_challenge_method=S256"
        "&state=" + UrlEncode(state);

    emit statusChanged(QStringLiteral("Tarayıcıda Google girişi bekleniyor..."));
    if (!QDesktopServices::openUrl(QUrl(QString::fromStdString(authUrl)))) {
        outError = QStringLiteral("Tarayıcı açılamadı.");
        return false;
    }

    QString authCode;
    QString oauthErr;
    bool gotCallback = false;
    QEventLoop loop;
    QTimer pollTimer;
    pollTimer.setInterval(150);
    int elapsedMs = 0;

    connect(&server, &QTcpServer::newConnection, [&]() {
        while (server.hasPendingConnections()) {
            QTcpSocket* sock = server.nextPendingConnection();
            sock->waitForReadyRead(2000);
            QByteArray raw = sock->readAll();
            QList<QByteArray> parts = raw.split(' ');
            if (parts.size() >= 2 && parts[1].startsWith("/callback")) {
                QUrl url("http://127.0.0.1" + QString::fromUtf8(parts[1]));
                QUrlQuery q(url);
                QString errP = q.queryItemValue("error");
                QString stP = q.queryItemValue("state");
                QString cdP = q.queryItemValue("code");

                bool ok = false;
                QByteArray html;
                if (!errP.isEmpty()) {
                    oauthErr = QStringLiteral("Google yetkilendirme reddedildi: ") + errP;
                    html = "<html><body><h2>Yetkilendirme Iptal Edildi</h2></body></html>";
                } else if (stP != QString::fromStdString(state)) {
                    oauthErr = QStringLiteral("OAuth state doğrulaması başarısız.");
                    html = "<html><body><h2>Guvenlik Hatasi</h2></body></html>";
                } else if (cdP.isEmpty()) {
                    oauthErr = QStringLiteral("Yetkilendirme kodu alınamadı.");
                    html = "<html><body><h2>Eksik Kod</h2></body></html>";
                } else {
                    ok = true;
                    authCode = cdP;
                    html = "<!DOCTYPE html><html><head><meta charset='utf-8'></head>"
                           "<body style='font-family:sans-serif;text-align:center;padding:48px;background:#1e1e24;color:#fff;'>"
                           "<h2>Google Drive Bağlantısı Tamamlandı!</h2>"
                           "<p>OpenLightshot hesabınıza başarıyla bağlandı. Bu sekmeyi kapatabilirsiniz.</p>"
                           "</body></html>";
                }

                QByteArray hdr = QByteArray("HTTP/1.1 ") + (ok ? "200 OK" : "400 Bad Request") +
                    "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " +
                    QByteArray::number(html.size()) + "\r\nConnection: close\r\n\r\n";
                sock->write(hdr + html);
                sock->flush();
                sock->disconnectFromHost();
                gotCallback = true;
                loop.quit();
            } else {
                sock->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                sock->disconnectFromHost();
            }
            sock->deleteLater();
        }
    });

    connect(&pollTimer, &QTimer::timeout, [&]() {
        elapsedMs += 150;
        if (oauthCancelled_) {
            oauthErr = QStringLiteral("Bağlantı iptal edildi.");
            loop.quit();
        } else if (elapsedMs >= 180000) {
            oauthErr = QStringLiteral("Google girişi zaman aşımına uğradı.");
            loop.quit();
        }
    });
    pollTimer.start();
    loop.exec();
    server.close();

    if (!gotCallback || !oauthErr.isEmpty()) {
        outError = oauthErr.isEmpty() ? QStringLiteral("Bağlantı tamamlanamadı.") : oauthErr;
        return false;
    }

    emit statusChanged(QStringLiteral("Erişim anahtarı alınıyor..."));
    std::string form =
        "code=" + UrlEncode(authCode.toStdString()) +
        "&client_id=" + UrlEncode(cfg.clientId) +
        "&redirect_uri=" + UrlEncode(redirectUri) +
        "&grant_type=authorization_code"
        "&code_verifier=" + UrlEncode(verifier);
    if (!cfg.clientSecret.empty()) {
        form += "&client_secret=" + UrlEncode(cfg.clientSecret);
    }

    HttpRes tok = DoPostForm("https://oauth2.googleapis.com/token", QByteArray::fromStdString(form));
    if (!tok.ok()) {
        outError = QStringLiteral("Token alma hatası: ") + ExtractError(tok);
        return false;
    }

    JsonValue tokDoc;
    if (!JsonValue::Parse(std::string(tok.body.constData(), static_cast<size_t>(tok.body.size())), tokDoc) ||
        tokDoc.Get("access_token").AsString().empty()) {
        outError = QStringLiteral("Token yanıtı geçersiz.");
        return false;
    }

    cfg.accessToken = tokDoc.Get("access_token").AsString();
    std::string newRef = tokDoc.Get("refresh_token").AsString();
    if (!newRef.empty()) cfg.refreshToken = newRef;
    cfg.tokenExpiryEpoch = CurrentUnixSeconds() + tokDoc.Get("expires_in").AsInt64(3600);
    cfg.driveFolderId.clear();

    HttpRes about = DoGet(
        "https://www.googleapis.com/drive/v3/about?fields=user(emailAddress,displayName)",
        QString::fromStdString(cfg.accessToken));
    if (about.ok()) {
        JsonValue doc;
        if (JsonValue::Parse(std::string(about.body.constData(), static_cast<size_t>(about.body.size())), doc)) {
            std::string email = doc.Get("user").Get("emailAddress").AsString();
            if (!email.empty()) cfg.accountEmail = email;
        }
    }
    SavePosixConfig(cfg);
    return true;
}

bool PosixGoogleDriveClient::EnsureValidToken(PosixConfig& cfg, bool forceRefresh, QString& outError) {
    if (!cfg.IsConnected()) {
        outError = QStringLiteral("Google Drive hesabı bağlı değil.");
        return false;
    }
    if (!forceRefresh && !cfg.accessToken.empty() && cfg.tokenExpiryEpoch > CurrentUnixSeconds() + 60) {
        return true;
    }
    if (cfg.refreshToken.empty() || cfg.clientId.empty()) {
        outError = QStringLiteral("Oturum süresi doldu. Lütfen Google hesabını yeniden bağlayın.");
        return false;
    }

    std::string form =
        "client_id=" + UrlEncode(cfg.clientId) +
        "&refresh_token=" + UrlEncode(cfg.refreshToken) +
        "&grant_type=refresh_token";
    if (!cfg.clientSecret.empty()) form += "&client_secret=" + UrlEncode(cfg.clientSecret);

    HttpRes r = DoPostForm("https://oauth2.googleapis.com/token", QByteArray::fromStdString(form));
    if (!r.ok()) {
        outError = QStringLiteral("Oturum yenileme hatası: ") + ExtractError(r);
        return false;
    }
    JsonValue doc;
    if (!JsonValue::Parse(std::string(r.body.constData(), static_cast<size_t>(r.body.size())), doc) ||
        doc.Get("access_token").AsString().empty()) {
        outError = QStringLiteral("Yenileme yanıtı geçersiz.");
        return false;
    }
    cfg.accessToken = doc.Get("access_token").AsString();
    cfg.tokenExpiryEpoch = CurrentUnixSeconds() + doc.Get("expires_in").AsInt64(3600);
    SavePosixConfig(cfg);
    return true;
}

bool PosixGoogleDriveClient::FindOrCreateFolder(PosixConfig& cfg, QString& outFolderId, QString& outError, int* outStatus) {
    if (outStatus) *outStatus = 0;
    QString bearer = QString::fromStdString(cfg.accessToken);
    if (!cfg.driveFolderId.empty()) {
        HttpRes chk = DoGet(
            "https://www.googleapis.com/drive/v3/files/" + QString::fromStdString(UrlEncode(cfg.driveFolderId)) + "?fields=id,trashed",
            bearer);
        if (chk.status == 401) {
            if (outStatus) *outStatus = 401;
            return false;
        }
        if (chk.ok()) {
            JsonValue d;
            if (JsonValue::Parse(std::string(chk.body.constData(), static_cast<size_t>(chk.body.size())), d) &&
                !d.Get("trashed").AsBool(false)) {
                outFolderId = QString::fromStdString(cfg.driveFolderId);
                return true;
            }
        }
        cfg.driveFolderId.clear();
    }

    std::string folderName = cfg.driveFolderName.empty() ? "OpenLightshot" : cfg.driveFolderName;
    std::string esc;
    for (char c : folderName) {
        if (c == '\\' || c == '\'') esc.push_back('\\');
        esc.push_back(c);
    }
    std::string q = "mimeType='application/vnd.google-apps.folder' and name='" + esc + "' and trashed=false";
    HttpRes sr = DoGet(
        "https://www.googleapis.com/drive/v3/files?q=" + QString::fromStdString(UrlEncode(q)) + "&fields=files(id)&pageSize=1",
        bearer);
    if (outStatus) *outStatus = sr.status;
    if (!sr.ok()) {
        outError = QStringLiteral("Klasör arama hatası: ") + ExtractError(sr);
        return false;
    }
    JsonValue sDoc;
    if (JsonValue::Parse(std::string(sr.body.constData(), static_cast<size_t>(sr.body.size())), sDoc)) {
        const auto& arr = sDoc.Get("files").AsArray();
        if (!arr.empty() && !arr[0].Get("id").AsString().empty()) {
            cfg.driveFolderId = arr[0].Get("id").AsString();
            outFolderId = QString::fromStdString(cfg.driveFolderId);
            SavePosixConfig(cfg);
            return true;
        }
    }

    JsonValue meta = JsonValue::MakeObject();
    meta.Set("name", JsonValue(folderName));
    meta.Set("mimeType", JsonValue("application/vnd.google-apps.folder"));
    HttpRes cr = DoPostJson(
        "https://www.googleapis.com/drive/v3/files?fields=id",
        QByteArray::fromStdString(meta.Dump(false)),
        bearer);
    if (outStatus) *outStatus = cr.status;
    if (!cr.ok()) {
        outError = QStringLiteral("Klasör oluşturma hatası: ") + ExtractError(cr);
        return false;
    }
    JsonValue cDoc;
    if (!JsonValue::Parse(std::string(cr.body.constData(), static_cast<size_t>(cr.body.size())), cDoc) ||
        cDoc.Get("id").AsString().empty()) {
        outError = QStringLiteral("Klasör ID alınamadı.");
        return false;
    }
    cfg.driveFolderId = cDoc.Get("id").AsString();
    outFolderId = QString::fromStdString(cfg.driveFolderId);
    SavePosixConfig(cfg);
    return true;
}

bool PosixGoogleDriveClient::TestAppsScriptBridge(const QString& url, QString& outError) {
    QString trimmed = url.trimmed();
    if (!trimmed.startsWith(QStringLiteral("https://"))) {
        outError = QStringLiteral("URL 'https://' ile başlamalıdır.");
        return false;
    }
    HttpRes r = DoGet(trimmed);
    if (!r.ok()) {
        outError = ExtractError(r);
        return false;
    }
    JsonValue doc;
    if (!JsonValue::Parse(std::string(r.body.constData(), static_cast<size_t>(r.body.size())), doc) ||
        !doc.IsObject() || !doc.Get("ok").AsBool(false)) {
        outError = QStringLiteral("Geçersiz yanıt. Web App erişiminin 'Herkes (Anyone)' olduğundan emin olun.");
        return false;
    }
    return true;
}

bool PosixGoogleDriveClient::UploadScreenshot(
    PosixConfig& cfg,
    const QByteArray& pngBytes,
    const std::string& fileName,
    PosixDriveResult& outResult,
    QString& outError) {

    ApplyPosixProxy(cfg);
    if (cfg.driveAuthMode == "apps_script") {
        if (cfg.appsScriptUrl.empty()) {
            outError = QStringLiteral("Apps Script Web App URL'si ayarlanmamış.");
            return false;
        }
        emit statusChanged(QStringLiteral("Apps Script üzerinden Google Drive'a yükleniyor..."));
        bool makePublic = (cfg.shareMode != "private");

        JsonValue req = JsonValue::MakeObject();
        req.Set("fileName", JsonValue(fileName));
        req.Set("folderName", JsonValue(cfg.driveFolderName.empty() ? std::string("OpenLightshot") : cfg.driveFolderName));
        req.Set("shareMode", JsonValue(makePublic ? std::string("public") : std::string("private")));
        req.Set("linkMode", JsonValue(cfg.linkMode));
        req.Set("token", JsonValue(cfg.appsScriptToken));
        req.Set("imageBase64", JsonValue(Base64Encode(
            reinterpret_cast<const uint8_t*>(pngBytes.constData()),
            static_cast<size_t>(pngBytes.size()))));

        HttpRes r = DoPostJson(
            QString::fromStdString(cfg.appsScriptUrl),
            QByteArray::fromStdString(req.Dump(false)),
            QString());
        if (!r.ok()) {
            outError = QStringLiteral("Apps Script hatası: ") + ExtractError(r);
            return false;
        }
        JsonValue doc;
        if (!JsonValue::Parse(std::string(r.body.constData(), static_cast<size_t>(r.body.size())), doc) ||
            !doc.IsObject() || !doc.Get("ok").AsBool(false)) {
            std::string msg = doc.Get("error").AsString();
            outError = msg.empty()
                ? QStringLiteral("Apps Script geçersiz yanıt döndürdü.")
                : QStringLiteral("Apps Script hatası: ") + QString::fromStdString(msg);
            return false;
        }
        outResult.fileId = doc.Get("id").AsString();
        outResult.fileName = doc.Get("name").AsStringOr(fileName);
        outResult.viewUrl = doc.Get("viewUrl").AsString();
        outResult.publicUrl = doc.Get("publicUrl").AsString();
        if (outResult.publicUrl.empty()) outResult.publicUrl = outResult.viewUrl;
        outResult.isPublic = doc.Has("isPublic") ? doc.Get("isPublic").AsBool(makePublic) : makePublic;
        return !outResult.publicUrl.empty();
    }

    emit statusChanged(QStringLiteral("Google Drive oturumu doğrulanıyor..."));
    if (!EnsureValidToken(cfg, false, outError)) return false;

    for (int attempt = 0; attempt < 2; ++attempt) {
        emit statusChanged(QStringLiteral("Hedef klasör hazırlanıyor..."));
        QString folderId;
        int fStatus = 0;
        if (!FindOrCreateFolder(cfg, folderId, outError, &fStatus)) {
            if (fStatus == 401 && attempt == 0) {
                outError.clear();
                if (EnsureValidToken(cfg, true, outError)) continue;
            }
            return false;
        }

        emit statusChanged(QStringLiteral("Ekran görüntüsü Google Drive'a yükleniyor..."));
        JsonValue meta = JsonValue::MakeObject();
        meta.Set("name", JsonValue(fileName));
        JsonValue parents = JsonValue::MakeArray();
        parents.Push(JsonValue(folderId.toStdString()));
        meta.Set("parents", parents);

        QString bearer = QString::fromStdString(cfg.accessToken);
        HttpRes up = DoPostMultipart(
            "https://www.googleapis.com/upload/drive/v3/files?uploadType=multipart&fields=id,name,webViewLink",
            QByteArray::fromStdString(meta.Dump(false)),
            pngBytes,
            bearer);
        if (up.status == 401 && attempt == 0) {
            if (EnsureValidToken(cfg, true, outError)) continue;
            return false;
        }
        if (!up.ok()) {
            outError = QStringLiteral("Yükleme hatası: ") + ExtractError(up);
            return false;
        }

        JsonValue upDoc;
        if (!JsonValue::Parse(std::string(up.body.constData(), static_cast<size_t>(up.body.size())), upDoc) ||
            upDoc.Get("id").AsString().empty()) {
            outError = QStringLiteral("Yüklenen dosya ID'si alınamadı.");
            return false;
        }

        std::string fileId = upDoc.Get("id").AsString();
        std::string webView = upDoc.Get("webViewLink").AsString();
        bool makePublic = (cfg.shareMode != "private");

        if (makePublic) {
            emit statusChanged(QStringLiteral("Kilitsiz (herkese açık) paylaşım linki oluşturuluyor..."));
            JsonValue perm = JsonValue::MakeObject();
            perm.Set("role", JsonValue("reader"));
            perm.Set("type", JsonValue("anyone"));
            HttpRes pr = DoPostJson(
                "https://www.googleapis.com/drive/v3/files/" + QString::fromStdString(UrlEncode(fileId)) + "/permissions",
                QByteArray::fromStdString(perm.Dump(false)),
                bearer);
            if (!pr.ok()) {
                outError = QStringLiteral("Herkese açık izin hatası: ") + ExtractError(pr);
                return false;
            }
        } else {
            emit statusChanged(QStringLiteral("Kilitli (özel) Google Drive linki hazırlanıyor..."));
        }

        outResult.fileId = fileId;
        outResult.fileName = upDoc.Get("name").AsStringOr(fileName);
        outResult.isPublic = makePublic;
        outResult.viewUrl = !webView.empty()
            ? webView
            : ("https://drive.google.com/file/d/" + fileId + "/view?usp=sharing");
        if (makePublic && cfg.linkMode == "direct") {
            outResult.publicUrl = "https://lh3.googleusercontent.com/d/" + fileId;
        } else {
            outResult.publicUrl = "https://drive.google.com/file/d/" + fileId + "/view?usp=sharing";
        }
        return true;
    }
    return false;
}

} // namespace ols
