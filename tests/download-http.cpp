// SPDX-License-Identifier: GPL-3.0-only
#include "packagedownload.h"
#include "updateclient.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <array>

namespace {
// Exercise Qt's real HTTP connection pool without consulting a proxy or DNS.
class LocalNetwork final : public QNetworkAccessManager {
public:
    LocalNetwork(quint16 port,QObject *parent)
        :QNetworkAccessManager(parent),url(QString("http://127.0.0.1:%1/update.bin").arg(port)){
        setProxy(QNetworkProxy::NoProxy);
    }
private:
    QNetworkReply *createRequest(Operation op,const QNetworkRequest &request,QIODevice *body) override {
        QNetworkRequest local(request);
        local.setUrl(url);
        return QNetworkAccessManager::createRequest(op,local,body);
    }
    const QUrl url;
};
}

int main(int argc,char **argv){
    constexpr int lanes=32,prefix=4096,bytes=10*1024*1024+1,part=(bytes+lanes-1)/lanes;
    QCoreApplication app(argc,argv);
    QTemporaryDir temp;
    QTcpServer server;
    server.setProxy(QNetworkProxy::NoProxy);
    server.setMaxPendingConnections(lanes);
    if(!temp.isValid()||!server.listen(QHostAddress::LocalHost,0)){
        qCritical()<<"Cannot start local download test"<<server.errorString();
        return 1;
    }
    QByteArray payload(bytes,Qt::Uninitialized);
    for(qsizetype i=0;i<payload.size();++i)payload[i]=char((i*131+i/251)&255);
    const oe::Release release{"1.0.0","update.bin",payload.size(),
                              QCryptographicHash::hash(payload,QCryptographicHash::Sha256)};
    const auto destination=temp.filePath(release.fileName);
    std::array<QPointer<QTcpSocket>,lanes> sockets;
    int requests=0,mode=0;
    bool reordered=false,failed=false;
    qint64 received=0;
    auto fail=[&](const QString &why){
        failed=true;
        qCritical()<<why<<"requests"<<requests<<"mode"<<mode<<"received"<<received;
        app.exit(1);
    };
    auto range=[&](int index){
        return QByteArray::number(index*part)+"-"+
               QByteArray::number(qMin<qint64>((index+1)*part,release.size)-1);
    };
    auto sendRest=[&](int index){
        auto *socket=sockets[index].data();
        if(!socket||socket->state()!=QAbstractSocket::ConnectedState){
            fail("Range connection closed prematurely");return;
        }
        socket->write(payload.mid(index*part+prefix,part-prefix));
        socket->disconnectFromHost();
    };
    QObject::connect(&server,&QTcpServer::newConnection,&app,[&]{
        while(auto *socket=server.nextPendingConnection()){
            QObject::connect(socket,&QTcpSocket::readyRead,&app,[&,socket]{
                if(!socket->peek(16384).contains("\r\n\r\n"))return;
                const auto headers=socket->readAll().split('\n');
                QByteArray requested;
                for(const auto &line:headers)
                    if(line.toLower().startsWith("range:"))requested=line.mid(6).trimmed();
                int index=0;
                while(index<lanes&&requested!="bytes="+range(index))++index;
                if(!headers.first().startsWith("GET /update.bin ")||index==lanes||sockets[index]||
                   (requests==0&&index!=0)){
                    fail("Unexpected or duplicate range request");return;
                }
                sockets[index]=socket;
                ++requests;
                const auto size=qMin<qint64>(part,release.size-index*part);
                socket->write("HTTP/1.1 206 Partial Content\r\nConnection: close\r\n"
                              "Content-Length: "+QByteArray::number(size)+"\r\nContent-Range: bytes "+
                              range(index)+"/"+QByteArray::number(release.size)+"\r\n\r\n");
                socket->write(payload.constData()+index*part,prefix);
                // Hold the bodies until 32 distinct TCP requests are active.
                // This also catches limits in the HTTP connection pool.
                if(requests==lanes)sendRest(lanes-1);
            });
        }
    });
    auto finished=[&](bool tail){
        if(reordered)return;
        if(requests!=lanes||!tail){
            fail("The short tail range must finish first");return;
        }
        reordered=true;
        for(int i=lanes-2;i>=0;--i)sendRest(i);
    };
    QThread thread;
    auto *download=new oe::PackageDownload(nullptr);
    download->setNetworkFactory([&,port=server.serverPort()](QObject *parent){
        auto *network=new LocalNetwork(port,parent);
        QObject::connect(network,&QNetworkAccessManager::finished,network,[&](QNetworkReply *reply){
            const bool tail=reply->error()==QNetworkReply::NoError&&
                            reply->request().rawHeader("Range")=="bytes="+range(lanes-1);
            QMetaObject::invokeMethod(&app,[&,tail]{finished(tail);},Qt::QueuedConnection);
        });
        return network;
    });
    download->setMaxConnections(lanes);
    QObject::connect(download,&oe::PackageDownload::transferMode,&app,[&](int n){mode=qMax(mode,n);});
    QObject::connect(download,&oe::PackageDownload::progress,&app,[&](qint64 bytes){
        if(bytes<received||bytes>release.size)fail("Invalid aggregate progress");
        received=bytes;
    });
    QObject::connect(download,&oe::PackageDownload::failed,&app,fail);
    QObject::connect(download,&oe::PackageDownload::downloaded,&app,[&]{
        QFile file(destination);
        if(failed||!reordered||requests!=lanes||mode!=lanes||received!=release.size||
           !file.open(QIODevice::ReadOnly)||file.readAll()!=payload){
            fail("Incomplete or corrupt multi-connection download");return;
        }
        qInfo()<<"Verified 32 concurrent HTTP connections, out-of-order replies and a short tail";
        app.exit(0);
    });
    QTimer::singleShot(15000,&app,[&]{fail("Local HTTP test timed out");});
    download->moveToThread(&thread);
    QObject::connect(&thread,&QThread::finished,download,&QObject::deleteLater);
    QObject::connect(&thread,&QThread::started,download,[&]{
        download->start(release,destination);
    },Qt::QueuedConnection);
    thread.start();
    const int code=app.exec();
    thread.quit();
    thread.wait();
    return code;
}
