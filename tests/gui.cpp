// SPDX-License-Identifier: GPL-3.0-only
#include "mainwindow.h"
#include "updateclient.h"
#include "updatedialog.h"
#include "update-network.h"
#include <QSslSocket>
#include <functional>
#ifdef Q_OS_WIN
#include "fluent.h"
#include "glass.h"
#include <qt_windows.h>
#include <dwmapi.h>
#endif

#ifdef Q_OS_MACOS
bool checkMacGlass(QWidget *window,bool dark);
#endif

#ifndef Q_OS_WIN
bool checkOptics();
#endif
#define REQUIRE(expr) do {if(!(expr)){qCritical()<<"Failed at line"<<__LINE__<<#expr; cap("failure");return 1;}}while(false)
int main(int argc,char **argv) {
#ifdef Q_OS_MACOS
    // Exercise the quit confirmation without leaving a native alert on screen.
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
#endif
    oe::EncoderApplication app(argc,argv);
    if(argc!=5){qCritical()<<"usage: orange_ui_tests scratch_dir (clip1 clip2 clip3 | --ts file seconds)";return 2;}
    const auto args=app.arguments();
    const bool checkTs=args[2]=="--ts";
    QDir scratch(args.at(1));
    if(!scratch.exists() || !scratch.isEmpty()) {qCritical()<<"Provide an empty temporary directory";return 2;}
    QStringList samples;
    if(!checkTs)for(int i=2;i<5;++i){
        QString path=scratch.filePath(oe::fileLabel(args[i]));
        if(!QFile::copy(args[i],path))return 2;
        samples<<path;
    }
    QElapsedTimer timer;timer.start();
    // Never change the user's appearance settings while exercising the switch.
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,scratch.absolutePath());
    QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,scratch.absolutePath());
    oe::installStyle(app);
    oe::MainWindow window;
    if (app.platformName()=="windows") window.setAttribute(Qt::WA_DontShowOnScreen);
#ifdef Q_OS_WIN
    const QSize standard(1140,742);
#else
    const QSize standard(1120,738);
