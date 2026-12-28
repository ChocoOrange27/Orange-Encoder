// SPDX-License-Identifier: GPL-3.0-only
#include "settingspanel.h"
#include "glass.h"
#ifdef Q_OS_WIN
#include "fluent.h"
#endif

namespace oe {
// The left edge is zero. A smaller output fills part of the original track.
// If the output is larger, only the additional bytes are painted in amber.
class SizeBar final : public QWidget {
public:
    SizeBar(){
        setObjectName("sizeBar");
#ifdef Q_OS_WIN
        setFixedHeight(4);
        motion.setDuration(180);
        motion.setEasingCurve(QEasingCurve::OutCubic);
        connect(&motion,&QVariantAnimation::valueChanged,this,[this](const QVariant &v){
            fillRange=v.toPointF();update();
        });
#else
        setFixedHeight(10);
#endif
    }
    void setEstimate(const SizeEstimate &e){
        fraction=e.expected/e.original;
        setAccessibleName(e.relativeSize()+"，"+e.change());
        setToolTip(fraction>1?"橙色部分为预计增加的体积":"彩色部分为预计保留的体积");
#ifdef Q_OS_WIN
        const QPointF next=fraction>1.?QPointF(1./fraction,1.):QPointF(0.,fraction);
        if(motion.state()==QAbstractAnimation::Running&&motion.endValue().toPointF()==next)return;
        motion.stop();
        if(isVisible()&&!fillRange.isNull()&&fillRange!=next&&!reduceGlassMotion()
           &&style()->styleHint(QStyle::SH_Widget_Animate)){
            motion.setStartValue(fillRange);motion.setEndValue(next);motion.start();
        }else fillRange=next;
#endif
        update();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const bool growing=fraction>1.;
#ifdef Q_OS_WIN
        const auto track=fluent::strokeRect(p,rect(),0);
        const auto radius=track.height()*.5;
        p.setPen(Qt::NoPen);
        p.setBrush(fluent::line());
        p.drawRoundedRect(track,radius,radius);
        // Clip only a very short fill. Repeating the rounded mask on a
        // full-width fill would multiply coverage at the end pixels.
        auto fill=track;
        fill.setLeft(track.left()+track.width()*fillRange.x());
        fill.setRight(track.left()+track.width()*fillRange.y());
        if(fill.isEmpty())return;
        if(fill.width()<track.height()){
            QPainterPath rail;
            rail.addRoundedRect(track,radius,radius);
            p.setClipPath(rail);
        }
        p.setBrush(growing||fluent::highContrast()?fluent::accent():fluent::success());
        p.drawRoundedRect(fill,radius,radius);
#else
        const QRectF track(0,(height()-4)/2,width(),4);
        QPainterPath mask;mask.addRoundedRect(track,2,2);
        const bool dark=darkMode();
        p.fillPath(mask,dark?QColor(208,218,246,45):QColor(47,61,86,30));
        p.setClipPath(mask);
        const double x=growing?width()/fraction:0.;
        const double right=growing?width():width()*fraction;
        QLinearGradient gradient(x,0,right,0);
        gradient.setColorAt(0,growing?"#ffb84d":dark?"#48c5a2":"#0c8771");
        gradient.setColorAt(1,growing?"#ff7524":dark?"#86efdc":"#17ab8d");
        p.fillRect(QRectF(x,3,right-x,4),gradient);
#endif
    }
private:
    double fraction=1.;
#ifdef Q_OS_WIN
    QVariantAnimation motion;
    QPointF fillRange;
#endif
};

namespace {
#ifdef Q_OS_WIN
constexpr int headerHeight=52;

// Paint the two surfaces and their rim together. The expanded body keeps its
// layout border but shares the outer frame's corner centres at every scale.
class InspectorCard final : public QFrame {
public:
    explicit InspectorCard(QWidget *section=nullptr):body(section){}
private:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto box=fluent::strokeRect(p,rect());
        const qreal radius=body?5.5:7.5;
        const bool contrast=fluent::highContrast(),dark=darkMode();
        const auto edge=contrast?fluent::text():dark?QColor(255,255,255,18):QColor(0,0,0,19);
        QLinearGradient rim(box.topLeft(),box.bottomLeft());
        rim.setColorAt(0,contrast?edge:dark?QColor(255,255,255,24):QColor(0,0,0,17));
        rim.setColorAt(.12,edge);
        p.setPen(QPen(QBrush(rim),1));
        p.setBrush(fluent::cardFill());
        p.drawRoundedRect(box,radius,radius);
        if(!body||body->isHidden())return;
        const auto divider=fluent::strokeRect(p,QRectF(0,body->y(),width(),1),0);
        const auto inside=box.adjusted(.5,.5,-.5,-.5);
        p.setClipRect(QRectF(0,divider.top(),width(),height()));
        p.setPen(Qt::NoPen);
        p.setBrush(fluent::secondaryFill());
        p.drawRoundedRect(inside,radius-.5,radius-.5);
        p.fillRect(QRectF(inside.left(),divider.top(),inside.width(),divider.height()),fluent::line());
    }
    QWidget *body;
};

// Leave the version number and file extension visible as the pane narrows.
class ScopeLabel final : public QLabel {
public:
    ScopeLabel(){
        setObjectName("muted");
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        const bool single=property("single").toBool();
        auto f=font();
        if(single)fluent::setUiWeight(f,QFont::Medium);
        p.setFont(f);
        p.setPen(single?qApp->palette().color(QPalette::Link):fluent::muted());
        p.drawText(rect(),Qt::AlignVCenter|Qt::AlignRight,
                   p.fontMetrics().elidedText(text(),Qt::ElideMiddle,width()));
    }
};

// Retain QPushButton's keyboard, accessibility and checkable state while
// laying out two independently styled lines and a rotating disclosure icon.
class ExpanderButton final : public QPushButton {
public:
    ExpanderButton(const QString &title,const QString &iconName):QPushButton(title),glyph(iconName){
        setObjectName("section");
        setFixedHeight(52);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setAutoDefault(false);
        turn.setDuration(180);turn.setEasingCurve(QEasingCurve::OutCubic);
        connect(&turn,&QVariantAnimation::valueChanged,this,[this]{update();});
        connect(this,&QPushButton::toggled,this,[this](bool open){
            const qreal start=turn.state()==QAbstractAnimation::Running?angle():(open?0.:180.);
            turn.stop();
            if(isVisible()&&!reduceGlassMotion()&&style()->styleHint(QStyle::SH_Widget_Animate)){
                turn.setStartValue(start);turn.setEndValue(open?180.:0.);turn.start();
            }
            update();
        });
    }
    QSize sizeHint() const override {return {144,52};}
private:
    qreal angle() const {
        if(turn.state()==QAbstractAnimation::Running)return turn.currentValue().toReal();
        return isChecked()?180.:0.;
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool focus=hasFocus()&&window()->testAttribute(Qt::WA_KeyboardFocusChange);
        p.setPen(QPen(focus?fluent::text():QColor(Qt::transparent),1.5));
        p.setBrush(isDown()?fluent::selection():underMouse()?fluent::hover():QColor(Qt::transparent));
        p.drawRoundedRect(fluent::strokeRect(p,rect(),1.5),4.25,4.25);
        const auto ink=isChecked()?qApp->palette().color(QPalette::Link):fluent::muted();
        symbol(glyph,ink).paint(&p,QRect(12,(height()-16)/2,16,16));
        auto f=font();f.setPixelSize(13);fluent::setUiWeight(f,QFont::DemiBold);p.setFont(f);
        p.setPen(fluent::text());
        p.drawText(QRect(38,6,width()-70,20),Qt::AlignLeft|Qt::AlignVCenter,text());
        f.setPixelSize(12);fluent::setUiWeight(f,QFont::Normal);p.setFont(f);
        p.setPen(fluent::highContrast()?fluent::text():darkMode()?QColor(255,255,255,138):QColor(0,0,0,117));
        const QRect detail(38,26,width()-70,18);
        p.drawText(detail,Qt::AlignLeft|Qt::AlignVCenter,
                   p.fontMetrics().elidedText(accessibleDescription(),Qt::ElideRight,detail.width()));
        p.translate(width()-18,height()/2.);p.rotate(angle());
        p.setPen(QPen(fluent::muted(),1.4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawPolyline(QPolygonF{{-3.5,-1.75},{0.,1.75},{3.5,-1.75}});
    }
    QString glyph;
    QVariantAnimation turn;
};
#endif

// Consistent controls on both Qt's Windows and offscreen platforms. Avoid
// changing a value just because the pointer is over it while scrolling.
template<class T>
class NumberField final : public T {
public:
    explicit NumberField(const QString &suffix={}) {
        this->setButtonSymbols(QAbstractSpinBox::NoButtons);
        this->lineEdit()->setTextMargins(0,0,56,0);
#ifdef Q_OS_WIN
        if(!suffix.isEmpty()){
            unit=oe::text(suffix.trimmed(),"tiny");
            unit->setParent(this);
            unit->setAttribute(Qt::WA_TransparentForMouseEvents);
            this->setAccessibleDescription("单位 "+unit->text());
        }
#else
        this->setSuffix(suffix);
#endif
        minus=button("−","step",{},this);
        plus=button("+","step",{},this);
        minus->setAccessibleName("减小");plus->setAccessibleName("增加");
        minus->setAutoRepeat(true);plus->setAutoRepeat(true);
        this->connect(minus,&QPushButton::clicked,this,[this]{this->stepDown();});
        this->connect(plus,&QPushButton::clicked,this,[this]{this->stepUp();});
    }
private:
    void resizeEvent(QResizeEvent *event) override {
        T::resizeEvent(event);
        const auto y=(this->height()-24)/2;
#ifdef Q_OS_WIN
        if(unit){
            const int w=unit->sizeHint().width();
            unit->setGeometry(this->width()-60-w,y,w,24);
            this->lineEdit()->setTextMargins(0,0,58+w,0);
        }
        minus->setGeometry(this->width()-54,y,24,24);
        plus->setGeometry(this->width()-28,y,24,24);
#else
        minus->setGeometry(this->width()-57,y,24,24);
        plus->setGeometry(this->width()-29,y,24,24);
#endif
    }
    void wheelEvent(QWheelEvent *event) override {event->ignore();}
    QPushButton *minus,*plus;
#ifdef Q_OS_WIN
    QLabel *unit=nullptr;
#endif
};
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
const QMap<QString,QString> audioNames{{"mute","移除音频"},{"auto","自动"},{"aac","AAC"},
    {"libopus","Opus"},{"copy","直接复制"},{"pcm_s16le","PCM 16 位"},{"pcm_s24le","PCM 24 位"}};
}

SettingsPanel::SettingsPanel(QWidget *parent) : QFrame(parent) {
    setObjectName("panel");
    auto *v=new QVBoxLayout(this);
    v->setContentsMargins(0,0,0,10);v->setSpacing(0);
    head=new QHBoxLayout;
#ifdef Q_OS_WIN
    setMinimumWidth(326);setMaximumWidth(364);
    setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Expanding);
    v->setContentsMargins(0,0,0,0);
    head->setContentsMargins(16,0,16,0);
    head->setSpacing(8);
    head->addStrut(headerHeight);
    back=button({},"small","back");
    back->setAccessibleName("返回整批");
    back->setToolTip("返回整批设置");
    back->setFixedSize(28,28);
    head->addWidget(back);
#else
    setFixedWidth(354);
    head->setContentsMargins(20,17,18,13);
#endif
    heading=text("输出设置","heading");
    head->addWidget(heading);
#ifdef Q_OS_WIN
    subject=new ScopeLabel;
    head->addWidget(subject,1);
#else
    head->addStretch();
    subject=text({},"muted");
    subject->setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Preferred);
    head->addWidget(subject);
    back=button("返回整批","small","back");
    head->addWidget(back);
#endif
    connect(back,&QPushButton::clicked,this,&SettingsPanel::dismissed);
    v->addLayout(head);
    scroll=new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body=new QWidget;
    body->setObjectName("panelBody");
    content=new QVBoxLayout(body);
#ifdef Q_OS_WIN
    content->setContentsMargins(16,4,16,16);
    content->setSpacing(12);
#else
    content->setContentsMargins(20,4,19,4);
    content->setSpacing(11);
#endif
    scroll->setWidget(body);
    scroll->viewport()->setAutoFillBackground(false);body->setAutoFillBackground(false);
    v->addWidget(scroll);
    preset=combo();preset->setObjectName("preset");
    for(const auto &p:presets())addPresetItem(preset,p.title,p.format,p.codec);
    content->addWidget(preset);
    connect(preset,&QComboBox::activated,this,[this](int i){
        if(i<0||i>=presets().size())return;
        Options next=fromPreset(i);
        next.targetMB=value.targetMB;next.mode=value.mode;next.bitrate=value.bitrate;
        next.audioTracks=value.audioTracks;next.subtitles=value.subtitles;
        next.quality=qualityAt(next.codec,qualityStep(value));
        value=next;refresh();emit changed(value);
    });
    format=combo();codec=combo();device=combo();profile=combo();
    height=combo();fps=combo();audio=combo();channels=combo();sample=combo();audioRate=combo();
    depth=combo();chroma=combo();speed=combo();matrix=combo();
    for(const auto &s:QStringList{"mp4","mov","mkv","webm"}) format->addItem(formatName(s),s);

