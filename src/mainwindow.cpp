// SPDX-License-Identifier: GPL-3.0-only
#include "mainwindow.h"
#include "preview.h"
#include "glass.h"
#include "updatedialog.h"
#include <utility>
#ifdef Q_OS_WIN
#include "fluent.h"
#include "queuecard.h"
#include <qt_windows.h>
#include <shlobj.h>
#endif

namespace oe {
namespace {
QStringList extensions(){
    return {"mp4","mkv","mov","m4v","avi","webm","mpeg","mpg","wmv","flv","mxf","3gp","ts","mts","m2ts",
            "vob","f4v","m2v","rm","rmvb","ogv","divx","asf","m4s","hevc","h264","h265","av1","y4m","dv"};
}
QString modeLabel(const Options &o){
    if(o.codec=="prores")return "ProRes "+QStringList{"422 Proxy","422 LT","422","422 HQ","4444","4444 XQ"}.value(o.prores.toInt());
    if(o.codec=="copy")return "不重编码";
    if(o.mode==Mode::Bitrate)return QString::number(o.bitrate)+" kb/s";
    if(o.mode==Mode::Size)return "约 "+QString::number(o.targetMB)+" MB";
    return qualityName(o);
}
QString description(const Options &o){
    QStringList parts{modeLabel(o)};
    if(o.codec!="copy"){
        if(o.height)parts<<"≤"+QString::number(o.height)+"p";
        if(o.fps)parts<<QString::number(o.fps)+" fps";
        if(o.depth)parts<<QString::number(o.depth)+" 位";
        if(o.chroma!="420"&&o.codec!="prores")parts<<"YUV "+o.chroma;
        if(o.device!="auto"&&o.codec!="prores"&&o.codec!="vp9")parts<<o.device.toUpper();
    }
    if(o.audioTracks.isEmpty())parts<<"无声";
    else if(!o.audioTracks.contains(-1))parts<<QString("%1 条音轨").arg(o.audioTracks.size());
    if(o.subtitles.size())parts<<QString("%1 条字幕").arg(o.subtitles.size());
    return parts.join("  ·  ");
}
int matchingPreset(const Options &o){
    for(int i=0;i<presets().size();++i)
        if(presets()[i].codec==o.codec&&presets()[i].format==o.format)return i;
    return -1;
}
QWidget *widget(const QString &name){
    auto *w=new QFrame;w->setObjectName(name);return w;
}
#ifdef Q_OS_WIN
QString encoderDetail(const QString &encoder,QString detail){
    if(encoder.endsWith("_nvenc"))detail.replace(encoder,"NVIDIA NVENC");
    else if(encoder.endsWith("_qsv"))detail.replace(encoder,"Intel Quick Sync");
    else if(encoder.endsWith("_amf"))detail.replace(encoder,"AMD AMF");
    else if(encoder=="copy")detail.replace(encoder,"直接复制");
    return detail;
}
QString encodingStatus(const QString &detail,const Runner &worker,int pct,double duration){
    const double speed=worker.speedFactor();
    if(speed==0||duration<=0||pct<=0||pct>=99)return detail;
    const double seconds=(duration-worker.encodedSeconds())/speed;
    if(!qIsFinite(seconds)||seconds>86400)return detail;
    const auto eta=seconds<60?QString("%1 秒").arg(qCeil(seconds)):clockLabel(seconds);
    return QString("%1x · 预计剩余 %2").arg(speed,0,'g',3).arg(eta);
}

// Keep encoder diagnostics in the tooltip. The row uses actual output bytes,
// including containers and tracks, rather than the pre-encode estimate.
QString outputSummary(qint64 original,const QString &path){
    const auto bytes=QFileInfo(path).size();
    if(bytes<=0)return "已完成";
    SizeEstimate result;
    result.original=original;
    result.expected=bytes;
    result.outputs=1;
    return "已完成 · "+estimateLabel(bytes)+(result.valid()?" · "+result.change():QString());
}
#endif
class Header final : public QFrame {
protected:
    void mousePressEvent(QMouseEvent *event) override {
#if defined(Q_OS_MACOS) && QT_VERSION >= QT_VERSION_CHECK(6,9,0)
        // Buttons handle their own presses. Drag from the unused title area.
        if(event->button()==Qt::LeftButton&&(window()->windowFlags()&Qt::ExpandedClientAreaHint)
            &&window()->windowHandle()->startSystemMove())return;
#endif
        QFrame::mousePressEvent(event);
    }
};
class Elide final : public QLabel {
public:
    bool wholeParts=false;
    QString compact;
    explicit Elide(const QString &s=QString(), const QString &role=QString()) {
        setObjectName(role);setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        setMinimumWidth(10);setText(s);setToolTip(s);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setPen(palette().color(QPalette::WindowText));
        QString label=text();
        QRect area=contentsRect();
#ifdef Q_OS_WIN
        if(property("finished").toBool()){
            fluent::paintStatusIcon(painter,QRectF(area.x(),(height()-14)/2.,14,14),false);
            area.adjust(18,0,0,0);
            // The checkmark already conveys completion. On short rows keep
            // the measured change visible even if the prefix has to go.
            if(fontMetrics().horizontalAdvance(label)>area.width()&&label.contains(" · "))
                label=label.section(" · ",1);
            if(fontMetrics().horizontalAdvance(label)>area.width()&&label.contains(" · "))
                label=label.section(" · ",-1);
        }
#endif
        const auto width=area.width();
        if(wholeParts&&fontMetrics().horizontalAdvance(label)>width){
            if(!compact.isEmpty())label=compact;
            while(label.contains("  ·  ")&&fontMetrics().horizontalAdvance(label)>width)
                label=label.left(label.lastIndexOf("  ·  ")).trimmed();
        }
        painter.drawText(area,Qt::AlignVCenter|Qt::AlignLeft,
            fontMetrics().elidedText(label,wholeParts?Qt::ElideRight:Qt::ElideMiddle,width));
    }
};
void setLabel(QLabel *l,const QString &s,const QString &role){
    l->setText(s);l->setToolTip(s);
    if(l->objectName()!=role){
        l->setObjectName(role);l->style()->unpolish(l);l->style()->polish(l);
    }
}
QPixmap posterImage(const QByteArray &data,Media &media){
    QImage pair=QImage::fromData(data,"PNG").convertToFormat(QImage::Format_RGB32);
    const int w=pair.width()/2,h=pair.height();
    if(!w||!h)return {};
    int changed=0,visible=0;
    double delta=0;
    // The second tile is black if the input ended before another frame was
    // available. Ignore blank or very dark samples instead of inferring motion.
    for(int y=0;y<h;++y){
        const QRgb *line=reinterpret_cast<const QRgb*>(pair.constScanLine(y));
        for(int x=0;x<w;++x){
            const auto a=line[x],b=line[x+w];
            int d=qMax(qAbs(qRed(a)-qRed(b)),qMax(qAbs(qGreen(a)-qGreen(b)),qAbs(qBlue(a)-qBlue(b))));
            changed+=d>12;
            visible+=qGray(a)>16&&qGray(b)>16;
            delta+=d;
        }
    }
    if(visible>w*h/8&&delta/(w*h)<3.)
        media.changedFraction=double(changed)/(w*h);
    const auto p=QPixmap::fromImage(pair.copy(0,0,w,h));
    const double duration=media.duration;
    auto scaled=p.scaled(188,116,Qt::KeepAspectRatioByExpanding,Qt::SmoothTransformation);
    QPixmap result(188,116);result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath shape;shape.addRoundedRect(0,0,188,116,12,12);painter.setClipPath(shape);
    painter.drawPixmap((188-scaled.width())/2,(116-scaled.height())/2,scaled);
    if(duration>0){
        const auto time=clockLabel(duration);
        auto font=painter.font();font.setPixelSize(20);
#ifdef Q_OS_WIN
        fluent::setUiWeight(font,QFont::DemiBold);
#else
        font.setWeight(QFont::DemiBold);
#endif
        painter.setFont(font);
        const int w=painter.fontMetrics().horizontalAdvance(time)+14;
        const QRect badge(180-w,79,w,29);
        painter.setPen(Qt::NoPen);painter.setBrush(QColor(15,22,33,162));painter.drawRoundedRect(badge,6,6);
        painter.setPen(Qt::white);painter.drawText(badge,Qt::AlignCenter,time);
    }
    painter.end();result.setDevicePixelRatio(2);return result;
}
}
void EncoderApplication::attach(MainWindow &window){
    mainWindow=&window;
    window.addPaths(std::exchange(pending,{}));
}
bool EncoderApplication::event(QEvent *e){
    if(e->type()!=QEvent::FileOpen)return QApplication::event(e);
    const auto path=static_cast<QFileOpenEvent*>(e)->url().toLocalFile();
    if(path.isEmpty())return false;
    if(!mainWindow){
        pending<<path;
    }else{
        if(mainWindow->isMinimized())mainWindow->showNormal();
        mainWindow->addPaths({path});
    }
    return true;
}
MainWindow::MainWindow(){
    setWindowTitle("Orange Encoder");
#ifdef Q_OS_WIN
    // A 1080p display at 200% leaves less than 540 logical pixels vertically.
    setMinimumSize(910,480);
#else
    setMinimumSize(910,570);
#endif
    const QSize space=QGuiApplication::primaryScreen()->availableGeometry().size();
    resize(qMin(1140,space.width()-56),qMin(742,space.height()-72));
    setAcceptDrops(true);
    setup();
    connect(&probe,&QProcess::finished,this,[this](int code,QProcess::ExitStatus exit){
        probeEnded(!code&&exit==QProcess::NormalExit);
    });
    connect(&probe,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
        if(e==QProcess::FailedToStart)probeEnded(false);
    });
    connect(&probe,&QProcess::readyReadStandardOutput,this,[this]{
        if(importStage!=ImportStage::Timeline)return;
        if(scan.feed(probe.readAllStandardOutput()))probeTimeout.start();
    });
    probeTimeout.setSingleShot(true);
    connect(&probeTimeout,&QTimer::timeout,this,[this]{probe.kill();});
    rebuild();
    if(tool("ffmpeg").isEmpty()||tool("ffprobe").isEmpty())
        notify("缺少转码组件，请重新安装或完整解压应用。",true);
}
MainWindow::~MainWindow(){
    closing=true;probe.disconnect(this);
    if(probe.state()!=QProcess::NotRunning){probe.kill();probe.waitForFinished(2000);}
}
void MainWindow::closeEvent(QCloseEvent *e){
    if(encoding){
        QMessageBox box(QMessageBox::Question,"退出 Orange Encoder",
            "停止所有转码任务并退出？已完成的文件将保留。",QMessageBox::NoButton,this);
#ifdef Q_OS_WIN
        fluent::styleWindow(&box);
#endif
        auto *stop=box.addButton("停止并退出",QMessageBox::DestructiveRole);
        auto *resume=box.addButton("继续转码",QMessageBox::RejectRole);
        box.setDefaultButton(resume);box.setEscapeButton(resume);
        box.exec();
        if(box.clickedButton()!=stop){e->ignore();return;}
    }
    closing=true;
    for(auto *runner:active.values())runner->cancel();
    probe.kill();e->accept();
}
#ifdef Q_OS_WIN
void MainWindow::resizeEvent(QResizeEvent *event){
    QMainWindow::resizeEvent(event);
    if(panel)panel->setFixedWidth(event->size().width()<1024?326:364);
}
#endif
void MainWindow::setup(){
#ifdef Q_OS_WIN
    auto *central=new fluent::Canvas(this);
#else
    auto *central=new GlassCanvas(this);
#endif
    setCentralWidget(central);
    auto *root=new QVBoxLayout(central);
    root->setSpacing(0);
    auto *header=new Header;
    header->setObjectName("header");
    auto *bar=new QHBoxLayout(header);
#ifdef Q_OS_WIN
    root->setContentsMargins(0,0,0,0);
    header->setFixedHeight(44);
    bar->setContentsMargins(16,7,16,7);
    bar->setSpacing(2);
#else
    root->setContentsMargins(16,0,16,15);
    bar->setContentsMargins(7,13,1,13);bar->setSpacing(10);
#endif
#if defined(Q_OS_MACOS) && QT_VERSION >= QT_VERSION_CHECK(6,9,0)
    if(windowFlags()&Qt::ExpandedClientAreaHint){
        bar->setContentsMargins(75,5,1,10);
        move(screen()->availableGeometry().center()-rect().center());
    }
#elif defined(Q_OS_WIN)
    if(property("integratedCaption").toBool()){
        // The system caption buttons are sized in native pixels, even if
        // Qt is using an additional application-specific scale factor.
        const auto hwnd=reinterpret_cast<HWND>(winId());
        const int buttons=qCeil(3*46.*GetDpiForWindow(hwnd)/(96.*devicePixelRatioF()));
        bar->setContentsMargins(16,7,buttons+12,7);
    }
#endif
#ifdef Q_OS_WIN
    auto *logo=text("");logo->setPixmap(brandIcon().pixmap(QSize(20,20),devicePixelRatioF()));
    bar->addWidget(logo);bar->addSpacing(6);
#else
    auto *logo=text("");logo->setPixmap(brandIcon().pixmap(30));
    bar->addWidget(logo);
#endif
    bar->addWidget(text("Orange Encoder","brand"));
    bar->addStretch();
#ifndef Q_OS_WIN
    bar->addWidget(themeControl(),0,Qt::AlignVCenter);
#endif
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    auto *updates=updateControl(this,[this]{
        return closing||encoding||!probing.isEmpty()||!inputs.isEmpty()||!deferredImports.isEmpty();
    });
    bar->addWidget(updates);
#endif
    auto *about=button("关于","ghost","info");
#ifdef Q_OS_WIN
    updates->setIconSize({18,14});
    updates->setFixedHeight(30);
    bar->addWidget(themeControl(),0,Qt::AlignVCenter);
    about->setText({});
    about->setFixedSize(32,30);
    about->setIconSize({14,14});
    about->setAccessibleName("关于");
    about->setToolTip("关于 Orange Encoder");
#endif
    bar->addWidget(about);
#ifdef Q_OS_WIN
    if(property("integratedCaption").toBool()){
        auto *divider=rule();divider->setFixedSize(1,16);
        bar->addSpacing(2);bar->addWidget(divider,0,Qt::AlignVCenter);
    }
#endif
    connect(about,&QPushButton::clicked,this,[this]{showAbout(this);});
    root->addWidget(header);
    auto *center=new QHBoxLayout;
    root->addLayout(center,1);
    auto *queuePane=widget("queue");
    auto *left=new QVBoxLayout(queuePane);
    center->addWidget(queuePane,1);

    panel=new SettingsPanel;
    center->addWidget(panel);
#ifdef Q_OS_WIN
    center->setContentsMargins(16,2,16,14);
    center->setSpacing(14);
    panel->setFixedWidth(width()<1024?326:364);
    left->setContentsMargins(0,0,0,0);
    left->setSpacing(0);
#else
    center->setSpacing(14);
    left->setContentsMargins(15,14,15,2);left->setSpacing(12);
    central->addSurface(panel,GlassRole::Panel);
#endif
    panel->edit(batch,nullptr,{});
    connect(panel,&SettingsPanel::dismissed,this,[this]{selectPanel(0);});
    connect(panel,&SettingsPanel::adjustingChanged,this,[this]{
        if(!panel->adjustingQuality()){
            for(const auto &c:std::as_const(clips))
                for(const auto &v:c.versions)if(selected?v.id==selected:v.linked)renderStatus(v);
        }
        updateEstimates();
    });
    connect(panel,&SettingsPanel::changed,this,[this](const Options &o){
        if(!selected)applyBatch(o);else setOptions(selected,o,false);
    });
    connect(panel,&SettingsPanel::compareRequested,this,[this]{
        if(auto *clip=previewClip()){
            auto *v=version(selected);
            const auto id=clip->versions.first().id;
            compareFrames(this,clip->media,v?v->options:batch,clip->samples,
                [this,id](int q,const VideoSamples &samples){
                    if(auto *clip=owner(id))clip->samples=samples;
                    panel->useQuality(q);
                    updateEstimates();
                });
        }
    });
    fileTools=new QWidget;
    auto *line=new QHBoxLayout(fileTools);
    line->setSpacing(9);
#ifdef Q_OS_WIN
    line->setContentsMargins(2,0,2,8);
    line->setSpacing(6);
    fileTools->setFixedHeight(44);
#else
    line->setContentsMargins(5,0,0,0);
#endif
    line->addWidget(text("视频队列","heading"));
    numFiles=text({},"count");line->addWidget(numFiles,0,Qt::AlignVCenter);
    line->addStretch();
    clear=button("清空","ghost","trash");line->addWidget(clear);
    choose=button("添加视频","plain","plus");line->addWidget(choose);
#ifdef Q_OS_WIN
    numFiles->setFixedHeight(20);
    clear->setFixedHeight(32);
    choose->setToolTip("添加视频 (Ctrl+O)");
    addFolder=button({},"addFolder","folder");
    addFolder->setFixedSize(32,32);
    addFolder->setAccessibleName("添加文件夹");
    addFolder->setToolTip("添加文件夹 (Ctrl+Shift+O)");
    line->addWidget(addFolder);
#endif
    connect(clear,&QPushButton::clicked,this,&MainWindow::reset);
    connect(choose,&QPushButton::clicked,this,&MainWindow::chooseFiles);
    left->addWidget(fileTools);
    notice=new Elide({},"muted");notice->hide();
#ifdef Q_OS_WIN
    notification=fluent::infoBar(notice);left->addWidget(notification);
#else
    left->addWidget(notice);
#endif
    stage=new QStackedWidget;left->addWidget(stage,1);
    auto *empty=widget("drop");
    auto *drop=new QVBoxLayout(empty);
    drop->setAlignment(Qt::AlignCenter);
#ifdef Q_OS_WIN
    drop->setContentsMargins(24,28,24,64);drop->setSpacing(0);
    drop->addWidget(welcomeArt(),0,Qt::AlignCenter);
    drop->addSpacing(18);
    drop->addWidget(text("拖入视频，开始转码","hero"),0,Qt::AlignCenter);
    drop->addSpacing(6);
    drop->addWidget(text("支持一次添加多个视频或整个文件夹，全部在本机离线处理","help"),0,Qt::AlignCenter);
    drop->addSpacing(22);
#else
    drop->setSpacing(9);
    drop->addWidget(welcomeArt(),0,Qt::AlignCenter);
    drop->addWidget(text("拖入视频，开始转码","hero"),0,Qt::AlignCenter);
    drop->addWidget(text("可一次添加多个视频或整个文件夹","help"),0,Qt::AlignCenter);
    drop->addSpacing(14);
#endif
    auto *buttons=new QHBoxLayout;buttons->setSpacing(10);
#ifdef Q_OS_WIN
    buttons->setAlignment(Qt::AlignCenter);
#endif
    auto *open=button("选择视频","primary","plus");
    auto *dir=button("添加文件夹","secondary","folder");
    buttons->addWidget(open);buttons->addWidget(dir);
    drop->addLayout(buttons);
#ifdef Q_OS_WIN
    connect(addFolder,&QPushButton::clicked,dir,&QPushButton::click);
    drop->addSpacing(18);
#else
    drop->addSpacing(11);
#endif
    drop->addWidget(text("MP4    ·    MOV    ·    MKV    ·    WebM    ·    AVI","tiny"),0,Qt::AlignCenter);
    connect(open,&QPushButton::clicked,this,&MainWindow::chooseFiles);
    connect(dir,&QPushButton::clicked,this,[this]{
        auto path=QFileDialog::getExistingDirectory(this,"添加文件夹");
        if(!path.isEmpty())addPaths({path});
    });
    stage->addWidget(empty);
    scroll=new QScrollArea;scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);scroll->setWidgetResizable(true);
    rows=new QWidget;list=new QVBoxLayout(rows);
