// SPDX-License-Identifier: GPL-3.0-only
#include "mainwindow.h"

namespace oe {
namespace {
QStringList extensions(){
    return {"mp4","mkv","mov","m4v","avi","webm","mpeg","mpg","wmv","flv","mxf","3gp","ts","mts","m2ts",
            "vob","f4v","m2v","rm","rmvb","ogv","divx","asf","m4s","hevc","h264","h265","av1","y4m","dv"};
}
QString modeLabel(const Options &o){
    if(o.codec=="prores")return QStringList{"422 Proxy","422 LT","422","422 HQ","4444","4444 XQ"}.value(o.prores.toInt());
    if(o.codec=="copy")return "不重编码";
    if(o.mode==Mode::Bitrate)return QString::number(o.bitrate)+" kb/s";
    if(o.mode==Mode::Size)return "约 "+QString::number(o.targetMB)+" MB";
    return "画质 "+QString::number(o.quality);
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
class Elide final : public QLabel {
public:
    explicit Elide(const QString &s=QString(), const QString &role=QString()) {
        setObjectName(role);setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        setMinimumWidth(10);setText(s);setToolTip(s);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(contentsRect(),Qt::AlignVCenter|Qt::AlignLeft,
            fontMetrics().elidedText(text(),Qt::ElideMiddle,contentsRect().width()));
    }
};
void setLabel(QLabel *l,const QString &s,const QString &role){
    l->setText(s);l->setToolTip(s);
    if(l->objectName()!=role){
        l->setObjectName(role);l->style()->unpolish(l);l->style()->polish(l);
    }
}
QPixmap posterImage(const QByteArray &data){
    QPixmap p;
    if(!p.loadFromData(data,"PNG"))return {};
    auto scaled=p.scaled(168,102,Qt::KeepAspectRatioByExpanding,Qt::SmoothTransformation);
    QPixmap result(168,102);result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath shape;shape.addRoundedRect(0,0,168,102,12,12);painter.setClipPath(shape);
    painter.drawPixmap((168-scaled.width())/2,(102-scaled.height())/2,scaled);
    painter.end();result.setDevicePixelRatio(2);return result;
}
}
MainWindow::MainWindow(){
    setWindowTitle("Orange Encoder");
    setMinimumSize(860,530);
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
    probeTimeout.setSingleShot(true);
    connect(&probeTimeout,&QTimer::timeout,this,[this]{probe.kill();});
    connect(&worker,&Runner::progress,this,[this](int pct,const QString &detail){
        progress->setValue(finished*100+pct);
        if(auto *v=version(runningId)){
            v->status=QString("%1%  ·  ").arg(pct)+detail;
            showStatus(runningId);
        }
        summary->setText(QString("正在处理 %1 / %2  ·  %3%").arg(finished+1).arg(total).arg(pct));
    });
    connect(&worker,&Runner::completed,this,[this](bool ok,const QString &why,const QString &path){
        if(closing)return;
        if(auto *v=version(runningId)){
            v->state=ok?State::Done:why=="已取消"?State::Canceled:State::Failed;
            v->status=why;v->path=path;v->details=worker.diagnostics();
            if(!ok)++failed;
            showStatus(v->id);
        }
        ++finished;runningId=0;
        QTimer::singleShot(0,this,&MainWindow::startNext);
    });
    rebuild();
    if(tool("ffmpeg").isEmpty()||tool("ffprobe").isEmpty())
        notify("缺少转码组件，请将便携包完整解压后运行。",true);
}
MainWindow::~MainWindow(){
    closing=true;probe.disconnect(this);
    if(probe.state()!=QProcess::NotRunning){probe.kill();probe.waitForFinished(2000);}
}
void MainWindow::closeEvent(QCloseEvent *e){
    if(encoding&&QMessageBox::question(this,"退出 Orange Encoder","停止当前任务并退出？已完成的文件将保留。",QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes){
        e->ignore();return;
    }
    closing=true;worker.cancel();probe.kill();e->accept();
}
void MainWindow::setup(){
    auto *central=new QWidget;
    setCentralWidget(central);
    auto *root=new QVBoxLayout(central);
    root->setSpacing(0);root->setContentsMargins(0,0,0,0);
    auto *header=widget("header");
    auto *bar=new QHBoxLayout(header);
    bar->setContentsMargins(23,15,20,15);bar->setSpacing(10);
    auto *logo=text("");logo->setPixmap(qApp->windowIcon().pixmap(32));
    bar->addWidget(logo);bar->addWidget(text("Orange Encoder","brand"));
    bar->addWidget(text("v" OE_VERSION,"release"));
    bar->addStretch();
    auto *about=button("关于","ghost","info");
    about->setFocusPolicy(Qt::TabFocus);
    bar->addWidget(about);
    connect(about,&QPushButton::clicked,this,[this]{showAbout(this);});
    root->addWidget(header);
    root->addWidget(rule());
    auto *center=new QHBoxLayout;center->setSpacing(0);
    root->addLayout(center,1);
    auto *left=new QVBoxLayout;
    left->setContentsMargins(21,17,21,15);left->setSpacing(12);
    center->addLayout(left,1);
    panel=new SettingsPanel;
    center->addWidget(panel);panel->hide();
    connect(panel,&SettingsPanel::dismissed,this,[this]{selectPanel(-1);});
    connect(panel,&SettingsPanel::changed,this,[this](const Options &o){
        if(!selected)applyBatch(o);else if(selected>0)setOptions(selected,o,false);
    });
    fileTools=new QWidget;
    auto *line=new QHBoxLayout(fileTools);
    line->setContentsMargins(0,0,0,0);line->setSpacing(8);
    numFiles=text({},"heading");line->addWidget(numFiles);
    line->addStretch();
    clear=button("清空","ghost","trash");line->addWidget(clear);
    choose=button("添加视频","plain","plus");line->addWidget(choose);
    connect(clear,&QPushButton::clicked,this,&MainWindow::reset);
    connect(choose,&QPushButton::clicked,this,&MainWindow::chooseFiles);
    left->addWidget(fileTools);
    controls=widget("card");
    auto *ctl=new QHBoxLayout(controls);
    ctl->setContentsMargins(13,11,12,11);ctl->setSpacing(7);
    ctl->addWidget(text("整批预设","muted"));
    batchPreset=combo();batchPreset->setAccessibleName("整批预设");
    for(const auto &p:presets())batchPreset->addItem(p.label);
    ctl->addWidget(batchPreset,5);
    batchMode=combo();batchMode->setAccessibleName("整批压缩方式");
    batchMode->addItems({"按画质","按体积","指定码率"});batchMode->setMinimumWidth(98);
    ctl->addWidget(batchMode,2);
    batchSize=new QDoubleSpinBox;
    batchSize->setKeyboardTracking(false);
    batchSize->setAccessibleName("每个视频的目标大小或码率");
    batchSize->setMinimumWidth(110);batchSize->setMaximumWidth(138);ctl->addWidget(batchSize);
    batchSettings=button("高级","ghost","sliders");
    batchSettings->setCheckable(true);batchSettings->setToolTip("整批高级设置");ctl->addWidget(batchSettings);
    connect(batchPreset,&QComboBox::activated,this,[this](int i){
        if(i>=presets().size())return;
        auto o=fromPreset(i);
        o.targetMB=batch.targetMB;o.mode=batch.mode;o.bitrate=batch.bitrate;
        applyBatch(o);
        if(selected==0)panel->edit(batch,nullptr,"整批设置 · 跟随预设的版本");
    });
    connect(batchMode,&QComboBox::activated,this,[this](int i){batch.mode=Mode(i);setBatchMode();});
    connect(batchSize,&QDoubleSpinBox::valueChanged,this,[this](double v){
        if(batch.mode==Mode::Size)batch.targetMB=v;else batch.bitrate=qRound(v);
        setBatchMode();
    });
    connect(batchSettings,&QPushButton::clicked,this,[this]{selectPanel(selected==0?-1:0);});
    left->addWidget(controls);
    notice=new Elide({},"muted");notice->hide();left->addWidget(notice);
    stage=new QStackedWidget;left->addWidget(stage,1);
    auto *empty=widget("drop");
    auto *drop=new QVBoxLayout(empty);
    drop->setAlignment(Qt::AlignCenter);drop->setSpacing(12);
    auto *art=widget("sample");
    art->setFixedSize(80,72);auto *fig=new QVBoxLayout(art);fig->setAlignment(Qt::AlignCenter);
    auto *film=text("");film->setPixmap(symbol("film",QColor("#e45a13")).pixmap(36));fig->addWidget(film);
    drop->addWidget(art,0,Qt::AlignCenter);drop->addSpacing(5);
    drop->addWidget(text("拖入视频，开始转码","hero"),0,Qt::AlignCenter);
    drop->addWidget(text("一次添加多个视频，按画质或目标大小导出","help"),0,Qt::AlignCenter);
    drop->addSpacing(8);
    auto *open=button("选择视频","primary","plus");open->setMinimumWidth(144);
    drop->addWidget(open,0,Qt::AlignCenter);
    auto *dir=button("添加文件夹","link");
    drop->addWidget(dir,0,Qt::AlignCenter);
    drop->addWidget(text("MP4    MOV    MKV    WebM    AVI    及更多格式","muted"),0,Qt::AlignCenter);
    connect(open,&QPushButton::clicked,this,&MainWindow::chooseFiles);
    connect(dir,&QPushButton::clicked,this,[this]{
        auto path=QFileDialog::getExistingDirectory(this,"添加文件夹");
        if(!path.isEmpty())addPaths({path});
    });
    stage->addWidget(empty);
    scroll=new QScrollArea;scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);scroll->setWidgetResizable(true);
    rows=new QWidget;list=new QVBoxLayout(rows);
    list->setSpacing(9);list->setContentsMargins(0,0,4,0);
    scroll->setWidget(rows);stage->addWidget(scroll);
    progress=new QProgressBar;progress->setTextVisible(false);progress->setFixedHeight(4);root->addWidget(progress);progress->hide();
    root->addWidget(rule());
    auto *footer=widget("footer");
    auto *f=new QHBoxLayout(footer);
    f->setContentsMargins(22,14,22,14);f->setSpacing(13);
    auto *location=new QVBoxLayout;location->setSpacing(2);
    summary=text({},"name");location->addWidget(summary);
    auto *dest=new QHBoxLayout;dest->setSpacing(4);
    destination=new Elide({},"muted");dest->addWidget(destination,1);
    folderReset=button("恢复默认","small");dest->addWidget(folderReset);
    connect(folderReset,&QPushButton::clicked,this,[this]{lastFolder.clear();updateSummary();});
    location->addLayout(dest);
    f->addLayout(location,1);
    folder=button("输出位置","plain","folder");f->addWidget(folder);
    connect(folder,&QPushButton::clicked,this,&MainWindow::chooseFolder);
    go=button("开始转码","primary","play");go->setMinimumWidth(138);f->addWidget(go);
    connect(go,&QPushButton::clicked,this,[this]{if(encoding)cancelQueue();else enqueue();});
    root->addWidget(footer);
    open->setFocus(Qt::OtherFocusReason);
    auto *shortcut=new QShortcut(QKeySequence::Open,this);connect(shortcut,&QShortcut::activated,this,&MainWindow::chooseFiles);
    auto *esc=new QShortcut(QKeySequence(Qt::Key_Escape),this);connect(esc,&QShortcut::activated,this,[this]{if(!encoding)selectPanel(-1);});
}

void MainWindow::notify(const QString &s,bool warning){
    setLabel(notice,s,warning?"err":"muted");
    notice->setVisible(!s.isEmpty());
}
void MainWindow::chooseFiles(){
    if(encoding)return;
    const QString filter="视频文件 (*."+extensions().join(" *.")+");;所有文件 (*)";
    addPaths(QFileDialog::getOpenFileNames(this,"添加视频",{},filter));
}
void MainWindow::dragEnterEvent(QDragEnterEvent *e){
    if(!encoding && e->mimeData()->hasUrls()) e->acceptProposedAction();
}
void MainWindow::dropEvent(QDropEvent *e){
    if(encoding)return;
    QStringList files;
    for(const auto &url:e->mimeData()->urls())if(url.isLocalFile())files<<url.toLocalFile();
    addPaths(files);e->acceptProposedAction();
}
void MainWindow::addPaths(const QStringList &paths){
    if(encoding||paths.isEmpty())return;
    if(tool("ffprobe").isEmpty()||tool("ffmpeg").isEmpty()){
        notify("未找到 FFmpeg 或 ffprobe，请完整解压软件包。",true);return;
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
    probeTimeout.start(20000);
    probe.start(tool("ffprobe"),probeArguments(probing));
}
void MainWindow::probeEnded(bool success){
    probeTimeout.stop();
    if(closing)return;
    const auto data=probe.readAllStandardOutput();
    probe.readAllStandardError();
    if(!importing){
        QString error;
        if(success)importing=parseMedia(data,probing,error);
        if(importing){
            const auto &m=*importing;
            QStringList args{"-v","error","-nostdin","-protocol_whitelist","file,pipe"};
            if(m.duration>2)args<<"-ss"<<QString::number(qMin(8.,m.duration*.15));
            args<<"-i"<<probing<<"-map"<<"0:"+QString::number(m.videoIndex)
                <<"-frames:v"<<"1"<<"-vf"<<"scale=336:204:force_original_aspect_ratio=decrease"
                <<"-c:v"<<"png"<<"-f"<<"image2pipe"<<"pipe:1";
            probeTimeout.start(10000);
            probe.start(tool("ffmpeg"),args);
            return;
        }
        badFiles<<fileLabel(probing);
    }else{
        Clip c;
        c.media=*importing;c.poster=posterImage(data);
        Version v;v.id=++serial;v.options=batch;
        c.versions<<v;clips<<c;
        importing.reset();
        if(clips.size()==1||clips.size()%10==0)rebuild();
    }
    QTimer::singleShot(0,this,&MainWindow::readNext);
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
    clips.clear();selected=-1;panel->hide();notify({});rebuild();
}
void MainWindow::removeClip(int i){
    if(encoding || i<0 || i>=clips.size())return;
    if(owner(selected)==&clips[i]){selected=-1;panel->hide();}
    clips.removeAt(i);
    if(clips.isEmpty()){selected=-1;panel->hide();}
    notify({});rebuild();
}
void MainWindow::addVersion(int i){
    if(encoding || i<0 || i>=clips.size())return;
    Version v;
    v.id=++serial;v.linked=false;
    v.options=fromPreset(clips[i].versions.first().options.codec=="prores"?0:5);
    clips[i].versions.append(v);selectPanel(v.id);
}
void MainWindow::setOptions(int id,const Options &o,bool link){
    if(encoding)return;
    if(auto *v=version(id)){
        *v=Version();v->id=id;v->linked=link;v->options=o;
        if(selected==id&&sender()!=panel)
            panel->edit(o,&owner(id)->media,fileLabel(owner(id)->media.path)+" · "+planLabel(o));
        rebuild();
    }
}
void MainWindow::updatePreset(){
    QSignalBlocker a(batchPreset),b(batchMode),c(batchSize);
    int n=matchingPreset(batch);
    if(batchPreset->count()>presets().size())batchPreset->removeItem(presets().size());
    if(n<0){batchPreset->addItem("自定义  ·  "+planLabel(batch));n=batchPreset->count()-1;}
    batchPreset->setCurrentIndex(n);
    bool normal=batch.codec!="copy"&&batch.codec!="prores";
    batchMode->setCurrentIndex(int(batch.mode));batchMode->setVisible(normal);
    batchSize->setVisible(normal&&batch.mode!=Mode::Quality);
    if(batch.mode==Mode::Size){
        batchSize->setDecimals(1);batchSize->setRange(.1,100000.);
        batchSize->setSuffix(" MB");batchSize->setValue(batch.targetMB);
        batchSize->setToolTip("每个视频的预计体积，实际大小可能略有浮动");
    }else if(batch.mode==Mode::Bitrate){
        batchSize->setDecimals(0);batchSize->setRange(48,1000000);
        batchSize->setSuffix(" kb/s");batchSize->setValue(batch.bitrate);
        batchSize->setToolTip("视频码率");
    }
    batchSettings->setChecked(selected==0);
}
void MainWindow::applyBatch(const Options &o){
    batch=o;
    for(auto &c:clips)for(auto &v:c.versions)if(v.linked){
        const int id=v.id;
        v=Version();v.id=id;v.options=batch;
        if(selected==id) panel->edit(v.options,&c.media,fileLabel(c.media.path)+" · "+planLabel(v.options));
    }
    rebuild();
}
void MainWindow::setBatchMode(){
    applyBatch(batch);
    if(selected==0)panel->edit(batch,nullptr,"整批设置 · 跟随预设的版本");
}
void MainWindow::selectPanel(int id){
    if(encoding)return;
    selected=id;
    if(id==0)panel->edit(batch,nullptr,"整批设置 · 跟随预设的版本");
    else if(auto *v=version(id)){
        Clip *c=owner(id);
        const int index=int(v-&c->versions[0])+1;
        panel->edit(v->options,&c->media,fileLabel(c->media.path)+QString("  ·  版本 %1").arg(index));
    }else selected=-1;
    panel->setVisible(selected>=0);rebuild();
}
void MainWindow::chooseFolder(){
    const QString dir=QFileDialog::getExistingDirectory(this,"选择输出目录",lastFolder);
    if(!dir.isEmpty()){lastFolder=dir;updateSummary();}
}
QString MainWindow::outputDir(const Clip &c) const{
    return lastFolder.isEmpty()?QFileInfo(c.media.path).absolutePath():lastFolder;
}
void MainWindow::reveal(const QString &path){
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
}
void MainWindow::updateSummary(){
    int count=0,pending=0,done=0;
    for(const auto &c:clips)for(const auto &v:c.versions){
        ++count;
        if(v.state==State::Done)++done;
        if(v.state==State::Pending||v.state==State::Canceled)++pending;
    }
    stage->setCurrentIndex(clips.isEmpty()?0:1);
    fileTools->setVisible(!clips.isEmpty());controls->setVisible(!clips.isEmpty());
    numFiles->setText(QString("视频队列   %1").arg(clips.size()));
    const bool idle=!encoding&&probing.isEmpty();
    clear->setEnabled(idle);choose->setEnabled(!encoding);controls->setEnabled(!encoding);
    folderReset->setVisible(!lastFolder.isEmpty());folderReset->setEnabled(!encoding);folder->setEnabled(!encoding);
    const QString dest="输出到   "+(lastFolder.isEmpty()?QString("原文件所在文件夹  ·  同名自动编号"):QDir::toNativeSeparators(lastFolder));
    destination->setText(dest);destination->setToolTip(dest);
    go->setEnabled(encoding?!stopping:idle&&count>0);
    progress->setVisible(encoding);
    if(encoding){
        go->setText(stopping?"正在停止":"停止全部");go->setIcon(symbol("stop",Qt::white));
        return;
    }
    go->setIcon(symbol("play",Qt::white));
    go->setText(count&&done==count?"再次转码":count&&!pending?"重试失败项":"开始转码");
    if(clips.isEmpty())summary->setText(probing.isEmpty()?"等待添加视频":"正在读取视频…");
    else summary->setText(QString("%1 段视频   ·   %2 个输出").arg(clips.size()).arg(count)
        +(done?QString("   ·   已完成 %1 个").arg(done):"   ·   依次处理"));
}

QWidget *MainWindow::versionLine(int i,int j){
    const auto &v=clips[i].versions[j];
    const int id=v.id;
    auto *wrap=new QWidget;wrap->setObjectName("version");
    auto *line=new QHBoxLayout(wrap);
    line->setContentsMargins(0,0,0,0);line->setSpacing(5);
    if(!encoding){
        auto *options=combo();
        options->setAccessibleName(QString("版本 %1 的预设").arg(j+1));
        options->addItem("跟随整批  ·  "+planLabel(batch));
        for(const auto &p:presets())options->addItem(formatName(p.format)+"  /  "+codecName(p.codec));
        int idx=matchingPreset(v.options)+1;
        if(!idx){options->addItem(planLabel(v.options));idx=options->count()-1;}
        options->setCurrentIndex(v.linked?0:idx);
        options->setMinimumWidth(128);
        options->setToolTip(planLabel(v.options)+"  ·  "+description(v.options));
        connect(options,&QComboBox::activated,this,[this,id](int row){
            if(row>presets().size())return;
            setOptions(id,row?fromPreset(row-1):batch,!row);
        });
        line->addWidget(options,5);
        auto *edit=button(selected==id?"收起":"高级设置","small",selected==id?"":"sliders");
        edit->setCheckable(true);edit->setChecked(id==selected);
        edit->setAccessibleName(QString("版本 %1 高级设置").arg(j+1));
        edit->setMinimumWidth(80);
        connect(edit,&QPushButton::clicked,this,[this,id]{selectPanel(id==selected?-1:id);});
        line->addWidget(edit);
    } else {
        auto *type=text(planLabel(v.options),"name");line->addWidget(type);
    }
    auto *msg=new Elide({},"muted");
    messages.insert(id,msg);line->addWidget(msg,encoding?5:4);
    auto *action=button("","link");
    actions.insert(id,action);
    connect(action,&QPushButton::clicked,this,[this,id]{
        auto *v=version(id);if(!v)return;
        if(v->state==State::Done)reveal(v->path);
        else if(v->state==State::Running)worker.cancel();
        else if(v->state==State::Failed)showDetails(id);
        else if(!encoding)enqueue(id);
        else if(v->state==State::Pending&&queue.removeOne(id)){
            v->state=State::Canceled;v->status="已取消";++finished;++failed;showStatus(id);
        }
    });
    line->addWidget(action);showStatus(id);
    if(!encoding){
        if(j==0){
            auto *extra=button("版本","link","plus");
            extra->setToolTip("再添加一个独立输出");
            connect(extra,&QPushButton::clicked,this,[this,i]{addVersion(i);});line->addWidget(extra);
        }else{
            auto *remove=button("移除","small");
            remove->setToolTip("从队列中移除当前版本，保留已导出的文件");
            connect(remove,&QPushButton::clicked,this,[this,i,id]{
                clips[i].versions.removeIf([id](const Version &v){return v.id==id;});
                if(selected==id){selected=-1;panel->hide();}
                rebuild();
            });
            line->addWidget(remove);
        }
    }
    return wrap;
}
void MainWindow::showStatus(int id){
    auto *v=version(id);
    auto *message=messages.value(id);
    auto *action=actions.value(id);
    if(!v||!message||!action)return;
    QString info=v->status,role="muted",label;
    switch(v->state) {
    case State::Running: label="取消";role="accent";break;
    case State::Done: label="打开目录";role="ok";break;
    case State::Canceled: if(!encoding)label="重试";break;
    case State::Failed: role="err";label="详情";break;
    case State::Pending:
        if(encoding&&queue.contains(id)){info="等待中";label="取消";}
        else info=description(v->options);
        break;
    }
    setLabel(message,info,role);
    if(v->state==State::Done)message->setToolTip(info+"\n"+QDir::toNativeSeparators(v->path)+"\n"+v->details);
    action->setText(label);action->setVisible(!label.isEmpty());
    if(!v->path.isEmpty())action->setToolTip(QDir::toNativeSeparators(v->path));
}
QWidget *MainWindow::clipCard(int i){
    const auto &c=clips[i];
    const auto &m=c.media;
    auto *card=widget("card");
    auto *main=new QVBoxLayout(card);
    main->setContentsMargins(14,12,10,12);main->setSpacing(8);
    auto *sourceRow=new QHBoxLayout;sourceRow->setSpacing(11);
    auto *image=text("","poster");image->setFixedSize(84,51);image->setAlignment(Qt::AlignCenter);
    image->setPixmap(c.poster.isNull()?symbol("film").pixmap(26):c.poster);sourceRow->addWidget(image);
    auto *details=new QVBoxLayout;details->setSpacing(3);
    auto *name=new Elide(fileLabel(m.path),"name");name->setToolTip(QDir::toNativeSeparators(m.path));
    details->addWidget(name);
    const QString meta=QString("%1 × %2   ·   %3   ·   %4   ·   %5")
        .arg(m.width).arg(m.height).arg(codecName(m.codec),clockLabel(m.duration),sizeLabel(m.bytes));
    auto *caption=new Elide(meta,"muted");
    caption->setToolTip(meta+QString("\n%1 fps   ·   %2   ·   %3 条音轨   ·   %4 条字幕")
        .arg(m.fps,0,'f',2).arg(m.pixelFormat).arg(m.audio.size()).arg(m.subtitles.size()));
    details->addWidget(caption);sourceRow->addLayout(details,1);
    if(c.versions.size()>1)sourceRow->addWidget(text(QString("%1 个版本").arg(c.versions.size()),"badge"),0,Qt::AlignVCenter);
    if(!encoding){
        auto *remove=button({},"ghost","close");remove->setToolTip("移出队列");remove->setAccessibleName("移除 "+fileLabel(m.path));
        connect(remove,&QPushButton::clicked,this,[this,i]{removeClip(i);});sourceRow->addWidget(remove);
    }
    main->addLayout(sourceRow);
    for(int j=0;j<c.versions.size();++j)main->addWidget(versionLine(i,j));
    return card;
}
void MainWindow::rebuild(){
    const int oldScroll=scroll->verticalScrollBar()->value();
    messages.clear();actions.clear();
    clearLayout(list);
    for(int i=0;i<clips.size();++i)list->addWidget(clipCard(i));
    list->addStretch();
    updatePreset();updateSummary();
    QTimer::singleShot(0,scroll,[this,oldScroll]{
        scroll->verticalScrollBar()->setValue(oldScroll);
    });
}
void MainWindow::showDetails(int id){
    auto *v=version(id);if(!v)return;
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
}
void MainWindow::enqueue(int onlyId){
    if(encoding||!probing.isEmpty())return;
    bool allDone=true;
    for(const auto &clip:clips)for(const auto &v:clip.versions)
        if(v.state!=State::Done)allDone=false;
    queue.clear();
    for(auto &clip:clips)for(auto &v:clip.versions){
        if(onlyId && v.id!=onlyId)continue;
        if(!onlyId&&!allDone&&v.state==State::Done)continue;
        v.state=State::Pending;v.status.clear();v.path.clear();v.details.clear();queue.enqueue(v.id);
    }
    if(queue.isEmpty())return;
    total=queue.size();finished=failed=0;
    progress->setRange(0,total*100);progress->setValue(0);
    stopping=false;encoding=true;selected=-1;panel->hide();notify({});
    rebuild();startNext();
}
void MainWindow::startNext(){
    if(closing)return;
    if(queue.isEmpty()||stopping){finishRun();return;}
    runningId=queue.dequeue();
    auto *v=version(runningId);auto *c=owner(runningId);
    if(!v||!c){++failed;++finished;QTimer::singleShot(0,this,&MainWindow::startNext);return;}
    v->state=State::Running;v->status="准备中";showStatus(runningId);
    scroll->ensureWidgetVisible(messages.value(runningId),8,35);
    worker.start(c->media,v->options,outputDir(*c));
}
void MainWindow::cancelQueue(){
    if(stopping)return;
    stopping=true;worker.cancel();
    for(int id:queue){
        if(auto *v=version(id)){v->state=State::Canceled;v->status="已取消";}
    }
    queue.clear();
    updateSummary();
}
void MainWindow::finishRun(){
    encoding=false;runningId=0;
    if(stopping)notify("已停止。已完成的文件保留在输出目录。");
    else if(failed)notify(QString("%1 个输出已完成，%2 个失败或取消。可单独重试。").arg(total-failed).arg(failed),true);
    else notify(QString("转码完成，共导出 %1 个文件。").arg(total));
    stopping=false;rebuild();
}
} // namespace oe