#endif
    window.resize(standard);window.show();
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
        if(checkTs)return; // The TS check can run against a private recording in place.
        idle();
        window.grab().save(scratch.filePath(name+".png"));
    };
    // Popups have a separate top-level window. Capture only the application's
    // two surfaces, at their actual relative positions and screen scale.
    auto menuCapture=[&](QComboBox *box,const QString &name){
        idle();
        auto *popup=box->view()->window();
#ifdef Q_OS_WIN
        // A QWidget grab preserves alpha even when the real Windows popup
        // blits its transparent shadow margins as an opaque black rectangle.
        if(app.platformName()=="windows"){
            const auto hwnd=reinterpret_cast<HWND>(popup->winId());
            const auto layered=GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_LAYERED;
            const auto alpha=popup->windowHandle()->format().hasAlpha();
            qInfo()<<name<<"alpha"<<alpha<<"layered"<<bool(layered)<<popup->windowFlags();
            if(!layered||!alpha)return false;
        }
#endif
        QPixmap image=window.grab();
        QPainter painter(&image);
        painter.drawPixmap(window.mapFromGlobal(popup->mapToGlobal(QPoint())),popup->grab());
        painter.end();
        return image.save(scratch.filePath(name+".png"));
    };
    auto menuKey=[&](QComboBox *box,Qt::Key code){
        QKeyEvent event(QEvent::KeyPress,code,Qt::NoModifier);
        QApplication::sendEvent(box->view(),&event);idle();
    };
    auto menuMouse=[&](QComboBox *box,int row,QEvent::Type type){
        auto *list=box->view();
        auto *surface=list->viewport();
        const QPointF pt=list->visualRect(box->model()->index(row,0)).center();
        QMouseEvent e(type,pt,surface->mapToGlobal(pt),type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
            type==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(surface,&e);idle();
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
    auto *estimate=runner->findChild<QFrame*>("estimate");
    auto *sizeBar=runner->findChild<QWidget*>("sizeBar");
    auto *amount=runner->findChild<QLabel*>("estimateAfter");
    auto *change=runner->findChild<QLabel*>("estimateChange");
    auto *share=runner->findChild<QLabel*>("estimateRatio");
    auto *scope=runner->findChild<QLabel*>("estimateTitle");
    REQUIRE(estimate&&sizeBar&&amount&&change&&share&&scope);
    REQUIRE(wait([&]{return window.isVisible();}));
    if(checkTs){
        const double seconds=args[4].toDouble();
        REQUIRE(QFileInfo(args[3]).isFile()&&qIsFinite(seconds)&&seconds>0);
        window.addPaths({args[3]});
        REQUIRE(wait([&]{return button("开始转码")&&button("开始转码")->isEnabled();},120000));
        auto *poster=window.findChild<QLabel*>("poster");
        REQUIRE(poster&&poster->isVisible());
        qInfo()<<"TS duration"<<poster->accessibleDescription()<<"estimate"<<amount->text();
        REQUIRE(poster->accessibleDescription().contains(oe::clockLabel(seconds)));
        // The fallback film icon is smaller than the thumbnail slot.
        REQUIRE(poster->pixmap().deviceIndependentSize().width()>=poster->width());
        REQUIRE(amount->isVisible()&&!amount->text().isEmpty()&&sizeBar->isVisible());
        auto *preview=button("画质对比");
        REQUIRE(preview&&preview->isEnabled());
        preview->click();
        REQUIRE(wait([&]{return window.findChild<QSlider*>("comparisonReady")!=nullptr;},60000));
        auto *sample=window.findChild<QLabel*>("previewEstimate");
        REQUIRE(sample&&sample->isVisible()&&!sample->text().isEmpty());
        qInfo()<<"TS sample estimate"<<sample->text();
        return 0;
    }
#ifdef Q_OS_MACOS
    auto menuAction=[&](const QString &label)->QAction*{
        for(auto *a:window.menuBar()->findChildren<QAction*>())
            if(a->text()==label)return a;
        return nullptr;
    };
    auto *openFiles=menuAction("添加视频…");
    auto *openFolder=menuAction("添加文件夹…");
    auto *closeWindow=menuAction("关闭窗口");
    auto *quit=menuAction("退出 Orange Encoder");
    REQUIRE(menuAction("检查更新…"));
    REQUIRE(openFiles&&openFiles->isEnabled()&&closeWindow&&quit&&quit->menuRole()==QAction::QuitRole);
    REQUIRE(openFolder&&openFolder->shortcut()==QKeySequence(Qt::CTRL|Qt::SHIFT|Qt::Key_O));
    if(app.platformName()=="cocoa"){
        REQUIRE(openFiles->shortcut()==QKeySequence::Open);
        REQUIRE(closeWindow->shortcut()==QKeySequence::Close);
        REQUIRE(quit->shortcut()==QKeySequence::Quit);
    }
#elif defined(Q_OS_WIN)
    auto shortcut=[&](QKeySequence key)->QShortcut*{
        for(auto *s:window.findChildren<QShortcut*>())
            if(s->isEnabled()&&s->keys().contains(key))return s;
        return nullptr;
    };
    REQUIRE(shortcut(QKeySequence(Qt::CTRL|Qt::Key_O)));
    REQUIRE(shortcut(QKeySequence(Qt::CTRL|Qt::SHIFT|Qt::Key_O)));
    auto *closeWindow=shortcut(QKeySequence(Qt::CTRL|Qt::Key_W));
    REQUIRE(closeWindow);
#endif
    qInfo()<<"window ready in ms"<<timer.elapsed();
    cap("empty");
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    // Exercise the updater without sending requests or starting an installer.
    REQUIRE(QSslSocket::supportsSsl());
    auto *control=button("检查更新");
    auto *updates=window.findChild<QDialog*>("updates");
    auto *client=window.findChild<oe::UpdateClient*>();
    REQUIRE(control&&updates&&client&&!updates->isVisible());
    auto *automatic=updates->findChild<QCheckBox*>();
    REQUIRE(automatic&&!automatic->isChecked());
    auto *limit=updates->findChild<QComboBox*>("downloadConnections");
    REQUIRE(limit&&limit->currentData().toInt()==8&&limit->count()==5);
    for(int n:{1,4,8,16,32})REQUIRE(limit->findData(n)>=0);
    auto *startup=updates->findChild<QTimer*>("startupUpdate");
    REQUIRE(startup&&startup->isSingleShot());
    startup->start(0);
    REQUIRE(wait([&]{return !startup->isActive();}));
    REQUIRE(!QSettings(QSettings::IniFormat,QSettings::UserScope,"Orange Encoder","Updates")
        .contains("lastCheck"));
    emit client->checked({"1.0.0","test.bin",45000000,QByteArray(32,'x')});
    REQUIRE(!updates->isVisible()&&control->text()=="更新至 1.0.0");
    control->click();idle();
    REQUIRE(updates->isVisible()&&button("下载更新")&&button("发布说明"));
    automatic->click();
    REQUIRE(QSettings(QSettings::IniFormat,QSettings::UserScope,"Orange Encoder","Updates")
        .value("automatic").toBool());
    REQUIRE(updates->grab().save(scratch.filePath("update.png")));
    limit->setCurrentIndex(limit->findData(32));
    REQUIRE(QSettings(QSettings::IniFormat,QSettings::UserScope,"Orange Encoder","Updates")
            .value("downloadConnections").toInt()==32);
    automatic->click();
    emit client->checked({});
    REQUIRE(button("重新检查")&&control->text()=="检查更新");
    updates->close();idle();
    {
        // Drive the real startup timer and buttons with an offline network.
        // The test executable is always a portable copy on Windows.
        QSettings prefs(QSettings::IniFormat,QSettings::UserScope,"Orange Encoder","Updates");
        prefs.setValue("automatic",true);
        prefs.setValue("lastCheck",QDateTime::currentSecsSinceEpoch()-86400);
        test::Network network;
        QWidget host;
        auto *indicator=oe::updateControl(&host,[]{return false;},&network);
        auto *dialog=host.findChild<QDialog*>("updates");
        REQUIRE(dialog);
        dialog->setAttribute(Qt::WA_DontShowOnScreen);
        auto *timer=dialog->findChild<QTimer*>("startupUpdate");
        REQUIRE(timer&&timer->isActive());
        auto *action=dialog->findChild<QPushButton*>("primary");
        REQUIRE(action);
        auto *saved=dialog->findChild<QComboBox*>("downloadConnections");
        auto *transport=dialog->findChild<oe::UpdateClient*>();
        auto *info=dialog->findChild<QLabel*>("help");
        REQUIRE(saved&&saved->currentData().toInt()==32&&transport&&info);
        timer->start(0);
        REQUIRE(wait([&]{return network.requests==1;}));
        REQUIRE(!dialog->isVisible()&&network.current->url().host()=="api.github.com");
        REQUIRE(prefs.value("lastCheck").toLongLong()>QDateTime::currentSecsSinceEpoch()-60);
        network.current->finish({},429);
        timer->start(0);
        REQUIRE(wait([&]{return !timer->isActive();})&&network.requests==1);
        indicator->click();
        REQUIRE(dialog->isVisible()&&network.requests==2&&action->text()=="取消");
        action->click();
        REQUIRE(network.current->aborted&&action->text()=="重新检查");
        action->click();
        REQUIRE(network.requests==3);
        QByteArray name="Orange-Encoder-99.0.1-";
#ifdef Q_OS_WIN
        name+="windows-x64.zip";
#else
        name+="macos-arm64.dmg";
#endif
        QByteArray feed=R"([{"tag_name":"v99.0.1","draft":false,"prerelease":false,"assets":[
            {"name":"PACKAGE","size":47334731,"state":"uploaded","digest":"sha256:HASH"},
            {"name":"PACKAGE.sig","state":"uploaded","size":384}]}])";
        feed.replace("PACKAGE",name).replace("HASH",QByteArray(64,'a'));
        network.current->finish(feed);
        REQUIRE(network.requests==3&&action->text()=="下载更新");
        action->click();
        REQUIRE(network.requests==4&&network.current->url().fileName()==QString::fromLatin1(name)+".sig");
        REQUIRE(!saved->isEnabled());
        // Drive the transfer labels without issuing any real network requests.
        emit transport->transferMode(32);
        emit transport->progress(17500000);
        REQUIRE(wait([&]{return info->text().contains("32 路并行")&&info->text().contains("/s")
            &&info->text().contains("17.50 MB");},2000));
        REQUIRE(dialog->grab().save(scratch.filePath("update-parallel.png")));
        emit transport->transferMode(1);
        emit transport->progress(0);
        REQUIRE(info->text().contains("单路下载"));
        dialog->close();
        REQUIRE(!network.current->aborted&&!dialog->isVisible()&&indicator->text()=="正在下载");
        indicator->click();
        REQUIRE(action->text()=="取消下载");
        action->click();
        REQUIRE(network.current->aborted&&action->text()=="下载更新"&&saved->isEnabled());
        action->click();
        network.current->finish(QByteArray(384,'x'));
        REQUIRE(network.requests==5&&action->text()=="重试");
        dialog->close();
        prefs.setValue("automatic",false);
    }