#ifdef Q_OS_WIN
    list->setSpacing(8);list->setContentsMargins(0,0,4,0);
#else
    list->setSpacing(0);list->setContentsMargins(0,0,0,0);
#endif
    scroll->setWidget(rows);stage->addWidget(scroll);
#ifndef Q_OS_WIN
    central->followQueue(scroll);
#endif
    scroll->viewport()->setAutoFillBackground(false);rows->setAutoFillBackground(false);
#ifndef Q_OS_WIN
    root->addSpacing(7);
#endif
    progress=new QProgressBar;progress->setTextVisible(false);progress->setFixedHeight(4);root->addWidget(progress);progress->hide();
#ifndef Q_OS_WIN
    root->addSpacing(7);
#endif
    auto *footer=widget("footer");
#ifdef Q_OS_WIN
    progress->setObjectName("queueProgress");
    progress->setFixedHeight(3);
    progress->setAccessibleName("队列总进度");
    central->bind(queuePane,panel,footer,stage);
#else
    central->addSurface(footer,GlassRole::Bar);
#endif
    auto *f=new QHBoxLayout(footer);
#ifdef Q_OS_WIN
    footer->setFixedHeight(60);
    f->setContentsMargins(16,0,16,0);f->setSpacing(10);
    folder=button("输出位置","plain","folder");f->addWidget(folder);
