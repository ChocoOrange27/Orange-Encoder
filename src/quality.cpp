// SPDX-License-Identifier: GPL-3.0-only
#include "quality.h"
#include "ui.h"
#include "glass.h"
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

namespace oe {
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
QualitySlider::QualitySlider():QSlider(Qt::Horizontal) {
    setRange(0,4);setValue(2);setPageStep(1);setFixedHeight(65);
    setAttribute(Qt::WA_Hover);setFocusPolicy(Qt::StrongFocus);setCursor(Qt::PointingHandCursor);
    setAccessibleName("画质");
    setAccessibleDescription("五档画质。向左减小体积，向右保留更多细节。");
    // Only the painted position glides. Settings and accessibility always
    // see the snapped step, even while a previous move is being interrupted.
    motion.setDuration(110);
    motion.setEasingCurve(QEasingCurve::OutCubic);
    motion.setEndValue(qreal(value()));
    connect(&motion,&QVariantAnimation::valueChanged,this,[this]{update();});
    connect(this,&QSlider::valueChanged,this,[this](int step){
        const auto from=motion.state()==QAbstractAnimation::Running?motion.currentValue():motion.endValue();
        motion.stop();
        motion.setStartValue(from);
        motion.setEndValue(qreal(step));
        if(isVisible()&&!reduceGlassMotion()&&style()->styleHint(QStyle::SH_Widget_Animate))
            motion.start();
    });
}
int QualitySlider::stepAt(double x) const {
    return qBound(0,qRound((x-16)*4/qMax(1,width()-32)),4);
}
void QualitySlider::mousePressEvent(QMouseEvent *e) {
    if (e->button()!=Qt::LeftButton){e->ignore();return;}
    setSliderDown(true);setValue(stepAt(e->position().x()));update();
}
void QualitySlider::mouseMoveEvent(QMouseEvent *e) {
    if (isSliderDown()) setValue(stepAt(e->position().x()));
}
void QualitySlider::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button()==Qt::LeftButton){setSliderDown(false);update();}
}
void QualitySlider::wheelEvent(QWheelEvent *e) { e->ignore(); }

void QualitySlider::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool dark=darkMode();
    const qreal step=motion.state()==QAbstractAnimation::Running?motion.currentValue().toReal():value();
    const double start=16,span=width()-2*start,y=29,knob=start+step*span/4;
    const QColor accent(dark?"#ff9a47":"#ed6519");
    const auto idle=dark?QColor(210,220,246,90):QColor(58,68,103,70);
    QLinearGradient gradient(start,0,start+span,0);
    gradient.setColorAt(0,QColor(dark?"#ffba65":"#ff922e"));gradient.setColorAt(1,QColor("#ff661d"));
    p.setPen(Qt::NoPen);
    for(int i=0;i<=48;++i) {
        const double x=start+span*i/48, h=3+10.*i/48;
        p.setBrush(x<=knob?QBrush(gradient):QBrush(idle));
        p.drawRoundedRect(QRectF(x-1,18-h,2,h),1,1);
    }
    const QRectF track(start,y-2.5,span,5);
    p.setBrush(idle);p.drawRoundedRect(track,2.5,2.5);
    if(step>0){p.setBrush(gradient);p.drawRoundedRect(QRectF(start,y-2.5,knob-start,5),2.5,2.5);}
    QLinearGradient shine(track.topLeft(),track.bottomLeft());
    shine.setColorAt(0,QColor(255,255,255,110));
    shine.setColorAt(.38,QColor(255,255,255,0));
    shine.setColorAt(1,QColor(35,19,39,49));
    p.setBrush(shine);p.drawRoundedRect(track,2.5,2.5);
    for(int i=0;i<5;++i) {
        const double x=start+span*i/4;
        p.setBrush(i<=step?accent:idle);p.drawEllipse(QPointF(x,y),3.5,3.5);
    }
    const auto down=isSliderDown();
    const qreal radius=(down?13.5:underMouse()?12.5:11)+qMin(1.5,qAbs(value()-step)*3);
    QRadialGradient glow(knob,y+1,19);
    glow.setColorAt(0,QColor(255,123,22,down?178:110));glow.setColorAt(1,QColor(255,100,0,0));
    p.setBrush(glow);p.drawEllipse(QPointF(knob,y+1),19,19);
    const QRectF lens(knob-radius,y-10.5,radius*2,21);
    drawLens(p,lens,10.5,true);
    if(hasFocus()){
        p.setPen(QPen(accent,1));p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(lens.adjusted(-2,-2,2,2),12.5,12.5);
    }
    p.setPen(QPen(QColor(138,54,2,75),.8));p.setBrush(QColor(255,253,246,246));
    p.drawEllipse(QPointF(knob,y),3.8,3.8);
    auto font=p.font();font.setPixelSize(12);p.setFont(font);
    for(int i:{0,2,4}){
        p.setPen(i==value()?QColor(dark?"#ffb36d":"#ad3d00"):palette().color(QPalette::PlaceholderText));
        const int align=i==0?Qt::AlignLeft:i==2?Qt::AlignHCenter:Qt::AlignRight;
        p.drawText(QRect(0,40,width(),22),align|Qt::AlignVCenter,
                   i==0?"更小体积":i==2?"均衡":"更清晰");
    }
}
} // namespace oe
