// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QCryptographicHash>
#include <QNetworkAccessManager>
#include <QSaveFile>
#include <QUrl>
#include <memory>

namespace oe {
enum class UpdatePackage { Mac, WindowsSetup, WindowsPortable };

struct Release {
    QString version, fileName;
    qint64 size=0;
    QByteArray sha256;
    QUrl page() const;
    QUrl downloadUrl() const;
    bool downloadable() const {return !sha256.isEmpty();}
};

// An empty version means the installed version is current. Newer unsigned
// releases are visible, but can never enter the download/install path.
Release selectRelease(const QByteArray &json,UpdatePackage package,const QString &installed,QString &error);

class UpdateClient final : public QObject {
    Q_OBJECT
public:
    explicit UpdateClient(QObject *parent=nullptr,QNetworkAccessManager *manager=nullptr);
    ~UpdateClient() override;
    void check(UpdatePackage package,const QString &installed);
    void download(const Release &release,const QString &destination);
    void cancel();
signals:
    void checked(const oe::Release &release);
    void progress(qint64 bytes);
    void downloaded();
    void failed(const QString &message);
private:
    enum class Request { Feed, Signature, Package };
    void get(Request request,const QUrl &url);
    void receive();
    void finish();
    void fail(const QString &message);
    QNetworkAccessManager *network;
    QNetworkReply *reply=nullptr;
    Request request=Request::Feed;
    QByteArray data;
    UpdatePackage package=UpdatePackage::Mac;
    QString installed,destination;
    Release release;
    std::unique_ptr<QSaveFile> file;
    QCryptographicHash hash{QCryptographicHash::Sha256};
};
} // namespace oe
