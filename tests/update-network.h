// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <cstring>

namespace test {
// Deliver replies synchronously, including a last chunk available only on finished().
class Reply final : public QNetworkReply {
public:
    Reply(QObject *parent,const QNetworkRequest &req):QNetworkReply(parent){
        setRequest(req);setUrl(req.url());open(ReadOnly);
        connect(this,&QNetworkReply::redirectAllowed,this,[this]{allowed=true;});
    }
    void abort() override {
        if(isFinished())return;
        aborted=true;setFinished(true);emit finished();
    }
    void headers(int status,const QByteArray &range={},qint64 length=-1){
        if(isFinished())return;
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute,status);
        if(!range.isEmpty())setRawHeader("Content-Range",range);
        if(length>=0)setRawHeader("Content-Length",QByteArray::number(length));
        emit metaDataChanged();
    }
    void chunk(const QByteArray &bytes){
        if(!attribute(QNetworkRequest::HttpStatusCodeAttribute).isValid())headers(200);
        if(isFinished())return;
        buffer+=bytes;emit readyRead();
    }
    void finish(const QByteArray &bytes,int status=0){
        if(status||!attribute(QNetworkRequest::HttpStatusCodeAttribute).isValid())headers(status?status:200);
        if(isFinished())return;
        buffer+=bytes;
        setFinished(true);emit finished();
    }
    void interrupt(NetworkError reason){
        if(isFinished())return;
        setError(reason,"Simulated interruption");setFinished(true);
        emit errorOccurred(reason);emit finished();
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
    QList<QPointer<Reply>> replies;
    QList<Reply*> pending() const {
        QList<Reply*> result;
        for(const auto &r:replies)if(r&&!r->isFinished())result.append(r.data());
        return result;
    }
    QNetworkReply *createRequest(Operation,const QNetworkRequest &req,QIODevice *) override {
        ++requests;
        current=new Reply(this,req);
        replies.append(current);
        return current;
    }
};
} // namespace test
