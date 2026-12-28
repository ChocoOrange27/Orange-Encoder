// SPDX-License-Identifier: GPL-3.0-only
#include "packagedownload.h"
#include "updatenetwork.h"
#include <QTimer>
#include <array>
#include <utility>

namespace oe {
namespace {
constexpr qint64 MiB=1024*1024;
constexpr int perPool=4;
const auto invalidPackage=QStringLiteral("安装包不完整或校验失败，已丢弃本次下载。");
const auto writeError=QStringLiteral("无法保存安装包，请检查可用磁盘空间。");

QByteArray bounds(qint64 first,qint64 end){
    return QByteArray::number(first)+"-"+QByteArray::number(end-1);
}
bool retryable(QNetworkReply *r,int status){
    if(status>=400)return status==408||status==500||status==502||status==503||status==504;
    switch(r->error()){
    case QNetworkReply::TimeoutError:
    case QNetworkReply::OperationCanceledError: // Qt's transfer timeout aborts the reply.
    case QNetworkReply::RemoteHostClosedError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::NetworkSessionFailedError:
        return true;
    default:return false;
    }
}
}

PackageDownload::PackageDownload(QNetworkAccessManager *manager,QObject *parent)
    :QObject(parent),injected(manager){}
PackageDownload::~PackageDownload(){cancel();}

void PackageDownload::cancel(){
    ++generation;
    for(auto &part:parts){
        if(auto *r=part.reply){
            r->disconnect(this);
            if(!r->isFinished())r->abort();
            r->deleteLater();
        }
    }
    parts.clear();
    file.reset();
    progressClock.invalidate();
    next=received=0;
}
void PackageDownload::fail(const QString &message){
    cancel();
    emit failed(message);
}
bool PackageDownload::openFile(){
    hash.reset();
    file=std::make_unique<QSaveFile>(destination);
    if(file->open(QIODevice::WriteOnly))return true;
    fail("无法创建下载文件，请检查可用磁盘空间。");
    return false;
}
void PackageDownload::start(const Release &update,const QString &path){
    cancel();
    if(!update.downloadable()){fail(invalidPackage);return;}
    release=update;
    destination=path;
    url=release.downloadUrl();
    if(!openFile())return;
    connections=1;
    mode=maxConnections>1&&release.size>=4*MiB?Mode::Probe:Mode::Single;
    // Bound the reorder buffer even with 32 connections and very large packages.
    // Use at least 256 KiB per part except for the tail.
    blockSize=mode==Mode::Single?release.size:
        qBound<qint64>(MiB/4,(release.size+maxConnections-1)/maxConnections,
                       qMin(2*MiB,32*MiB/maxConnections));
    const auto id=generation;
    emit transferMode(1);
    if(id==generation)schedule();
}
void PackageDownload::single(){
    // A later response ignored Range. Throw away the incomplete staging file
    // and outstanding replies before issuing one ordinary GET.
    cancel();
    if(!openFile())return;
    mode=Mode::Single;
    connections=1;
    blockSize=release.size;
    const auto id=generation;
    emit transferMode(1);
    if(id==generation)emit progress(0);
    if(id==generation)schedule();
}
void PackageDownload::schedule(){
    // Each manager owns an independent HTTP connection pool. A single manager
    // queues same-host requests, so raising just the number of replies would
    // not actually give us 16 or 32 simultaneous connections.
    std::array<int,32/perPool> busy{};
    int active=0;
    for(const auto &p:std::as_const(parts)){
        if(!p.complete){++busy[p.pool];++active;}
    }
    // A slow earlier range may hold back hashing. Keep only a bounded window
    // of completed ranges while still allowing the other connections to run.
    while(next<release.size&&active<connections&&parts.size()<connections+4){
        int pool=0;
        while(busy[pool]>=perPool)++pool;
        ++busy[pool];++active;
        const auto start=next;
        next=qMin(start+blockSize,release.size);
        auto &part=parts[start];
        part.end=next;
        part.pool=pool;
        issue(start);
    }
}
void PackageDownload::issue(qint64 start){
    auto &part=parts[start];
    auto *network=injected;
    if(!network){
        while(pools.size()<=part.pool)
            pools.append(factory?factory(this):new QNetworkAccessManager(this));
        network=pools[part.pool];
    }
    auto req=updates::request(url,30000);
    req.setRawHeader("Accept-Encoding","identity");
    if(mode!=Mode::Single){
        req.setRawHeader("Range","bytes="+bounds(start,part.end));
        // Use distinct connections instead of multiplexing every range over
        // one HTTP/2 stream pool, including after an HTTPS redirect.
        req.setAttribute(QNetworkRequest::Http2AllowedAttribute,false);
    }
    ++part.attempts;
    auto *r=part.reply=network->get(req);
    r->setReadBufferSize(256*1024);
    connect(r,&QNetworkReply::redirected,this,[this,start,r](const QUrl &nextUrl){
        if(!current(start,r))return;
        if(updates::trustedRedirect(nextUrl))r->redirectAllowed();
        else fail("更新地址不受信任，已停止下载。");
    });
    connect(r,&QNetworkReply::metaDataChanged,this,[this,start,r]{headers(start,r);});
    connect(r,&QIODevice::readyRead,this,[this,start,r]{receive(start,r);});
    connect(r,&QNetworkReply::finished,this,[this,start,r]{finish(start,r);});
}
bool PackageDownload::current(qint64 start,QNetworkReply *r) const{
    const auto it=parts.constFind(start);
    return it!=parts.cend()&&it->reply==r;
}
bool PackageDownload::headers(qint64 start,QNetworkReply *r){
    if(!current(start,r))return false;
    auto &part=parts[start];
    if(part.ready)return true;
    const int status=r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if(mode!=Mode::Single&&(status==416||status==501||(status==200&&mode==Mode::Parallel))){
        single();return false;
    }
    if(status!=200&&status!=206)return false; // including intermediate redirects
    if(status==200&&mode==Mode::Probe){
        // No range support. The entire body is already on its way.
        mode=Mode::Single;
        part.end=next=release.size;
    }
    const auto range=r->rawHeader("Content-Range").trimmed().toLower();
    const auto coding=r->rawHeader("Content-Encoding").trimmed().toLower();
    const auto length=r->rawHeader("Content-Length");
    if((!coding.isEmpty()&&coding!="identity")||
       (!length.isEmpty()&&length.toLongLong()!=part.end-start)||
       (mode==Mode::Single?(status!=200||!range.isEmpty()):
        (status!=206||range!="bytes "+bounds(start,part.end)+"/"+QByteArray::number(release.size)))){
        fail("更新服务器返回的分段范围或长度不正确，已停止下载。");return false;
    }
    part.ready=true;
    if(mode==Mode::Probe){
        mode=Mode::Parallel;
        connections=qMin<qint64>(maxConnections,(release.size+blockSize-1)/blockSize);
        // Reuse only the validated final HTTPS address for this transfer.
        // No need for every part to request a fresh GitHub redirect.
        if(updates::trustedRedirect(r->url()))url=r->url();
        schedule();
        emit transferMode(connections);
    }
    return current(start,r);
}
bool PackageDownload::append(const QByteArray &bytes){
    if(file->write(bytes)!=bytes.size()){fail(writeError);return false;}
    hash.addData(bytes);
    return true;
}
void PackageDownload::receive(qint64 start,QNetworkReply *r){
    if(!headers(start,r)){
        if(current(start,r))r->readAll(); // discard error/redirect bodies
        return;
    }
    const auto data=r->readAll();
    if(data.isEmpty())return;
    auto &part=parts[start];
    const bool singleStream=mode==Mode::Single;
    const qint64 count=(singleStream?file->pos():part.bytes.size())+data.size();
    if(count>part.end-start){fail(invalidPackage);return;}
    if(singleStream){
        if(!append(data))return;
    }else{
        if(part.bytes.isEmpty())part.bytes.reserve(part.end-start);
        part.bytes+=data;
    }
    // A retried part replaces its old data. Never double-count those bytes.
    if(count>part.credited){
        received+=count-part.credited;
        part.credited=count;
        // Coalesce cross-thread notifications, keeping the first and last.
        if(!progressClock.isValid()||progressClock.elapsed()>=50||received==release.size){
            progressClock.start();
            emit progress(received);
        }
    }
}
void PackageDownload::finish(qint64 start,QNetworkReply *r){
    if(!current(start,r))return;
    const int status=r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if(r->bytesAvailable())receive(start,r);
    if(!current(start,r))return; // cancellation or synchronous replacement
    if(!parts[start].ready)headers(start,r);
    if(!current(start,r))return;
    auto &part=parts[start];
    const bool interrupted=r->error()!=QNetworkReply::NoError||!part.ready;
    const bool shortPart=mode!=Mode::Single&&part.bytes.size()!=part.end-start;
    if(mode!=Mode::Single&&part.attempts<3&&(retryable(r,status)||(!interrupted&&shortPart))){
        part.bytes.clear();
        part.ready=false;
        part.reply=nullptr;
        r->disconnect(this);
        r->deleteLater();
        const auto id=generation;
        QTimer::singleShot(250*part.attempts,this,[this,id,start]{
            if(id==generation)issue(start);
        });
        return;
    }
    if(interrupted){fail(updates::error(r));return;}
    if(shortPart){fail(invalidPackage);return;}
    part.complete=true;
    part.reply=nullptr;
    r->disconnect(this);
    r->deleteLater();
    if(mode==Mode::Single){commit();return;}
    while(!parts.isEmpty()&&parts.first().complete){
        if(!append(parts.first().bytes))return;
        parts.erase(parts.begin());
    }
    if(parts.isEmpty()&&next==release.size){commit();return;}
    schedule();
}
void PackageDownload::commit(){
    if(file->pos()!=release.size||hash.result()!=release.sha256){fail(invalidPackage);return;}
    if(!file->commit()){fail(writeError);return;}
    cancel();
    emit downloaded();
}
} // namespace oe