#else
    f->setContentsMargins(14,10,10,10);f->setSpacing(12);
    folder=button("输出位置","plain","folder");f->addWidget(folder);
#endif
    destination=new Elide({},"muted");f->addWidget(destination,1);
    folderReset=button("恢复默认","small");f->addWidget(folderReset);
    connect(folderReset,&QPushButton::clicked,this,[this]{lastFolder.clear();updateSummary();});
    connect(folder,&QPushButton::clicked,this,&MainWindow::chooseFolder);
#ifdef Q_OS_WIN
    auto *parallelLabel=text("并发转码","muted");
    parallel=combo();
    parallel->setObjectName("parallelLimit");
    parallel->setAccessibleName("并发转码");
    parallelLabel->setBuddy(parallel);
    parallel->addItems({"关闭（1 条）","同时 2 条","同时 3 条"});
    parallel->setFixedWidth(122);
    parallel->setToolTip("调高上限会启动等待中的任务。调低不会中断已开始的任务。\n同时转码多条视频会增加处理器、显卡和内存占用。");
    auto *prefs=new QSettings(QSettings::IniFormat,QSettings::UserScope,"Orange Encoder","Queue",this);
    const int saved=prefs->value("parallelLimit",1).toInt();
    if(saved>=1&&saved<=parallel->count())parallelLimit=saved;
    parallel->setCurrentIndex(parallelLimit-1);
    connect(parallel,&QComboBox::currentIndexChanged,this,[this,prefs](int index){
        if(index<0)return;
        parallelLimit=index+1;
        prefs->setValue("parallelLimit",parallelLimit);
        prefs->sync();
        if(encoding)startNext();
        else updateSummary();
        if(prefs->status()!=QSettings::NoError)notify("无法保存并发设置，本次选择只在当前窗口生效。",true);
    });
    f->addWidget(parallelLabel);f->addWidget(parallel);
