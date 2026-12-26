// SPDX-License-Identifier: GPL-3.0-only
#include "glass.h"
#include "ui.h"

namespace oe {
namespace {
QColor white(int alpha) { return {255,255,255,alpha}; }
QColor shade(int alpha) { return {5,8,20,alpha}; }

void light(QPainter &p,qreal x,qreal y,qreal rx,qreal ry,QColor color) {
    p.save();
    p.translate(x,y);
    p.scale(rx,ry);
    QRadialGradient radial(0,0,1);
    radial.setColorAt(0,color);
    color.setAlpha(0);
    radial.setColorAt(1,color);
    p.fillRect(QRectF(-1,-1,2,2),radial);
    p.restore();
}

// A folded ribbon of warm and cool light, drawn once at a bounded resolution.
// The darker upper part stays quiet behind the text and the thumbnails.
QImage backdrop(bool dark) {
    QImage image(1120,740,QImage::Format_RGB32);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient base(0,0,1080,680);
    base.setColorAt(0,dark?"#181822":"#ffdfcb");
    base.setColorAt(.46,dark?"#0d101b":"#e1e1fb");
    base.setColorAt(1,dark?"#101828":"#b4d6ff");
    p.fillRect(image.rect(),base);
    light(p,25,-72,480,365,dark?QColor(202,87,27,136):QColor(255,173,98,116));
    light(p,954,0,524,422,dark?QColor(84,112,228,137):QColor(100,155,254,145));
    light(p,604,690,540,540,dark?QColor(88,53,192,205):QColor(173,128,255,165));
    light(p,66,576,490,404,dark?QColor(239,76,30,137):QColor(255,159,71,113));
    light(p,1050,678,484,348,dark?QColor(50,81,153,134):QColor(121,205,248,117));
    QPainterPath arc;
    arc.moveTo(412,-14);
    arc.cubicTo(717,93,873,-64,1140,233);
    arc.lineTo(1140,-14);
    arc.closeSubpath();
    QLinearGradient lightBand(455,-20,1100,104);
    lightBand.setColorAt(0,white(0));
    lightBand.setColorAt(.42,dark?QColor(168,163,255,83):white(180));
    lightBand.setColorAt(.75,dark?QColor(160,197,255,35):white(70));
    lightBand.setColorAt(1,white(0));
    p.fillPath(arc,lightBand);
    p.setPen(QPen(lightBand,1.5));p.drawPath(arc);
    for(int i=0;i<3;++i){
        QPainterPath wave;
        wave.moveTo(-12,262+i*81);
        wave.cubicTo(202,406+i*78,295,731-i*13,563,554+i*39);
        wave.cubicTo(789,421+i*31,879,295+i*83,1132,448+i*122);
        wave.lineTo(1132,752);wave.lineTo(-12,752);wave.closeSubpath();
        QLinearGradient silk(0,0,1040,0);
        silk.setColorAt(0,QColor("#ff8234"));
        silk.setColorAt(.20,QColor("#ff5029"));
        silk.setColorAt(.42,QColor("#dc677a"));
        silk.setColorAt(.61,QColor("#8663f7"));
        silk.setColorAt(1,QColor("#518de8"));
        p.setOpacity((dark?.40:.28)+i*.033);
        p.fillPath(wave,silk);
        p.setOpacity(.25);
        p.setPen(QPen(QBrush(silk),12.));
        p.drawPath(wave);
        p.setOpacity(.58);
        p.setPen(QPen(white(127),1.3));p.drawPath(wave);
    }
    p.setOpacity(1);
    QPainterPath sweep;
    sweep.moveTo(-3,527);sweep.cubicTo(249,714,335,637,551,602);
    sweep.cubicTo(791,563,820,756,1123,545);
    sweep.lineTo(1123,741);sweep.lineTo(-3,741);sweep.closeSubpath();
    QLinearGradient silk(0,580,0,755);
    silk.setColorAt(0,dark?QColor(20,19,39,8):white(145));
    silk.setColorAt(1,dark?QColor(12,16,29,232):white(2));
    p.fillPath(sweep,silk);
    p.setPen(QPen(white(dark?39:145),1.1));p.drawPath(sweep);
    light(p,112,562,314,205,dark?QColor(255,109,19,112):QColor(255,200,87,126));
    light(p,965,486,380,140,dark?QColor(73,121,255,85):QColor(114,179,255,75));
    return image;
}

// A small separable blur keeps the curved highlights smooth, including on
// scaled displays. Work is fixed at 280 x 185, independent of the window.
QImage diffuse(const QImage &source) {
    QImage image=source.scaled(280,185,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    QImage next(image.size(),QImage::Format_RGB32);
    for(int pass=0;pass<2;++pass){
        for(int y=0;y<image.height();++y){
            auto *line=reinterpret_cast<QRgb*>(next.scanLine(y));
            for(int x=0;x<image.width();++x){
                int r=0,g=0,b=0;
                for(int i=-3;i<=3;++i){
                    const int weight=4-qAbs(i);
                    const QRgb sample=image.pixel(qBound(0,x+(pass?0:i),image.width()-1),
                                                  qBound(0,y+(pass?i:0),image.height()-1));
                    r+=weight*qRed(sample);g+=weight*qGreen(sample);b+=weight*qBlue(sample);
                }
                line[x]=qRgb((r+8)/16,(g+8)/16,(b+8)/16);
            }
        }
        image.swap(next);
    }
    return image;
}

void rim(QPainter &p,const QRectF &r,qreal radius,bool dark) {
    QLinearGradient edge(r.topLeft(),r.bottomRight());
    edge.setColorAt(0,white(dark?205:255));
    edge.setColorAt(.26,white(dark?60:186));
    edge.setColorAt(.65,white(dark?38:118));
    edge.setColorAt(1,white(dark?143:255));
    p.setBrush(Qt::NoBrush);p.setPen(QPen(QBrush(edge),1.1));
    p.drawRoundedRect(r,radius,radius);
    QLinearGradient sheen(r.topLeft(),r.bottomLeft());
    sheen.setColorAt(0,white(dark?44:149));
    sheen.setColorAt(.055,white(0));
    sheen.setColorAt(.91,shade(0));sheen.setColorAt(1,shade(dark?22:10));
    p.setPen(QPen(QBrush(sheen),1.4));p.drawRoundedRect(r.adjusted(1,1,-1,-1),radius-1,radius-1);
}
constexpr qreal paneRadius=23;
constexpr int glintSize=145;
QRect reflectionArea(QPointF at) {
    return QRect(at.toPoint()-QPoint(glintSize,glintSize),QSize(glintSize*2+1,glintSize*2+1));
}
} // namespace

#ifndef Q_OS_MACOS
bool reduceGlassMotion() { return false; }
#endif

GlassCanvas::GlassCanvas(QWidget *parent):QWidget(parent) {
#ifdef Q_OS_MACOS
    prepareGlass();
#endif
}
void GlassCanvas::frost(QWidget *pane) {
    panes.append(pane);
    pane->setAttribute(Qt::WA_Hover);
    pane->installEventFilter(this);
}
bool GlassCanvas::eventFilter(QObject *object,QEvent *event) {
    auto *pane=static_cast<QWidget *>(object);
    switch(event->type()){
    case QEvent::Resize: case QEvent::Move: case QEvent::Hide: case QEvent::Show:
        cache={};update();break;
    case QEvent::HoverEnter: case QEvent::HoverMove:
        if(opaque||reduceGlassMotion())break;
        if(hovered)update(reflectionArea(pointer));
        hovered=pane;
        pointer=static_cast<QHoverEvent*>(event)->position()+pane->pos();
        update(reflectionArea(pointer));
        break;
    case QEvent::HoverLeave:
        if(hovered==pane){
            hovered.clear();
            update(reflectionArea(pointer));
        }
        break;
    default:break;
    }
    return QWidget::eventFilter(object,event);
}

QPixmap GlassCanvas::render(bool native) const {
    const bool dark=wasDark;
    const auto frost=native||opaque?QImage():diffuse(art);
    // Cap the extra backing store on large, high-DPI displays.
    const auto dpr=qMin(devicePixelRatioF(),qSqrt(2500000./qMax(1.,qreal(width())*height())));
    QPixmap buffer((size()*dpr).expandedTo(QSize(1,1)));
    buffer.setDevicePixelRatio(dpr);
    buffer.fill(Qt::transparent);
    QPainter p(&buffer);
    p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
    const QRectF entire(rect());
    if(!native)p.drawImage(entire,art);
    for(const auto &pane:panes){
        if(!pane||pane->isHidden())continue;
        const QRectF surface=QRectF(pane->geometry()).adjusted(.65,.65,-.65,-.65);
        constexpr qreal radius=paneRadius-.65;
        QPainterPath mask;mask.addRoundedRect(surface,radius,radius);
        p.save();
        p.setPen(Qt::NoPen);
        if(native){
            QPainterPath outside;outside.addRect(entire);outside.addPath(mask);
            p.setClipPath(outside);
        }
        p.setBrush(shade(dark?(native?4:7):3));
        for(int i=10;i>=1;--i)
            p.drawRoundedRect(surface.adjusted(-i,4-i,i,4+i),radius+i,radius+i);
        if(!native){
            if(opaque){
                p.fillPath(mask,QColor(dark?"#212431":"#fafaff"));
                p.restore();
                rim(p,surface,radius,dark);
                continue;
            }
            // Increase the displacement towards the curved lip, centred on
            // each pane so neighbouring edges bend the same ribbon oppositely.
            for(qreal inset:{0.,2.,5.}){
                const qreal magnify=1.+(7.-inset)*.019;
                const QPointF offset=surface.center()*(1.-magnify);
                QPainterPath inside;
                inside.addRoundedRect(surface.adjusted(inset,inset,-inset,-inset),radius-inset,radius-inset);
                p.setClipPath(inside);
                p.drawImage(QRectF(offset,entire.size()*magnify),inset==0.?art:frost);
            }
        }
        p.setClipPath(mask);
        QLinearGradient body(surface.topLeft(),surface.bottomLeft());
        const bool wide=pane->objectName()=="queue";
        body.setColorAt(0,dark?QColor(27,28,47,native?(wide?40:86):96):white(native?18:87));
        body.setColorAt(.55,dark?QColor(15,18,35,native?(wide?69:114):119):white(native?37:100));
        body.setColorAt(1,dark?QColor(13,13,32,wide?76:147):white(wide?28:94));
        p.fillPath(mask,body);
        light(p,surface.left()+30,surface.top()-25,275,150,white(dark?22:94));
        QLinearGradient bounce(surface.bottomLeft(),surface.bottomLeft()-QPointF(0,13));
        bounce.setColorAt(0,white(dark?47:156));bounce.setColorAt(.3,white(dark?9:35));
        bounce.setColorAt(1,white(0));
        p.fillPath(mask,bounce);
        p.restore();
        rim(p,surface,radius,dark);
    }
    return buffer;
}
void GlassCanvas::paintEvent(QPaintEvent *) {
    const bool themeChanged=art.isNull()||wasDark!=darkMode();
    if(themeChanged){
        wasDark=darkMode();
        art=backdrop(wasDark);
        art.setColorSpace(QColorSpace::SRgb);
    }
    if(cache.isNull()||themeChanged||screenScale!=devicePixelRatioF()||cachedSize!=size()){
        screenScale=devicePixelRatioF();
        cachedSize=size();
#ifdef Q_OS_MACOS
        nativeActive=syncGlass(paneRadius);
#endif
        cache=render(nativeActive);
    }
    // A QWidget render target (e.g. a regression screenshot) has no NSView.
    const auto *target=redirected(nullptr);
    const bool snapshot=nativeActive&&target&&target->devType()==QInternal::Pixmap;
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    if(nativeActive&&!snapshot)p.setCompositionMode(QPainter::CompositionMode_Source);
    p.drawPixmap(rect(),snapshot?render(false):cache);
    if(!hovered)return;
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setRenderHint(QPainter::Antialiasing);
    QRadialGradient glint(pointer,glintSize);
    glint.setColorAt(0,white(wasDark?25:66));
    glint.setColorAt(1,white(0));
    p.setBrush(glint);
    glint.setColorAt(0,white(235));
    p.setPen(QPen(QBrush(glint),2.2));
    p.drawRoundedRect(QRectF(hovered->geometry()).adjusted(1.2,1.2,-1.2,-1.2),paneRadius-1.2,paneRadius-1.2);
}

void drawLens(QPainter &p,const QRectF &r,qreal radius,bool amber) {
    const bool dark=darkMode();
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(shade(dark?58:16));
    p.drawRoundedRect(r.translated(0,1.5),radius,radius);
    QLinearGradient g(r.topLeft(),r.bottomLeft());
    if(amber){
        g.setColorAt(0,QColor("#ffca88"));g.setColorAt(.27,QColor("#ff9f47"));
        g.setColorAt(.72,QColor("#ff7720"));g.setColorAt(1,QColor("#ffa958"));
    } else {
        g.setColorAt(0,white(dark?84:251));g.setColorAt(.54,white(dark?30:147));g.setColorAt(1,white(dark?58:228));
    }
    p.setBrush(g);p.drawRoundedRect(r,radius,radius);
    rim(p,r,radius,dark);
    p.restore();
}

Segments::Segments(bool icons):group(new QButtonGroup(this)),compact(icons) {
    setObjectName(icons?"appearance":"segments");
    auto *row=new QHBoxLayout(this);
    row->setContentsMargins(3,3,3,3);row->setSpacing(0);
    motion.setDuration(225);
    QEasingCurve spring(QEasingCurve::OutBack);
    spring.setOvershoot(.47);
    motion.setEasingCurve(spring);
    connect(&motion,&QVariantAnimation::valueChanged,this,[this](const QVariant &v){
        current=v.toRectF();update();
    });
}
void Segments::add(QPushButton *item,int id) {
    item->setCheckable(true);
    group->addButton(item,id);
    static_cast<QHBoxLayout*>(layout())->addWidget(item,1);
    connect(item,&QPushButton::toggled,this,[this,item](bool selected){
        if(!selected)return;
        motion.stop();
        if(isVisible()&&!current.isEmpty()&&!reduceGlassMotion()&&style()->styleHint(QStyle::SH_Widget_Animate)){
            motion.setStartValue(current);motion.setEndValue(QRectF(item->geometry()));
            motion.start();
        }
        update();
    });
}
void Segments::paintEvent(QPaintEvent *) {
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
    const qreal radius=height()/2.;
    p.setPen(QPen(white(darkMode()?22:160),1));
    p.setBrush(shade(darkMode()?98:18));
    p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),radius,radius);
    auto *checked=group->checkedButton();
    if(!checked)return;
    if(motion.state()!=QAbstractAnimation::Running)current=checked->geometry();
    drawLens(p,current.adjusted(.5,.5,-.5,-.5),radius-3.5,compact);
}

