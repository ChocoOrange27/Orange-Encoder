// SPDX-License-Identifier: GPL-3.0-only
#include "preview.h"
#include "quality.h"
#include "ui.h"
#include "glass.h"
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
        screen.addRoundedRect(QRectF(rect()),screenRadius,screenRadius);p.setClipPath(screen);
        p.fillPath(screen,QColor("#0d0f16"));
        if(encoded.isNull()||original.isNull()){
            p.setPen(Qt::white);p.drawText(rect(),Qt::AlignCenter,"正在生成对比画面…");return;
        }
        QSize scaled=original.size().scaled(size(),Qt::KeepAspectRatio);
        picture=QRectF(QPointF((width()-scaled.width())*.5,(height()-scaled.height())*.5),scaled);
        const qreal divider=picture.x()+picture.width()*value()/100.;
        p.drawPixmap(picture,original,original.rect());
        p.save();
        p.setClipRect(QRectF(divider,picture.y(),picture.right()-divider,picture.height()));
        p.drawPixmap(picture,encoded,encoded.rect());
        p.restore();
        p.setPen(QPen(Qt::white,2));
        p.drawLine(QPointF(divider,picture.top()),QPointF(divider,picture.bottom()));
        p.translate(divider,height()*.5);
#ifdef Q_OS_WIN
        p.setBrush(fluent::accent());
        p.setPen(QPen(Qt::white,1.5));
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
            QRect r(i?width()-90:16,16,74,28);
            p.setPen(Qt::NoPen);p.setBrush(QColor(15,18,22,170));p.drawRoundedRect(r,labelRadius,labelRadius);
            p.setPen(Qt::white);p.drawText(r,Qt::AlignCenter,i?"转码后":"原片");
        }
    }
};

class Preview final : public QDialog {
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
    QLabel *note,*level,*sizeHintLabel;
    QFrame *choices;
    QPushButton *apply;
    int pass=0;
    SplitFrame *canvas;
public:
    Preview(QWidget *parent,const Media &m,const Options &o,const VideoSamples &previous,
            std::function<void(int,const VideoSamples &)> onApply)
        :QDialog(parent),media(m),opts(o),samples(previous) {
        setWindowTitle("画质对比 · "+fileLabel(m.path));
        setAttribute(Qt::WA_DeleteOnClose);
        setWindowModality(Qt::WindowModal);
        resize(qMin(968,parent->width()-48),qMin(680,parent->height()-32));
        auto *layout=new QVBoxLayout(this);
        layout->setContentsMargins(20,18,20,15);layout->setSpacing(14);
        auto *head=new QHBoxLayout;
        head->addWidget(text("画质对比","heading"));
        level=text(qualityName(o),"badge");head->addWidget(level);
        head->addStretch();
        sizeHintLabel=text({},"name");sizeHintLabel->setObjectName("previewEstimate");
        head->addWidget(sizeHintLabel);head->addSpacing(12);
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
        auto *footer=new QHBoxLayout;
        note=text("正在使用当前设置试编码一小段视频…","muted");note->setWordWrap(true);
        footer->addWidget(note,1);
        auto *close=button("取消","plain");
        connect(close,&QPushButton::clicked,this,&QDialog::reject);
        footer->addWidget(close);
        apply=button("使用此画质","primary");apply->setEnabled(false);
        connect(apply,&QPushButton::clicked,this,[this,onApply]{
            onApply(opts.quality,samples);accept();
        });
        footer->addWidget(apply);layout->addLayout(footer);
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
        offset=m.duration>3?qMin(m.duration*.3,m.duration-2.):0;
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
        canvas->encoded={};canvas->show();canvas->update();
        level->setText(qualityName(opts));
        sizeHintLabel->clear();
        note->setText("正在试编码，关闭窗口即可取消。");
        apply->setEnabled(false);choices->setEnabled(false);
        encode();
    }
    void fail(const QString &why){
        timeout.stop();canvas->hide();
        choices->setEnabled(true);
        note->setText("预览失败 · "+why);
    }
    void launch(const QStringList &args,const QString &program="ffmpeg"){
        timeout.start(60000);process.start(tool(program),args);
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
        const int input=args.indexOf("-i");
        args.insert(input,"-ss");args.insert(input+1,QString::number(offset,'f',6));
        args.insert(args.size()-1,"-t");args.insert(args.size()-1,"1.4");
        launch(args);
    }
    void frame(){
        const bool original=stage==Original;
        launch({"-v","error","-nostdin","-protocol_whitelist","file,pipe",
                "-ss",QString::number(original?offset:0,'f',6),
                "-i",original?media.path:file,"-ss",QString::number(moment,'f',6),
                "-map",original?"0:"+QString::number(media.videoIndex):"0:v:0",
                "-frames:v","1","-vf","scale=w='min(iw,1600)':h='min(ih,1000)':force_original_aspect_ratio=decrease",
                "-c:v","png","-f","image2pipe","pipe:1"});
    }
    void finishedStage(bool ok){
        timeout.stop();
        const auto data=process.readAllStandardOutput();
        const auto reason=QString::fromUtf8(process.readAllStandardError()).trimmed();
        if(stage==Measuring){
            if(ok)samples.record(opts,previewVideoRate(data,media,opts));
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
            if(moment>0){moment=0;stage=Original;frame();return;}
            return fail("没有可以显示的视频帧。");
        }
        if(stage==Original){stage=Result;frame();return;}
        canvas->setObjectName("comparisonReady");canvas->update();canvas->setFocus();
        note->setText("拖动分隔线对比画面，点击其他档位重新预览。  ·  "+current);
        apply->setEnabled(true);choices->setEnabled(true);
    }
};
}
void compareFrames(QWidget *parent,const Media &source,const Options &settings,const VideoSamples &samples,
                   std::function<void(int,const VideoSamples &)> apply){
    auto *window=new Preview(parent,source,settings,samples,apply);
    if(parent->testAttribute(Qt::WA_DontShowOnScreen))window->setAttribute(Qt::WA_DontShowOnScreen);
#ifdef Q_OS_WIN
    fluent::styleWindow(window);
#endif
    window->open();
}
} // namespace oe