#endif
    summary=text({},"muted");f->addWidget(summary);f->addSpacing(4);
#ifdef Q_OS_WIN
    stopAll=button("停止全部","stopAll","stop");
    stopAll->setToolTip("停止正在转码和等待中的任务，保留已导出的文件");
    connect(stopAll,&QPushButton::clicked,this,&MainWindow::cancelQueue);
    f->addWidget(stopAll);
#endif
    go=button("开始转码","primary","play");
#ifdef Q_OS_WIN
    go->setMinimumWidth(138);
    folderReset->setObjectName("link");
#else
    go->setMinimumWidth(155);
#endif
    f->addWidget(go);
#ifdef Q_OS_WIN
    connect(go,&QPushButton::clicked,this,[this]{enqueue();});
#else
    connect(go,&QPushButton::clicked,this,[this]{if(encoding)cancelQueue();else enqueue();});
#endif
    root->addWidget(footer);
    open->setFocus(Qt::OtherFocusReason);
#ifdef Q_OS_MACOS
    auto *files=menuBar()->addMenu("文件");
    openFilesAction=files->addAction("添加视频…",QKeySequence::Open,this,&MainWindow::chooseFiles);
    openFolderAction=files->addAction("添加文件夹…",QKeySequence(Qt::CTRL|Qt::SHIFT|Qt::Key_O),dir,&QPushButton::click);
    files->addSeparator();
    files->addAction("关闭窗口",QKeySequence::Close,this,&QWidget::close);
    files->addAction("关于 Orange Encoder",about,&QPushButton::click)->setMenuRole(QAction::AboutRole);
    files->addAction("检查更新…",updates,&QPushButton::click)->setMenuRole(QAction::ApplicationSpecificRole);
    files->addAction("退出 Orange Encoder",QKeySequence::Quit,this,&QWidget::close)->setMenuRole(QAction::QuitRole);
    auto *windows=menuBar()->addMenu("窗口");
    windows->addAction("最小化",QKeySequence(Qt::CTRL|Qt::Key_M),this,&QWidget::showMinimized);
#else
    auto *shortcut=new QShortcut(QKeySequence::Open,this);connect(shortcut,&QShortcut::activated,this,&MainWindow::chooseFiles);
#ifdef Q_OS_WIN
    new QShortcut(QKeySequence(Qt::CTRL|Qt::SHIFT|Qt::Key_O),this,[this,dir]{if(canImport())dir->click();});
    new QShortcut(QKeySequence(Qt::CTRL|Qt::Key_W),this,[this]{close();});
#endif
#endif
    auto *esc=new QShortcut(QKeySequence(Qt::Key_Escape),this);connect(esc,&QShortcut::activated,this,[this]{if(selected)selectPanel(0);});
}

