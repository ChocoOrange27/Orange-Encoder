// SPDX-License-Identifier: GPL-3.0-only
#include "material.h"
#include "glass.h"
#include "ui.h"
#include <algorithm>
#include <cmath>

namespace oe {
#ifndef Q_OS_WIN
namespace {
struct Material {
    QRgb tint;
    float density,scatter,edge,depth;
};

Material material(GlassRole role,bool dark){
    // Scatter and edge width are in points. Depth controls the lateral offset
    // of a ray transmitted through the curved lip of the lens.
    switch(role){
    case GlassRole::Menu:
        return {dark?0xff17212f:0xfff7faff,.78f,13,12,10};
    case GlassRole::Panel:
        return {dark?0xff132133:0xfff6fbff,.49f,6,16,16};
    case GlassRole::Bar:
        return {dark?0xff132233:0xfff6fbff,.36f,5,11,9};
    case GlassRole::Accent:
        return {0xffff8c19,.94f,2,7,7};
    case GlassRole::Thumb:
        return {dark?0xffd7ecff:0xffffffff,.36f,.65f,7,6};
    case GlassRole::Selection:
        return {dark?0xffe7f5ff:0xffffffff,dark?.19f:.66f,2,5,5};
    case GlassRole::Capsule:
        return {dark?0xffeef7ff:0xfffbfeff,dark?.13f:.48f,3,7,6};
    }
    Q_UNREACHABLE();
}

float sq(float x){return x*x;}
float bounded(float x){return std::clamp(x,0.f,1.f);}
int channel(float x){return std::clamp(int(x+.5f),0,255);}

// Downsample before reconstructing the image to diffuse detail over a fixed
// point radius. The source is always local artwork, a track, or our own menu.
QImage scatter(const QImage &source,QSizeF span,float distance){
    if(source.isNull())return {};
    const auto size=(span/distance).toSize().expandedTo(QSize(2,2));
    auto image=source.scaled(size,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    // Interpolate premultiplied channels so translucent ticks do not
    // pick up a dark fringe from their transparent neighbours.
    return image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

QRgb bilinear(const QImage &source,float x,float y){
    x=std::clamp(x,0.f,float(source.width()-1));
    y=std::clamp(y,0.f,float(source.height()-1));
    const int i=qMin(int(x),source.width()-2),j=qMin(int(y),source.height()-2);
    const QRgb *a=reinterpret_cast<const QRgb*>(source.constScanLine(j))+i;
    const QRgb *b=reinterpret_cast<const QRgb*>(source.constScanLine(j+1))+i;
    const float u=x-i,v=y-j;
    auto mix=[=](int shift){
        auto c=[=](QRgb color){return (color>>shift)&255;};
        return int((1-v)*((1-u)*c(a[0])+u*c(a[1]))+v*((1-u)*c(b[0])+u*c(b[1]))+.5f);
    };
    return qRgba(mix(16),mix(8),mix(0),mix(24));
}
} // namespace

void paintGlass(QPainter &p,const QRectF &rect,qreal radius,GlassRole role,
                const QImage &behind,QPointF focus,qreal hover,qreal press){
    if(rect.isEmpty())return;
    const bool dark=darkMode(),solid=reduceTransparency();
    const auto m=material(role,dark);
    const float w=rect.width(),h=rect.height(),r=qMin(float(radius),qMin(w,h)*.5f);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    if(solid){
        QColor c=QColor::fromRgb(m.tint);
        if(dark&&(role==GlassRole::Selection||role==GlassRole::Capsule))c=QColor("#405165");
        if(role==GlassRole::Thumb)c=QColor("#ff9e45");
        if(press>0)c=c.darker(112);
        p.setBrush(c);p.drawRoundedRect(rect,r,r);
        p.restore();return;
    }
    // Only small controls are drawn every interaction frame. Menus and
    // portable panel surfaces are cached by their owners.
    const float scale=qMin(p.device()->devicePixelRatioF(),qSqrt(410000./(w*h)));
    QImage lens(qMax(1,qRound(w*scale)),qMax(1,qRound(h*scale)),QImage::Format_ARGB32_Premultiplied);
    auto src=scatter(behind,rect.size()+QSizeF(24,24),m.scatter);
    const float pixelX=w/lens.width(),pixelY=h/lens.height();
    const float sx=src.width()/(w+24),sy=src.height()/(h+24);
    const float bevel=qMax(.01f,qMin(r,m.edge*(1.f+.14f*float(press))));
    const float depth=m.depth*(1.f+float(press)*.19f);
    const float px=focus.x()-rect.x(),py=focus.y()-rect.y();
    const float strength=hover*.22+press*.13;
    // In the flat core the normal points straight at the viewer. Let Qt's
    // vectorised image path handle that area, and trace only the curved rim.
    const bool flatCore=!src.isNull()&&strength==0&&w*h>16000;
    const int left=qCeil(r/pixelX),right=lens.width()-left;
    if(flatCore){
        QPainter base(&lens);
        base.setCompositionMode(QPainter::CompositionMode_Source);
        base.setRenderHint(QPainter::SmoothPixmapTransform);
        base.drawImage(QRectF(lens.rect()),src,QRectF(12*sx,12*sy,w*sx,h*sy));
        base.setCompositionMode(QPainter::CompositionMode_SourceOver);
        QColor tint=QColor::fromRgb(m.tint);tint.setAlphaF(m.density);
        base.fillRect(lens.rect(),tint);
    }
    for(int j=0;j<lens.height();++j){
        QRgb *out=reinterpret_cast<QRgb*>(lens.scanLine(j));
        const float y=(j+.5f)*pixelY,dy=y-std::clamp(y,r,h-r);
        const bool flatRow=flatCore&&y>=bevel&&y<=h-bevel;
        for(int i=0;i<lens.width();++i){
            if(flatRow&&i==left&&right>left){i=right-1;continue;}
            const float x=(i+.5f)*pixelX,dx=x-std::clamp(x,r,w-r);
            // Distance to the boundary and its continuous outward normal.
            const float length=std::sqrt(dx*dx+dy*dy),d=r-length;
            if(d< -1){out[i]=0;continue;}
            const float tilt=bounded(1-d/bevel);
            const float nx=length>.001f?dx/length:0,ny=length>.001f?dy/length:0;
            // Snell's law for an air/glass interface. The slope rolls off
            // smoothly towards the flat centre, independent of aspect ratio.
            const float incident=.975f*tilt*(2-tilt),transmitted=incident/1.46f;
            const float ci=std::sqrt(1-incident*incident),ct=std::sqrt(1-transmitted*transmitted);
            const float bend=depth*(incident*ct-transmitted*ci)/(ci*ct+incident*transmitted);
            QRgb bg=src.isNull()?0:bilinear(src,(x+12-nx*bend)*sx-.5f,(y+12-ny*bend)*sy-.5f);
            // Soft reflections occupy only the light-facing arcs of the lip.
            const float key=-.56f*nx-.83f*ny,opposite=.74f*nx+.67f*ny;
            const float light=sq(qMax(0.f,key))+.72f*sq(qMax(0.f,opposite));
            const float hotspot=strength/(1+(sq(x-px)+sq(y-py))*.0008f);
            const float band=sq(sq(bounded(1-d/3.8f)));
            const float highlight=(.08f+.82f*light+hotspot)*band+
                                  (.065f+.12f*light+hotspot*.25f)*sq(tilt)+hotspot*.24f;
            const float shade=.15f*sq(tilt)*(1-light)+.14f*tilt*(1-tilt);
            const float tint=m.density*(1-(role==GlassRole::Accent?.06f:.26f)*tilt);
            const float alpha=(1-tint)*qAlpha(bg)/255.f+tint;
            const float reflection=bounded(highlight);
            auto lit=[=](int base,int color){
                return channel(((1-tint)*base+tint*color)*(1-shade)*(1-reflection)+255*reflection);
            };
            out[i]=qRgba(lit(qRed(bg),qRed(m.tint)),lit(qGreen(bg),qGreen(m.tint)),
                         lit(qBlue(bg),qBlue(m.tint)),channel(255*(alpha+(1-alpha)*reflection)));
        }
    }
    QPainterPath clip;clip.addRoundedRect(rect,r,r);
    p.setClipPath(clip,Qt::IntersectClip);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(rect,lens);
    p.restore();
}

#endif // !Q_OS_WIN

GlassResponse::GlassResponse(QWidget *target):QObject(target),owner(target){
    owner->setAttribute(Qt::WA_Hover);
    owner->installEventFilter(this);
    for(auto *track:{&highlight,&compression}){
        track->setStartValue(0.);
        track->setEndValue(0.);
        connect(track,&QVariantAnimation::valueChanged,this,[this]{owner->update();});
    }
}
void GlassResponse::animate(QVariantAnimation &track,bool on,int ms){
    auto start=track.currentValue();
    track.stop();
    const qreal end=on?1.:0.;
    const bool instant=reduceGlassMotion()||!owner->isVisible()||
        !owner->style()->styleHint(QStyle::SH_Widget_Animate);
    track.setStartValue(instant?QVariant(end):start);
    track.setEndValue(end);
    if(instant){track.setCurrentTime(0);owner->update();return;}
    QEasingCurve curve(QEasingCurve::OutCubic);
#ifndef Q_OS_WIN
    if(!on && &track==&compression){
        curve.setType(QEasingCurve::OutBack);
        curve.setOvershoot(1.22);
    }
#endif
    track.setEasingCurve(curve);
    track.setDuration(ms);track.start();
}
void GlassResponse::setPressed(bool pressed){
    animate(compression,pressed,pressed?86:245);
}
bool GlassResponse::eventFilter(QObject *,QEvent *e){
    switch(e->type()){
    case QEvent::HoverEnter:case QEvent::HoverMove:
        if(e->type()==QEvent::HoverEnter)animate(highlight,true,145);
        if(!reduceGlassMotion()){
            point=static_cast<QHoverEvent*>(e)->position();
            owner->update();
        }else point=owner->rect().center();
        break;
    case QEvent::HoverLeave:animate(highlight,false,190);break;
    case QEvent::Hide:animate(highlight,false,0);animate(compression,false,0);break;
    default:break;
    }
    return false;
}
} // namespace oe
