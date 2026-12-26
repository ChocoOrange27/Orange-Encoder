// SPDX-License-Identifier: GPL-3.0-only
#include "updateclient.h"
#include "update-signature-fixture.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QTemporaryDir>
#include <QTimer>
#include <cstring>

using namespace oe;
#define REQUIRE(expr) do{if(!(expr)){qCritical()<<"Failed at line"<<__LINE__<<#expr;return 1;}}while(false)

namespace {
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
    QNetworkReply *createRequest(Operation,const QNetworkRequest &req,QIODevice *) override {
        return current=new Reply(this,req);
    }
};

// Explicit opt-in for checking production connectivity. Never download a package.
int live(){
    UpdateClient client;
    QObject::connect(&client,&UpdateClient::checked,[](const Release &r){
        qInfo()<<r.version<<r.fileName<<r.size<<"signed metadata:"<<r.downloadable();
        QCoreApplication::exit(0);
    });
    QObject::connect(&client,&UpdateClient::failed,[](const QString &s){qCritical()<<s;QCoreApplication::exit(1);});
    QTimer::singleShot(0,&client,[&]{client.check(UpdatePackage::Mac,"0.0.0");});
    QTimer::singleShot(30000,[]{QCoreApplication::exit(2);});
    return QCoreApplication::exec();
}
} // namespace

int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    if(app.arguments().value(1)=="--live")return live();
    const QString mac="macos-arm64.dmg";
    const QByteArray payload="Orange Encoder test\n";
    const auto hash=QCryptographicHash::hash(payload,QCryptographicHash::Sha256);
    auto item=[&](QString version,QString suffix,bool signedAsset=true){
        const auto name="Orange-Encoder-"+version+"-"+suffix;
        QJsonArray assets{QJsonObject{{"name",name},{"size",20},{"state","uploaded"},
            {"browser_download_url","https://example.invalid/evil"},{"digest","sha256:"+QString::fromLatin1(hash.toHex())}}};
        if(signedAsset)assets.append(QJsonObject{{"name",name+".sig"},{"state","uploaded"},{"size",384}});
        return QJsonObject{{"tag_name","v"+version},{"prerelease",false},{"draft",false},{"assets",assets}};
    };
    auto draft=item("9.0.0",mac),beta=item("8.0.0",mac);
    draft["draft"]=true;beta["prerelease"]=true;
    const auto feed=QJsonDocument(QJsonArray{draft,beta,item("7.0.0-rc",mac),item("6.0.0","windows-x64.zip"),
        item("0.9.9",mac),item("0.10.1",mac),item("5.1.2","windows-x64-setup.exe"),item("0.10.0",mac)}).toJson();
    QString error;
    const auto best=selectRelease(feed,UpdatePackage::Mac,"0.9.8",error);
    REQUIRE(error.isEmpty()&&best.version=="0.10.1"&&best.sha256==hash);
    REQUIRE(best.downloadUrl().toString()=="https://github.com/ChocoOrange27/Orange-Encoder/releases/download/v0.10.1/Orange-Encoder-0.10.1-macos-arm64.dmg");
    REQUIRE(selectRelease(feed,UpdatePackage::WindowsSetup,"0.4.1",error).version=="5.1.2");
    REQUIRE(selectRelease(feed,UpdatePackage::WindowsPortable,"0.4.1",error).version=="6.0.0");
    for(auto version:{"0.10.1","1.0.0"})
        REQUIRE(selectRelease(feed,UpdatePackage::Mac,version,error).version.isEmpty()&&error.isEmpty());
    for(auto json:{"not JSON","{}","[]"})
        REQUIRE(selectRelease(json,UpdatePackage::Mac,"0.1.0",error).version.isEmpty()&&!error.isEmpty());
    const auto missing=QJsonDocument(QJsonArray{item("1.0.0",mac,false)}).toJson();
    for(const auto &json:{missing,QByteArray(feed).replace("sha256:","sha256:Z")}){
        const auto result=selectRelease(json,UpdatePackage::Mac,"0.1.0",error);
        REQUIRE(error.isEmpty()&&!result.version.isEmpty()&&!result.downloadable());
    }

    Network net;
    UpdateClient client(nullptr,&net);
    int failures=0,checks=0,downloads=0;
    qint64 progress=0;
    QObject::connect(&client,&UpdateClient::failed,[&](const QString &){++failures;});
    QObject::connect(&client,&UpdateClient::checked,[&](const Release &r){if(r.version==best.version)++checks;});
    QObject::connect(&client,&UpdateClient::downloaded,[&]{++downloads;});
    QObject::connect(&client,&UpdateClient::progress,[&](qint64 bytes){progress=bytes;});
    auto check=[&]{client.check(UpdatePackage::Mac,"0.9.8");};
    check();
    REQUIRE(net.current->url().host()=="api.github.com");
    REQUIRE(net.current->request().attribute(QNetworkRequest::RedirectPolicyAttribute).toInt()
            ==QNetworkRequest::UserVerifiedRedirectPolicy);
    net.current->chunk(feed.left(16));net.current->finish(feed.mid(16));
    REQUIRE(checks==1&&failures==0);
    check();net.current->finish(feed,429);
    REQUIRE(checks==1&&failures==1);
    for(auto url:{"http://github.com/","https://github.com.evil.invalid/","https://github.com:8443/","https://user@github.com/"}){
        const auto before=failures;
        check();emit net.current->redirected(QUrl(url));
        REQUIRE(!net.current->allowed&&net.current->aborted&&failures==before+1);
    }
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString path=dir.filePath("download.bin");
    const auto sig=QByteArray::fromBase64(updateTestSignature);
    const Release release{"0.0.1","test-update.bin",payload.size(),hash};
    failures=0;
    client.download(best,path);
    net.current->finish(sig); // Valid signature, wrong package name.
    REQUIRE(failures==1&&!QFile::exists(path));
    client.download(release,path);
    net.current->chunk(sig+"x");
    REQUIRE(failures==2&&net.current->aborted&&!QFile::exists(path));
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    auto download=[&]{client.download(release,path);net.current->finish(sig);};
    download();
    REQUIRE(net.current->url()==release.downloadUrl());
    emit net.current->redirected(QUrl("https://release-assets.githubusercontent.com/download"));
    REQUIRE(net.current->allowed);
    net.current->chunk(payload.left(5));
    REQUIRE(progress==5&&!QFile::exists(path));
    client.cancel();
    REQUIRE(net.current->aborted&&failures==2&&!downloads&&QDir(dir.path()).isEmpty());
    for(const auto &bad:{payload.left(3),QByteArray(payload.size(),'x'),payload+"x"}){
        const auto before=failures;
        download();net.current->finish(bad);
        REQUIRE(failures==before+1&&!downloads&&QDir(dir.path()).isEmpty());
    }
    download();net.current->chunk(payload.left(7));net.current->finish(payload.mid(7));
    QFile result(path);
    REQUIRE(downloads==1&&progress==payload.size()&&result.open(QIODevice::ReadOnly)&&result.readAll()==payload);
#endif
    return 0;
}
