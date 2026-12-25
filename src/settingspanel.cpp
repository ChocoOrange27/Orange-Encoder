// SPDX-License-Identifier: GPL-3.0-only
#include "settingspanel.h"

namespace oe {
namespace {
void pick(QComboBox *c,const QVariant &v){
    int index=c->findData(v);
    if(c->currentIndex()!=index) c->setCurrentIndex(qMax(0,index));
}
void fill(QComboBox *c,const QStringList &items,const QString &selected,const QMap<QString,QString> &labels={}) {
    QStringList previous;
    for(int i=0;i<c->count();++i) previous.append(c->itemData(i).toString());
    if(previous!=items){
        c->clear();
        for(const auto &item:items) c->addItem(labels.value(item,item),item);
    }
    pick(c,selected);
}
QWidget *field(const QString &caption,QWidget *editor){
    auto *w=new QWidget;
    auto *layout=new QVBoxLayout(w);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(5);
    layout->addWidget(text(caption,"caption"));
    editor->setAccessibleName(caption);
    layout->addWidget(editor);
    return w;
}
void showField(QWidget *w,bool on) { w->parentWidget()->setVisible(on); }
QWidget *pairFields(const QString &a,QWidget *first,const QString &b,QWidget *second) {
    auto *box=new QWidget;
    auto *row=new QHBoxLayout(box);
    row->setSpacing(10);
    row->setContentsMargins(0,0,0,0);
    row->addWidget(field(a,first),1);
    row->addWidget(field(b,second),1);
    return box;
}
QMap<QString,QString> devices{{"auto","自动 · 优先硬件"},{"cpu","软件编码 · CPU"},
    {"nvenc","NVIDIA NVENC"},{"qsv","Intel Quick Sync"},{"amf","AMD AMF"},{"videotoolbox","Apple VideoToolbox"}};
}
SettingsPanel::SettingsPanel(QWidget *parent) : QFrame(parent) {
    setObjectName("panel");
    setFixedWidth(324);
    auto *v=new QVBoxLayout(this);
    v->setContentsMargins(0,0,0,0);
    v->setSpacing(0);
    auto *head=new QHBoxLayout;
    head->setContentsMargins(18,14,14,2);
    head->addWidget(text("高级设置","heading"));
    auto *close=button("收起","ghost","close");
    head->addStretch();
    head->addWidget(close);
    connect(close,&QPushButton::clicked,this,&SettingsPanel::dismissed);
    v->addLayout(head);
    subject=text({},"accent");
    subject->setContentsMargins(18,0,14,13);
    v->addWidget(subject);
    v->addWidget(rule());
    auto *scroll=new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body=new QWidget;
    body->setObjectName("panelBody");
    content=new QVBoxLayout(body);
    content->setContentsMargins(17,15,16,22);
    content->setSpacing(13);
    scroll->setWidget(body);
    v->addWidget(scroll);
    format=combo();codec=combo();mode=combo();quality=combo();device=combo();profile=combo();
    height=combo();fps=combo();audio=combo();channels=combo();sample=combo();audioRate=combo();
    depth=combo();chroma=combo();speed=combo();matrix=combo();
    for(const auto &s:QStringList{"mp4","mov","mkv","webm"}) format->addItem(formatName(s),s);
    mode->addItems({"按画质压缩","按目标体积压缩","指定视频码率"});
    quality->addItem("高画质  ·  18",18);quality->addItem("均衡  ·  22",22);
    quality->addItem("节省空间  ·  28",28);
    for(int q=1;q<=51;++q)
        if(quality->findData(q)<0) quality->addItem(QString("质量系数  %1").arg(q),q);
    quality->setToolTip("质量系数越低，画面通常越清晰。不同编码器的数值不可直接比较。");
    profile->addItems({"ProRes 422 Proxy","ProRes 422 LT","ProRes 422","ProRes 422 HQ","ProRes 4444","ProRes 4444 XQ"});
    for(int h:{0,2160,1440,1080,720,540,480,360}) height->addItem(h?QString("%1p").arg(h):"原始尺寸",h);
    for(double f:{0.,23.976,24.,25.,29.97,30.,50.,59.94,60.,120.}) fps->addItem(f?QString::number(f)+" fps":"跟随原片",f);
    target=new QDoubleSpinBox;
    target->setRange(.1,100000.);target->setDecimals(1);target->setSuffix(" MB");target->setKeyboardTracking(false);
    rate=new QSpinBox; rate->setRange(48,1000000);rate->setSuffix(" kb/s");rate->setKeyboardTracking(false);
    gop=new QSpinBox;gop->setRange(0,10000);gop->setSpecialValueText("自动");gop->setSuffix(" 帧");gop->setKeyboardTracking(false);
    for(int k:{48,64,80,96,128,160,192,256,320,384,512})audioRate->addItem(QString::number(k)+" kb/s",k);
    for(int k:{0,44100,48000,96000})sample->addItem(k?QString::number(k/1000.)+" kHz":"自动",k);
    for(int k:{0,1,2,6})channels->addItem(k?QString::number(k)+" 声道":"跟随原片",k);
    speed->addItems({"快速","均衡","精细"});
    matrix->addItem("跟随原片",QString());
    matrix->addItem("BT.709","bt709");matrix->addItem("BT.601 · NTSC","smpte170m");matrix->addItem("BT.2020 NCL","bt2020nc");
    matrix->setToolTip("转换 YUV 色彩矩阵。不会改变色域和传递函数，也不会执行 HDR 色调映射。");
    content->addWidget(pairFields("输出格式",format,"视频编码",codec));
    content->addWidget(field("导出方式",mode));
    content->addWidget(field("画质",quality));
    content->addWidget(field("预计大小（每个文件）",target));
    content->addWidget(field("视频码率",rate));
    content->addWidget(field("剪辑规格",profile));
    content->addWidget(pairFields("最大高度",height,"帧率",fps));
    content->addWidget(field("编码设备",device));
    hint=text({},"muted");hint->setWordWrap(true);
    content->addWidget(hint);
    content->addWidget(rule());
    content->addWidget(text("音频与字幕","name"));
    content->addWidget(pairFields("音频编码",audio,"音频码率",audioRate));
    content->addWidget(pairFields("声道",channels,"采样率",sample));
    tracks=new QWidget;
    auto *trackLayout=new QVBoxLayout(tracks);
    trackLayout->setContentsMargins(0,0,0,0);
    trackLayout->setSpacing(7);
    content->addWidget(tracks);
    content->addWidget(rule());
    auto *toggle=button("专业参数    ＋","plain","sliders");
    toggle->setCheckable(true);
    content->addWidget(toggle);
    advanced=new QWidget;
    auto *adv=new QVBoxLayout(advanced);
    adv->setContentsMargins(0,0,0,0);adv->setSpacing(12);
    adv->addWidget(pairFields("位深",depth,"像素格式",chroma));
    adv->addWidget(field("色彩空间 · YUV 矩阵",matrix));
    adv->addWidget(pairFields("关键帧间隔",gop,"编码预设",speed));
    content->addWidget(advanced);
    advanced->hide();
    content->addStretch();
    connect(toggle,&QPushButton::toggled,this,[=](bool on){
        toggle->setText(on?"专业参数    −":"专业参数    ＋");
        advanced->setVisible(on);
        if(on) QTimer::singleShot(1,scroll,[=]{scroll->ensureWidgetVisible(advanced,0,10);});
    });
    for(auto *c:{format,codec,mode,quality,profile,height,fps,device,audio,audioRate,channels,sample,depth,chroma,matrix,speed})
        connect(c,&QComboBox::currentIndexChanged,this,[this]{if(!loading)commit();});
    connect(target,&QDoubleSpinBox::valueChanged,this,[this]{if(!loading)commit();});
    for(auto *s:{rate,gop})connect(s,&QSpinBox::valueChanged,this,[this]{if(!loading)commit();});
}
void SettingsPanel::edit(const Options &o,const Media *media,const QString &title) {
    value=o;
    if(media) source=*media;else source.reset();
    subject->setToolTip(title);
    subject->setText(subject->fontMetrics().elidedText(title,Qt::ElideMiddle,width()-38));
    trackList();
    refresh();
}
void SettingsPanel::trackList(){
    auto *layout=qobject_cast<QVBoxLayout*>(tracks->layout());
    clearLayout(layout);
    if(!source){
        auto *help=text("整批使用默认音轨。要指定音轨或字幕，请在对应视频的版本中设置。","muted");
        help->setWordWrap(true);layout->addWidget(help);return;
    }
    const auto &m=*source;
    if(m.audio.isEmpty())layout->addWidget(text("此视频没有音轨","caption"));
    for(bool sub:{false,true}){
        const auto &streams=sub?m.subtitles:m.audio;
        if(streams.isEmpty())continue;
        layout->addWidget(text(sub?"内封字幕":"保留音轨","caption"));
        for(const auto &track:streams){
            int id=track.index;
            const auto label=track.label();
            auto *box=new QCheckBox(fontMetrics().elidedText(label,Qt::ElideRight,244));
            box->setToolTip(label);
            box->setChecked(sub ? value.subtitles.contains(id) :
                value.audioTracks.contains(id) || (value.audioTracks.contains(-1) && id==m.defaultAudio()));
            layout->addWidget(box);
            connect(box,&QCheckBox::toggled,this,[this,id,sub](bool on){
                auto &ids=sub?value.subtitles:value.audioTracks;
                if(!sub && ids.contains(-1)) ids={source->defaultAudio()};
                if(on && !ids.contains(id))ids<<id;
                if(!on)ids.removeAll(id);
                refresh();
                emit changed(value);
            });
        }
    }
}
void SettingsPanel::refresh(){
    loading=true;
    const auto &o=value;
    const bool pro=o.codec=="prores",copy=o.codec=="copy",normal=!pro&&!copy;
    pick(format,o.format);
    QMap<QString,QString> labels;
    for(const auto &s:codecsFor(o.format))labels[s]=codecName(s);
    fill(codec,codecsFor(o.format),o.codec,labels);
    fill(device,devicesFor(o),o.device,devices);
    auto audioOptions=audioFor(o);
    if (!source) audioOptions << "mute";
    fill(audio,audioOptions,!source && o.audioTracks.isEmpty() ? "mute" : o.audioCodec,
        {{"mute","移除音频"},{"auto","自动"},{"aac","AAC"},{"libopus","Opus"},{"copy","直接复制"},
        {"pcm_s16le","PCM 16 位"},{"pcm_s24le","PCM 24 位"}});
    mode->setCurrentIndex(int(o.mode));
    pick(quality,o.quality);target->setValue(o.targetMB);rate->setValue(o.bitrate);
    pick(height,o.height);pick(fps,o.fps);profile->setCurrentIndex(o.prores.toInt());
    pick(audioRate,o.audioKbps);pick(sample,o.sampleRate);pick(channels,o.channels);
    pick(matrix,o.matrix);gop->setValue(o.gop);speed->setCurrentIndex(o.speed);
    fill(chroma,chromasFor(o),o.chroma,{{"420","YUV 4:2:0"},{"422","YUV 4:2:2"},{"444","YUV 4:4:4"}});
    QStringList ds={"0","8","10"};
    if(pro) ds={"10"};
    if(o.codec=="h264" && o.device!="auto" && o.device!="cpu")ds={"0","8"};
    fill(depth,ds,QString::number(pro?10:o.depth),{{"0","自动"},{"8","8 位"},{"10","10 位"}});
    showField(mode,normal);showField(quality,normal&&o.mode==Mode::Quality);
    showField(rate,normal&&o.mode==Mode::Bitrate);showField(target,normal&&o.mode==Mode::Size);
    showField(profile,pro);
    for(QWidget *w:QList<QWidget*>{height,fps,matrix}) w->setEnabled(!copy);
    device->setEnabled(devicesFor(o).size()>1);
    depth->setEnabled(normal);chroma->setEnabled(normal && chromasFor(o).size()>1);
    speed->setEnabled(normal);gop->setEnabled(normal);
    const bool audioOn=!o.audioTracks.isEmpty() && (!source || !source->audio.isEmpty());
    const bool pcm=o.audioCodec.startsWith("pcm")||(pro&&o.audioCodec=="auto");
    const bool changeAudio=audioOn&&o.audioCodec!="copy";
    audio->setEnabled(!source || audioOn);audioRate->setEnabled(changeAudio&&!pcm);
    channels->setEnabled(changeAudio);
    sample->setEnabled(changeAudio&&o.audioCodec!="libopus"&&o.format!="webm");
    QString msg;
    if(pro)msg="剪辑编码可能比原文件大。选择 4444 时使用 YUV 4:4:4。";
    else if(copy)msg="直接复制视频流，画面不重编码。音轨可独立转换。";
    else if(o.mode==Mode::Size)msg="按时长估算，实际大小允许略有浮动。";
    if(source){
        const auto cmd=commandFor(*source,o,candidates(*source,o).first(),"preview");
        if(!cmd.error.isEmpty())msg=cmd.error;
        else if(!cmd.warning.isEmpty())msg=cmd.warning;
        else if(o.mode==Mode::Size && cmd.videoKbps>0){
            msg=QString("预计视频码率 %1 kb/s，实际大小可能略有浮动。").arg(cmd.videoKbps);
            if (cmd.videoKbps<=256) msg+="码率很低，建议降低分辨率或增大目标体积。";
        }
    }
    hint->setText(msg);hint->setVisible(!msg.isEmpty());
    loading=false;
}
void SettingsPanel::commit(){
    Options next=value;
    next.format=format->currentData().toString();
    next.codec=codec->currentData().toString();
    if(!codecsFor(next.format).contains(next.codec))next.codec=codecsFor(next.format).first();
    next.audioCodec=audio->currentData().toString();
    if(!source) next.audioTracks=next.audioCodec=="mute"?QList<int>{}:QList<int>{-1};
    if(!audioFor(next).contains(next.audioCodec))next.audioCodec="auto";
    next.mode=Mode(mode->currentIndex());next.quality=quality->currentData().toInt();
    next.bitrate=rate->value();next.targetMB=target->value();
    next.height=height->currentData().toInt();next.fps=fps->currentData().toDouble();
    next.audioKbps=audioRate->currentData().toInt();next.sampleRate=sample->currentData().toInt();
    next.channels=channels->currentData().toInt();
    next.prores=QString::number(profile->currentIndex());
    next.chroma=chroma->currentData().toString();
    next.device=device->currentData().toString();
    next.depth=depth->currentData().toInt();
    next.gop=gop->value();next.speed=speed->currentIndex();next.matrix=matrix->currentData().toString();
    if(next.codec!=value.codec) {
        next.chroma="420";next.depth=0;next.device="auto";
        if(next.codec=="prores")next.prores="2";
    }
    if(next.codec=="prores")next.chroma=next.prores.toInt()>=4?"444":"422";
    if(!chromasFor(next).contains(next.chroma))next.chroma=chromasFor(next).first();
    if(!devicesFor(next).contains(next.device))next.device="cpu";
    if(next.codec=="h264" && next.device!="auto" && next.device!="cpu")next.depth=8;
    value=next;refresh();emit changed(value);
}
} // namespace oe