void MainWindow::notify(const QString &s,bool warning){
    setLabel(notice,s,warning?"err":"muted");
    notice->setVisible(!s.isEmpty());
#ifdef Q_OS_WIN
    auto *bar=notice->parentWidget();
    if(warning!=bar->property("warning").toBool()){
        bar->setProperty("warning",warning);
        bar->style()->unpolish(bar);bar->style()->polish(bar);
        bar->update();
    }
    notification->setVisible(!s.isEmpty());
#endif
}
bool MainWindow::canImport() const{
#ifdef Q_OS_WIN
    return !closing;
#else
    return !closing&&!encoding;
#endif
}
bool MainWindow::editable(const Version &v) const{
    return !encoding||(canImport()&&v.state==State::Pending);
}
// Finishing the last running task must not expand the scope of an edit
// in progress to include earlier results. Explicit per-row edits still work.
bool MainWindow::pendingOnly() const{
#ifdef Q_OS_WIN
    if(encoding)return true;
    for(const auto &clip:clips)for(const auto &v:clip.versions)
        if(v.state==State::Pending)return true;
#endif
    return false;
}
void MainWindow::chooseFiles(){
    if(!canImport())return;
    const QString filter="视频文件 (*."+extensions().join(" *.")+");;所有文件 (*)";
    addPaths(QFileDialog::getOpenFileNames(this,"添加视频",{},filter));
}
void MainWindow::highlightDrop(bool active){
    auto *area=stage->widget(0);
    area->setProperty("dragging",active);
    area->style()->unpolish(area);area->style()->polish(area);area->update();
}
void MainWindow::dragEnterEvent(QDragEnterEvent *e){
    if(canImport() && e->mimeData()->hasUrls()){
        e->acceptProposedAction();highlightDrop(true);
    }
}
void MainWindow::dragLeaveEvent(QDragLeaveEvent *e){highlightDrop(false);e->accept();}
void MainWindow::dropEvent(QDropEvent *e){
    highlightDrop(false);
    if(!canImport())return;
    QStringList files;
    for(const auto &url:e->mimeData()->urls())if(url.isLocalFile())files<<url.toLocalFile();
    addPaths(files);e->acceptProposedAction();
}
void MainWindow::addPaths(const QStringList &paths){
    if(closing||paths.isEmpty())return;
    if(!canImport()){
        deferredImports+=paths;
        notify("新视频将在当前批次结束后添加。");
        return;
    }
    if(tool("ffprobe").isEmpty()||tool("ffmpeg").isEmpty()){
        notify("未找到 FFmpeg 或 ffprobe，请重新安装或完整解压应用。",true);return;
    }
    QSet<QString> known;
    for(const auto &c:clips)known.insert(c.media.path);
    for(const auto &p:inputs)known.insert(p);
    if(!probing.isEmpty())known.insert(probing);
    const qsizetype before=inputs.size();
    auto add=[&](const QFileInfo &info){
        if(!info.isFile())return;
        QString canonical=info.canonicalFilePath();
        if(canonical.isEmpty()||known.contains(canonical))return;
        inputs.enqueue(canonical);known.insert(canonical);
    };
    for(const auto &path:paths){
        QFileInfo info(path);
        if(info.isDir()){
            for(const auto &entry:QDir(path).entryInfoList(QDir::Files,QDir::Name))
                if(extensions().contains(entry.suffix().toLower()))add(entry);
        } else add(info);
    }
    if(inputs.size()==before){notify("没有新的视频。重复文件会自动跳过。");return;}
    if(probing.isEmpty()){badFiles.clear();readNext();}
}
void MainWindow::readNext(){
    if(closing)return;
    if(inputs.isEmpty()){
        probing.clear();
        if(badFiles.isEmpty())notify({});
        else notify(QString("跳过 %1 个无法读取的视频  ·  %2").arg(badFiles.size()).arg(badFiles.join("、")),true);
        rebuild();return;
    }
    probing=inputs.dequeue();
    notify("正在读取  "+fileLabel(probing)+QString("   ·   还有 %1 个").arg(inputs.size()));
    updateSummary();
    importStage=ImportStage::Metadata;
    probeTimeout.start(20000);
    probe.start(tool("ffprobe"),probeArguments(probing));
}
void MainWindow::probeEnded(bool success){
    probeTimeout.stop();
    if(closing)return;
    const auto data=probe.readAllStandardOutput();
    probe.readAllStandardError();
    if(importStage==ImportStage::Metadata){
        QString error;
        if(success)importing=parseMedia(data,probing,error);
        if(!importing){
            badFiles<<fileLabel(probing);
            QTimer::singleShot(0,this,&MainWindow::readNext);
            return;
        }
        if(importing->reportedTsDuration){
            importStage=ImportStage::Timeline;
            scan=TransportScan{};
            notify("正在核对 TS 时长  "+fileLabel(probing));
            probeTimeout.start(30000);
            probe.start(tool("ffmpeg"),transportScanArguments(*importing));
            return;
        }
    }else if(importStage==ImportStage::Timeline){
        if(success){
            scan.feed(data);
            scan.apply(*importing);
        }
    }else{
        Clip c;
        c.media=*importing;c.poster=posterImage(data,c.media);
        Version v;v.id=++serial;v.options=batch;
        c.versions<<v;clips<<c;
        importing.reset();
        if(clips.size()==1||clips.size()%10==0)rebuild();
        QTimer::singleShot(0,this,&MainWindow::readNext);
        return;
    }
    importStage=ImportStage::Poster;
    const auto &m=*importing;
    QStringList args{"-v","error","-nostdin","-protocol_whitelist","file,pipe"};
    if(m.duration>2&&m.canSeekByTime())args<<"-ss"<<QString::number(qMin(8.,m.duration*.15));
    args<<"-i"<<probing<<"-map"<<"0:"+QString::number(m.videoIndex)
        <<"-frames:v"<<"1"<<"-vf"<<"framestep=5,scale=336:204:force_original_aspect_ratio=decrease,tile=2x1"
        <<"-c:v"<<"png"<<"-f"<<"image2pipe"<<"pipe:1";
    probeTimeout.start(10000);
    probe.start(tool("ffmpeg"),args);
}
Clip *MainWindow::owner(int id){
    for(auto &c:clips)for(const auto &v:c.versions)if(v.id==id)return &c;
    return nullptr;
}
Version *MainWindow::version(int id){
    if(auto *c=owner(id))for(auto &v:c->versions)if(v.id==id)return &v;
    return nullptr;
}
void MainWindow::reset(){
    if(encoding||!probing.isEmpty())return;
    clips.clear();selected=0;panel->edit(batch,nullptr,{});notify({});rebuild();
}
void MainWindow::removeClip(int i){
    if(i<0||i>=clips.size())return;
    for(const auto &v:clips[i].versions)if(!editable(v))return;
    if(owner(selected)==&clips[i]){selected=0;panel->edit(batch,nullptr,{});}
    clips.removeAt(i);
    if(clips.isEmpty()){selected=0;panel->edit(batch,nullptr,{});}
    notify({});rebuild();
}
void MainWindow::addVersion(int i){
    if(!canImport()||i<0||i>=clips.size())return;
    Version v;
    v.id=++serial;v.linked=false;
    v.options=fromPreset(clips[i].versions.first().options.codec=="prores"?0:5);
    clips[i].versions.append(v);selectPanel(v.id);
}
void MainWindow::setOptions(int id,const Options &o,bool link){
    if(auto *v=version(id)){
        if(!editable(*v))return;
        const bool reuse=v->linked==link&&v->options.format==o.format&&v->options.codec==o.codec;
        *v=Version();v->id=id;v->linked=link;v->options=o;
        if(selected==id&&sender()!=panel){
#ifdef Q_OS_WIN
            auto *clip=owner(id);
            const int index=int(v-clip->versions.constData())+1;
            panel->edit(o,&clip->media,fileLabel(clip->media.path)+QString(" · 版本 %1").arg(index));
#else
            panel->edit(o,&owner(id)->media,fileLabel(owner(id)->media.path)+" · "+planLabel(o));
#endif
        }
        if(reuse){renderStatus(*v);updateSummary();}
        else rebuild();
    }
}
Clip *MainWindow::previewClip(){
    if(encoding||!probing.isEmpty())return nullptr;
    if(selected>0)return owner(selected);
    const bool pending=pendingOnly();
    for(auto &c:clips)for(const auto &v:c.versions)
        if(v.linked&&(!pending||v.state==State::Pending))return &c;
    return nullptr;
}
void MainWindow::applyBatch(const Options &o){
    const bool reuse=batch.format==o.format&&batch.codec==o.codec;
    batch=o;
    const bool pending=pendingOnly();
    for(auto &c:clips)for(auto &v:c.versions){
        if(!v.linked||(pending&&v.state!=State::Pending))continue;
        const int id=v.id;
        v=Version();v.id=id;v.options=batch;
        if(reuse)renderStatus(v);
    }
    if(reuse)updateSummary();
    else rebuild();
}
void MainWindow::selectPanel(int id){
    auto *v=version(id);
    if(id&&(!v||!editable(*v)))return;
    selected=id;
    if(v){
        Clip *c=owner(id);
        const int index=int(v-&c->versions[0])+1;
        panel->edit(v->options,&c->media,fileLabel(c->media.path)+QString(" · 版本 %1").arg(index));
    }else {selected=0;panel->edit(batch,nullptr,{});}
    rebuild();
}
void MainWindow::chooseFolder(){
    const QString dir=QFileDialog::getExistingDirectory(this,"选择输出目录",lastFolder);
    if(!dir.isEmpty()){lastFolder=dir;updateSummary();}
}
QString MainWindow::outputDir(const Clip &c) const{
    return lastFolder.isEmpty()?QFileInfo(c.media.path).absolutePath():lastFolder;
}
void MainWindow::reveal(const QString &path){
#ifdef Q_OS_MACOS
    if(QFileInfo::exists(path)&&QProcess::startDetached("/usr/bin/open",{"-R",path}))return;
#elif defined(Q_OS_WIN)
    const auto native=QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()).toStdWString();
    PIDLIST_ABSOLUTE item=nullptr;
    if(SUCCEEDED(SHParseDisplayName(native.c_str(),nullptr,&item,0,nullptr))){
        const HRESULT result=SHOpenFolderAndSelectItems(item,0,nullptr,0);
        CoTaskMemFree(item);
        if(SUCCEEDED(result))return;
    }
