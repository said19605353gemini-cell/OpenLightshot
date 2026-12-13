#pragma once

#include "posix_config.h"
#include <QByteArray>
#include <QObject>
#include <QString>

namespace ols {

struct PosixDriveResult {
    std::string fileId;
    std::string fileName;
    std::string publicUrl;
    std::string viewUrl;
    bool isPublic = true;
};

bool ImportPosixClientSecretJsonFile(
    const QString& filePath,
    std::string& outClientId,
    std::string& outClientSecret,
    QString& outError);

void ApplyPosixProxy(const PosixConfig& cfg);

class PosixGoogleDriveClient : public QObject {
    Q_OBJECT
public:
    explicit PosixGoogleDriveClient(QObject* parent = nullptr);

    bool StartOAuthFlow(PosixConfig& cfg, QString& outError, QObject* statusReceiver = nullptr);
    void CancelOAuth();
    bool TestAppsScriptBridge(const QString& url, QString& outError);

    bool UploadScreenshot(
        PosixConfig& cfg,
        const QByteArray& pngBytes,
        const std::string& fileName,
        PosixDriveResult& outResult,
        QString& outError);

signals:
    void statusChanged(const QString& status);

private:
    struct HttpRes {
        int status = 0;
        QByteArray body;
        QString networkError;
        bool ok() const { return status >= 200 && status < 300; }
    };

    HttpRes DoGet(const QString& url, const QString& bearerToken = QString());
    HttpRes DoPostForm(const QString& url, const QByteArray& form);
    HttpRes DoPostJson(const QString& url, const QByteArray& json, const QString& bearerToken);
    HttpRes DoPostMultipart(const QString& url, const QByteArray& metaJson, const QByteArray& pngBytes, const QString& bearerToken);

    bool EnsureValidToken(PosixConfig& cfg, bool forceRefresh, QString& outError);
    bool FindOrCreateFolder(PosixConfig& cfg, QString& outFolderId, QString& outError, int* outStatus);
    static QString ExtractError(const HttpRes& r);

    bool oauthCancelled_ = false;
};

} // namespace ols
