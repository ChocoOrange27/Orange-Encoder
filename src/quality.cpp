// SPDX-License-Identifier: GPL-3.0-only
#include "quality.h"
#include "ui.h"
#include "glass.h"
#ifdef Q_OS_WIN
#include "fluent.h"
#endif
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

namespace oe {
namespace {
#ifdef Q_OS_WIN
constexpr qreal trackInset=13; // Include the keyboard focus ring at both ends.
#else
constexpr qreal trackInset=16;
#endif
}
int qualityAt(const QString &codec, int step) {
    const int balanced=balancedQuality(codec);
    constexpr int offset[]={12,6,0,-4,-8};
    return balanced+offset[qBound(0,step,4)];
}
int qualityStep(const Options &o) {
    int best=2;
    for(int i=0;i<5;++i)
        if(qAbs(qualityAt(o.codec,i)-o.quality)<qAbs(qualityAt(o.codec,best)-o.quality)) best=i;
    return best;
}
QString qualityName(const Options &o) {
    static const QStringList names{"强力压缩","节省空间","均衡","清晰","保留细节"};
    const int step=qualityStep(o);
    return qualityAt(o.codec,step)==o.quality?names.at(step):QString("自定义 %1").arg(o.quality);
}
QString qualityHint(const Options &o) {
    static const QStringList hints{
        "适合快速预览，纹理和小字可能模糊。",
        "适合手机分享，减少文件占用。",
        "兼顾清晰度和文件大小，适合日常分享。",
        "适合演示和录屏，保留更多文字细节。",
        "优先保留画面细节，文件可能比原片大。"};
    return hints.at(qualityStep(o));
}
QualitySlider::QualitySlider():QSlider(Qt::Horizontal),response(this) {
    setRange(0,4);setValue(2);setPageStep(1);
#ifdef Q_OS_WIN
    setFixedHeight(60);
#else
    setFixedHeight(65);
#endif
    setFocusPolicy(Qt::StrongFocus);setCursor(Qt::PointingHandCursor);
    setAccessibleName("画质");
    setAccessibleDescription("五档画质。向左减小体积，向右保留更多细节。");
#ifdef Q_OS_WIN
    motion.setDuration(100);
    QEasingCurve ease(QEasingCurve::BezierSpline);
    ease.addCubicBezierSegment({.1,.9},{.2,1.},{1.,1.});
    motion.setEasingCurve(ease);
#else
    motion.setDuration(140);
    motion.setEasingCurve(QEasingCurve::OutCubic);
#endif
    connect(&motion,&QVariantAnimation::valueChanged,this,[this](const QVariant &v){
        position=v.toReal();update();
    });
    connect(this,&QSlider::valueChanged,this,[this](int step){
        if(!isSliderDown())settle(step);
    });
    connect(this,&QSlider::sliderPressed,this,[this]{motion.stop();response.setPressed(true);});
    connect(this,&QSlider::sliderReleased,this,[this]{response.setPressed(false);settle(value());});
}

void QualitySlider::settle(int step){
    motion.stop();
    if(isVisible()&&!qFuzzyCompare(position+1,step+1.)&&!reduceGlassMotion()
        &&style()->styleHint(QStyle::SH_Widget_Animate)){
        motion.setStartValue(position);motion.setEndValue(qreal(step));
        motion.start();
    }else{
        position=step;update();
    }
}
void QualitySlider::trackPointer(qreal x){
    // The handle follows the pointer continuously. Only the five discrete stops
    // are exposed to the encoder, size estimates and accessibility clients.
    position=qBound(0.,(x-trackInset)*4/qMax(1.,width()-2*trackInset),4.);
    setValue(qRound(position));update();
}
void QualitySlider::mousePressEvent(QMouseEvent *e) {
    if(e->button()!=Qt::LeftButton){e->ignore();return;}
    setSliderDown(true);trackPointer(e->position().x());
}
void QualitySlider::mouseMoveEvent(QMouseEvent *e) {
    if(isSliderDown())trackPointer(e->position().x());
}
void QualitySlider::mouseReleaseEvent(QMouseEvent *e) {
    if(e->button()==Qt::LeftButton)setSliderDown(false);
}
void QualitySlider::wheelEvent(QWheelEvent *e) { e->ignore(); }

void QualitySlider::paintEvent(QPaintEvent *) {
    const qreal step=isSliderDown()||motion.state()==QAbstractAnimation::Running?position:value();
    const qreal start=trackInset,span=width()-2*start,knob=start+step*span/4;
#ifdef Q_OS_WIN
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if(!isEnabled())p.setOpacity(.5);
    const auto rail=fluent::strokeRect(p,QRectF(start-2,16,span+4,4),0);
    const qreal half=rail.height()*.5;
    const QPointF center(knob,rail.center().y());
    const bool contrast=fluent::highContrast(),dark=darkMode();
    const QColor idle=contrast?fluent::text():dark?QColor(255,255,255,61):QColor(0,0,0,51);
    p.setPen(Qt::NoPen);
    // Meet the two colours behind the thumb so the exposed rounded ends
    // are never painted twice. Keep the moving x coordinate continuous.
    if(step<4){
        auto rest=rail;
        rest.setLeft(qMax(rail.left(),knob-half));
        p.setBrush(idle);p.drawRoundedRect(rest,half,half);
    }
    if(step>0){
        auto active=rail;
        active.setRight(qMin(rail.right(),knob+half));
        p.setBrush(fluent::accent());p.drawRoundedRect(active,half,half);
    }
    QColor passed=fluent::accent();
    if(!contrast)passed.setAlpha(184);
    const QColor tick=contrast?fluent::text():dark?QColor(255,255,255,56):QColor(0,0,0,56);
    // Use the same number of physical pixels for all five tick marks,
    // including at 125% where two logical pixels span two and a half.
    const auto scale=p.device()->devicePixelRatioF();
    const qreal tickWidth=qRound(2*scale)/scale;
    for(int i=0;i<=4;++i){
        p.setBrush(i<=value()?passed:tick);
        const auto mark=fluent::strokeRect(p,QRectF(start+span*i/4-tickWidth*.5,32,tickWidth,5),0);
        p.drawRoundedRect(mark,mark.width()*.5,mark.width()*.5);
    }
    // The 20 px outer ring stays fixed. Only the inner dot changes size.
    const qreal press=qBound(0.,response.press(),1.);
    const qreal radius=(6.+response.hover())*(1.-press)+4.75*press;
    if(!contrast){
        const QPointF drop=center+QPointF(0,1);
        QRadialGradient shadow(drop,12.5);
        shadow.setColorAt(.72,QColor(0,0,0,65));
        shadow.setColorAt(1,QColor(0,0,0,0));
        p.setBrush(shadow);
        p.drawEllipse(drop,12.5,12.5);
    }
    p.setBrush(contrast?fluent::control():QColor(dark?"#3d3d3d":"#ffffff"));
    p.setPen(QPen(contrast?fluent::text():dark?QColor(255,255,255,41):QColor(0,0,0,41),1));
    p.drawEllipse(center,9.5,9.5);
    p.setPen(Qt::NoPen);
    p.setBrush(fluent::accent());
    p.drawEllipse(center,radius,radius);
    if(hasFocus()&&window()->testAttribute(Qt::WA_KeyboardFocusChange)){
        p.setPen(QPen(fluent::text(),2));p.setBrush(Qt::NoBrush);
        p.drawEllipse(center,12.,12.);
    }
    auto font=p.font();font.setPixelSize(12);p.setFont(font);
    p.setPen(contrast?fluent::text():dark?QColor(255,255,255,138):QColor(0,0,0,117));
    const QRect labels(0,40,width(),18);
    p.drawText(labels,Qt::AlignLeft|Qt::AlignVCenter,"更小体积");
    p.drawText(labels,Qt::AlignCenter,"均衡");
    p.drawText(labels,Qt::AlignRight|Qt::AlignVCenter,"更清晰");
#else
    const bool dark=darkMode();
    const qreal y=28;
    const QColor accent(dark?"#ffac61":"#ec711b");
    const auto idle=dark?QColor(210,225,242,90):QColor(44,66,92,79);
    const auto dpr=qMin(devicePixelRatioF(),2.);
    QImage rail(QSize(width(),42)*dpr,QImage::Format_ARGB32_Premultiplied);
    rail.setDevicePixelRatio(dpr);rail.fill(Qt::transparent);
    QPainter track(&rail);
    track.setRenderHint(QPainter::Antialiasing);
    track.setPen(Qt::NoPen);
    for(int i=0;i<=48;++i) {
        const qreal x=start+span*i/48,h=3+10.*i/48;
        track.setBrush(x<=knob?accent:idle);
        track.drawRoundedRect(QRectF(x-.9,19-h,1.8,h),.9,.9);
    }
    track.setBrush(idle);
    track.drawRoundedRect(QRectF(start,y-2,span,4),2,2);
    track.setBrush(accent);
    if(step>0)track.drawRoundedRect(QRectF(start,y-2,knob-start,4),2,2);
    for(int i=0;i<5;++i){
        track.setBrush(i<=step?accent:idle);
        track.drawEllipse(QPointF(start+span*i/4,y),3.,3.);
    }
    track.end();

    const qreal hover=response.hover()*qMax(0.,1-qAbs(response.focus().x()-knob)/56);
    const qreal press=response.press();
    const qreal rx=qMin(12.5+hover+4*press,qMin(knob,width()-knob)-1.);
    const qreal ry=10.5+.5*hover+press;
    const QRectF lens(knob-rx,y-ry,2*rx,2*ry);
    // Sample the same rail we display, at subpixel offsets even on Retina.
    // The transparent padding keeps the ticks and end stops registered.
    const QRectF sample=lens.adjusted(-12,-12,12,12);
    QImage behind((sample.size()*dpr).toSize(),QImage::Format_ARGB32_Premultiplied);
    behind.fill(Qt::transparent);
    QPainter capture(&behind);
    capture.setRenderHint(QPainter::SmoothPixmapTransform);
    capture.drawImage(QRectF(behind.rect()),rail,QRectF(sample.topLeft()*dpr,sample.size()*dpr));
    capture.end();

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath outside;outside.addRect(rect());outside.addRoundedRect(lens,ry,ry);
    p.save();
    p.setClipPath(outside);
    p.drawImage(QPointF(),rail);
    p.setPen(Qt::NoPen);
    for(int i=4;i>0;--i){
        p.setBrush(QColor(10,28,46,10));
        p.drawRoundedRect(lens.adjusted(-i,1-i,i,1+i),ry+i,ry+i);
    }
    p.restore();
    paintGlass(p,lens,ry,GlassRole::Thumb,behind,response.focus(),hover,press);
    if(hasFocus()&&window()->testAttribute(Qt::WA_KeyboardFocusChange)){
        p.setPen(QPen(accent,1.3));p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(lens.adjusted(-2,-2,2,2),ry+2,ry+2);
    }
    auto font=p.font();font.setPixelSize(12);p.setFont(font);
    for(int i:{0,2,4}){
        p.setPen(i==value()?QColor(dark?"#ffb36d":"#ad3d00"):palette().color(QPalette::PlaceholderText));
        const int align=i==0?Qt::AlignLeft:i==2?Qt::AlignHCenter:Qt::AlignRight;
        p.drawText(QRect(0,40,width(),22),align|Qt::AlignVCenter,
                   i==0?"更小体积":i==2?"均衡":"更清晰");
    }
#endif
}
} // namespace oe