#endif
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
}
void MainWindow::updateEstimates(){
    if(encoding&&panel->isHidden())return;
    const bool pending=!selected&&pendingOnly();
    SizeEstimate totalSize;
    // A batch change only applies to linked outputs. A shared source occupies
    // disk once, even when two of its outputs are linked to the same slider.
    for(const auto &clip:std::as_const(clips)){
        bool counted=false;
        for(const auto &v:clip.versions){
            if(selected?v.id!=selected:!v.linked)continue;
            if(pending&&v.state!=State::Pending)continue;
            const auto part=estimateSize(clip.media,v.options,clip.samples);
            totalSize.include(part,!counted);
            counted=true;
            if(panel->adjustingQuality()&&part.valid()&&v.state==State::Pending){
                if(auto *label=messages.value(v.id)){
                    const auto detail="约 "+estimateLabel(part.expected)+"  ·  "+part.change();
                    setLabel(label,detail,part.percentage()>100?"accent":"ok");
                }
            }
            if(auto *entry=formats.value(v.id)){
                QString info=planLabel(v.options)+"  ·  "+description(v.options);
                if(part.valid())info+="\n预计 "+estimateLabel(part.expected)+"  ·  "+part.relativeSize()+"  ·  "+part.change();
                entry->setToolTip(info);
            }
        }
    }
    panel->showEstimate(totalSize,!clips.isEmpty());
}
void MainWindow::updateSummary(){
    int count=0,pending=0,done=0,canceled=0;
    for(const auto &c:std::as_const(clips))for(const auto &v:c.versions){
        ++count;
        if(v.state==State::Done)++done;
        if(v.state==State::Pending)++pending;
        if(v.state==State::Canceled)++canceled;
    }
    stage->setCurrentIndex(clips.isEmpty()?0:1);
    fileTools->setVisible(!clips.isEmpty());
    numFiles->setText(QString::number(clips.size()));
    const bool idle=!encoding&&probing.isEmpty();
    clear->setEnabled(idle);choose->setEnabled(canImport());
    const bool settingsVisible=!encoding||(canImport()&&pending>0);
    panel->setVisible(settingsVisible);
#ifdef Q_OS_WIN
    clear->setVisible(!encoding);
    stopAll->setVisible(encoding);
    stopAll->setEnabled(!stopping);
    stopAll->setText(stopping?"正在停止":"停止全部");
    go->setVisible(!encoding||pending>0);
    parallel->setEnabled(!stopping);
#endif
#ifdef Q_OS_MACOS
    openFilesAction->setEnabled(!encoding);
    openFolderAction->setEnabled(!encoding);
#endif
    auto *source=previewClip();
    panel->setPreviewSource(source?fileLabel(source->media.path):QString());
    updateEstimates();
    folderReset->setVisible(!lastFolder.isEmpty());
    folderReset->setEnabled(settingsVisible);folder->setEnabled(settingsVisible);
    folder->setToolTip(encoding?"选择新任务的输出目录，已提交的任务保持原位置":"选择输出目录");
    const QString dest=(lastFolder.isEmpty()?QString("原文件所在文件夹"):QDir::toNativeSeparators(lastFolder));
    destination->setText(dest);destination->setToolTip(dest);
    progress->setVisible(encoding);
#ifdef Q_OS_WIN
    summary->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    go->setEnabled(!stopping&&probing.isEmpty()&&(encoding?pending>0:count>0));
    if(encoding){
        go->setText("加入转码");
        updateProgress();
        return;
    }
#else
    go->setEnabled(encoding?!stopping:idle&&count>0);
    if(encoding){
        go->setText(stopping?"正在停止":"停止全部");setGlyph(go,"stop");
        return;
    }
#endif
    setGlyph(go,"play");
    go->setText(count&&done==count?"再次转码":count&&!pending&&!canceled?"重试失败项":"开始转码");
    if(clips.isEmpty())summary->setText(probing.isEmpty()?"":"正在读取视频…");
    else summary->setText(QString("%1 段视频   ·   %2 个输出").arg(clips.size()).arg(count)
        +(done?QString("   ·   已完成 %1 个").arg(done):parallelLimit==1?"   ·   依次处理":""));
}

QWidget *MainWindow::versionLine(int i,int j){
    const auto &v=clips[i].versions[j];
    const int id=v.id;
    const bool locked=!editable(v);
#ifdef Q_OS_WIN
    auto *wrap=new fluent::VersionRow(j>0,locked,hasResults);
    versionRows.insert(id,wrap);
    auto *line=new QHBoxLayout;
    wrap->line->insertLayout(0,line,1);
    line->setSpacing(j?8:12);
    auto *tools=wrap->tools;
    auto *info=wrap->plan;
#else
    auto *wrap=widget("version");
    auto *line=new QHBoxLayout(wrap);
    line->setContentsMargins(11,11,8,11);line->setSpacing(6);
    auto *tools=line;
    auto *info=new QVBoxLayout;info->setSpacing(1);
#endif
    wrap->setProperty("selected",id==selected);
    const auto &c=clips[i];
    const auto &m=c.media;
    if(!j){
        auto *image=text("","poster");image->setFixedSize(94,58);image->setAlignment(Qt::AlignCenter);
        image->setAccessibleDescription(m.duration>0?"时长 "+clockLabel(m.duration):"时长未知");
        image->setToolTip(image->accessibleDescription());
#ifdef Q_OS_WIN
        wrap->poster=image;
        image->setScaledContents(!c.poster.isNull());
#endif
        image->setPixmap(c.poster.isNull()?symbol("film").pixmap(26):c.poster);line->addWidget(image);
        auto *details=new QVBoxLayout;
#ifdef Q_OS_WIN
        details->setSpacing(3);details->setAlignment(Qt::AlignVCenter);
#else
        line->addSpacing(3);details->setSpacing(4);
#endif
        auto *name=new Elide(fileLabel(m.path),"name");name->setToolTip(QDir::toNativeSeparators(m.path));
        details->addWidget(name);
#ifdef Q_OS_WIN
        const auto depth=m.depth>8?QString(" %1 位").arg(m.depth):QString();
        const auto meta=QString("%1 × %2 · %3 · %4").arg(m.width).arg(m.height).arg(codecName(m.codec)+depth,sizeLabel(m.bytes));
#else
        const auto meta=QString("%1 × %2   ·   %3   ·   %4").arg(m.width).arg(m.height).arg(codecName(m.codec),sizeLabel(m.bytes));
#endif
        auto *caption=new Elide(meta,"muted");
        caption->wholeParts=true;
        caption->compact=QString("%1×%2  ·  %3").arg(m.width).arg(m.height).arg(sizeLabel(m.bytes));
        caption->setToolTip(meta+QString("\n%1 fps   ·   %2   ·   %3 条音轨   ·   %4 条字幕")
            .arg(m.fps,0,'f',2).arg(m.pixelFormat).arg(m.audio.size()).arg(m.subtitles.size()));
        details->addWidget(caption);
        line->addLayout(details,1);
    }else{
#ifdef Q_OS_WIN
        auto *branch=text("");branch->setPixmap(symbol("branch").pixmap(16));
        const auto index=matchingPreset(v.options);
        const auto suffix=index<0?QString():" · "+presets()[index].title;
        line->addWidget(branch);
        line->addWidget(new Elide(QString("版本 %1").arg(j+1)+suffix,"muted"),1);
#else
        line->addSpacing(19);
        auto *branch=text("");branch->setPixmap(symbol("branch",QColor("#8c96a4")).pixmap(18));
        line->addWidget(branch);
        line->addWidget(new Elide(QString("版本 %1").arg(j+1),"muted"),1);
#endif
    }
    if(!locked){
        auto *options=combo();
        formats.insert(id,options);
        options->setObjectName("inline");
        options->setAccessibleName(QString("版本 %1 的预设").arg(j+1));
        options->addItem("跟随整批");
        options->setItemData(0,planLabel(v.linked?v.options:batch),Qt::UserRole+1);
        for(const auto &p:presets())options->addItem(formatName(p.format)+"  /  "+codecName(p.codec));
        int idx=matchingPreset(v.options)+1;
        if(!idx){options->addItem(planLabel(v.options));idx=options->count()-1;}
        options->setCurrentIndex(v.linked?0:idx);
#ifdef Q_OS_WIN
        options->setFixedSize(126,28);
#else
        options->setFixedWidth(142);
#endif
        connect(options,&QComboBox::activated,this,[this,id](int row){
            if(row>presets().size())return;
            setOptions(id,row?fromPreset(row-1):batch,!row);
        });
#ifdef Q_OS_WIN
        info->addWidget(options,0,Qt::AlignLeft);
#else
        info->addWidget(options);
#endif
    } else {
#ifdef Q_OS_WIN
        info->addWidget(text(planLabel(v.options).simplified(),"plan"));
#else
        info->addWidget(text(planLabel(v.options),"name"));
#endif
    }
    auto *msg=new Elide({},"muted");
    msg->wholeParts=true;
#ifdef Q_OS_WIN
    if(!locked)msg->setContentsMargins(8,0,0,0);
    msg->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);
