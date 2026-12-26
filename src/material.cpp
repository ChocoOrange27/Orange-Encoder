// SPDX-License-Identifier: GPL-3.0-only
#include "material.h"
#include "glass.h"
#include "ui.h"
#include <algorithm>
#include <cmath>

namespace oe {
namespace {
struct Material {
    QRgb tint;
    float density,scatter,edge,depth;
};

Material material(GlassRole role,bool dark){
    // Scatter and edge width are in points. Depth controls the lateral offset
    // of a ray transmitted through the curved lip of the lens.
#ifdef Q_OS_WIN
    // Match the different transmission and colour of regular and clear
    // glass. Keep some of the warm sunset even at the inspector's centre.
    if(role==GlassRole::Panel)return {dark?0xff495e75:0xffe1f6ff,dark?.49f:.56f,9,19,24};
    if(role==GlassRole::Bar)return {dark?0xff384e5e:0xfff4fbff,dark?.35f:.47f,4,13,16};
    if(role==GlassRole::Thumb)return {dark?0xffd7ecff:0xfff5fcff,.29f,.65f,7,7};
#endif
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

#ifdef Q_OS_WIN
// A separable binomial filter on a tiny image avoids block-shaped contours
// in the interior. Retain the original image for the much clearer bevel.
QImage diffuse(QImage source){
    if(source.isNull())return {};
    for(int pass=0;pass<2;++pass){
        QImage result(source.size(),source.format());
        const int step=pass?source.bytesPerLine()/4:1;
        const int last=(pass?source.height():source.width())-1;
        for(int y=0;y<source.height();++y){
            auto *dst=reinterpret_cast<QRgb*>(result.scanLine(y));
            const auto *row=reinterpret_cast<const QRgb*>(source.constScanLine(y));
            for(int x=0;x<source.width();++x){
                const int pos=pass?y:x;
                auto tap=[&](int n){return row[x+std::clamp(n,-pos,last-pos)*step];};
                auto pair=[&](int shift){
                    auto c=[&](int n){return (tap(n)>>shift)&0xff00ff;};
                    return ((c(-2)+4*c(-1)+6*c(0)+4*c(1)+c(2)+0x80008)>>4)&0xff00ff;
                };
                dst[x]=pair(0)|(pair(8)<<8);
            }
        }
        source=std::move(result);
    }
    return source;
}
#endif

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

#ifdef Q_OS_WIN
// The scrolling bar takes three samples per edge pixel. Resolve scanline
// strides once per image and interpolate pairs of premultiplied channels.
struct Sampler {
    const QRgb *base;
    int width,height,stride;
    explicit Sampler(const QImage &image):
        base(reinterpret_cast<const QRgb*>(image.constBits())),width(image.width()),
        height(image.height()),stride(int(image.bytesPerLine()/4)){}
    static inline QRgb mix(QRgb a,QRgb b,unsigned f){
        constexpr unsigned mask=0xff00ff;
        auto blend=[&](unsigned u,unsigned v){
            return (((u&mask)*(256-f)+(v&mask)*f+0x800080)>>8)&mask;
        };
        return blend(a,b)|(blend(a>>8,b>>8)<<8);
    }
    inline QRgb operator()(float x,float y) const{
        x=std::clamp(x,0.f,float(width-1));
        y=std::clamp(y,0.f,float(height-1));
        const int i=int(x),j=int(y);
        const auto *a=base+j*stride+i;
        const auto *b=j+1<height?a+stride:a;
        const int next=i+1<width;
        const unsigned fx=unsigned((x-i)*256),fy=unsigned((y-j)*256);
        return mix(mix(*a,a[next],fx),mix(*b,b[next],fx),fy);
    }
};
#else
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
#endif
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
#ifdef Q_OS_WIN
        if(role==GlassRole::Panel||role==GlassRole::Bar)c=QColor(dark?"#17283b":"#edf7ff");
#endif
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
#ifdef Q_OS_WIN
    const bool panel=role==GlassRole::Panel,bar=role==GlassRole::Bar;
    if(panel||role==GlassRole::Menu)src=diffuse(std::move(src));
    const auto clear=(panel||bar)?behind.convertToFormat(QImage::Format_ARGB32_Premultiplied):QImage();
    const Sampler scattered(src),detail(clear);
    const float u=clear.width()/(w+24),v=clear.height()/(h+24);
#endif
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
#ifdef Q_OS_WIN
        // Along the straight parts of a large bar the normal is constant
        // across a scanline. The underlay has already been low-pass filtered,
        // so reconstruct neighbouring pixels horizontally. Preserve every
        // vertical sample and trace the curved end caps at full resolution.
        const int step=bar&&flatCore&&right-left>512?(pixelX<.8f?4:2):1;
#endif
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
#ifdef Q_OS_WIN
            QRgb bg=scattered.base?scattered((x+12-nx*bend)*sx-.5f,(y+12-ny*bend)*sy-.5f):0;
            if(detail.base&&tilt>.04f){
                // The thin outer lip transmits sharper detail. A small
                // wavelength-dependent offset separates colours at grazing
                // angles only, leaving the text and flat core untouched.
                const float ax=(x+12-nx*bend)*u-.5f,ay=(y+12-ny*bend)*v-.5f;
                const float spread=bend*.034f;
                const auto red=detail(ax+nx*spread*u,ay+ny*spread*v);
                const auto blue=detail(ax-nx*spread*u,ay-ny*spread*v);
                const float k=(panel?.72f:.61f)*tilt*tilt;
                bg=qRgba(channel(qRed(bg)*(1-k)+qRed(red)*k),
                        channel(qGreen(bg)*(1-k)+(qGreen(red)+qGreen(blue))*.5f*k),
                        channel(qBlue(bg)*(1-k)+qBlue(blue)*k),
                        channel(qAlpha(bg)*(1-k)+(qAlpha(red)+qAlpha(blue))*.5f*k));
            }
#else
            QRgb bg=src.isNull()?0:bilinear(src,(x+12-nx*bend)*sx-.5f,(y+12-ny*bend)*sy-.5f);
#endif
            // Soft reflections occupy only the light-facing arcs of the lip.
            const float key=-.56f*nx-.83f*ny,opposite=.74f*nx+.67f*ny;
            const float light=sq(qMax(0.f,key))+.72f*sq(qMax(0.f,opposite));
            const float hotspot=strength/(1+(sq(x-px)+sq(y-py))*.0008f);
#ifdef Q_OS_WIN
            const float band=sq(sq(bounded(1-d/((panel||bar)?2.7f:3.7f))));
            const float rim=1/(1+sq((d-1.25f)*2.8f));
            const float highlight=(.09f+.82f*light+hotspot)*band+
                                  (.02f+.075f*light+hotspot*.25f)*sq(tilt)+hotspot*.26f+
                                  (.035f+.16f*light)*rim*tilt;
            const float shade=.13f*sq(tilt)*(1-light)+.09f*tilt*(1-tilt);
#else
            const float band=sq(sq(bounded(1-d/3.8f)));
            const float highlight=(.08f+.82f*light+hotspot)*band+
                                  (.065f+.12f*light+hotspot*.25f)*sq(tilt)+hotspot*.24f;
            const float shade=.15f*sq(tilt)*(1-light)+.14f*tilt*(1-tilt);
#endif
            const float tint=m.density*(1-(role==GlassRole::Accent?.06f:.26f)*tilt);
            const float alpha=(1-tint)*qAlpha(bg)/255.f+tint;
            const float reflection=bounded(highlight);
            auto lit=[=](int base,int color){
                return channel(((1-tint)*base+tint*color)*(1-shade)*(1-reflection)+255*reflection);
            };
            out[i]=qRgba(lit(qRed(bg),qRed(m.tint)),lit(qGreen(bg),qGreen(m.tint)),
                         lit(qBlue(bg),qBlue(m.tint)),channel(255*(alpha+(1-alpha)*reflection)));
#ifdef Q_OS_WIN
            if(step>1&&!flatRow&&i>=left&&i<right){
                if(i>left&&(i-left)%step==0){
                    for(int k=1;k<step;++k)out[i-step+k]=Sampler::mix(out[i-step],out[i],256*k/step);
                }
                if(i+step<right)i+=step-1;
            }
#endif
        }
    }
    QPainterPath clip;clip.addRoundedRect(rect,r,r);
    p.setClipPath(clip,Qt::IntersectClip);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(rect,lens);
    p.restore();
}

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
#ifdef Q_OS_WIN
    // A click can finish between two frame ticks. Keep a small, visible
    // release impulse even when no intermediate pressed frame was painted.
    if(!on && ms>0 && &track==&compression && track.state()==QAbstractAnimation::Running)
        start=qMax(.52,start.toReal());
