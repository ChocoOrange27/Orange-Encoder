// SPDX-License-Identifier: GPL-3.0-only
#include "macupdate.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <sys/xattr.h>

static void check(bool ok,const QString &message){
    if(!ok){
        qCritical().noquote()<<message;
        throw 1;
    }
}

static void verify(const QString &error){
    check(error.isEmpty(),error);
}

static bool quarantined(const QString &path){
    return getxattr(QFile::encodeName(path),"com.apple.quarantine",nullptr,0,0,0)>0;
}

static QByteArray fingerprint(const QString &path){
    QFile file(path+"/Contents/MacOS/Orange Encoder");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    check(file.open(QIODevice::ReadOnly)&&hash.addData(&file),"Cannot fingerprint app");
    return hash.result();
}

static void testUpdate(const QStringList &args){
    // Never run the real relaunch or move anything to the user's Trash.
    QTemporaryDir root(QDir::tempPath()+"/Orange 更新 XXXXXX");
    check(root.isValid(),root.errorString());
    QTemporaryDir stage(root.filePath(".orange-update-XXXXXX"));
    check(stage.isValid(),stage.errorString());
    check(oe::macUpdateStageTemplate().isEmpty(),"The test binary must not be an installation");
    check(!oe::installMacUpdate(stage).isEmpty(),"Refuse to update the test binary");
    const auto image=root.filePath("更新包.dmg");
    QFile file(image);
    check(file.open(QIODevice::WriteOnly),"Failed to create fixture");
    file.close();
    verify(oe::markMacDownload(image));
    check(quarantined(image),"Download mark missing");

    const QString app="Orange Encoder.app";
    const auto target=root.filePath(app),prepared=stage.filePath(app);
    if(args.size()==1){
        // Exercise rollback on ordinary CTest runs without mounting a DMG.
        for(const auto &path:{target,prepared}){
            check(QDir().mkpath(path+"/Contents/MacOS"),"Cannot create bundle fixture");
            QFile payload(path+"/Contents/MacOS/Orange Encoder");
            check(payload.open(QIODevice::WriteOnly)&&payload.write(path.toUtf8())>0,"Cannot write bundle fixture");
        }
        verify(oe::markMacDownload(prepared));
    }else{
        check(args.size()==5,"Expected: OLD.dmg OLD_VERSION NEW.dmg NEW_VERSION");
        check(file.remove()&&QFile::copy(args[3],image),"Cannot copy update image");
        verify(oe::markMacDownload(image));
        check(!oe::stageMacUpdate(image,args[2],stage).isEmpty()&&!QFileInfo::exists(prepared),
              "Accepted a mismatched update");
        verify(oe::stageMacUpdate(args[1],args[2],root));
        verify(oe::stageMacUpdate(image,args[4],stage));
    }
    check(quarantined(prepared),"Staged app lost the download mark");
    const auto before=fingerprint(target),after=fingerprint(prepared);
    check(before!=after,"Expected two distinct versions");
    const auto succeed=[](const QString &){return true;};
    const auto fail=[](const QString &){return false;};
    check(!oe::detail::exchangeMacUpdate(root.filePath("missing.app"),stage,succeed).isEmpty(),
          "Exchange with nonexistent target succeeded");
    check(!oe::detail::exchangeMacUpdate(target,stage,fail).isEmpty()&&stage.autoRemove()&&
          fingerprint(target)==before&&fingerprint(prepared)==after,"Failed to restore original app");
    verify(oe::detail::exchangeMacUpdate(target,stage,succeed));
    check(!stage.autoRemove()&&fingerprint(target)==after&&fingerprint(prepared)==before,
          "Exchange did not retain previous app");
    check(quarantined(target),"Replacement lost the download mark");
    check(QFileInfo::exists(image),"Exchange damaged a sibling file");
    qInfo()<<"Verified rollback and atomic replacement"<<args.mid(1);
}

int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try{testUpdate(app.arguments());}
    catch(int code){return code;}
    return 0;
}