namespace {
// The empty state is a small, resolution-independent stack of film and glass.
class FilmArt final : public QWidget {
public:
    FilmArt() {setFixedSize(302,174);}
    void paintEvent(QPaintEvent *) override {
        const bool dark=darkMode();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(151,86);
        light(p,4,-3,148,83,QColor(255,116,28,dark?100:85));
        light(p,0,65,104,13,QColor(48,14,21,dark?122:44));
        auto layer=[&](int x,int y,qreal angle,QColor a,QColor b){
            p.save();
            p.translate(x,y);p.rotate(angle);
            QRectF r(-73,-46,146,92);
            QLinearGradient fill(r.topLeft(),r.bottomRight());
            fill.setColorAt(0,a);fill.setColorAt(1,b);
            p.setBrush(fill);p.setPen(Qt::NoPen);p.drawRoundedRect(r,17,17);
            rim(p,r,17,dark);
            p.setBrush(white(167));p.setPen(Qt::NoPen);
            for(int i=-5;i<=5;++i)p.drawRoundedRect(QRectF(11*i-3,-39,6,4),1.3,1.3);
            p.restore();
        };
        layer(-18,-7,-17,QColor("#ffbb61"),QColor("#f5521b"));
        layer(20,-5,14,QColor("#ffd490"),QColor("#ff621e"));
        p.translate(0,9);
        const QRectF frame(-81,-48,162,100);
        p.setPen(Qt::NoPen);
        for(int i=10;i>0;--i){
            p.setBrush(QColor(103,40,12,7));
            p.drawRoundedRect(frame.adjusted(-i*.6,2-i*.4,i*.6,2+i*.7),21+i*.6,21+i*.6);
        }
        QPainterPath film;film.addRoundedRect(frame,21,21);
        p.save();p.setClipPath(film);
        QLinearGradient orange(-75,-52,29,68);
        orange.setColorAt(0,QColor(255,216,133,221));orange.setColorAt(.36,QColor(255,157,48,232));
        orange.setColorAt(.8,QColor("#ff6917"));orange.setColorAt(1,QColor("#eb3811"));
        p.fillPath(film,orange);
        QPainterPath wave;
        wave.moveTo(-89,-16);wave.cubicTo(-35,-22,-19,53,89,-18);
        wave.lineTo(89,69);wave.lineTo(-89,69);wave.closeSubpath();
        QLinearGradient reflected(-48,-12,11,57);
        reflected.setColorAt(0,QColor("#ff8f18"));reflected.setColorAt(.78,QColor("#f8450f"));
        reflected.setColorAt(1,QColor("#ff9552"));
        p.fillPath(wave,reflected);
        light(p,76,32,86,81,QColor(255,187,34,225));
        light(p,-67,-45,105,65,white(109));
        p.restore();
        rim(p,frame,21,false);
        p.setPen(QPen(white(122),1.6));p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(frame.adjusted(3,3,-3,-3),18,18);
        QPainterPath play;
        play.moveTo(-14,-16);play.quadTo(-14,-26,-5,-21);play.lineTo(23,-4);
        play.quadTo(31,1,23,6);play.lineTo(-5,23);play.quadTo(-14,28,-14,18);play.closeSubpath();
        for(int i=6;i>0;--i)p.fillPath(play.translated(0,i),QColor(124,35,3,16));
        QLinearGradient face(-5,-21,9,21);
        face.setColorAt(0,white(255));face.setColorAt(.67,white(201));face.setColorAt(1,white(244));
        p.fillPath(play,face);p.setPen(QPen(Qt::white,1.3));p.drawPath(play);
    }
};
} // namespace
QWidget *welcomeArt(){return new FilmArt;}
} // namespace oe