#endif
    track.stop();
    const qreal end=on?1.:0.;
    const bool instant=reduceGlassMotion()||!owner->isVisible()||
        !owner->style()->styleHint(QStyle::SH_Widget_Animate);
    track.setStartValue(instant?QVariant(end):start);
    track.setEndValue(end);
    if(instant){track.setCurrentTime(0);owner->update();return;}
    QEasingCurve curve(QEasingCurve::OutCubic);
    if(!on && &track==&compression){
        curve.setType(QEasingCurve::OutBack);
#ifdef Q_OS_WIN
        curve.setOvershoot(1.84);
#else
        curve.setOvershoot(1.22);
#endif
    }
    track.setEasingCurve(curve);
    track.setDuration(ms);track.start();
}
void GlassResponse::setPressed(bool pressed){
    animate(compression,pressed,pressed?86:245);
}
bool GlassResponse::eventFilter(QObject *,QEvent *e){
    switch(e->type()){
#ifdef Q_OS_WIN
    case QEvent::MouseButtonRelease:
        // Qt can clear isDown() without emitting released() if a fast drag
        // ends outside the target with no intermediate mouse-move event.
        if(auto *button=qobject_cast<QAbstractButton*>(owner);button&&button->isDown()&&
           static_cast<QMouseEvent*>(e)->button()==Qt::LeftButton&&
           !owner->rect().contains(static_cast<QMouseEvent*>(e)->position().toPoint()))
            setPressed(false);
        break;
#endif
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
