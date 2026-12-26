// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <cstring>

namespace test {
// Deliver replies synchronously, including a last chunk available only on finished().
class Reply final : public QNetworkReply {
public:
    Reply(QObject *parent,const QNetworkRequest &req):QNetworkReply(parent){
        setRequest(req);setUrl(req.url());open(ReadOnly);
        connect(this,&QNetworkReply::redirectAllowed,this,[this]{allowed=true;});
    }
    void abort() override {aborted=true;setFinished(true);emit finished();}
    void chunk(const QByteArray &bytes){buffer+=bytes;emit readyRead();}
    void finish(const QByteArray &bytes,int status=200){
        buffer+=bytes;setAttribute(QNetworkRequest::HttpStatusCodeAttribute,status);
        setFinished(true);emit finished();
    }
    qint64 bytesAvailable() const override {return buffer.size()+QNetworkReply::bytesAvailable();}
    bool aborted=false,allowed=false;
private:
    QByteArray buffer;
    qint64 readData(char *dest,qint64 limit) override {
        const auto size=qMin<qint64>(buffer.size(),limit);
        std::memcpy(dest,buffer.constData(),size);
        buffer.remove(0,size);
        return size;
    }
};
class Network final : public QNetworkAccessManager {
public:
    Reply *current=nullptr;
    int requests=0;
    QNetworkReply *createRequest(Operation,const QNetworkRequest &req,QIODevice *) override {
        ++requests;
        return current=new Reply(this,req);
    }
};
} // namespace test