#endif
#ifndef Q_OS_WIN
    REQUIRE(checkOptics());
#endif
#ifdef Q_OS_WIN
    auto *queue=window.findChild<QWidget*>("queue");
    auto *footer=window.findChild<QWidget*>("footer");
    REQUIRE(queue&&footer);
    auto *parallel=window.findChild<QComboBox*>("parallelLimit");
    REQUIRE(parallel&&parallel->isVisible()&&parallel->count()==3&&parallel->currentIndex()==0);
    auto *header=window.findChild<QWidget*>("header");
    REQUIRE(header&&header->height()==44&&runner->width()==364&&footer->height()==60);
    REQUIRE(queue->x()==16&&runner->x()-queue->geometry().right()==15);
    REQUIRE(header->findChildren<QPushButton*>("theme").size()==1);
    auto centered=[](QDialog *dialog){
        auto *panel=dialog->findChild<QFrame*>("dialogPanel");
        return panel&&dialog->rect().contains(panel->geometry())
            &&(panel->geometry().center()-dialog->rect().center()).manhattanLength()<=2;
    };
    bool aboutVisible=false;
    QTimer::singleShot(0,&window,[&]{
        if(auto *dialog=window.findChild<QDialog*>("about")){
            aboutVisible=dialog->isVisible()&&centered(dialog)&&dialog->findChild<QFrame*>("dialogActions")
                &&dialog->grab().save(scratch.filePath("about.png"));
            dialog->reject();
        }
    });
    REQUIRE(button("关于"));button("关于")->click();
    REQUIRE(aboutVisible);
    REQUIRE(queue->y()==runner->y()&&queue->height()==runner->size().height());
    REQUIRE(footer->width()==window.width()&&footer->geometry().bottom()==window.rect().bottom());
    const auto page=QRect(queue->mapTo(&window,QPoint()),queue->size());
    const auto welcome=window.grab(page).toImage();
    REQUIRE(!welcome.isNull());
    const auto cardColour=oe::fluent::card();
    REQUIRE(oe::fluent::text().lightness()>cardColour.lightness()||oe::fluent::highContrast());
    if(app.platformName()=="windows"){
        auto hwnd=reinterpret_cast<HWND>(window.winId());
        int type=0;
        const auto hr=DwmGetWindowAttribute(hwnd,38,&type,sizeof(type));
        qInfo()<<"Windows backdrop"<<hr<<type<<"alpha"<<window.windowHandle()->format().hasAlpha()
               <<"reduced transparency"<<oe::reduceTransparency();
        REQUIRE(!(GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_LAYERED));
#if QT_VERSION >= QT_VERSION_CHECK(6,9,0)
        if(SUCCEEDED(hr)&&QOperatingSystemVersion::current().microVersion()>=22621
                &&!oe::reduceTransparency())REQUIRE(type==2);
#endif
    }
    auto *folder=button("添加文件夹");
    REQUIRE(folder);
    const auto icon=folder->icon().pixmap(QSize(16,16),1.5).toImage();
    REQUIRE(!icon.isNull()&&icon.hasAlphaChannel()&&qAlpha(icon.pixel(0,0))==0);
    const auto idleButton=folder->grab().toImage();
    const QPointF inside=folder->rect().center(),outside(-5,-5);
    QMouseEvent press(QEvent::MouseButtonPress,inside,folder->mapToGlobal(inside),
                      Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease,outside,folder->mapToGlobal(outside),
                        Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
    QApplication::sendEvent(folder,&press);
    cap("pressed");
    REQUIRE(folder->isDown()&&folder->grab().toImage()!=idleButton);
    QApplication::sendEvent(folder,&release);
    REQUIRE(!folder->isDown());
    REQUIRE(wait([&]{return folder->grab().toImage()==idleButton;},1500));
#endif
#ifdef Q_OS_MACOS
    REQUIRE(checkMacGlass(&window,true));
#endif
#ifndef Q_OS_WIN
    REQUIRE(oe::darkMode()&&button("深色模式")&&button("浅色模式"));
#else
    REQUIRE(oe::darkMode()&&button("浅色模式")&&!button("深色模式"));
    // A blank strip inside the settings card should share the ambient tint.
    // Sample the complete window so that transition layers are included.
    auto panelTone=[&](int y){
        const auto point=runner->mapTo(&window,QPoint(8,y));
        const auto image=window.grab(QRect(point,QSize(2,2))).toImage();
        return image.pixelColor(0,0);
    };
    const QColor darkTop=panelTone(24),darkBottom=panelTone(runner->size().height()-24);
#endif
    button("浅色模式")->click();
#ifdef Q_OS_WIN
    REQUIRE(!oe::darkMode()&&button("深色模式")&&!button("浅色模式"));
#else
    REQUIRE(!oe::darkMode()&&button("浅色模式")->isChecked());
#endif
    REQUIRE(!QSettings(QSettings::IniFormat,QSettings::UserScope,"Orange Encoder","Appearance")
             .value("dark",true).toBool());
#ifdef Q_OS_WIN
    if(!oe::reduceGlassMotion()&&!oe::fluent::highContrast()){
        const int start=panelTone(24).lightness();
        REQUIRE(qAbs(start-darkTop.lightness())<25);
        REQUIRE(wait([&]{
            const int mid=panelTone(24).lightness();
            return mid>start+12&&mid<210;
        },600));
    }
    wait([]{return false;},300);
    if(!oe::fluent::highContrast()){
        REQUIRE(panelTone(24).lightness()>darkTop.lightness()+90);
        if(!oe::reduceTransparency()){
            REQUIRE(darkTop!=darkBottom);
            REQUIRE(panelTone(24)!=panelTone(runner->size().height()-24));
        }
    }
#endif
    idle();cap("empty-light");
#ifdef Q_OS_WIN
    REQUIRE(oe::fluent::highContrast()||oe::fluent::card().lightness()>cardColour.lightness());
#else
    REQUIRE(checkOptics());
#endif
#ifdef Q_OS_MACOS
    REQUIRE(checkMacGlass(&window,false));
#endif
    auto *preset=combo("整批预设");
    REQUIRE(preset&&preset->count()==7&&preset->currentIndex()==0);
    preset->showPopup();idle();
    REQUIRE(preset->view()->isVisible());
    menuMouse(preset,1,QEvent::MouseMove);
    REQUIRE(menuCapture(preset,"presets-light"));
    REQUIRE(preset->currentIndex()==0);
    const QPoint anchor=preset->mapToGlobal(QPoint(0,preset->height()));
    const QPoint origin=preset->view()->viewport()->mapToGlobal(QPoint());
    REQUIRE(qAbs(anchor.x()-origin.x())<=10&&origin.y()>anchor.y()&&origin.y()-anchor.y()<=18);
    REQUIRE(preset->view()->currentIndex().row()==1);
    REQUIRE(preset->view()->visualRect(preset->model()->index(6,0)).bottom()<preset->view()->viewport()->height());
    menuKey(preset,Qt::Key_Escape);
    REQUIRE(!preset->view()->isVisible()&&preset->currentIndex()==0);
    button("深色模式")->click();
    idle();idle();
    preset->showPopup();idle();
    menuKey(preset,Qt::Key_Home);menuKey(preset,Qt::Key_Down);
    REQUIRE(menuCapture(preset,"presets-dark"));
    REQUIRE(preset->view()->currentIndex().row()==1&&preset->currentIndex()==0);
    menuKey(preset,Qt::Key_Return);
    REQUIRE(preset->currentIndex()==1&&!preset->view()->isVisible());
    preset->showPopup();idle();
    menuMouse(preset,0,QEvent::MouseMove);
    menuMouse(preset,0,QEvent::MouseButtonPress);
    menuMouse(preset,0,QEvent::MouseButtonRelease);
    REQUIRE(!preset->view()->isVisible()&&preset->currentIndex()==0);
#ifndef Q_OS_WIN
    REQUIRE(oe::darkMode()&&button("深色模式")->isChecked());
    REQUIRE(button("深色模式")->parentWidget()->width()<100);
#else
    REQUIRE(oe::darkMode()&&button("浅色模式"));
    REQUIRE(button("浅色模式")->size()==QSize(32,30));
    window.resize(910,480);cap("short");
    REQUIRE(window.size()==QSize(910,480)&&runner->width()==326);
    REQUIRE(!button("选择视频")->visibleRegion().isEmpty()&&footer->geometry().bottom()<480);
#endif
    window.resize(910,570);cap("empty-compact");
#ifdef Q_OS_MACOS
    REQUIRE(checkMacGlass(&window,true));
#endif
    REQUIRE(window.size()==QSize(910,570));
    window.resize(standard);
    REQUIRE(!estimate->isVisible());
    REQUIRE(!oe::brandIcon().pixmap(30).isNull());
#ifdef Q_OS_MACOS
    // Cover launch from Finder and opening additional files while running.
    QFileOpenEvent initial(QUrl::fromLocalFile(samples[0]));
    REQUIRE(QApplication::sendEvent(&app,&initial));
    app.attach(window);
    QFileOpenEvent another(samples[1]);
    REQUIRE(QApplication::sendEvent(&app,&another));
    REQUIRE(QApplication::sendEvent(&app,&initial)); // repeated event is not a new clip
    REQUIRE(wait([&]{return button("开始转码")&&button("开始转码")->isEnabled();}));
    REQUIRE(window.findChildren<QWidget*>("version").size()==2);
    button("开始转码")->click();
    REQUIRE(!openFiles->isEnabled());
    QFileOpenEvent duringRun(samples[2]);
    REQUIRE(QApplication::sendEvent(&app,&duringRun));
    bool confirmed=false;
    QTimer::singleShot(0,&window,[&]{
        if(auto *box=window.findChild<QMessageBox*>()){
            confirmed=box->defaultButton()&&box->buttonRole(box->defaultButton())==QMessageBox::RejectRole;
            box->reject();
        }
    });
    quit->trigger();
    REQUIRE(confirmed&&window.isVisible());
    REQUIRE(button("停止全部"));button("停止全部")->click();
    REQUIRE(wait([&]{
        return button("开始转码")&&button("开始转码")->isEnabled()
            &&window.findChildren<QWidget*>("version").size()==3;
    }));
    REQUIRE(openFiles->isEnabled());
    button("清空")->click();idle();
    REQUIRE(button("选择视频"));
#endif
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
#ifdef Q_OS_WIN
    cap("drop");
#endif
    REQUIRE(window.findChild<QWidget*>("drop")->property("dragging").toBool());
    QDropEvent drop(QPointF(80,80),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(&window,&drop);
    REQUIRE(!window.findChild<QWidget*>("drop")->property("dragging").toBool());
    REQUIRE(wait([&]{return button("开始转码")&&button("开始转码")->isEnabled();}));
#ifdef Q_OS_WIN
    // Imported clips float directly on Mica and keep their own rounded outline.
    const auto cards=queue->findChildren<QFrame*>("card");
    REQUIRE(cards.size()==3&&queue->findChildren<QFrame*>("stack").isEmpty());
    REQUIRE(cards[1]->y()-cards[0]->geometry().bottom()==9);
    REQUIRE(button("添加文件夹")&&button("添加文件夹")->size()==QSize(32,32));
    REQUIRE(wait([&]{
        const auto image=window.grab(page).toImage();
        const int mid=image.width()/2,y=image.height()-24;
        if(oe::reduceTransparency())return image.pixelColor(mid,y)==oe::fluent::base();
        if(image.pixelColor(mid,y)==welcome.pixelColor(mid,y))return false;
        int low=255,high=0;
        for(int x=mid-24;x<mid+24;++x){
            const int l=image.pixelColor(x,y).lightness();
            low=qMin(low,l);high=qMax(high,l);
        }
        return high-low<9&&high<120;
    },1500));
    REQUIRE(window.grab(page).toImage()!=welcome);
#endif
    cap("queue");
    auto *rowMenu=combo("版本 1 的预设");
    REQUIRE(rowMenu);
    rowMenu->showPopup();REQUIRE(menuCapture(rowMenu,"version-menu"));
    menuKey(rowMenu,Qt::Key_Escape);
    REQUIRE(!rowMenu->view()->isVisible()&&rowMenu->currentIndex()==0);
    REQUIRE(window.findChildren<QWidget*>("version").size()==3);
    auto *slider=runner->findChild<QSlider*>();
    REQUIRE(slider&&slider->isVisible()&&slider->value()==2&&slider->maximum()==4);
    REQUIRE(estimate->isVisible()&&scope->text().contains("3 个输出"));
    REQUIRE(!amount->text().isEmpty()&&share->text().contains("%"));
    REQUIRE(sizeBar->isVisible()&&sizeBar->accessibleName().contains(share->text()));
    const auto balancedAmount=amount->text();
    const QColor darkInk=amount->palette().color(QPalette::WindowText);
    button("浅色模式")->click();
#ifdef Q_OS_WIN
    wait([]{return false;},300);
#endif
    idle();cap("light");
    REQUIRE(!oe::darkMode()&&amount->text()==balancedAmount&&slider->value()==2);
    REQUIRE(darkInk.lightness()>amount->palette().color(QPalette::WindowText).lightness());
    button("深色模式")->click();idle();
    REQUIRE(oe::darkMode()&&amount->text()==balancedAmount&&slider->value()==2);
    REQUIRE(darkInk==amount->palette().color(QPalette::WindowText));
    REQUIRE(!combo("画质"));
    auto click=[&](const QString &name){
        auto *item=button(name);
        if(!item)return false;
        item->click();idle();return true;
    };
    REQUIRE(click("版本 1 高级设置"));
    for(int i=0;i<5;++i){
        slider->setValue(i);
        qInfo()<<"first source step"<<i<<amount->text()<<share->text();
        if(i==1)cap("single");
    }
    activate(combo("版本 1 的预设"),0);idle();
    REQUIRE(click("返回整批"));
    REQUIRE(amount->text()==balancedAmount);
    REQUIRE(click("目标大小"));
    REQUIRE(!estimate->isVisible());
    REQUIRE(!slider->isVisible()&&runner->findChild<QDoubleSpinBox*>()->isVisible());
    cap("size");
    REQUIRE(click("指定码率"));
    REQUIRE(!slider->isVisible());
    REQUIRE(click("按画质"));
    REQUIRE(slider->isVisible()&&estimate->isVisible());
    auto drag=[&](QEvent::Type type,int x){
        const QPointF point(x,27);
        QMouseEvent event(type,point,slider->mapToGlobal(point),
            type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
            type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(slider,&event);
    };
    drag(QEvent::MouseButtonPress,10);
    REQUIRE(slider->isSliderDown()&&amount->text()!=balancedAmount&&change->text().contains("节省"));
    REQUIRE(change->property("tone")=="saving"&&sizeBar->toolTip().contains("保留"));
    const auto lowest=amount->text();
    drag(QEvent::MouseMove,slider->width()/4);
    REQUIRE(amount->text()!=lowest&&amount->text()!=balancedAmount);
    int updated=0;
    for(auto *row:window.findChildren<QWidget*>("version"))
        if(row->isVisible())for(auto *label:row->findChildren<QLabel*>())
            if(label->text().startsWith("约 ") && label->text().contains("%"))++updated;
    REQUIRE(updated==3);
    cap("drag");
    drag(QEvent::MouseMove,slider->width()-8);
    REQUIRE(amount->text()!=balancedAmount&&change->text().contains("增大"));
    REQUIRE(change->property("tone")=="growing"&&sizeBar->toolTip().contains("增加"));
    drag(QEvent::MouseButtonRelease,slider->width()-8);
    REQUIRE(!slider->isSliderDown());
    REQUIRE(click("专业参数"));
    QSpinBox *factor=nullptr;
    for(auto *s:runner->findChildren<QSpinBox*>())if(s->maximum()==51)factor=s;
    REQUIRE(factor&&factor->isVisible()&&factor->value()==14);
#ifdef Q_OS_WIN
    REQUIRE(button("专业参数")->accessibleDescription().contains("系数 14"));
#endif
    slider->setValue(0);REQUIRE(factor->value()==34);
    factor->setValue(19);idle();REQUIRE(factor->value()==19&&slider->value()==3);
    slider->setValue(2);idle();REQUIRE(factor->value()==22);
    REQUIRE(click("专业参数"));
    REQUIRE(click("画质对比"));
    REQUIRE(wait([&]{return window.findChild<QSlider*>("comparisonReady")!=nullptr;},60000));
    auto *compare=window.findChild<QSlider*>("comparisonReady");
    compare->setValue(41);idle();
    auto *dialog=qobject_cast<QDialog*>(compare->window());
    REQUIRE(dialog&&dialog->isVisible());
#ifdef Q_OS_WIN
    REQUIRE(centered(dialog));
#endif
    REQUIRE(click("节省空间"));
    REQUIRE(wait([&]{return compare->objectName()=="comparisonReady";},60000));
    REQUIRE(compare->value()==41);
    auto *previewEstimate=dialog->findChild<QLabel*>("previewEstimate");
    REQUIRE(previewEstimate&&previewEstimate->text().contains("本片预计"));
    qInfo()<<"sample estimate"<<previewEstimate->text();
    dialog->grab().save(scratch.filePath("compare.png"));
    REQUIRE(click("使用此画质"));
    REQUIRE(slider->value()==1&&factor->value()==28);
    REQUIRE(scope->text().contains("部分试算"));
    cap("calibrated");
    slider->setValue(2);idle();
    REQUIRE(click("画质对比"));
    REQUIRE(click("取消"));
    REQUIRE(factor->value()==22&&!window.findChild<QLabel*>("previewEstimate"));
    REQUIRE(click("音频与字幕"));
    REQUIRE(combo("音频编码") && combo("音频编码")->findData("mute")>=0);
    combo("音频编码")->setCurrentIndex(combo("音频编码")->findData("mute"));idle();
    REQUIRE(!combo("音频码率")->isEnabled());
    combo("音频编码")->setCurrentIndex(0);idle();
    REQUIRE(combo("音频码率")->isEnabled());
    REQUIRE(click("音频与字幕"));
    REQUIRE(click("版本"));
    REQUIRE(!estimate->isVisible());
    REQUIRE(window.findChildren<QWidget*>("version").size()==4);
#ifdef Q_OS_WIN
    auto *first=combo("版本 1 的预设"),*second=combo("版本 2 的预设");
    REQUIRE(first&&second);
    auto *card=first->parentWidget()->parentWidget()->parentWidget();
    REQUIRE(card->objectName()=="card"&&card->isAncestorOf(second));
    REQUIRE(card->findChildren<QWidget*>("version").size()==2);
    REQUIRE(card->findChildren<QFrame*>("rule").size()==1);
    REQUIRE(button("音频与字幕")->isChecked());
    cap("versions");
#endif
    REQUIRE(!slider->isVisible()&&combo("剪辑规格"));
    REQUIRE(click("视频设置"));
    REQUIRE(combo("视频编码")&&combo("视频编码")->currentData()=="prores");
    REQUIRE(click("版本 1 高级设置"));
    REQUIRE(slider->isVisible());
#ifdef Q_OS_MACOS
    const auto *device=combo("编码设备");
#ifdef Q_PROCESSOR_ARM_64
    REQUIRE(device&&device->count()==3&&device->findData("videotoolbox")>=0);
#else
    REQUIRE(device&&device->count()==1&&device->currentData()=="cpu");
#endif
    REQUIRE(device->findData("nvenc")==-1);
#elif defined(Q_OS_WIN)
    const auto *device=combo("编码设备");
    REQUIRE(device&&device->isEnabled()&&device->currentData()=="auto");
    for(const auto *id:{"auto","cpu","nvenc","qsv","amf"})REQUIRE(device->findData(id)>=0);
    REQUIRE(device->findData("videotoolbox")==-1);
#endif
    REQUIRE(scope->text().startsWith("预计大小")&&scope->text().contains("已试算"));
    slider->setValue(3);idle();REQUIRE(factor->value()==18);
    REQUIRE(combo("最大高度"));
    combo("最大高度")->setCurrentIndex(combo("最大高度")->findData(720));idle();
#ifdef Q_OS_WIN
    REQUIRE(button("视频设置")->accessibleDescription().contains("720p"));
#endif
    REQUIRE(click("视频设置"));
#ifdef Q_OS_WIN
    REQUIRE(button("音频与字幕")&&button("音频与字幕")->isChecked());
#else
    REQUIRE(click("音频与字幕"));
#endif
    for(auto *b:runner->findChildren<QCheckBox*>())if(b->isVisible()&&!b->isChecked())b->click();
    idle();cap("tracks");
    REQUIRE(click("音频与字幕"));cap("inspector");
    REQUIRE(click("专业参数"));cap("advanced");
    REQUIRE(combo("位深"));
    auto *matrix=combo("色彩空间 · YUV 矩阵");
    REQUIRE(matrix);
    matrix->showPopup();REQUIRE(menuCapture(matrix,"color-menu"));
    REQUIRE(matrix->view()->isVisible());
    const int menuEnd=matrix->view()->mapToGlobal(QPoint(0,matrix->view()->height())).y();
    REQUIRE(menuEnd<=window.mapToGlobal(QPoint(0,window.height())).y());
    menuKey(matrix,Qt::Key_Escape);
    REQUIRE(!matrix->view()->isVisible()&&matrix->currentIndex()==0);
    REQUIRE(click("专业参数"));
#ifdef Q_OS_WIN
    window.resize(910,620);cap("compact");
    REQUIRE(window.size()==QSize(910,620)&&runner->width()==326);
#else
    window.resize(920,600);cap("compact");
    REQUIRE(window.size()==QSize(920,600));
#endif
    REQUIRE(!sizeBar->visibleRegion().isEmpty()&&!button("开始转码")->visibleRegion().isEmpty());
#ifdef Q_OS_WIN
    window.resize(910,480);cap("short-queue");
    REQUIRE(window.size()==QSize(910,480)&&!button("开始转码")->visibleRegion().isEmpty());
#endif
    window.resize(standard);
    REQUIRE(click("返回整批"));
    REQUIRE(combo("整批预设")&&slider->value()==2);
    REQUIRE(scope->text().contains("2 个输出"));
    activate(combo("整批预设"),2);idle();
    REQUIRE(factor->value()==25);
    REQUIRE(combo("版本 1 的预设")->currentIndex()==1);
    REQUIRE(combo("版本 2 的预设")->currentIndex()==6);
    REQUIRE(click("版本 1 高级设置"));
    REQUIRE(factor->value()==18);
    REQUIRE(click("返回整批"));
    cap("batch");
    REQUIRE(button("开始转码"));button("开始转码")->click();
#ifdef Q_OS_WIN
    REQUIRE(!runner->isVisible()&&button("添加视频")&&button("添加视频")->isEnabled()&&button("关闭提示"));
    REQUIRE(button("添加文件夹")&&button("添加文件夹")->isEnabled()&&parallel->isEnabled());
    REQUIRE(window.findChild<QProgressBar*>("queueProgress")->isVisible());
    // Rows are created during the click and shown on the next layout pass.
    REQUIRE(wait([&]{
        int active=0;
        for(auto *strip:queue->findChildren<QProgressBar*>("clipProgress"))
            if(strip->isVisible()&&strip->height()==3)++active;
        return active==1;
    },1500));
#endif
    idle();cap("progress");
#ifdef Q_OS_WIN
    // Capture running data from the encoder, including a sub-row when possible.
    wait([&]{
        if(!button("停止全部"))return true;
        for(auto *strip:queue->findChildren<QProgressBar*>("clipProgress")){
            if(!strip->isVisible()||strip->value()<=0||strip->value()>=99)continue;
            window.centralWidget()->layout()->activate();
            return window.grab().save(scratch.filePath("encoding.png"));
        }
        return false;
    },1200);
    if(button("停止全部")){
        REQUIRE(button("关闭提示"));button("关闭提示")->click();
        REQUIRE(!window.findChild<QFrame*>("infoBar")->isVisible());
    }
#endif
    button("浅色模式")->click();button("深色模式")->click();
    REQUIRE(wait([&]{return button("再次转码")||button("重试失败项")||(button("开始转码")&&button("开始转码")->isEnabled());},120000));
    cap("done");
    for(auto *l:window.findChildren<QLabel*>())if(l->isVisible()&&l->objectName()=="err")qCritical()<<l->toolTip();
    REQUIRE(button("再次转码"));
#ifdef Q_OS_WIN
    REQUIRE(window.findChild<QFrame*>("infoBar")->isVisible());
    int completed=0;
    for(auto *msg:queue->findChildren<QLabel*>("ok")){
        if(msg->isVisible()&&msg->property("finished").toBool()&&msg->text().startsWith("已完成")){
            REQUIRE(msg->width()>=178);
            REQUIRE(msg->text().contains("%")||msg->text().contains("大小相近"));
            ++completed;
        }
    }
    REQUIRE(completed==4);
    window.resize(910,570);cap("done-compact");
    REQUIRE(button("打开目录")&&!button("打开目录")->icon().isNull());
    for(auto *name:window.findChildren<QLabel*>("name"))
        if(name->isVisible()&&name->parentWidget()->objectName()=="version")REQUIRE(name->width()>=72);
    window.resize(standard);idle();
    REQUIRE(button("打开目录")&&button("打开目录")->text()=="打开目录");
#endif
    REQUIRE(scratch.entryList({"*.mp4","*.mov","*.mkv","*.webm"},QDir::Files).size()==7);
    button("再次转码")->click();
    REQUIRE(button("停止全部"));button("停止全部")->click();
    // The rebuilt row can receive its Show event after the footer has updated.
    REQUIRE(wait([&]{return button("开始转码")&&button("重试");}));
    REQUIRE(scratch.entryList({".orange-*"},QDir::Dirs|QDir::Hidden).isEmpty());
    button("重试")->click();
    REQUIRE(wait([&]{return button("开始转码")&&button("开始转码")->isEnabled();}));
    REQUIRE(scratch.entryList({"* (2).mp4"},QDir::Files).size()==1);
    // The first source disappearing must not prevent the other two from finishing.
    const QString moved=samples[0]+".offline";
    REQUIRE(QFile::rename(samples[0],moved));
    button("开始转码")->click();
    REQUIRE(wait([&]{return button("重试失败项")&&button("详情");},60000));
    REQUIRE(scratch.entryList({"* (2).mkv"},QDir::Files).size()==2);
#ifdef Q_OS_WIN
    cap("failed");
    bool detailsVisible=false;
    QTimer::singleShot(0,&window,[&]{
        if(auto *dialog=window.findChild<QDialog*>("taskDetails")){
            detailsVisible=dialog->isVisible()&&centered(dialog)&&dialog->findChild<QFrame*>("dialogActions")
                &&dialog->grab().save(scratch.filePath("details.png"));
            dialog->reject();
        }
    });
    button("详情")->click();
    REQUIRE(detailsVisible);
#endif
    REQUIRE(QFile::rename(moved,samples[0]));
    button("重试失败项")->click();
    REQUIRE(wait([&]{return button("再次转码");},60000));
    REQUIRE(scratch.entryList({"* (2).mov"},QDir::Files).size()==1);
    REQUIRE(scratch.entryList({".orange-*"},QDir::Dirs|QDir::Hidden).isEmpty());
    REQUIRE(button("清空"));button("清空")->click();idle();
    REQUIRE(!estimate->isVisible());
    REQUIRE(button("选择视频"));
#ifdef Q_OS_MACOS
    closeWindow->trigger();
    REQUIRE(!window.isVisible());
#elif defined(Q_OS_WIN)
    {
        // Use real, CPU-only VP9 jobs. Remux the short fixture on a loop so
        // even a fast machine has time to append inputs while it encodes.
        QTemporaryDir work(scratch.absoluteFilePath("parallel-XXXXXX"));
        REQUIRE(work.isValid());
        const auto first=work.filePath("海岸线 01.mkv");
        const auto second=work.filePath("海岸线 02.mkv");
        const auto third=work.filePath("海岸线 03.mkv");
        const auto fourth=work.filePath("海岸线 04.mkv");
        REQUIRE(QProcess::execute(oe::tool("ffmpeg"),{"-nostdin","-n","-v","error",
            "-stream_loop","11","-i",samples[0],"-map","0:v:0","-c:v","copy","-t","36",first})==0);
        REQUIRE(QFile::copy(first,second)&&QFile::copy(first,third)&&QFile::copy(first,fourth));
        auto tempDirs=[&]{
            return QDir(work.path()).entryList({".orange-*"},QDir::Dirs|QDir::Hidden,QDir::Name);
        };
        auto running=[&]{
            QList<QProgressBar*> active;
            for(auto *strip:queue->findChildren<QProgressBar*>("clipProgress"))
                if(strip->isVisible())active<<strip;
            return active;
        };
        REQUIRE(combo("整批预设"));
        activate(combo("整批预设"),3);
        window.addPaths({first});
        REQUIRE(wait([&]{return button("开始转码")&&button("开始转码")->isEnabled();}));
        button("开始转码")->click();
        REQUIRE(wait([&]{return running().size()==1&&running().first()->value()>0;}));
        const auto original=tempDirs();
        REQUIRE(original.size()==1);
        const auto beforeDrop=running().first()->value();
        auto *stop=window.findChild<QPushButton*>("stopAll");
        REQUIRE(stop&&stop->isVisible()&&stop->isEnabled()&&parallel->isEnabled());

        // The first input is deliberately repeated. Rebuilding the cards
        // must preserve its progress and must not restart or duplicate it.
        QMimeData extra;
        extra.setUrls({QUrl::fromLocalFile(first),QUrl::fromLocalFile(second),QUrl::fromLocalFile(third)});
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        QDragEnterEvent more(QPointF(80,80),Qt::CopyAction,&extra,Qt::LeftButton,Qt::NoModifier);
#else
        QDragEnterEvent more(QPoint(80,80),Qt::CopyAction,&extra,Qt::LeftButton,Qt::NoModifier);
#endif
        QApplication::sendEvent(&window,&more);
        REQUIRE(more.isAccepted());
        QDropEvent append(QPointF(80,80),Qt::CopyAction,&extra,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(&window,&append);
        REQUIRE(append.isAccepted());
        REQUIRE(wait([&]{return button("加入转码")&&button("加入转码")->isEnabled()
            &&queue->findChildren<QFrame*>("card").size()==3;}));
        REQUIRE(running().size()==1&&running().first()->value()>=beforeDrop&&tempDirs()==original);
        REQUIRE(runner->isVisible()&&runner->isEnabled());
        cap("parallel-append");
        button("加入转码")->click();
        idle();
        REQUIRE(running().size()==1&&tempDirs()==original);
        activate(parallel,1);
        REQUIRE(wait([&]{
            const auto active=running();
            return active.size()==2&&active[0]->value()>0&&active[1]->value()>0;
        }));
        const auto both=tempDirs();
        REQUIRE(both.size()==2&&both.contains(original.first()));
        cap("parallel");
        window.resize(910,480);cap("parallel-compact");
        REQUIRE(window.size()==QSize(910,480)&&!stop->visibleRegion().isEmpty()
            &&!parallel->visibleRegion().isEmpty()&&button("添加视频")&&button("添加视频")->isEnabled());
        window.resize(standard);

        activate(parallel,0);
        idle();
        REQUIRE(running().size()==2&&tempDirs()==both);
        const auto liveCards=queue->findChildren<QFrame*>("card");
        REQUIRE(liveCards.size()==3);
        auto *cancel=liveCards[1]->findChild<QPushButton*>("cancelItem");
        REQUIRE(cancel&&cancel->isVisible()&&cancel->isEnabled());
        const auto beforeCancel=running().first()->value();
        cancel->click();
        REQUIRE(wait([&]{return running().size()==1&&tempDirs()==original
            &&running().first()->value()>beforeCancel;}));
        // The third output is still waiting. Append a fourth without
        // resubmitting the canceled output, then fill all three slots.
        window.addPaths({fourth});
        REQUIRE(wait([&]{return button("加入转码")&&button("加入转码")->isEnabled();}));
        button("加入转码")->click();
        activate(parallel,2);
        REQUIRE(wait([&]{
            const auto current=running();
            if(current.size()!=3||tempDirs().size()!=3)return false;
            for(auto *bar:current)if(bar->value()<=0)return false;
            return true;
        }));
        cap("parallel-three");
        stop->click();
        REQUIRE(wait([&]{return button("开始转码")&&button("开始转码")->isEnabled()
            &&running().isEmpty()&&tempDirs().isEmpty();}));
        REQUIRE(QDir(work.path()).entryList({"*.webm"},QDir::Files).isEmpty());
        REQUIRE(button("重试")&&button("清空"));
        button("清空")->click();idle();
        // The test application redirects all INI settings to scratch.
        {
            oe::MainWindow reopened;
            auto *saved=reopened.findChild<QComboBox*>("parallelLimit");
            REQUIRE(saved&&saved->currentIndex()==2);
        }
        // A second version of a running source shares the card but must
        // have its own progress strip, temporary file and final filename.
        const auto shared=work.filePath("双版本.mkv");
        REQUIRE(QProcess::execute(oe::tool("ffmpeg"),{"-nostdin","-n","-v","error",
            "-i",first,"-map","0:v:0","-c:v","copy","-t","12",shared})==0);
        activate(parallel,1);
        window.resize(910,480);
        window.addPaths({shared});
        REQUIRE(wait([&]{return button("开始转码")&&button("开始转码")->isEnabled();}));
        button("开始转码")->click();
        REQUIRE(wait([&]{return running().size()==1&&button("版本")&&tempDirs().size()==1;}));
        button("版本")->click();
        REQUIRE(wait([&]{return combo("版本 2 的预设")&&button("加入转码");}));
        activate(combo("版本 2 的预设"),0);
        idle();
        REQUIRE(window.size()==QSize(910,480)&&button("加入转码")&&button("加入转码")->isEnabled());
        const auto controls=footer->findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly);
        for(auto *item:controls){
            if(!item->isVisible()||item->geometry().isEmpty())continue;
            REQUIRE(footer->rect().contains(item->geometry()));
            for(auto *other:controls)
                if(other!=item&&other->isVisible())REQUIRE(!item->geometry().intersects(other->geometry()));
        }
        cap("parallel-append-compact");
        button("加入转码")->click();
        REQUIRE(wait([&]{
            const auto active=running();
            return active.size()==2&&active[0]->value()>0&&active[1]->value()>0;
        }));
        REQUIRE(queue->findChildren<QFrame*>("card").size()==1&&tempDirs().size()==2);
        const auto strips=running();
        const auto stripBox=[&](QProgressBar *s){return QRect(s->mapTo(queue,QPoint()),s->size());};
        REQUIRE(strips[0]->parentWidget()!=strips[1]->parentWidget());
        REQUIRE(!stripBox(strips[0]).intersects(stripBox(strips[1])));
        cap("parallel-versions");
        // Leave a new input unsubmitted until both earlier outputs
        // finish. Editing the batch must not silently queue them again.
        window.addPaths({second});
        REQUIRE(wait([&]{return button("加入转码")&&button("加入转码")->isEnabled();}));
        REQUIRE(wait([&]{return button("开始转码")&&button("开始转码")->isEnabled();},60000));
        activate(combo("整批预设"),0);
        idle();
        int doneRows=0;
        for(auto *msg:queue->findChildren<QLabel*>("ok"))
            if(msg->isVisible()&&msg->property("finished").toBool())++doneRows;
        REQUIRE(doneRows==2);
        REQUIRE(tempDirs().isEmpty());
        const QDir outputs(work.path());
        const auto files=outputs.entryList({"*.webm"},QDir::Files);
        REQUIRE(files.size()==2&&outputs.entryList({"* (2).webm"},QDir::Files).size()==1);
        for(const auto &file:files)
            REQUIRE(QProcess::execute(oe::tool("ffmpeg"),{"-nostdin","-v","error","-xerror",
                "-i",outputs.filePath(file),"-map","0:v:0","-f","null","-"})==0);
        REQUIRE(button("清空"));
        button("清空")->click();idle();
        window.resize(standard);
        activate(parallel,0);
        qInfo()<<"Windows live import, saved parallel limit, cancellation and same-source outputs PASS";
    }
    // Keep the extra inputs separate from the eight queue outputs checked by smoke.py.
    QTemporaryDir clips(scratch.absoluteFilePath("scroll-XXXXXX"));
    REQUIRE(clips.isValid());
    QStringList paths;
    for(int i=0;i<10;++i){
        const auto &source=samples.at(i%samples.size());
        paths<<clips.filePath(QString("%1  %2").arg(i+1,2,10,QChar('0')).arg(oe::fileLabel(source)));
        REQUIRE(QFile::copy(source,paths.last()));
    }
    REQUIRE(combo("整批预设"));
    activate(combo("整批预设"),0);
    window.addPaths(paths);
    REQUIRE(wait([&]{return button("开始转码")&&button("开始转码")->isEnabled()
        &&window.findChildren<QLabel*>("poster").size()==paths.size();},60000));
    idle(); // Let the deferred scroll restoration after the final rebuild finish.
    auto *list=queue->findChild<QScrollArea*>();
    REQUIRE(list&&list->verticalScrollBar()->maximum()>0);
    auto *scroll=list->verticalScrollBar();
    scroll->setValue(scroll->maximum());
    idle();
    // The cards scroll together. Neither adjacent surface should
    // depend on the geometry or colour of a thumbnail outside the viewport.
    const auto posters=list->findChildren<QLabel*>("poster");
    REQUIRE(posters.size()==paths.size());
    const int offset=scroll->maximum()/2;
    REQUIRE(offset>0&&offset<scroll->maximum());
    const QRect band(footer->mapTo(&window,QPoint()),footer->size());
    const QRect inspector(runner->mapTo(&window,QPoint()),runner->size());
    const auto base=window.grab(band).toImage();
    const auto fixed=window.grab(inspector).toImage();
    const auto last=window.grab(page).toImage();
    REQUIRE(!base.isNull()&&!fixed.isNull());
    scroll->setValue(offset);
    cap("scroll");
    const auto beneath=window.grab(band).toImage();
    REQUIRE(last!=window.grab(page).toImage());
    REQUIRE(base==beneath&&fixed==window.grab(inspector).toImage());
    scroll->setValue(scroll->maximum());idle();
    REQUIRE(base==window.grab(band).toImage());
    closeWindow->activated();
    REQUIRE(!window.isVisible());
#endif
    qInfo()<<"UI PASS";
    return 0;
}
