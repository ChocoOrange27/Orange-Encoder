// SPDX-License-Identifier: GPL-3.0-only
#include "updateclient.h"
#include "updatesignature.h"
#include "packagedownload.h"
#include "updatenetwork.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QVersionNumber>
#include <utility>

namespace oe {
namespace {
const QString repo="https://github.com/ChocoOrange27/Orange-Encoder/releases";
const QUrl feed("https://api.github.com/repos/ChocoOrange27/Orange-Encoder/releases?per_page=100");
constexpr qint64 maxFeed=8*1024*1024, maxPackage=512*1024*1024, signatureSize=384;
QString suffix(UpdatePackage package){
    switch(package){
    case UpdatePackage::Mac:return "macos-arm64.dmg";
    case UpdatePackage::WindowsSetup:return "windows-x64-setup.exe";
    case UpdatePackage::WindowsPortable:return "windows-x64.zip";
    }
    return {};
}
}
QUrl Release::page() const {return QUrl(version.isEmpty()?repo:repo+"/tag/v"+version);}
QUrl Release::downloadUrl() const {return QUrl(repo+"/download/v"+version+"/"+fileName);}
bool Release::downloadable() const {
    return sha256.size()==32&&size>0&&size<=maxPackage;
}

Release selectRelease(const QByteArray &json,UpdatePackage package,const QString &installed,QString &error){
    // Releases can be published out of version order and for only one OS.
    static const QRegularExpression tag(R"(\Av(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\.(0|[1-9][0-9]{0,8})\z)");
    static const QRegularExpression digest(R"(\Asha256:([0-9a-f]{64})\z)");
    error.clear();
    const auto doc=QJsonDocument::fromJson(json);
    if(!doc.isArray()){
        error="无法读取 GitHub 发布信息，请稍后重试。";return {};
    }
    Release best;
    auto newest=QVersionNumber::fromString(installed);
    bool found=false;
    for(const auto &entry:doc.array()){
        const auto item=entry.toObject();
        if(item["draft"].toBool(true)||item["prerelease"].toBool(true))continue;
        const auto name=item["tag_name"].toString();
        if(!tag.match(name).hasMatch())continue;
        Release candidate;
        candidate.version=name.mid(1);
        candidate.fileName="Orange-Encoder-"+candidate.version+"-"+suffix(package);
        QJsonObject asset;
        bool hasSignature=false;
        for(const auto &value:item["assets"].toArray()){
            const auto obj=value.toObject();
            if(obj["state"]!="uploaded")continue;
            if(obj["name"]==candidate.fileName)asset=obj;
            if(obj["name"]==candidate.fileName+".sig" && obj["size"].toInteger()==signatureSize)
                hasSignature=true;
        }
        if(asset.isEmpty())continue;
        found=true;
        const auto version=QVersionNumber::fromString(candidate.version);
        if(version<=newest)continue;
        newest=version;
        candidate.size=asset["size"].toInteger();
        const auto match=digest.match(asset["digest"].toString());
        if(hasSignature&&candidate.size>0&&candidate.size<=maxPackage&&match.hasMatch())
            candidate.sha256=QByteArray::fromHex(match.captured(1).toLatin1());
        best=candidate;
    }
    if(!found)error="暂时找不到适用于此版本的安装包，请查看发布页。";
    return best;
}

UpdateClient::UpdateClient(QObject *parent,QNetworkAccessManager *manager)
    :QObject(parent),network(manager),injected(manager!=nullptr){}
UpdateClient::~UpdateClient(){cancel();}
void UpdateClient::cancel(){
    if(auto *r=std::exchange(reply,nullptr)){
        r->disconnect(this);
        r->abort();
        r->deleteLater();
    }
    stopPackage();
    data.clear();
}
void UpdateClient::fail(const QString &message){
    cancel();
    emit failed(message);
}
void UpdateClient::check(UpdatePackage kind,const QString &current){
    cancel();
    package=kind;
    installed=current;
    get(Request::Feed,feed);
}
void UpdateClient::download(const Release &update,const QString &path){
    cancel();
    if(!update.downloadable()){fail("缺少更新签名或校验值。");return;}
    release=update;
    destination=path;
    get(Request::Signature,QUrl(release.downloadUrl().toString()+".sig"));
}
void UpdateClient::get(Request kind,const QUrl &url){
    if(!network)network=new QNetworkAccessManager(this);
    request=kind;
    data.clear();
    auto req=updates::request(url,15000);
    if(kind==Request::Feed)req.setRawHeader("Cache-Control","no-cache");
    reply=network->get(req);
    reply->setReadBufferSize(256*1024);
    connect(reply,&QNetworkReply::redirected,this,[this](const QUrl &next){
        if(updates::trustedRedirect(next))reply->redirectAllowed();
        else fail("更新地址不受信任，已停止下载。");
    });
    connect(reply,&QIODevice::readyRead,this,&UpdateClient::receive);
    connect(reply,&QNetworkReply::finished,this,&UpdateClient::finish);
}
void UpdateClient::receive(){
    const auto chunk=reply->readAll();
    if(data.size()+chunk.size()>(request==Request::Feed?maxFeed:signatureSize)){
        fail("发布信息大小异常，已停止下载。");return;
    }
    data+=chunk;
}
void UpdateClient::finish(){
    auto *completed=reply;
    const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if(reply->error()!=QNetworkReply::NoError||status!=200){
        fail(updates::error(reply,request==Request::Feed));
        return;
    }
    if(reply->bytesAvailable())receive();
    // A failure handler may already have cancelled or started a retry.
    if(reply!=completed)return;
    reply->disconnect(this);
    std::exchange(reply,nullptr)->deleteLater();
    if(request==Request::Feed){
        QString error;
        const auto update=selectRelease(data,package,installed,error);
        if(error.isEmpty())emit checked(update);
        else fail(error);
    }else{
        if(!verifyUpdateSignature(release.fileName,release.sha256,data)){
            fail("发布签名校验失败，已停止下载。");return;
        }
        startPackage();
    }
}
void UpdateClient::startPackage(){
    // Injected managers must stay on their owner's thread. In production the
    // HTTP pools, hashing and ordered writes all live off the UI thread.
    auto *job=new PackageDownload(injected?network:nullptr);
    transfer=job;
    job->setMaxConnections(maxConnections);
    const auto id=++generation;
    connect(job,&PackageDownload::transferMode,this,[this,id](int count){
        if(id==generation)emit transferMode(count);
    });
    connect(job,&PackageDownload::progress,this,[this,id](qint64 bytes){
        if(id==generation)emit progress(bytes);
    });
    connect(job,&PackageDownload::failed,this,[this,id](const QString &error){
        if(id==generation)fail(error);
    });
    connect(job,&PackageDownload::downloaded,this,[this,id]{
        if(id!=generation)return;
        stopPackage();
        emit downloaded();
    });
    if(injected){
        job->start(release,destination);
        return;
    }
    job->moveToThread(&worker);
    connect(&worker,&QThread::finished,job,&QObject::deleteLater);
    connect(&worker,&QThread::started,job,[job,update=release,path=destination]{
        job->start(update,path);
    },Qt::QueuedConnection);
    worker.start();
}
void UpdateClient::stopPackage(){
    if(!transfer)return;
    ++generation; // Discard queued notifications from a cancelled transfer.
    auto *job=std::exchange(transfer,nullptr);
    if(injected){
        job->cancel();
        job->deleteLater();
    }else{
        // Release the staging file before the dialog clears its temporary directory.
        worker.quit();
        worker.wait();
    }
}
} // namespace oe