#else
    msg->setContentsMargins(5,0,0,0);
    line->addLayout(info,encoding?1:0);
#endif
    messages.insert(id,msg);info->addWidget(msg);
    auto *action=button("","link");
#ifdef Q_OS_WIN
    wrap->action=action;
#endif
    actions.insert(id,action);
    connect(action,&QPushButton::clicked,this,[this,id]{
        auto *v=version(id);if(!v)return;
        if(v->state==State::Done)reveal(v->path);
        else if(v->state==State::Running){
            if(auto *runner=active.value(id))runner->cancel();
        }
        else if(v->state==State::Failed)showDetails(id);
        else if(!encoding)enqueue(id);
        else if(v->state==State::Queued&&queue.removeOne(id)){
            v->state=State::Canceled;v->status="已取消";++finished;++failed;showStatus(id);
            updateProgress();
        }
    });
    tools->addWidget(action);renderStatus(v);
    if(!locked){
        auto *edit=button("","tool","sliders");
        edit->setCheckable(true);edit->setChecked(id==selected);
        edit->setAccessibleName(QString("版本 %1 高级设置").arg(j+1));
        edit->setToolTip(id==selected?"返回整批设置":"单独设置这个版本");
        connect(edit,&QPushButton::clicked,this,[this,id]{selectPanel(id==selected?0:id);});
        tools->addWidget(edit);
    }
    if(j==0&&canImport()){
        auto *extra=button("版本","small","plus");extra->setToolTip("为这段视频再添加一个输出版本");
#ifdef Q_OS_WIN
        wrap->extra=extra;
        extra->setAccessibleName("版本");
#endif
        connect(extra,&QPushButton::clicked,this,[this,i]{addVersion(i);});tools->addWidget(extra);
    }
    if(!locked){
        if(j==0){
            auto *remove=button("","tool","close");remove->setToolTip("移出队列");remove->setAccessibleName("移除 "+fileLabel(m.path));
            for(const auto &item:c.versions)if(!editable(item))remove->setEnabled(false);
            connect(remove,&QPushButton::clicked,this,[this,i]{removeClip(i);});tools->addWidget(remove);
        }else{
            auto *remove=button("移除","small","close");
#ifdef Q_OS_WIN
            wrap->extra=remove;
            remove->setAccessibleName(QString("移除版本 %1").arg(j+1));
#else
            remove->setMinimumWidth(90);
#endif
            remove->setToolTip("从队列中移除当前版本，保留已导出的文件");
            connect(remove,&QPushButton::clicked,this,[this,i,id]{
                const auto *item=version(id);
                if(!item||!editable(*item))return;
                clips[i].versions.removeIf([id](const Version &v){return v.id==id;});
                if(selected==id){selected=0;panel->edit(batch,nullptr,{});}
                rebuild();
            });
            tools->addWidget(remove);
        }
    }
    return wrap;
}
void MainWindow::showStatus(int id){
    if(auto *v=version(id))renderStatus(*v);
}
void MainWindow::renderStatus(const Version &item){
    const auto *v=&item;
    const int id=v->id;
    auto *message=messages.value(id);
    auto *action=actions.value(id);
    if(!message||!action)return;
    if(auto *options=formats.value(id))options->setToolTip(planLabel(v->options)+"  ·  "+description(v->options));
    QString info=v->status,role="muted",label;
    switch(v->state) {
    case State::Running: label="取消";role="accent";break;
    case State::Done: label="打开目录";role="ok";break;
    case State::Canceled: if(!encoding)label="重试";break;
    case State::Failed: role="err";label="详情";break;
    case State::Queued:info="等待中";label="取消";break;
    case State::Pending:
        info=(v->linked?QString("跟随整批  ·  "):QString())+description(v->options);
        break;
    }
#ifdef Q_OS_WIN
    message->setProperty("finished",v->state==State::Done);
    if(v->state==State::Pending&&!v->linked)role="accent";
    if(v->state==State::Running)info=info.simplified();
    versionRows.value(id)->setAction(label);
#endif
    setLabel(message,info,role);
    if(v->state==State::Running||v->state==State::Queued){
        auto detail=info;
#ifdef Q_OS_WIN
        if(auto *runner=active.value(id)){
            const auto name=encoderDetail(runner->encoder(),runner->encoder());
            if(!name.isEmpty()&&!info.contains(name))detail+="\n"+name;
        }
#endif
        message->setToolTip(detail+"\n输出到 "+QDir::toNativeSeparators(v->targetDir));
    }
    if(v->state==State::Done)message->setToolTip(info+"\n"+QDir::toNativeSeparators(v->path)+"\n"+v->details);
#ifndef Q_OS_WIN
    action->setText(label);action->setVisible(!label.isEmpty());
#endif
    action->setToolTip(QDir::toNativeSeparators(v->path));
}
QWidget *MainWindow::clipCard(int i){
#ifdef Q_OS_WIN
    auto *card=new fluent::ClipCard(encoding);
    for(int j=0;j<clips[i].versions.size();++j){
        auto *row=static_cast<fluent::VersionRow*>(versionLine(i,j));
        card->add(row);
        const auto &v=clips[i].versions[j];
        if(v.state==State::Running){
            card->setRunning(row,true);
            card->setProgress(row,v.percent);
        }
    }
#else
    auto *card=widget("card");
    auto *layout=new QVBoxLayout(card);
    layout->setContentsMargins(0,0,0,0);layout->setSpacing(0);
    for(int j=0;j<clips[i].versions.size();++j){
        if(j>0)layout->addWidget(rule());
        layout->addWidget(versionLine(i,j));
    }
#endif
    return card;
}
void MainWindow::rebuild(){
    const int oldScroll=scroll->verticalScrollBar()->value();
    messages.clear();actions.clear();formats.clear();
    clearLayout(list);
#ifdef Q_OS_WIN
    versionRows.clear();
    hasResults=false;
    for(const auto &clip:std::as_const(clips))for(const auto &v:clip.versions)
        if(v.state!=State::Pending)hasResults=true;
    for(int i=0;i<clips.size();++i)list->addWidget(clipCard(i));
#else
    if(!clips.isEmpty()){
        auto *group=widget("stack");
        auto *items=new QVBoxLayout(group);
        items->setContentsMargins(1,1,1,1);items->setSpacing(0);
        for(int i=0;i<clips.size();++i){
            if(i)items->addWidget(rule());
            items->addWidget(clipCard(i));
        }
        list->addWidget(group);
    }
#endif
    list->addStretch();
    updateSummary();
    QTimer::singleShot(0,scroll,[this,oldScroll]{
        scroll->verticalScrollBar()->setValue(oldScroll);
    });
}
void MainWindow::showDetails(int id){
    auto *v=version(id);if(!v)return;
#ifdef Q_OS_WIN
    const auto item=fileLabel(owner(id)->media.path)+"  ·  "+planLabel(v->options);
    switch(showTaskDetails(this,item,v->status,v->details,!encoding&&probing.isEmpty(),!encoding)){
    case TaskAction::Retry:enqueue(id);break;
    case TaskAction::Edit:selectPanel(id);break;
    case TaskAction::Close:break;
    }
#else
    QMessageBox info(this);info.setWindowTitle("任务详情");
    info.setTextFormat(Qt::PlainText);info.setIcon(QMessageBox::Warning);
    info.setText(fileLabel(owner(id)->media.path)+"  ·  "+planLabel(v->options));
    info.setInformativeText(v->status);
    if(!v->details.isEmpty())info.setDetailedText(v->details);
    auto *again=info.addButton("重试",QMessageBox::AcceptRole);
    auto *edit=info.addButton("修改设置",QMessageBox::ActionRole);
    again->setEnabled(!encoding&&probing.isEmpty());edit->setEnabled(!encoding);
    info.addButton("关闭",QMessageBox::RejectRole);
    info.exec();
    if(info.clickedButton()==again)enqueue(id);
    if(info.clickedButton()==edit)selectPanel(id);
#endif
}
void MainWindow::enqueue(int onlyId){
    if(!canImport()||stopping||!probing.isEmpty()||(encoding&&onlyId))return;
    const bool append=encoding;
    const bool pending=!onlyId&&pendingOnly();
    bool allDone=true;
    for(const auto &clip:std::as_const(clips))for(const auto &v:clip.versions)
        if(v.state!=State::Done)allDone=false;
    const int before=queue.size();
    for(auto &clip:clips)for(auto &v:clip.versions){
        if(onlyId&&v.id!=onlyId)continue;
        // Appending never resubmits a failed, canceled or already committed output.
        if(pending&&v.state!=State::Pending)continue;
        if(!onlyId&&!allDone&&v.state==State::Done)continue;
        v.state=State::Queued;v.percent=0;
        v.targetDir=outputDir(clip);
        v.status.clear();v.path.clear();v.details.clear();
        queue.enqueue(v.id);
    }
    if(queue.size()==before)return;
    if(!append)total=finished=failed=0;
    total+=queue.size()-before;
    progress->setRange(0,total*100);
    encoding=true;
    selected=0;panel->edit(batch,nullptr,{});
#ifdef Q_OS_WIN
    notify(append?QString("已加入 %1 个输出，有空位时自动开始。").arg(queue.size()-before)
                 :QString("正在转码，可继续添加视频或输出版本。"));
#else
    notify({});
#endif
    rebuild();startNext();
}

