// SPDX-License-Identifier: GPL-3.0-only
#include "updateclient.h"
#include "updatesignature.h"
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
bool trustedRedirect(const QUrl &url){
    const auto host=url.host();
    return url.scheme()=="https" && url.port(443)==443 && url.userInfo().isEmpty()
        && (host=="github.com" || host=="api.github.com" || host=="release-assets.githubusercontent.com"
            || host=="objects.githubusercontent.com");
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
    :QObject(parent),network(manager){}
UpdateClient::~UpdateClient(){cancel();}
void UpdateClient::cancel(){
    if(auto *r=std::exchange(reply,nullptr)){
        r->disconnect(this);
        r->abort();
        r->deleteLater();
    }
    file.reset();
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
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent","Orange-Encoder-Updater");
    if(kind==Request::Feed)req.setRawHeader("Cache-Control","no-cache");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::UserVerifiedRedirectPolicy);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    req.setMaximumRedirectsAllowed(5);
    req.setTransferTimeout(kind==Request::Package?30000:15000);
    reply=network->get(req);
    reply->setReadBufferSize(256*1024);
    connect(reply,&QNetworkReply::redirected,this,[this](const QUrl &next){
        if(trustedRedirect(next))reply->redirectAllowed();
        else fail("更新地址不受信任，已停止下载。");
    });
    connect(reply,&QIODevice::readyRead,this,&UpdateClient::receive);
    connect(reply,&QNetworkReply::finished,this,&UpdateClient::finish);
}
void UpdateClient::receive(){
    const auto chunk=reply->readAll();
    if(request!=Request::Package){
        if(data.size()+chunk.size()>(request==Request::Feed?maxFeed:signatureSize)){
            fail("发布信息大小异常，已停止下载。");return;
        }
        data+=chunk;
        return;
    }
    if(file->pos()+chunk.size()>release.size){
        fail("安装包超出预期大小，已停止下载。");return;
    }
    if(file->write(chunk)!=chunk.size()){
        fail("无法保存安装包，请检查可用磁盘空间。");return;
    }
    hash.addData(chunk);
    emit progress(file->pos());
}
void UpdateClient::finish(){
    auto *completed=reply;
    const int status=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if(reply->error()!=QNetworkReply::NoError||status!=200){
        if(status==403||status==429)fail("GitHub 暂时限制了请求，请稍后再试。");
        else if(request!=Request::Feed&&(reply->error()==QNetworkReply::ConnectionRefusedError||
                                        reply->error()==QNetworkReply::HostNotFoundError))
            fail("无法连接 GitHub 附件服务。请检查网络、代理和 hosts 中的 release-assets.githubusercontent.com 设置后重试。");
        else if(status&&status!=200)fail(QString("GitHub 返回 HTTP %1，请稍后重试。").arg(status));
        else if(reply->error()==QNetworkReply::SslHandshakeFailedError)
            fail("无法建立与 GitHub 的安全连接，请检查系统时间、网络和证书。");
        else if(reply->error()==QNetworkReply::TimeoutError||reply->error()==QNetworkReply::OperationCanceledError)
            fail("连接 GitHub 超时，请检查网络后重试。");
        else fail("连接 GitHub 失败或下载中断，请检查网络后重试。");
        return;
    }
    if(reply->bytesAvailable())receive();
    // A progress/error handler may already have cancelled or started a retry.
    if(reply!=completed)return;
    reply->disconnect(this);
    std::exchange(reply,nullptr)->deleteLater();
    if(request==Request::Feed){
        QString error;
        const auto update=selectRelease(data,package,installed,error);
        if(error.isEmpty())emit checked(update);
        else fail(error);
    }else if(request==Request::Signature){
        if(!verifyUpdateSignature(release.fileName,release.sha256,data)){
            fail("发布签名校验失败，已停止下载。");return;
        }
        file=std::make_unique<QSaveFile>(destination);
        if(!file->open(QIODevice::WriteOnly)){
            fail("无法创建下载文件，请检查可用磁盘空间。");return;
        }
        hash.reset();
        get(Request::Package,release.downloadUrl());
    }else{
        if(file->pos()!=release.size||hash.result()!=release.sha256){
            fail("安装包不完整或校验失败，已丢弃本次下载。");return;
        }
        if(!file->commit()){fail("无法保存安装包，请检查可用磁盘空间。");return;}
        file.reset();
        emit downloaded();
    }
}
} // namespace oe