    auto *segments=new Segments;
    modes=segments;
    mode=segments->group;
    for(const auto &s:QStringList{"按画质","目标大小","指定码率"}){
        auto *item=button(s,"segment");
        segments->add(item,int(mode->buttons().size()));
    }
    content->addWidget(modes);
    connect(mode,&QButtonGroup::idClicked,this,[this](int id){
        if(!loading&&int(value.mode)!=id)commit();
    });

    qualityArea=new QWidget;
    auto *area=new QVBoxLayout(qualityArea);
    auto *row=new QHBoxLayout;
    row->setSpacing(8);
#ifdef Q_OS_WIN
    area->setSpacing(10);area->setContentsMargins(0,0,0,0);
    row->addStrut(28);
    row->addWidget(text("画质","name"));
    qualityTitle=text({},"qualityStop");row->addWidget(qualityTitle);
#else
    area->setSpacing(2);area->setContentsMargins(0,2,0,3);
    row->addWidget(text("画质","name"));
    qualityTitle=text({},"badge");row->addWidget(qualityTitle,0,Qt::AlignVCenter);
#endif
    row->addStretch();
    preview=button("画质对比","link","compare");
    row->addWidget(preview);
    connect(preview,&QPushButton::clicked,this,&SettingsPanel::compareRequested);
    area->addLayout(row);
    quality=new QualitySlider;
    area->addWidget(quality);
    qualityHelp=text({},"muted");
    qualityHelp->setWordWrap(true);
    area->addWidget(qualityHelp);
#ifdef Q_OS_WIN
    estimateBox=new InspectorCard;
#else
    area->addSpacing(6);
    estimateBox=new QFrame;
#endif
    estimateBox->setObjectName("estimate");
    auto *card=new QVBoxLayout(estimateBox);
#ifdef Q_OS_WIN
    card->setContentsMargins(14,12,14,12);card->setSpacing(6);
#else
    card->setContentsMargins(12,9,12,10);card->setSpacing(3);
#endif
    auto *top=new QHBoxLayout;
    estimateTitle=text({},"estimateTitle");
    estimateChange=text({},"estimateChange");
#ifdef Q_OS_WIN
    // Reserve space for the percentage when a batch also shows sample status.
    estimateTitle->setWordWrap(true);
    top->addWidget(estimateTitle,1);top->addWidget(estimateChange);
#else
    top->addWidget(estimateTitle);top->addStretch();top->addWidget(estimateChange);
#endif
    card->addLayout(top);
    auto *amount=new QHBoxLayout;
    amount->setSpacing(8);
    estimateBefore=text({},"muted");estimateAfter=text({},"estimateAfter");
#ifdef Q_OS_WIN
    estimateBefore->setObjectName("estimateBefore");
    amount->addWidget(estimateBefore,0,Qt::AlignBaseline);amount->addWidget(estimateAfter,0,Qt::AlignBaseline);
#else
    amount->addWidget(estimateBefore);amount->addWidget(estimateAfter);
#endif
    amount->addStretch();
    card->addLayout(amount);
    sizeBar=new SizeBar;
    card->addWidget(sizeBar);
    auto *bottom=new QHBoxLayout;
    estimateRatio=text({},"estimateRatio");estimateRange=text({},"muted");
#ifdef Q_OS_WIN
    estimateRange->setObjectName("estimateRange");
    estimateRange->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    estimateRange->setWordWrap(true);
    bottom->addWidget(estimateRatio);bottom->addWidget(estimateRange,1);
#else
    bottom->addWidget(estimateRatio);bottom->addStretch();bottom->addWidget(estimateRange);
#endif
    card->addLayout(bottom);
    area->addWidget(estimateBox);estimateBox->hide();
    content->addWidget(qualityArea);
    factor=new NumberField<QSpinBox>;factor->setRange(1,51);factor->setKeyboardTracking(false);
    factor->setToolTip("质量系数越低，画面通常越清晰。不同编码器的数值不可直接比较。");
    connect(quality,&QSlider::valueChanged,this,[this](int step){
        if(!loading)factor->setValue(qualityAt(value.codec,step));
    });
    // A click on the nearest stop can also restore a custom numeric value to that stop.
    connect(quality,&QSlider::sliderReleased,this,[this]{
        factor->setValue(qualityAt(value.codec,quality->value()));
    });
    connect(quality,&QSlider::sliderPressed,this,&SettingsPanel::adjustingChanged);
    connect(quality,&QSlider::sliderReleased,this,&SettingsPanel::adjustingChanged);
    profile->addItems({"ProRes 422 Proxy","ProRes 422 LT","ProRes 422","ProRes 422 HQ","ProRes 4444","ProRes 4444 XQ"});
    for(int h:{0,2160,1440,1080,720,540,480,360}) height->addItem(h?QString("%1p").arg(h):"原始尺寸",h);
    for(double f:{0.,23.976,24.,25.,29.97,30.,50.,59.94,60.,120.}) fps->addItem(f?QString::number(f)+" fps":"跟随原片",f);
    target=new NumberField<QDoubleSpinBox>(" MB");
    target->setRange(.1,100000.);target->setDecimals(1);target->setKeyboardTracking(false);
    rate=new NumberField<QSpinBox>(" kb/s");rate->setRange(48,1000000);rate->setKeyboardTracking(false);
    gop=new NumberField<QSpinBox>;gop->setRange(0,10000);gop->setSpecialValueText("自动");gop->setSuffix(" 帧");gop->setKeyboardTracking(false);
    for(int k:{48,64,80,96,128,160,192,256,320,384,512})audioRate->addItem(QString::number(k)+" kb/s",k);
    for(int k:{0,44100,48000,96000})sample->addItem(k?QString::number(k/1000.)+" kHz":"自动",k);
    for(int k:{0,1,2,6})channels->addItem(k?QString::number(k)+" 声道":"跟随原片",k);
    speed->addItems({"快速","均衡","精细"});
    matrix->addItem("跟随原片",QString());
    matrix->addItem("BT.709","bt709");matrix->addItem("BT.601 · NTSC","smpte170m");matrix->addItem("BT.2020 NCL","bt2020nc");
    matrix->setToolTip("转换 YUV 色彩矩阵。不会改变色域和传递函数，也不会执行 HDR 色调映射。");

