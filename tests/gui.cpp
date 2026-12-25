// SPDX-License-Identifier: GPL-3.0-only
#include "mainwindow.h"
#include <functional>

#define REQUIRE(expr) do {if(!(expr)){qCritical()<<"Failed at line"<<__LINE__<<#expr; cap("failure");return 1;}}while(false)
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    if(argc!=5){qCritical()<<"usage: orange_ui_tests scratch_dir clip1 clip2 clip3";return 2;}
    const auto args=app.arguments();
    QDir scratch(args.at(1));
    if(!scratch.exists() || !scratch.isEmpty()) {qCritical()<<"Provide an empty temporary directory";return 2;}
    QStringList samples;
    for(int i=2;i<5;++i){
        QString path=scratch.filePath(oe::fileLabel(args[i]));
        if(!QFile::copy(args[i],path))return 2;
        samples<<path;
    }
    QElapsedTimer timer;timer.start();
    oe::installStyle(app);
    oe::MainWindow window;
    if (app.platformName()=="windows") window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(1120,738);window.show();
    auto wait=[&](const std::function<bool()> &predicate,int limit=20000){
        QElapsedTimer t;t.start();
        do{
            app.processEvents(QEventLoop::AllEvents,30);
            QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
            if(predicate())return true;
            QThread::msleep(12);
        }while(t.elapsed()<limit);
        return false;
    };
    auto idle=[&]{wait([]{return false;},90);};
    auto cap=[&](const QString &name){
        idle();
        window.grab().save(scratch.filePath(name+".png"));
    };
    auto button=[&](const QString &s)->QPushButton*{
        for(auto *b:window.findChildren<QPushButton*>())
            if(b->isVisible()&&(b->text()==s||b->accessibleName()==s))return b;
        return nullptr;
    };
    auto combo=[&](const QString &s)->QComboBox*{
        for(auto *b:window.findChildren<QComboBox*>())
            if(b->isVisible()&&b->accessibleName()==s)return b;
        return nullptr;
    };
    auto activate=[](QComboBox *c,int row){c->setCurrentIndex(row);emit c->activated(row);};
    auto *runner=window.findChild<oe::SettingsPanel*>();
    REQUIRE(runner);
    REQUIRE(wait([&]{return window.isVisible();}));
    qInfo()<<"window ready in ms"<<timer.elapsed();
    cap("empty");
    REQUIRE(!app.windowIcon().isNull());
    QMimeData mime;
    QList<QUrl> urls;
    for(auto &s:samples)urls<<QUrl::fromLocalFile(s);
    mime.setUrls(urls);
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
    QDragEnterEvent enter(QPointF(80,80),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
#else
    QDragEnterEvent enter(QPoint(80,80),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
#endif
    QApplication::sendEvent(&window,&enter);
    REQUIRE(enter.isAccepted());
    QDropEvent drop(QPointF(80,80),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(&window,&drop);
    REQUIRE(wait([&]{return button("开始转码")&&button("开始转码")->isEnabled();}));
    cap("queue");
    REQUIRE(window.findChildren<QWidget*>("version").size()==3);
    REQUIRE(button("高级"));
    button("高级")->click();idle();
    REQUIRE(combo("音频编码") && combo("音频编码")->findData("mute")>=0);
    combo("音频编码")->setCurrentIndex(combo("音频编码")->findData("mute"));idle();
    REQUIRE(!combo("音频码率")->isEnabled());
    combo("音频编码")->setCurrentIndex(0);idle();
    REQUIRE(combo("音频码率")->isEnabled());
    button("高级")->click();idle();
    REQUIRE(button("版本"));
    button("版本")->click();idle();
    REQUIRE(window.findChildren<QWidget*>("version").size()==4);
    REQUIRE(combo("视频编码")&&combo("视频编码")->currentData()=="prores");
    REQUIRE(button("版本 1 高级设置"));
    button("版本 1 高级设置")->click();idle();
    REQUIRE(combo("最大高度"));
    combo("最大高度")->setCurrentIndex(combo("最大高度")->findData(720));idle();
    REQUIRE(combo("音频编码"));
    for(auto *b:runner->findChildren<QCheckBox*>())if(b->isVisible()&&!b->isChecked())b->click();
    idle();cap("inspector");
    REQUIRE(button("专业参数    ＋"));
    button("专业参数    ＋")->click();idle();cap("advanced");
    REQUIRE(combo("位深"));
    window.resize(920,600);cap("compact");
    window.resize(1120,738);
    REQUIRE(combo("整批预设"));
    activate(combo("整批预设"),2);idle();
    REQUIRE(combo("版本 1 的预设")->currentIndex()==1);
    REQUIRE(combo("版本 2 的预设")->currentIndex()==6);
    REQUIRE(button("收起"));button("收起")->click();idle();
    cap("batch");
    REQUIRE(button("开始转码"));button("开始转码")->click();idle();cap("progress");
    REQUIRE(wait([&]{return button("再次转码")||button("重试失败项")||(button("开始转码")&&button("开始转码")->isEnabled());},120000));
    cap("done");
    for(auto *l:window.findChildren<QLabel*>())if(l->isVisible()&&l->objectName()=="err")qCritical()<<l->toolTip();
    REQUIRE(button("再次转码"));
    REQUIRE(scratch.entryList({"*.mp4","*.mov","*.mkv","*.webm"},QDir::Files).size()==7);
    button("再次转码")->click();
    REQUIRE(button("停止全部"));button("停止全部")->click();
    REQUIRE(wait([&]{return button("开始转码");}));
    REQUIRE(scratch.entryList({".orange-*"},QDir::Dirs|QDir::Hidden).isEmpty());
    REQUIRE(button("重试"));
    button("重试")->click();
    REQUIRE(wait([&]{return button("开始转码")&&button("开始转码")->isEnabled();}));
    REQUIRE(scratch.entryList({"* (2).mp4"},QDir::Files).size()==1);
    // The first source disappearing must not prevent the other two from finishing.
    const QString moved=samples[0]+".offline";
    REQUIRE(QFile::rename(samples[0],moved));
    button("开始转码")->click();
    REQUIRE(wait([&]{return button("重试失败项");},60000));
    REQUIRE(button("详情"));
    REQUIRE(scratch.entryList({"* (2).mkv"},QDir::Files).size()==2);
    REQUIRE(QFile::rename(moved,samples[0]));
    button("重试失败项")->click();
    REQUIRE(wait([&]{return button("再次转码");},60000));
    REQUIRE(scratch.entryList({"* (2).mov"},QDir::Files).size()==1);
    REQUIRE(scratch.entryList({".orange-*"},QDir::Dirs|QDir::Hidden).isEmpty());
    REQUIRE(button("清空"));button("清空")->click();idle();
    REQUIRE(button("选择视频"));qInfo()<<"UI PASS";
    return 0;
}
