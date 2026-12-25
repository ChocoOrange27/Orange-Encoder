// SPDX-License-Identifier: GPL-3.0-only
#include "quality.h"
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

namespace oe {
int qualityAt(const QString &codec, int step) {
    const int balanced=codec=="hevc"?25:(codec=="vp9"||codec=="av1")?30:22;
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
    setFocusPolicy(Qt::StrongFocus);setCursor(Qt::PointingHandCursor);
    setAccessibleName("画质");
    setAccessibleDescription("五档画质。向左减小体积，向右保留更多细节。");
}
int QualitySlider::stepAt(double x) const {
    return qBound(0,qRound((x-11)*4/qMax(1,width()-22)),4);
}
void QualitySlider::mousePressEvent(QMouseEvent *e) {
    if (e->button()!=Qt::LeftButton){e->ignore();return;}
    setSliderDown(true);setValue(stepAt(e->position().x()));
}
void QualitySlider::mouseMoveEvent(QMouseEvent *e) {
    if (isSliderDown()) setValue(stepAt(e->position().x()));
}
void QualitySlider::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button()==Qt::LeftButton) setSliderDown(false);
}
void QualitySlider::wheelEvent(QWheelEvent *e) { e->ignore(); }

void QualitySlider::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const double start=11, span=width()-2*start, y=27, knob=start+value()*span/4;
    const QColor orange("#f16122"), ink("#20242e");
    QLinearGradient gradient(start,0,start+span,0);
    gradient.setColorAt(0,QColor("#ffad49"));gradient.setColorAt(1,QColor("#f25318"));
    // The growing tick marks give an additional indication of direction.
    p.setPen(Qt::NoPen);
    for(int i=0;i<=48;++i) {
        const double x=start+span*i/48, h=3+11.*i/48;
        p.setBrush(x<=knob?QBrush(gradient):QBrush(QColor("#dadfe7")));
        p.drawRoundedRect(QRectF(x-1,18-h,2,h),1,1);
    }
    p.setBrush(QColor("#e5e8ed"));p.drawRoundedRect(QRectF(start,y-2,span,4),2,2);
    if (value()>0){p.setBrush(gradient);p.drawRoundedRect(QRectF(start,y-2,knob-start,4),2,2);}
    for(int i=0;i<5;++i) {
        const double x=start+span*i/4;
        p.setBrush(i<=value()?orange:QColor("#c4cbd6"));p.drawEllipse(QPointF(x,y),3.5,3.5);
    }
    if(hasFocus()) {
        p.setBrush(QColor(241,97,34,45));p.drawEllipse(QPointF(knob,y),11.,11.);
    }
    p.setBrush(orange);p.drawEllipse(QPointF(knob,y),8.8,8.8);
    p.setBrush(Qt::white);p.drawEllipse(QPointF(knob,y),5.,5.);
    auto font=p.font();font.setPixelSize(12);p.setFont(font);
    for(int i:{0,2,4}){
        p.setPen(i==value()?QColor("#c6450a"):QColor("#646c79"));
        const int align=i==0?Qt::AlignLeft:i==2?Qt::AlignHCenter:Qt::AlignRight;
        p.drawText(QRect(0,40,width(),22),align|Qt::AlignVCenter,
                   i==0?"更小体积":i==2?"均衡":"更清晰");
    }
}
} // namespace oe
