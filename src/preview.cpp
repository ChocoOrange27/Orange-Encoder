// SPDX-License-Identifier: GPL-3.0-only
#include "preview.h"
#include "quality.h"
#include "ui.h"
#include "glass.h"
#include "contentdialog.h"
#ifdef Q_OS_WIN
#include "fluent.h"
#endif

namespace oe {
namespace {
#ifdef Q_OS_WIN
constexpr int screenRadius=8,labelRadius=4;
#else
constexpr int screenRadius=14,labelRadius=7;
#endif
// Paint both native frame grabs in exactly the same viewport.
class SplitFrame final : public QSlider {
public:
    SplitFrame():QSlider(Qt::Horizontal) {
        setRange(0,100);setValue(50);setMinimumSize(400,225);
        setCursor(Qt::SplitHCursor);
        setAccessibleName("左右拖动对比原片与转码效果");
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    }
    QPixmap original,encoded;
#ifdef Q_OS_WIN
    QString error;
#endif
private:
    QRectF picture;
    void moveDivider(const QPointF &pt) {
        if(picture.width()>0)setValue(qRound(100*(pt.x()-picture.left())/picture.width()));
    }
    void mousePressEvent(QMouseEvent *e) override {
        if(e->button()==Qt::LeftButton)moveDivider(e->position());
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if(e->buttons()&Qt::LeftButton)moveDivider(e->position());
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHints(QPainter::SmoothPixmapTransform|QPainter::Antialiasing);
        QPainterPath screen;
#ifdef Q_OS_WIN
        const auto viewport=fluent::strokeRect(p,rect(),0);
        screen.addRoundedRect(viewport,screenRadius,screenRadius);
        p.setClipPath(screen);
        // The clip already supplies antialiased coverage at the four corners.
        p.fillRect(viewport,QColor("#0d1117"));
        if(!error.isEmpty()){
            p.setPen(Qt::white);
            p.drawText(rect().adjusted(40,20,-40,-20),Qt::AlignCenter|Qt::TextWrapAnywhere,error);
            return;
        }
#else
        screen.addRoundedRect(QRectF(rect()),screenRadius,screenRadius);p.setClipPath(screen);
        p.fillPath(screen,QColor("#0d0f16"));
#endif
        if(encoded.isNull()||original.isNull()){
            p.setPen(Qt::white);p.drawText(rect(),Qt::AlignCenter,"正在生成对比画面…");return;
        }
        QSize scaled=original.size().scaled(size(),Qt::KeepAspectRatio);
        picture=QRectF(QPointF((width()-scaled.width())*.5,(height()-scaled.height())*.5),scaled);
        const qreal divider=picture.x()+picture.width()*value()/100.;
        p.drawPixmap(picture,original,original.rect());
        p.save();
        p.setClipRect(QRectF(divider,picture.y(),picture.right()-divider,picture.height()),Qt::IntersectClip);
        p.drawPixmap(picture,encoded,encoded.rect());
        p.restore();
#ifdef Q_OS_WIN
        p.setPen(QPen(fluent::line(),1));p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(fluent::strokeRect(p,viewport),screenRadius-.5,screenRadius-.5);
        QLinearGradient shade(divider-5,0,divider+5,0);
        shade.setColorAt(0,Qt::transparent);shade.setColorAt(.5,QColor(0,0,0,114));shade.setColorAt(1,Qt::transparent);
        p.fillRect(QRectF(divider-5,0,10,height()),shade);
        p.setPen(QPen(QColor(255,255,255,235),2));
        p.drawLine(QPointF(divider,0),QPointF(divider,height()));
#else
        p.setPen(QPen(Qt::white,2));
        p.drawLine(QPointF(divider,picture.top()),QPointF(divider,picture.bottom()));
#endif
        p.translate(divider,height()*.5);
#ifdef Q_OS_WIN
        QRadialGradient shadow(QPointF(0,3),24);
        shadow.setColorAt(.5,QColor(0,0,0,107));shadow.setColorAt(1,Qt::transparent);
        p.setPen(Qt::NoPen);p.setBrush(shadow);p.drawEllipse(QPointF(0,3),24.,24.);
        p.setBrush(fluent::accent());
        p.setPen(QPen(Qt::white,2));
        p.drawEllipse(QPointF(),15.,15.);
        if(hasFocus()&&window()->testAttribute(Qt::WA_KeyboardFocusChange)){
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(Qt::black,3));
            p.drawEllipse(QPointF(),18.,18.);
            p.setPen(QPen(Qt::white,1.5));
            p.drawEllipse(QPointF(),18.,18.);
        }
        p.setPen(QPen(fluent::onAccent(),1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
#else
        paintGlass(p,QRectF(-17,-17,34,34),17,GlassRole::Accent);
        p.setPen(QPen(QColor("#341803"),1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
#endif
        for(int i:{-1,1})p.drawPolyline(QPolygonF{{3.*i,-4.},{7.*i,0.},{3.*i,4.}});
        p.resetTransform();
        for(int i:{0,1}){
#ifdef Q_OS_WIN
            auto f=p.font();f.setPixelSize(12);fluent::setUiWeight(f,QFont::Medium);p.setFont(f);
            const QString label=i?"转码后":"原片";
            const int w=p.fontMetrics().horizontalAdvance(label)+20;
            const auto inset=picture.width()>=172?qRound(picture.left()):0;
            const auto top=picture.height()>=100?qRound(picture.top()):0;
            const QRect r(i?width()-inset-14-w:inset+14,top+14,w,p.fontMetrics().height()+8);
            p.setPen(Qt::NoPen);p.setBrush(QColor(14,18,24,184));p.drawRoundedRect(r,labelRadius,labelRadius);
            p.setPen(Qt::white);p.drawText(r,Qt::AlignCenter,label);
#else
            QRect r(i?width()-90:16,16,74,28);
            p.setPen(Qt::NoPen);p.setBrush(QColor(15,18,22,170));p.drawRoundedRect(r,labelRadius,labelRadius);
            p.setPen(Qt::white);p.drawText(r,Qt::AlignCenter,i?"转码后":"原片");
#endif
        }
    }
};

class Preview final : public ContentDialog {
    enum Stage { Encoding, Measuring, Original, Result } stage=Encoding;
    QTemporaryDir scratch;
    Media media;
    Options opts;
    VideoSamples samples;
    QProcess process;
    QTimer timeout;
    QStringList encoders;
    QString file,current;
    double offset=0, moment=0;
    qint64 byteOffset=0;
    QLabel *note,*level,*sizeHintLabel;
    QFrame *choices;
    QPushButton *apply;
    int pass=0;
    SplitFrame *canvas;
public:
    Preview(QWidget *parent,const Media &m,const Options &o,const VideoSamples &previous,
            std::function<void(int,const VideoSamples &)> onApply)
        :ContentDialog(parent),media(m),opts(o),samples(previous) {
        setWindowTitle("画质对比 · "+fileLabel(m.path));
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowModality(Qt::WindowModal);
#ifdef Q_OS_WIN
        setObjectName("comparison");
        setContentSize(880,600);
        auto *layout=dialogBody;
        layout->setContentsMargins(20,16,20,14);layout->setSpacing(12);
        auto *head=new QHBoxLayout;
        head->setSpacing(10);
#else
        resize(qMin(968,parent->width()-48),qMin(680,parent->height()-32));
        auto *layout=new QVBoxLayout(this);
        layout->setContentsMargins(20,18,20,15);layout->setSpacing(14);
        auto *head=new QHBoxLayout;
#endif
        head->addWidget(text("画质对比","heading"));
        level=text(qualityName(o),"badge");head->addWidget(level);
        head->addStretch();
        sizeHintLabel=text({},"name");sizeHintLabel->setObjectName("previewEstimate");
        head->addWidget(sizeHintLabel);
#ifndef Q_OS_WIN
        head->addSpacing(12);
#endif
        head->addWidget(text(planLabel(o),"muted"));layout->addLayout(head);
        canvas=new SplitFrame;layout->addWidget(canvas,1);
        auto *steps=new Segments;
        choices=steps;
        auto *group=steps->group;
        for(int step=0;step<5;++step){
            Options test=o;test.quality=qualityAt(o.codec,step);
            auto *b=button(qualityName(test),"segment");b->setCheckable(true);
            b->setToolTip(qualityHint(test));steps->add(b,test.quality);
            b->setChecked(test.quality==o.quality);
        }
        connect(group,&QButtonGroup::idClicked,this,[this](int q){
            if(q!=opts.quality||canvas->encoded.isNull()){
                opts.quality=q;
                beginSample();
            }
        });
        layout->addWidget(choices);
#ifdef Q_OS_WIN
        auto *footer=dialogButtons;
#else
        auto *footer=new QHBoxLayout;
        layout->addLayout(footer);
#endif
        note=text("正在使用当前设置试编码一小段视频…","muted");note->setWordWrap(true);
        footer->addWidget(note,1);
        auto *close=button("取消","plain");
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        footer->addWidget(close);
        apply=button("使用此画质","primary");apply->setEnabled(false);
        connect(apply,&QPushButton::clicked,this,[this,onApply]{
            onApply(opts.quality,samples);accept();
        });
        footer->addWidget(apply);
        timeout.setSingleShot(true);
        connect(&timeout,&QTimer::timeout,this,[this]{
            process.disconnect(this);process.kill();fail("预览超时。请尝试更快的编码预设。");
            choices->setEnabled(false);
        });
        connect(&process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
            if(e==QProcess::FailedToStart)fail("无法启动 FFmpeg，请检查程序文件。");
        });
        connect(&process,&QProcess::finished,this,[this](int code,QProcess::ExitStatus status){
            finishedStage(code==0&&status==QProcess::NormalExit);
        });
        if(m.duration>3){
            if(m.canSeekByTime())offset=qMin(m.duration*.3,m.duration-2.);
            else if(m.videoPid>=0)byteOffset=qint64(m.bytes*.3);
        }
        moment=m.duration>.5?qMin(.65,m.duration*.32):0;
        choices->setEnabled(false);
        QTimer::singleShot(0,this,&Preview::beginSample);
    }
    ~Preview() override {
        process.disconnect(this);
        if(process.state()!=QProcess::NotRunning){process.kill();process.waitForFinished(3000);}
    }
private:
    void beginSample(){
        if(!scratch.isValid())return fail("无法创建临时目录。");
        stage=Encoding;
        encoders=candidates(media,opts);
        canvas->setObjectName("loading");
#ifdef Q_OS_WIN
        canvas->error.clear();
#endif
        canvas->encoded={};canvas->show();canvas->update();
        level->setText(qualityName(opts));
        sizeHintLabel->clear();
        note->setText("正在试编码，关闭窗口即可取消。");
        apply->setEnabled(false);choices->setEnabled(false);
        encode();
    }
    void fail(const QString &why){
        timeout.stop();
#ifdef Q_OS_WIN
        canvas->error="预览失败\n"+why;canvas->update();
        note->setText("未能生成对比画面。");
#else
        canvas->hide();
        note->setText("预览失败 · "+why);
#endif
        choices->setEnabled(true);
    }
    void launch(const QStringList &args,const QString &program="ffmpeg"){
        timeout.start(60000);process.start(tool(program),args);
    }
    void positionInput(QStringList &args) const {
        const int input=args.indexOf("-i");
        if(offset>0){
            args.insert(input,"-ss");args.insert(input+1,QString::number(offset,'f',6));
        }else if(byteOffset>0){
            // A TS with reset clocks cannot seek by the corrected time.
            // After a byte seek, stream order can change and the first
            // decodable keyframe may appear well after the first packet.
            args.insert(input,"-skip_initial_bytes");args.insert(input+1,QString::number(byteOffset));
            args[args.indexOf("-map")+1]="0:i:"+QString::number(media.videoPid);
            QString filters="setpts=PTS-STARTPTS";
            const int vf=args.indexOf("-vf");
            // Whole-file encoding uses the first segment's dimensions even
            // when the sampled segment switches resolution.
            if(stage==Encoding && (vf<0 || !args[vf+1].contains("scale=")))
                filters+=QString(",scale=%1:%2").arg(media.width).arg(media.height);
            if(vf>=0)args[vf+1].prepend(filters+",");
            else{
                args.insert(args.size()-1,"-vf");
                args.insert(args.size()-1,filters);
            }
        }
    }
    void retryFromStart(){
        byteOffset=0;
        canvas->original={};
        samples={};
        beginSample();
    }
    void encode(){
        // Each attempt writes a fresh path in this dialog's private directory.
        if(!file.isEmpty())QFile::remove(file);
        file=scratch.filePath(QString("sample-%1.").arg(++pass)+opts.format);
        current=encoders.takeFirst();
        auto videoOnly=opts;
        videoOnly.audioTracks.clear();videoOnly.subtitles.clear();
        auto command=commandFor(media,videoOnly,current,file);
        if(!command.error.isEmpty())return fail(command.error);
        auto &args=command.args;
        positionInput(args);
        args.insert(args.size()-1,"-t");args.insert(args.size()-1,"1.4");
        launch(args);
    }
    void frame(){
        const bool original=stage==Original;
        QStringList args{"-v","error","-nostdin","-protocol_whitelist","file,pipe",
                "-i",original?media.path:file,"-ss",QString::number(moment,'f',6),
                "-map",original?"0:"+QString::number(media.videoIndex):"0:v:0",
                "-frames:v","1","-vf","scale=w='min(iw,1600)':h='min(ih,1000)':force_original_aspect_ratio=decrease",
                "-c:v","png","-f","image2pipe","pipe:1"};
        if(original)positionInput(args);
        launch(args);
    }
    void finishedStage(bool ok){
        timeout.stop();
        const auto data=process.readAllStandardOutput();
        const auto reason=QString::fromUtf8(process.readAllStandardError()).trimmed();
        if(stage==Measuring){
            const double rate=ok?previewVideoRate(data,media,opts):0;
            if(byteOffset>0&&rate<=0)return retryFromStart();
            samples.record(opts,rate);
            const auto est=estimateSize(media,opts,samples);
            if(est.valid()){
                sizeHintLabel->setText("本片预计 "+estimateLabel(est.expected)+"  ·  "+est.change());
                setEstimateTone(sizeHintLabel,est.percentage());
            }
            stage=canvas->original.isNull()?Original:Result;
            frame();return;
        }
        if(!ok){
            if(stage==Encoding&&!encoders.isEmpty()){
                encode();return;
            }
            if(byteOffset>0)return retryFromStart();
            return fail(reason.isEmpty()?"未能读取此片段。":reason.section('\n',0,0).left(125));
        }
        if(stage==Encoding){
            stage=Measuring;
            launch({"-v","error","-protocol_whitelist","file,pipe","-of","json","-show_entries",
                    "packet=size,flags:format=duration","-select_streams","v:0","-i",file},"ffprobe");
            return;
        }
        QPixmap &dest=stage==Original?canvas->original:canvas->encoded;
        if(!dest.loadFromData(data,"PNG")){
            if(byteOffset>0)return retryFromStart();
            if(moment>0){moment=0;stage=Original;frame();return;}
            return fail("没有可以显示的视频帧。");
        }
        if(stage==Original){stage=Result;frame();return;}
        canvas->setObjectName("comparisonReady");canvas->update();canvas->setFocus();
#ifdef Q_OS_WIN
        note->setText("左右拖动分隔线对比画面细节  ·  试编码器 "+current);
#else
        note->setText("拖动分隔线对比画面，点击其他档位重新预览。  ·  "+current);
#endif
        apply->setEnabled(true);choices->setEnabled(true);
    }
};
}
void compareFrames(QWidget *parent,const Media &source,const Options &settings,const VideoSamples &samples,
                   std::function<void(int,const VideoSamples &)> apply){
    auto *window=new Preview(parent,source,settings,samples,apply);
    if(parent->testAttribute(Qt::WA_DontShowOnScreen))window->setAttribute(Qt::WA_DontShowOnScreen);
    window->open();
}
} // namespace oe
