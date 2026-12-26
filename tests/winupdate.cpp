// SPDX-License-Identifier: GPL-3.0-only
#include "update-network.h"
#include "updateclient.h"
#include "updatedialog.h"
#include "winupdate.h"
#include <QApplication>
#include <QDialog>
#include <QFileInfo>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>

#define REQUIRE(expr) do{if(!(expr)){qCritical()<<"Failed at line"<<__LINE__<<#expr;return 1;}}while(false)

// Run with the packaged Windows plug-ins, using only a private INI directory.
// The installer regression runs this binary as OrangeEncoder.exe in the test
// installation. The portable test runs it separately, outside that directory.
int main(int argc,char **argv){
    QApplication app(argc,argv);
    QTemporaryDir scratch;
    REQUIRE(scratch.isValid()&&app.arguments().size()==3);
    for(auto scope:{QSettings::UserScope,QSettings::SystemScope})
        QSettings::setPath(QSettings::IniFormat,scope,scratch.path());
    const bool installed=app.arguments()[1]=="--installed";
    REQUIRE(installed||app.arguments()[1]=="--portable");
    REQUIRE(oe::isWindowsInstallation()==installed);
    const auto path=app.arguments()[2];
    QFile payload(path),signature(path+".sig");
    REQUIRE(payload.open(QIODevice::ReadOnly)&&signature.open(QIODevice::ReadOnly));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    REQUIRE(hash.addData(&payload)&&payload.seek(0));
    const oe::Release release{OE_VERSION,QFileInfo(path).fileName(),payload.size(),hash.result()};
    REQUIRE(release.fileName==QString("Orange-Encoder-" OE_VERSION "-windows-x64")+(installed?"-setup.exe":".zip"));

    test::Network network;
    QWidget host;
    auto *indicator=oe::updateControl(&host,[]{return true;},&network);
    auto *dialog=host.findChild<QDialog*>("updates");
    REQUIRE(dialog);
    dialog->setAttribute(Qt::WA_DontShowOnScreen);
    auto *action=dialog->findChild<QPushButton*>("primary");
    auto *client=dialog->findChild<oe::UpdateClient*>();
    REQUIRE(action&&client);
    auto hasText=[&](QString text){
        for(const auto *label:dialog->findChildren<QLabel*>())
            if(label->text().contains(text))return true;
        return false;
    };
    REQUIRE(hasText(installed?"Windows · 安装版":"Windows · 便携版"));
    emit client->checked(release);
    indicator->click();
    REQUIRE(action->text()=="下载更新");
    action->click();
    REQUIRE(network.requests==1&&network.current->url().fileName()==release.fileName+".sig");
    network.current->finish(signature.readAll());
    REQUIRE(network.requests==2&&network.current->url()==release.downloadUrl());
    while(!payload.atEnd()){
        const auto data=payload.read(128*1024);
        REQUIRE(!data.isEmpty());
        network.current->chunk(data);
    }
    network.current->finish({});
    if(!hasText(installed?"已就绪":"手动安装")){
        for(const auto *label:dialog->findChildren<QLabel*>())qCritical()<<label->text();
        return 1;
    }
    REQUIRE(action->text()==(installed?"退出并更新":"保存 ZIP"));
    if(installed){
        action->click();
        REQUIRE(hasText("正在导入或转码"));
        app.setApplicationVersion(OE_VERSION);
        REQUIRE(oe::installWindowsUpdate(path,release.sha256).contains("版本不匹配"));
        app.setApplicationVersion("0.0.0");
        auto changed=release.sha256;
        changed[0]^=1;
        REQUIRE(oe::installWindowsUpdate(path,changed).contains("校验失败"));
    }else{
        REQUIRE(oe::installWindowsUpdate(path,release.sha256).contains("安装目录已改变"));
    }
    qInfo()<<"PASS: Windows update dialog, signed payload and attachment checks"<<release.fileName;
    return 0;
}
