// SPDX-License-Identifier: GPL-3.0-only
#import <CoreServices/CoreServices.h>
#import <Foundation/Foundation.h>
#include "macupdate.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QProcess>
#include <QStorageInfo>
#include <QThread>
#include <QVersionNumber>
#include <stdio.h>

namespace oe {
namespace {
const QString appName="Orange Encoder.app";
const QString executable="/Contents/MacOS/Orange Encoder";

bool run(const QString &tool,const QStringList &args,QByteArray *output=nullptr){
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.start("/usr/bin/"+tool,args);
    if(!process.waitForFinished(90000)){
        process.kill();
        process.waitForFinished();
        return false;
    }
    if(output)*output=process.readAllStandardOutput();
    return process.exitStatus()==QProcess::NormalExit&&process.exitCode()==0;
}

QString bundleVersion(const QString &app){
    QFileInfo bundle(app);
    if(!bundle.isDir()||bundle.isSymbolicLink())return {};
    auto url=[NSURL fileURLWithPath:(app+"/Contents/Info.plist").toNSString()];
    NSDictionary *info=[[NSDictionary alloc] initWithContentsOfURL:url error:nil];
    if(![info[@"CFBundleIdentifier"] isEqual:@"io.github.chocoorange27.orange-encoder"]||
       ![info[@"CFBundleExecutable"] isEqual:@"Orange Encoder"]||
       ![info[@"CFBundlePackageType"] isEqual:@"APPL"])return {};
    NSString *version=info[@"CFBundleShortVersionString"], *minimum=info[@"LSMinimumSystemVersion"];
    if(![version isKindOfClass:NSString.class]||![minimum isKindOfClass:NSString.class])return {};
    const auto required=QVersionNumber::fromString(QString::fromNSString(minimum));
    if(required.isNull()||required>QVersionNumber::fromString(QSysInfo::productVersion()))return {};
    for(const auto &path:{executable,QString("/Contents/Helpers/engine/ffprobe"),QString("/Contents/Helpers/engine/ffmpeg")}){
        QFileInfo file(app+path);
        if(!file.isFile()||!file.isExecutable()||file.canonicalFilePath()!=bundle.canonicalFilePath()+path)return {};
    }
    return QString::fromNSString(version);
}

QString installedBundle(){
    const QString binary=QCoreApplication::applicationFilePath();
    if(!binary.endsWith("/"+appName+executable)||binary.contains("/AppTranslocation/"))return {};
    const auto app=binary.chopped(executable.size());
    const auto version=QCoreApplication::applicationVersion();
    if(version.isEmpty()||version!=bundleVersion(app)||QStorageInfo(app).isReadOnly())return {};
    return app;
}

bool restartAfterExit(const QString &installed){
    // Pass user paths as arguments, never shell source. LaunchServices handles
    // Gatekeeper prompts just as it would when opening the app from Finder.
    const QString waitAndOpen=R"(
        i=0
        while kill -0 "$1" 2>/dev/null; do
            [ "$i" -lt 300 ] || exit 1
            /bin/sleep .1
            i=$((i+1))
        done
        exec /usr/bin/open "$2"
    )";
    return QProcess::startDetached("/bin/sh",{"-c",waitAndOpen,"orange-update",
                                   QString::number(QCoreApplication::applicationPid()),installed},"/");
}
}

QString markMacDownload(const QString &path){
    @autoreleasepool {
        NSURL *url=[NSURL fileURLWithPath:path.toNSString()];
        NSDictionary *properties=@{(__bridge NSString *)kLSQuarantineTypeKey:
                                   (__bridge NSString *)kLSQuarantineTypeWebDownload};
        if(![url setResourceValue:properties forKey:NSURLQuarantinePropertiesKey error:nil])
            return "无法为更新文件标记下载来源，请从发布页手动下载。";
        return {};
    }
}

QString macUpdateStageTemplate(){
    const QString app=installedBundle();
    if(app.isEmpty())return {};
    const QString parent=QFileInfo(app).absolutePath();
    if(!QFileInfo(parent).isWritable())return {};
    return parent+"/.orange-update-XXXXXX";
}

QString stageMacUpdate(const QString &imagePath,const QString &version,QTemporaryDir &stage){
    @autoreleasepool {
        if(!stage.isValid()||QFileInfo::exists(stage.filePath(appName)))
            return "无法创建更新目录，请确认应用所在位置可写。";
        QByteArray output;
        if(!run("hdiutil",{"attach","-readonly","-nobrowse","-plist",imagePath},&output))
            return "无法挂载更新映像，请重试或手动安装。";
        // Let Disk Arbitration choose a mount point even on external disks.
        NSDictionary *result=[NSPropertyListSerialization propertyListWithData:output.toNSData()
                                      options:NSPropertyListImmutable format:nullptr error:nil];
        QString device,mount;
        for(NSDictionary *item in result[@"system-entities"]){
            if(device.isEmpty())device=QString::fromNSString(item[@"dev-entry"]);
            if(mount.isEmpty())mount=QString::fromNSString(item[@"mount-point"]);
        }
        const QString source=mount+"/"+appName, staged=stage.filePath(appName);
        const bool matches=!device.isEmpty()&&!mount.isEmpty()&&!version.isEmpty()&&
                           bundleVersion(source)==version;
        const bool copied=matches&&!QThread::currentThread()->isInterruptionRequested()&&run("ditto",{source,staged});
        if(!device.isEmpty())run("hdiutil",{"detach",device});
        if(QThread::currentThread()->isInterruptionRequested())return "已取消更新。";
        if(!matches)return "更新包与所选版本或当前系统不匹配。";
        if(!copied)return "无法复制新版应用，请检查剩余空间和目录权限。";
        if(bundleVersion(staged)!=version||!run("codesign",{"--verify","--deep","--strict",staged}))
            return "新版应用未通过完整性检查，请重新下载。";
        return markMacDownload(staged);
    }
}

QString detail::exchangeMacUpdate(const QString &installed,QTemporaryDir &stage,
                                  bool (*scheduleRestart)(const QString &)){
    if(!stage.isValid()||installed.isEmpty())return "当前安装位置不支持直接更新。";
    const auto target=QFile::encodeName(installed), prepared=QFile::encodeName(stage.filePath(appName));
    // A swap never exposes a half-installed app, even if power is lost. Once
    // swapped, the stage owns the old installation and must not delete it.
    if(renamex_np(target.constData(),prepared.constData(),RENAME_SWAP)!=0)
        return "无法替换应用，请检查目录权限或手动安装。";
    stage.setAutoRemove(false);
    if(!scheduleRestart(installed)){
        if(renamex_np(target.constData(),prepared.constData(),RENAME_SWAP)!=0)
            return "无法重新启动，旧版保存在 "+stage.path();
        stage.setAutoRemove(true);
        return "无法安排重新启动，已恢复原版。";
    }
    return {};
}

QString installMacUpdate(QTemporaryDir &stage){
    const auto installed=installedBundle();
    if(installed.isEmpty()||!stage.isValid()||
       QFileInfo(stage.path()).absolutePath()!=QFileInfo(installed).absolutePath()||
       QVersionNumber::fromString(bundleVersion(stage.filePath(appName)))<=
          QVersionNumber::fromString(QCoreApplication::applicationVersion()))
        return "安装位置或版本已改变，请重新检查更新。";
    const auto error=detail::exchangeMacUpdate(installed,stage,restartAfterExit);
    if(error.isEmpty()&&QFile::moveToTrash(stage.filePath(appName)))QDir().rmdir(stage.path());
    return error;
}
}
