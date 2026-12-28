// SPDX-License-Identifier: GPL-3.0-only
#include "updateclient.h"
#include "update-network.h"
#ifdef Q_OS_WIN
#include "update-signature-fixture-windows.h"
#else
#include "update-signature-fixture.h"
#endif
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QSslSocket>
#include <QTemporaryDir>
#include <QTimer>

using namespace oe;
#define REQUIRE(expr) do{if(!(expr)){qCritical()<<"Failed at line"<<__LINE__<<#expr;return 1;}}while(false)

namespace {
// Explicit opt-in for checking production connectivity without downloading.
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
#ifdef Q_OS_WIN
// Use the production discovery, signature, streaming and commit paths. Do not
// launch installers or overwrite a previous run's verification evidence.
int liveWindows(const QString &from,const QString &expected,const QDir &out,const QString &kind){
    REQUIRE(kind.isEmpty()||kind=="setup"||kind=="portable");
    // An explicit proxy for a test network affects this process only. TLS
    // validation, the production redirect allowlist and signatures still apply.
    const QUrl proxy(qEnvironmentVariable("ORANGE_TEST_PROXY"));
    if(!proxy.isEmpty()){
        REQUIRE(proxy.scheme()=="http"&&!proxy.host().isEmpty()&&proxy.port()>0&&proxy.userInfo().isEmpty());
        QNetworkProxy::setApplicationProxy({QNetworkProxy::HttpProxy,proxy.host(),quint16(proxy.port())});
    }
    REQUIRE(QSslSocket::supportsSsl());
    REQUIRE(!from.isEmpty()&&!expected.isEmpty()&&QDir().mkpath(out.absolutePath()));
    qInfo()<<"TLS backend:"<<QSslSocket::activeBackend();
    UpdateClient client;
    if(qEnvironmentVariableIsSet("ORANGE_TEST_CONNECTIONS")){
        const int limit=qEnvironmentVariableIntValue("ORANGE_TEST_CONNECTIONS");
        REQUIRE(limit==1||limit==4||limit==8||limit==16||limit==32);
        client.setMaxConnections(limit);
    }
    QObject::connect(&client,&UpdateClient::transferMode,[](int n){qInfo()<<"Package connection limit:"<<n;});
    UpdatePackage package=kind=="portable"?UpdatePackage::WindowsPortable:UpdatePackage::WindowsSetup;
    Release release;
    bool checkingCurrent=false;
    QString path;
    auto check=[&]{client.check(package,checkingCurrent?expected:from);};
    QObject::connect(&client,&UpdateClient::checked,[&](const Release &r){
        if(checkingCurrent){
            if(!r.version.isEmpty()){
                qCritical()<<"Unexpected newer version"<<r.version;
                QCoreApplication::exit(1);return;
            }
            qInfo()<<"No further update for"<<expected;
            if(!kind.isEmpty()||package==UpdatePackage::WindowsPortable){
                QCoreApplication::exit(0);return;
            }
            package=UpdatePackage::WindowsPortable;
            checkingCurrent=false;
            check();return;
        }
        qInfo()<<"Discovered"<<r.version<<r.fileName<<r.size;
        if(r.version!=expected||!r.downloadable()){
            qCritical()<<"Expected a signed package for"<<expected;
            QCoreApplication::exit(1);return;
        }
        release=r;
        path=out.absoluteFilePath(r.fileName);
        const QFileInfo target(path);
        if(target.exists()||target.isSymLink()){
            qCritical()<<"Destination already exists:"<<path;
            QCoreApplication::exit(1);return;
        }
        client.download(release,path);
    });
    QObject::connect(&client,&UpdateClient::downloaded,[&]{
        QFile file(path);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if(!file.open(QIODevice::ReadOnly)||file.size()!=release.size||
           !hash.addData(&file)||hash.result()!=release.sha256){
            qCritical()<<"File verification failed:"<<path;
            QCoreApplication::exit(1);return;
        }
        qInfo()<<"Signature and SHA-256 verified:"<<hash.result().toHex()<<release.fileName;
        checkingCurrent=true;
        check();
    });
    QObject::connect(&client,&UpdateClient::failed,[](const QString &error){
        qCritical()<<error;QCoreApplication::exit(1);
    });
    QTimer::singleShot(0,&client,check);
    QTimer::singleShot(20*60*1000,[]{qCritical()<<"Live test timed out";QCoreApplication::exit(2);});
    return QCoreApplication::exec();
}
#endif
} // namespace

int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    if(args.size()==2&&args.at(1)=="--live")return live();
#ifdef Q_OS_WIN
    if((args.size()==5||args.size()==6)&&args.at(1)=="--live-windows")
        return liveWindows(args.at(2),args.at(3),QDir(args.at(4)),args.value(5));
#endif
    if(args.size()!=1){
        qCritical()<<"usage: orange_update_tests [--live | --live-windows FROM EXPECTED OUT_DIR [setup|portable]]";
        return 2;
    }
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

    test::Network net;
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
    const auto requests=net.requests;
    for(auto invalid:{Release{"1.0.0","test-update.bin",0,hash},
                     Release{"1.0.0","test-update.bin",512*1024*1024+1,hash},
                     Release{"1.0.0","test-update.bin",20,hash.left(31)}}){
        REQUIRE(!invalid.downloadable());
        client.download(invalid,path);
        REQUIRE(net.requests==requests&&!QFile::exists(path));
    }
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
    // A synchronous restart from the last progress signal must leave the
    // replacement request and its destination untouched.
    const auto restart=QObject::connect(&client,&UpdateClient::progress,[&](qint64){check();});
    const auto before=failures;
    download();net.current->finish(payload);
    QObject::disconnect(restart);
    REQUIRE(failures==before&&!downloads&&QDir(dir.path()).isEmpty());
    REQUIRE(net.current->url().host()=="api.github.com"&&!net.current->aborted);
    net.current->finish(feed);
    REQUIRE(checks==2&&failures==before);
    download();net.current->chunk(payload.left(7));net.current->finish(payload.mid(7));
    QFile result(path);
    REQUIRE(downloads==1&&progress==payload.size()&&result.open(QIODevice::ReadOnly)&&result.readAll()==payload);
#endif
    return 0;
}