    content->addWidget(field("目标大小 · 每个文件",target));
    content->addWidget(field("视频码率",rate));
    content->addWidget(field("剪辑规格",profile));
    hint=text({},"muted");hint->setWordWrap(true);
    content->addWidget(hint);
#ifdef Q_OS_WIN
    auto *sections=new QVBoxLayout;
    sections->setSpacing(6);
    content->addLayout(sections);
#else
    auto *sections=content;
#endif
    auto section=[&](const QString &title,const QString &glyph,QWidget *part,QPushButton *&toggle){
#ifdef Q_OS_WIN
        auto *group=new InspectorCard(part);
        group->setObjectName("expander");
        auto *rows=new QVBoxLayout(group);
        rows->setContentsMargins(0,0,0,0);
        rows->setSpacing(0);
        sections->addWidget(group);
        toggle=new ExpanderButton(title,glyph);
        part->setObjectName("expanderBody");
#else
        sections->addWidget(rule());
        auto *rows=sections;
        toggle=button(title,"section",glyph);
#endif
        toggle->setCheckable(true);
        rows->addWidget(toggle);
        rows->addWidget(part);part->hide();
        connect(toggle,&QPushButton::toggled,part,&QWidget::setVisible);
        // Scroll only on an explicit request. Entering single-version editing
        // also opens the tracks, but should keep the preset and slider visible.
        connect(toggle,&QPushButton::clicked,this,[this,part,toggle](bool on){
            if(on)QTimer::singleShot(0,this,[this,part,toggle]{
                if(part->isVisible()){
                    auto *bar=scroll->verticalScrollBar();
                    int top=toggle->mapTo(scroll->widget(),QPoint()).y();
                    int bottom=part->mapTo(scroll->widget(),QPoint()).y()+part->height();
                    bar->setValue(qMin(top,qMax(bar->value(),bottom-scroll->viewport()->height()+12)));
                }
            });
        });
        auto *layout=new QVBoxLayout(part);
#ifdef Q_OS_WIN
        layout->setContentsMargins(12,12,12,12);layout->setSpacing(10);
#else
        layout->setContentsMargins(0,0,0,4);layout->setSpacing(12);
#endif
        return layout;
    };
#ifdef Q_OS_WIN
    using SectionBody=QFrame;
#else
    using SectionBody=QWidget;
#endif
    auto *video=section("视频设置","video",new SectionBody,videoToggle);
    video->addWidget(pairFields("输出格式",format,"视频编码",codec));
    video->addWidget(pairFields("最大高度",height,"帧率",fps));
    video->addWidget(field("编码设备",device));
    auto *sound=section("音频与字幕","audio",new SectionBody,audioToggle);
    sound->addWidget(pairFields("音频编码",audio,"音频码率",audioRate));
    sound->addWidget(pairFields("声道",channels,"采样率",sample));
    tracks=new QWidget;
    auto *trackLayout=new QVBoxLayout(tracks);
    trackLayout->setContentsMargins(0,0,0,0);
    trackLayout->setSpacing(8);
    sound->addWidget(tracks);
    advanced=new SectionBody;
    auto *adv=section("专业参数","sliders",advanced,proToggle);
    adv->addWidget(field("质量系数 · 数值越小越清晰",factor));
    adv->addWidget(pairFields("位深",depth,"像素格式",chroma));
    adv->addWidget(field("色彩空间 · YUV 矩阵",matrix));
    adv->addWidget(pairFields("关键帧间隔",gop,"编码预设",speed));
    content->addStretch();
    for(auto *c:{format,codec,profile,height,fps,device,audio,audioRate,channels,sample,depth,chroma,matrix,speed})
        connect(c,&QComboBox::currentIndexChanged,this,[this]{if(!loading)commit();});
    connect(target,&QDoubleSpinBox::valueChanged,this,[this]{if(!loading)commit();});
    for(auto *s:{rate,gop,factor})connect(s,&QSpinBox::valueChanged,this,[this]{if(!loading)commit();});
}
void SettingsPanel::setPreviewSource(const QString &file){
    preview->setVisible(!file.isEmpty());
    preview->setToolTip("试编码并对比同一帧 · "+file);
}
void SettingsPanel::showEstimate(const SizeEstimate &e,bool hasFiles){
    const bool show=hasFiles && value.mode==Mode::Quality && value.codec!="prores" && value.codec!="copy";
#ifdef Q_OS_WIN
    // After import, the live estimate takes the place of the beginner hint.
    qualityHelp->setVisible(!show);
#endif
    estimateBox->setVisible(show);
    if(!show)return;
    const bool valid=e.valid();
    sizeBar->setVisible(valid);
    for(auto *label:{estimateBefore,estimateAfter,estimateChange,estimateRatio,estimateRange})
        label->setVisible(valid);
    if(!valid){
        estimateTitle->setText(!e.outputs?"没有跟随整批的输出":"缺少媒体信息或设置不兼容，暂无法估算");
        estimateBox->setToolTip({});
        return;
    }
    QString scope=e.outputs>1?QString("预计合计 · %1 个输出").arg(e.outputs):"预计大小";
#ifdef Q_OS_WIN
    if(source)scope+=" · 当前版本";
#endif
    estimateTitle->setText(scope+(e.sampled?(e.sampled==e.outputs?" · 已试算":" · 部分试算"):""));
    estimateBefore->setText(estimateLabel(e.original)+"   →");
    estimateAfter->setText("约 "+estimateLabel(e.expected));
    estimateChange->setText(e.change());
    setEstimateTone(estimateChange,e.percentage());
    sizeBar->setEstimate(e);
    estimateRatio->setText(e.relativeSize());
    estimateRange->setText("参考 "+estimateLabel(e.low)+" – "+estimateLabel(e.high));
    const QString detail=QString("原片大小 / 预计大小 ≈ %1 : 1\n").arg(e.original/e.expected,0,'g',3)
        +(source?"仅计算当前版本。":"仅合计跟随整批的输出，同一原片只计一次。")
        +"\n根据源片、编码设置和音轨估算。右下角为参考范围，实际结果可能超出。"
        +(e.sampled?"\n已参考当前视频设置下的试编码。":"\n可在画质对比中试编码并应用，更新估算。");
    estimateBox->setToolTip(detail);
    estimateBox->setAccessibleName(scope+"，"+estimateAfter->text()+"，"+e.relativeSize()+"，"+e.change());
}
#ifdef Q_OS_WIN
void SettingsPanel::paintEvent(QPaintEvent *event){
    QFrame::paintEvent(event);
    if(!source)return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto inside=fluent::strokeRect(p,rect(),2);
    const auto divider=fluent::strokeRect(p,QRectF(0,headerHeight-1,width(),1),0);
    QPainterPath header;
    header.addRoundedRect(inside,7,7);
    p.setClipRect(QRectF(0,0,width(),divider.bottom()));
    p.fillPath(header,fluent::selection());
    p.fillRect(QRectF(inside.left(),divider.top(),inside.width(),divider.height()),fluent::selection(true));
}
#endif
void SettingsPanel::edit(const Options &o,const Media *media,const QString &title) {
    value=o;
#ifdef Q_OS_WIN
    if(media&&!source){
        batchAudioExpanded=audioToggle->isChecked();
        audioToggle->setChecked(true);
    }else if(!media&&source)audioToggle->setChecked(batchAudioExpanded);
    const int inset=media?12:16;
    head->setContentsMargins(inset,0,inset,0);
    content->setContentsMargins(16,media?12:4,16,16);
    subject->setProperty("single",bool(media));
    subject->setText(media?title:"应用到整批");
    update();
#else
    subject->setText(media?subject->fontMetrics().elidedText(title,Qt::ElideMiddle,118):"应用到整批");
#endif
    if(media) source=*media;else source.reset();
    heading->setText(media?"单独设置":"输出设置");
    subject->setToolTip(title);
    back->setVisible(bool(media));
    preset->setAccessibleName(media?"当前版本预设":"整批预设");
    trackList();
    refresh();
    scroll->verticalScrollBar()->setValue(0);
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
#ifdef Q_OS_WIN
            // Fit the label next to an 18 px indicator even in the 326 px
            // pane with a scrollbar. Preserve the track ID and codec.
            auto *box=new QCheckBox(fontMetrics().elidedText(label,Qt::ElideMiddle,230).replace("&","&&"));
            box->setAccessibleName(label);
#else
            auto *box=new QCheckBox(fontMetrics().elidedText(label,Qt::ElideRight,244));
#endif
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
#ifdef Q_OS_WIN
void SettingsPanel::refreshSummaries(){
    const auto &o=value;
    const bool copy=o.codec=="copy",pro=o.codec=="prores";
    const auto show=[](QPushButton *button,const QStringList &parts){
        const QString summary=parts.join(" · ");
        if(button->accessibleDescription()==summary)return;
        button->setAccessibleDescription(summary);
        button->setToolTip(summary);
        button->update();
    };
    QStringList video{format->currentText(),codec->currentText()};
    if(!copy){
        video<<(o.height?"≤"+height->currentText():height->currentText());
        if(o.fps>0)video<<fps->currentText();
        const auto id=device->currentData().toString();
        video<<(id=="auto"?QString("优先硬件"):id.toUpper());
    }
    show(videoToggle,video);

    QStringList sound;
    const bool silent=o.audioTracks.isEmpty()||(source&&source->audio.isEmpty());
    if(silent)sound<<(source&&source->audio.isEmpty()?"原片无音轨":"移除音频");
    else if(source)sound<<QString("%1 条音轨").arg(o.audioTracks.size());
    if(!o.subtitles.isEmpty())sound<<QString("%1 条内封字幕").arg(o.subtitles.size());
    if(!silent){
        const auto ac=effectiveAudioCodec(o);
        QString name=audioNames.value(ac,ac);
        if(!source&&o.audioCodec=="auto")name.prepend("自动 ");
        if(ac=="aac"||ac=="libopus")name+=(source?" ":" · ")+audioRate->currentText();
        sound<<name;
        if(!source)sound<<"保留默认音轨";
        if(o.channels&&channels->isEnabled())sound<<channels->currentText();
        if(o.sampleRate&&sample->isEnabled())sound<<sample->currentText();
    }
    show(audioToggle,sound);

    QStringList professional;
    if(copy)professional<<"直接复制视频流";
    else{
        if(!pro&&o.mode==Mode::Quality)professional<<QString("系数 %1").arg(o.quality);
        if(pro)professional<<profile->currentText();
        professional<<(!pro&&!o.depth?"自动位深":depth->currentText())<<chroma->currentText();
        if(!pro)professional<<speed->currentText();
        if(!o.matrix.isEmpty())professional<<matrix->currentText();
        if(!pro&&o.gop)professional<<QString("每 %1 帧").arg(o.gop);
    }
    show(proToggle,professional);
}
#endif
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
    fill(audio,audioOptions,!source && o.audioTracks.isEmpty() ? "mute" : o.audioCodec,audioNames);
    if(preset->count()>presets().size())preset->removeItem(presets().size());
    int n=0;
    while(n<presets().size()&&(presets()[n].format!=o.format||presets()[n].codec!=o.codec))++n;
    if(n==presets().size())addPresetItem(preset,"自定义",o.format,o.codec);
    preset->setCurrentIndex(n);
    mode->button(int(o.mode))->setChecked(true);
    quality->setValue(qualityStep(o));factor->setValue(o.quality);
    qualityTitle->setText(qualityName(o));
#ifdef Q_OS_WIN
    quality->setToolTip(qualityHint(o));
#endif
    qualityHelp->setText(qualityHint(o));
    quality->setAccessibleDescription(qualityName(o)+"。"+qualityHint(o));
    target->setValue(o.targetMB);rate->setValue(o.bitrate);
    pick(height,o.height);pick(fps,o.fps);profile->setCurrentIndex(o.prores.toInt());
    pick(audioRate,o.audioKbps);pick(sample,o.sampleRate);pick(channels,o.channels);
    pick(matrix,o.matrix);gop->setValue(o.gop);speed->setCurrentIndex(o.speed);
    fill(chroma,chromasFor(o),o.chroma,{{"420","YUV 4:2:0"},{"422","YUV 4:2:2"},{"444","YUV 4:4:4"}});
    QStringList ds={"0","8","10"};
    if(pro) ds={"10"};
    if(o.codec=="h264" && o.device!="auto" && o.device!="cpu")ds={"0","8"};
    fill(depth,ds,QString::number(pro?10:o.depth),{{"0","自动"},{"8","8 位"},{"10","10 位"}});
    modes->setVisible(normal);qualityArea->setVisible(normal&&o.mode==Mode::Quality);
    showField(factor,normal&&o.mode==Mode::Quality);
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
#ifdef Q_OS_WIN
    refreshSummaries();
    if(pro)msg="剪辑编码可能比原文件大。选择 4444 时使用 YUV 4:4:4 10 位，当前不保留透明通道。";
    else if(copy)msg="直接复制视频流，画面不重编码。音轨可独立转换。";
    else if(o.mode==Mode::Size)msg="按时长估算并扣除音轨与封装占用，实际大小可能略有浮动。上传限制严格时请预留余量。";
    else if(o.mode==Mode::Bitrate)msg="按指定的平均视频码率编码。音频与封装会额外占用空间。";
#else
    if(pro)msg="剪辑编码可能比原文件大。选择 4444 时使用 YUV 4:4:4。";
    else if(copy)msg="直接复制视频流，画面不重编码。音轨可独立转换。";
    else if(o.mode==Mode::Size)msg="按时长估算，实际大小允许略有浮动。";
#endif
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
    next.mode=Mode(mode->checkedId());next.quality=factor->value();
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
        next.quality=qualityAt(next.codec,qualityStep(value));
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
