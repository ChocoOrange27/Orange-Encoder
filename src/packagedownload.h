// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "updateclient.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QMap>
#include <QSaveFile>
#include <functional>
#include <memory>

namespace oe {
// This stage receives only metadata authenticated by UpdateClient. All network
// events, the ordered hash and the staging file belong to one worker thread.
class PackageDownload final : public QObject {
    Q_OBJECT
public:
    explicit PackageDownload(QNetworkAccessManager *network,QObject *parent=nullptr);
    ~PackageDownload() override;
    void setMaxConnections(int count){maxConnections=qBound(1,count,32);}
    using NetworkFactory=std::function<QNetworkAccessManager *(QObject *)>;
    void setNetworkFactory(NetworkFactory create){factory=std::move(create);}
    void start(const Release &release,const QString &destination);
    void cancel();
signals:
    void transferMode(int connections);
    void progress(qint64 bytes);
    void downloaded();
    void failed(const QString &message);
private:
    struct Part {
        qint64 end=0,credited=0; // end is exclusive, credited survives retries
        QByteArray bytes;
        QNetworkReply *reply=nullptr;
        int attempts=0,pool=0;
        bool ready=false,complete=false;
    };
    enum class Mode { Probe, Parallel, Single };
    bool openFile();
    void fail(const QString &message);
    void single();
    void schedule();
    void issue(qint64 start);
    bool headers(qint64 start,QNetworkReply *reply);
    void receive(qint64 start,QNetworkReply *reply);
    void finish(qint64 start,QNetworkReply *reply);
    bool current(qint64 start,QNetworkReply *reply) const;
    bool append(const QByteArray &bytes);
    void commit();
    QNetworkAccessManager *injected;
    NetworkFactory factory;
    QList<QNetworkAccessManager *> pools;
    QMap<qint64,Part> parts;
    Release release;
    QUrl url;
    QString destination;
    std::unique_ptr<QSaveFile> file;
    QCryptographicHash hash{QCryptographicHash::Sha256};
    QElapsedTimer progressClock;
    Mode mode=Mode::Single;
    int maxConnections=8,connections=1;
    quint64 generation=0;
    qint64 blockSize=0,next=0,received=0;
};
} // namespace oe
