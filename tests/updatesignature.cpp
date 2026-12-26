// SPDX-License-Identifier: GPL-3.0-only
#include "updatesignature.h"
#ifdef Q_OS_WIN
#include "update-signature-fixture-windows.h"
namespace otherPlatform {
#include "update-signature-fixture.h"
}
#else
#include "update-signature-fixture.h"
namespace otherPlatform {
#include "update-signature-fixture-windows.h"
}
#endif
#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDebug>
#include <QFileInfo>
#include <QFile>

#define REQUIRE(expr) do{if(!(expr)){qCritical()<<"Failed at line"<<__LINE__<<#expr;return 1;}}while(false)
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    using oe::verifyUpdateSignature;
    const QString name="test-update.bin";
    const auto hash=QCryptographicHash::hash("Orange Encoder test\n",QCryptographicHash::Sha256);
    auto sig=QByteArray::fromBase64(updateTestSignature);
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    REQUIRE(verifyUpdateSignature(name,hash,sig));
    REQUIRE(!verifyUpdateSignature(name,hash,QByteArray::fromBase64(otherPlatform::updateTestSignature)));
#else
    REQUIRE(!verifyUpdateSignature(name,hash,sig));
#endif
    REQUIRE(!verifyUpdateSignature("other.bin",hash,sig));
    REQUIRE(!verifyUpdateSignature("../"+name,hash,sig));
    REQUIRE(!verifyUpdateSignature(name,QByteArray(32,'\0'),sig));
    REQUIRE(!verifyUpdateSignature(name,hash.toHex(),sig));
    REQUIRE(!verifyUpdateSignature(name,hash,sig.left(383)));
    sig[0]^=1;
    REQUIRE(!verifyUpdateSignature(name,hash,sig));
    for(const auto &path:app.arguments().mid(1)){
        QFile package(path),signature(path+".sig");
        QCryptographicHash digest(QCryptographicHash::Sha256);
        REQUIRE(package.open(QIODevice::ReadOnly)&&digest.addData(&package));
        REQUIRE(signature.open(QIODevice::ReadOnly)&&signature.size()==384);
        REQUIRE(verifyUpdateSignature(QFileInfo(package).fileName(),digest.result(),signature.readAll()));
        qInfo()<<"Verified"<<path;
    }
    return 0;
}