void MainWindow::startNext(){
    if(closing||!encoding)return;
    // Only this dispatcher owns slots. A lower limit takes effect as
    // existing encoders finish, including validation and cancellation.
    while(!stopping&&!queue.isEmpty()&&active.size()<parallelLimit)
        startOutput(queue.dequeue());
    if(active.isEmpty()){finishRun();return;}
    updateProgress();
}

void MainWindow::startOutput(int id){
    auto *v=version(id);
    if(!v||v->state!=State::Queued){++failed;++finished;return;}
    auto *runner=new Runner(this);
    active.insert(id,runner);
    v->state=State::Running;v->status="准备中";showStatus(id);
#ifdef Q_OS_WIN
    if(auto *row=versionRows.value(id))row->owner->setRunning(row,true);
#endif
    if(auto *message=messages.value(id))scroll->ensureWidgetVisible(message,8,35);
    // Import and edit operations can reallocate the list and rebuild every
    // card. Resolve the row, media and output by stable ID for each signal.
    connect(runner,&Runner::progress,this,[this,id,runner](int pct,const QString &detail){
        if(closing||active.value(id)!=runner)return;
        if(auto *v=version(id)){
            v->percent=pct;
#ifdef Q_OS_WIN
            if(auto *row=versionRows.value(id))row->owner->setProgress(row,pct);
            const auto readable=encoderDetail(runner->encoder(),detail);
            v->status=pct<0?readable:QString("%1% · ").arg(pct)+encodingStatus(readable,*runner,pct,owner(id)->media.duration);
#else
            v->status=pct<0?detail:QString("%1%  ·  ").arg(pct)+detail;
#endif
            renderStatus(*v);
        }
        updateProgress();
    });
    connect(runner,&Runner::completed,this,[this,id,runner](bool ok,const QString &why,const QString &path){
        if(closing||active.value(id)!=runner)return;
        active.remove(id);
        runner->deleteLater();
        if(auto *v=version(id)){
            v->state=ok?State::Done:why=="已取消"?State::Canceled:State::Failed;
            v->status=why;v->path=path;v->details=runner->diagnostics();
#ifdef Q_OS_WIN
            if(ok){
                v->status=outputSummary(owner(id)->media.bytes,path);
                v->details=why+"\n"+v->details;
            }
            if(auto *row=versionRows.value(id))row->owner->setRunning(row,false);
#endif
            renderStatus(*v);
        }
        if(!ok)++failed;
        ++finished;
        updateProgress();
        QTimer::singleShot(0,this,&MainWindow::startNext);
    });
    runner->start(owner(id)->media,v->options,v->targetDir);
}

void MainWindow::updateProgress(){
    int current=0;
    bool unknown=false;
    for(auto it=active.cbegin();it!=active.cend();++it)
        if(auto *v=version(it.key())){
            if(v->percent<0)unknown=true;
            else current+=v->percent;
        }
    progress->setRange(0,unknown?0:total*100);
    if(!unknown)progress->setValue(finished*100+current);
#ifdef Q_OS_WIN
    summary->setText(QString("%1 条转码中 · %2 条等待").arg(active.size()).arg(queue.size()));
    summary->setToolTip(QString("已完成 %1 个，共提交 %2 个，失败或取消 %3 个").arg(finished-failed).arg(total).arg(failed));
#else
    summary->setText(QString("正在处理 %1 / %2").arg(qMin(finished+1,total)).arg(total)
        +(unknown?QString():QString("  ·  %1%").arg(current)));
#endif
}

void MainWindow::cancelQueue(){
    if(stopping||!encoding)return;
    stopping=true;
    for(int id:queue){
        if(auto *v=version(id)){
            v->state=State::Canceled;v->status="已取消";++finished;++failed;
            renderStatus(*v);
        }
    }
    queue.clear();
    for(auto *runner:active.values())runner->cancel();
    updateSummary();
    if(active.isEmpty())finishRun();
}
void MainWindow::finishRun(){
    encoding=false;
    summary->setToolTip({});
    if(stopping)notify("已停止。已完成的文件保留在输出目录。");
#ifdef Q_OS_WIN
    else if(failed)notify(QString("本次已完成 %1 个输出，%2 个失败或取消。可单独重试。").arg(total-failed).arg(failed),true);
    else notify(QString("转码完成，本次导出 %1 个文件。").arg(total));
#else
    else if(failed)notify(QString("%1 个输出已完成，%2 个失败或取消。可单独重试。").arg(total-failed).arg(failed),true);
    else notify(QString("转码完成，共导出 %1 个文件。").arg(total));
#endif
    stopping=false;rebuild();
    addPaths(std::exchange(deferredImports,{}));
}
} // namespace oe
