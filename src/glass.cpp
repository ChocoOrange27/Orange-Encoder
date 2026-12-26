// SPDX-License-Identifier: GPL-3.0-only
#include "glass.h"
#include "ui.h"

namespace oe {
namespace {
#ifdef Q_OS_WIN
constexpr int glintSize=196;
#else
constexpr int glintSize=140;
#endif
QRect reflectionArea(QPointF at) {
    return QRect(at.toPoint()-QPoint(glintSize,glintSize),QSize(glintSize*2+1,glintSize*2+1));
}
void shadow(QPainter &p,const QRectF &surface,qreal radius,bool dark) {
    p.save();
    QPainterPath outside;outside.addRect(surface.adjusted(-12,-12,12,16));
    outside.addRoundedRect(surface,radius,radius);
    p.setClipPath(outside,Qt::IntersectClip);
    p.setPen(Qt::NoPen);
    for(int i=10;i>=1;--i){
        p.setBrush(QColor(6,17,30,(dark?9:6)*(11-i)/10));
        p.drawRoundedRect(surface.adjusted(-i,3-i,i,3+i),radius+i,radius+i);
    }
    p.restore();
}
// Only soften an edge if the queue continues beyond it. Two narrow strips
// avoid an offscreen copy of the whole scrolling list on every wheel event.
class QueueEdge final : public QWidget {
public:
    QueueEdge(QScrollArea *area,bool atBottom):QWidget(area->viewport()),bottom(atBottom){
        setAttribute(Qt::WA_TransparentForMouseEvents);
        parentWidget()->installEventFilter(this);
        auto *scroll=area->verticalScrollBar();
        auto refresh=[this,scroll]{
            setVisible(bottom?scroll->value()<scroll->maximum():scroll->value()>scroll->minimum());
        };
        connect(scroll,&QScrollBar::rangeChanged,this,refresh);
        connect(scroll,&QScrollBar::valueChanged,this,refresh);
        position();refresh();
    }
private:
    bool bottom;
    void position(){
        const int h=bottom?22:14;
        setGeometry(0,bottom?parentWidget()->height()-h:0,parentWidget()->width(),h);
    }
    bool eventFilter(QObject *,QEvent *e) override {
        if(e->type()==QEvent::Resize)position();
        return false;
    }
    void paintEvent(QPaintEvent *) override {
        const auto scene=GlassCanvas::sample(this,rect());
        if(scene.isNull()||reduceTransparency())return;
        QImage strip(size()*qMin(2.,devicePixelRatioF()),QImage::Format_ARGB32_Premultiplied);
        strip.fill(Qt::transparent);
        QPainter edge(&strip);
        edge.scale(qreal(strip.width())/width(),qreal(strip.height())/height());
        edge.setRenderHint(QPainter::SmoothPixmapTransform);
        edge.drawImage(rect().adjusted(-12,-12,12,12),scene);
        edge.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        QLinearGradient fade(0,bottom?0:height(),0,bottom?height():0);
        fade.setColorAt(0,Qt::transparent);fade.setColorAt(.5,QColor(0,0,0,52));
        fade.setColorAt(1,Qt::black);edge.fillRect(rect(),fade);edge.end();
        QPainter(this).drawImage(rect(),strip);
    }
};
} // namespace

#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)
bool reduceGlassMotion(){return false;}
bool reduceTransparency(){return false;}
#endif

GlassCanvas::GlassCanvas(QWidget *parent):QWidget(parent) {
#ifdef Q_OS_MACOS
    prepareGlass();
#elif defined(Q_OS_WIN)
    prepareWindowsGlass();
#endif
    glint.setEasingCurve(QEasingCurve::OutCubic);
    connect(&glint,&QVariantAnimation::valueChanged,this,[this]{update(reflectionArea(pointer));});
}
void GlassCanvas::addSurface(QWidget *pane,GlassRole role){
    surfaces.append(Surface{pane,role});
    if(role==GlassRole::Bar)bar=pane;
    pane->setAttribute(Qt::WA_Hover);
    pane->installEventFilter(this);
}
void GlassCanvas::followQueue(QScrollArea *area){
    queue=area;
    new QueueEdge(area,false);
    new QueueEdge(area,true);
    auto *scroll=area->verticalScrollBar();
    connect(scroll,&QScrollBar::valueChanged,this,&GlassCanvas::scheduleSpill);
    connect(scroll,&QScrollBar::rangeChanged,this,&GlassCanvas::scheduleSpill);
}
void GlassCanvas::scheduleSpill(){
    if(spillPending)return;
    spillPending=true;
    QTimer::singleShot(0,this,&GlassCanvas::refreshSpill);
}
void GlassCanvas::refreshSpill(){
    spillPending=false;
    if(!queue||!bar||!queue->widget())return;
    // Continue the clipped queue into the colour layer *under* the bar.
    // Only render the narrow strip crossing it, at half resolution, then
    // scatter the colours enough that no filename competes with the controls.
    auto *rows=queue->widget();
    const QRect area(rows->mapFrom(this,bar->pos()),bar->size());
    auto source=area.intersected(rows->rect());
    if(opaque||!queue->isVisible()||source.isEmpty()){
        if(spill.isNull())return;
        spill={};
    }else{
        QImage strip(bar->size()/2,QImage::Format_ARGB32_Premultiplied);
        strip.fill(Qt::transparent);
        QPainter paint(&strip);
        paint.scale(.5,.5);
        rows->render(&paint,source.topLeft()-area.topLeft(),source,QWidget::DrawChildren);
        paint.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        QLinearGradient fade(0,0,0,bar->height());
        fade.setColorAt(0,QColor(0,0,0,152));
        fade.setColorAt(1,Qt::transparent);
        paint.fillRect(bar->rect(),fade);
        paint.end();
        spill=strip.scaled(bar->size()/7,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    }
#ifdef Q_OS_MACOS
    if(nativeActive)syncSpill();
#elif defined(Q_OS_WIN)
    renderBar();
#endif
    update(bar->geometry());
}
bool GlassCanvas::eventFilter(QObject *object,QEvent *event) {
    auto *pane=static_cast<QWidget *>(object);
    switch(event->type()){
    case QEvent::Resize: case QEvent::Move: case QEvent::Hide: case QEvent::Show:
        cache={};update();break;
    case QEvent::HoverEnter: case QEvent::HoverMove:
        if(opaque||reduceGlassMotion())break;
        if(hovered)update(reflectionArea(pointer));
        if(hovered!=pane||event->type()==QEvent::HoverEnter){
            glint.stop();
            glint.setStartValue(hovered==pane?glint.currentValue().toReal():0.);
            glint.setEndValue(1.);glint.setDuration(140);glint.start();
        }
        hovered=pane;
        pointer=static_cast<QHoverEvent*>(event)->position()+pane->pos();
        update(reflectionArea(pointer));
        break;
    case QEvent::HoverLeave:
        if(hovered==pane){
            glint.stop();glint.setStartValue(glint.currentValue());
            glint.setEndValue(0.);glint.setDuration(210);glint.start();
        }
        break;
    default:break;
    }
    return QWidget::eventFilter(object,event);
}

// Read in artwork coordinates, never from the desktop or a previous frame.
// This keeps a moving lens registered to the same point in the scene.
QImage GlassCanvas::sample(const QWidget *widget,const QRectF &rect){
    auto *canvas=widget;
    while(canvas&&!dynamic_cast<const GlassCanvas*>(canvas))canvas=canvas->parentWidget();
    if(!canvas)return {};
    const auto &scene=static_cast<const GlassCanvas*>(canvas)->art;
    if(scene.isNull()||canvas->size().isEmpty())return {};
    auto area=rect.adjusted(-12,-12,12,12).translated(widget->mapTo(canvas,QPoint()));
    const auto sx=qreal(scene.width())/canvas->width(),sy=qreal(scene.height())/canvas->height();
    return scene.copy(QRectF(area.x()*sx,area.y()*sy,area.width()*sx,area.height()*sy).toRect());
}

#ifdef Q_OS_WIN
// The footer is a separate lens. A scroll changes its incident light, never
// the static landscape or inspector. Refract the thumbnail colours together
// with the scene, below the specular layer and the controls.
void GlassCanvas::renderBar(){
    if(!bar||bar->size().isEmpty()||art.isNull())return;
    const qreal scale=qMin(2.,devicePixelRatioF());
    auto scene=opaque?QImage():sample(this,bar->geometry());
    if(!scene.isNull()&&!spill.isNull()){
        QPainter behind(&scene);
        behind.setRenderHint(QPainter::SmoothPixmapTransform);
        behind.scale(qreal(scene.width())/(bar->width()+24),qreal(scene.height())/(bar->height()+24));
        behind.drawImage(QRectF(12,12,bar->width(),bar->height()),spill);
    }
    barLens=QImage(bar->size()*scale,QImage::Format_ARGB32_Premultiplied);
    barLens.setDevicePixelRatio(scale);
    barLens.fill(Qt::transparent);
    QPainter lens(&barLens);
    paintGlass(lens,bar->rect(),bar->height()*.5,GlassRole::Bar,scene);
}

QImage GlassCanvas::underControl(const QWidget *widget,const QRectF &rect){
    if(reduceTransparency())return {};
    auto *ancestor=widget;
    while(ancestor&&!dynamic_cast<const GlassCanvas*>(ancestor))ancestor=ancestor->parentWidget();
    const auto *canvas=static_cast<const GlassCanvas*>(ancestor);
    if(!canvas||canvas->cache.isNull())return {};
    const auto area=rect.adjusted(-12,-12,12,12).translated(widget->mapTo(canvas,QPoint()));
    const auto scale=qMin(2.,widget->devicePixelRatioF());
    QImage result((area.size()*scale).toSize(),QImage::Format_ARGB32_Premultiplied);
    result.fill(Qt::transparent);
    QPainter p(&result);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.scale(result.width()/area.width(),result.height()/area.height());
    p.translate(-area.topLeft());
    p.drawPixmap(canvas->rect(),canvas->cache);
    if(canvas->bar&&canvas->bar->geometry().intersects(area.toAlignedRect()))
        p.drawImage(canvas->bar->geometry(),canvas->barLens);
    return result;
}
#endif

QPixmap GlassCanvas::render(bool native) const {
    const auto dpr=qMin(devicePixelRatioF(),qSqrt(2500000./qMax(1.,qreal(width())*height())));
    QPixmap buffer((size()*dpr).expandedTo(QSize(1,1)));
    buffer.setDevicePixelRatio(dpr);buffer.fill(Qt::transparent);
    QPainter p(&buffer);
    p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
    if(!native)p.drawImage(rect(),art);
    for(const auto &s:surfaces){
        if(!s.pane||s.pane->isHidden())continue;
        const QRectF bounds(s.pane->geometry());
        if(!native){
            shadow(p,bounds,s.radius(),wasDark);
#ifdef Q_OS_WIN
            if(s.role==GlassRole::Bar)continue;
#endif
            paintGlass(p,bounds,s.radius(),s.role,opaque?QImage():sample(this,bounds));
        }else if(s.role==GlassRole::Bar){
            // Clear glass leaves the underlying colours intact. A small
            // exposure correction keeps the output path readable over water.
            p.setPen(Qt::NoPen);
            p.setBrush(wasDark?QColor(5,22,37,76):QColor(245,251,255,92));
            p.drawRoundedRect(bounds,s.radius(),s.radius());
        }else{
            // The inspector receives a short reflection from each side.
            // Let the system draw the remaining silhouette and shadow.
            p.setBrush(Qt::NoBrush);
            for(auto corner:{bounds.topLeft(),bounds.bottomRight()}){
                QRadialGradient shine(corner,110);
                shine.setColorAt(0,QColor(233,248,255,wasDark?108:156));
                shine.setColorAt(1,QColor(233,248,255,0));
                p.setPen(QPen(QBrush(shine),1.1));
                p.drawRoundedRect(bounds.adjusted(.6,.6,-.6,-.6),s.radius()-.6,s.radius()-.6);
            }
        }
    }
    return buffer;
}
void GlassCanvas::paintEvent(QPaintEvent *) {
    const bool themeChanged=art.isNull()||wasDark!=darkMode();
    if(themeChanged){
#ifdef Q_OS_WIN
        if(!cache.isNull()&&!reduceGlassMotion()&&!opaque&&cachedSize==size()){
            previous=cache;
            appearance.stop();
            appearance.start();
        }
#endif
        wasDark=darkMode();
        art=landscape(wasDark);
    }
    if(cache.isNull()||themeChanged||screenScale!=devicePixelRatioF()||cachedSize!=size()){
        screenScale=devicePixelRatioF();
        cachedSize=size();
#ifdef Q_OS_MACOS
        nativeActive=syncGlass();
#elif defined(Q_OS_WIN)
        renderBar();
#endif
        cache=render(nativeActive);
        scheduleSpill();
    }
    const auto *target=redirected(nullptr);
    const bool snapshot=nativeActive&&target&&target->devType()==QInternal::Pixmap;
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    if(nativeActive&&!snapshot)p.setCompositionMode(QPainter::CompositionMode_Source);
    p.drawPixmap(rect(),snapshot?render(false):cache);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
#ifdef Q_OS_WIN
    if(!previous.isNull()){
        p.setOpacity(appearance.currentValue().toReal());
        p.drawPixmap(rect(),previous);
        p.setOpacity(1.);
    }
    if(bar&&!barLens.isNull())p.drawImage(bar->geometry(),barLens);
#else
    if((!nativeActive||snapshot)&&!spill.isNull()&&bar&&!opaque){
        p.save();
        QPainterPath mask;mask.addRoundedRect(bar->geometry(),bar->height()*.5,bar->height()*.5);
        p.setClipPath(mask,Qt::IntersectClip);
        p.setOpacity(.58);p.drawImage(bar->geometry(),spill);
        p.restore();
    }
#endif
    if(!hovered||!hovered->isVisible()||glint.currentValue().toReal()<=0)return;
    p.setRenderHint(QPainter::Antialiasing);
    p.setOpacity(glint.currentValue().toReal());
    QRadialGradient light(pointer,glintSize);
    light.setColorAt(0,QColor(245,252,255,wasDark?15:33));
    light.setColorAt(1,QColor(245,252,255,0));
    p.setBrush(light);
    light.setColorAt(0,QColor(245,252,255,145));
    p.setPen(QPen(QBrush(light),1.25));
    for(const auto &s:surfaces){
        if(s.pane==hovered){
            p.drawRoundedRect(QRectF(hovered->geometry()).adjusted(.8,.8,-.8,-.8),s.radius()-.8,s.radius()-.8);
#ifdef Q_OS_WIN
            // Follow the point of incidence around the inner lip. The short
            // white reflection and broader coloured band move together.
            const auto g=QRectF(hovered->geometry());
            const auto r=s.radius();
            const QPointF centre(qBound(g.left()+r,pointer.x(),g.right()-r),
                                 qBound(g.top()+r,pointer.y(),g.bottom()-r));
            const auto delta=pointer-centre;
            const auto length=qMax(.001,qHypot(delta.x(),delta.y()));
            const QPointF hit=centre+delta*(r/length);
            QRadialGradient sheen(hit,86);
            sheen.setColorAt(0,QColor(255,255,255,187));
            sheen.setColorAt(.4,QColor(199,233,255,67));
            sheen.setColorAt(1,Qt::transparent);
            p.setPen(QPen(QBrush(sheen),1.3));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(g.adjusted(1.,1.,-1.,-1.),r-1,r-1);
            sheen.setColorAt(0,QColor(186,229,255,31));
            sheen.setColorAt(.4,QColor(187,226,255,15));
            p.setPen(QPen(QBrush(sheen),3.4));
            p.drawRoundedRect(g.adjusted(3,3,-3,-3),r-3,r-3);
#endif
            break;
        }
    }
}

Segments::Segments(bool icons):group(new QButtonGroup(this)),compact(icons) {
    setObjectName(icons?"appearance":"segments");
    auto *row=new QHBoxLayout(this);
    row->setContentsMargins(3,3,3,3);row->setSpacing(0);
    motion.setDuration(265);
    QEasingCurve spring(QEasingCurve::OutBack);spring.setOvershoot(.4);
    motion.setEasingCurve(spring);
    connect(&motion,&QVariantAnimation::valueChanged,this,[this](const QVariant &v){
        current=v.toRectF();update();
    });
}
void Segments::add(QPushButton *item,int id) {
    item->setCheckable(true);
    group->addButton(item,id);
    static_cast<QHBoxLayout*>(layout())->addWidget(item,1);
    connect(item,&QPushButton::pressed,this,[this]{response.setPressed(true);});
    connect(item,&QPushButton::released,this,[this]{response.setPressed(false);});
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
    p.setPen(Qt::NoPen);
    p.setBrush(darkMode()?QColor(3,13,26,95):QColor(36,60,91,29));
    p.drawRoundedRect(QRectF(rect()),radius,radius);
    auto *checked=group->checkedButton();
    if(!checked)return;
    const bool moving=motion.state()==QAbstractAnimation::Running;
    if(!moving)current=checked->geometry();
    // Stretch along the direction of travel and recover as the lens settles.
    qreal stretch=moving?qSin(3.141592653589793*motion.currentTime()/motion.duration())*(compact?3.:7.):0.;
    const auto squash=response.press()*1.35;
    QRectF lens=current.adjusted(-stretch+squash,squash,stretch-squash,-squash);
    lens.moveLeft(qBound(1.,lens.left(),qMax(1.,width()-lens.width()-1)));
    QImage behind;
#ifdef Q_OS_WIN
    behind=GlassCanvas::underControl(this,lens);
    if(!behind.isNull()){
        QPainter track(&behind);
        track.setRenderHint(QPainter::Antialiasing);
        track.scale(behind.width()/(lens.width()+24),behind.height()/(lens.height()+24));
        track.translate(12-lens.x(),12-lens.y());
        track.setBrush(p.brush());track.setPen(Qt::NoPen);
        track.drawRoundedRect(QRectF(rect()),radius,radius);
    }
#endif
    paintGlass(p,lens,lens.height()*.5,compact?GlassRole::Accent:GlassRole::Selection,
               behind,response.focus(),response.hover(),response.press());
}

namespace {
// The play disc is a lens over two offset film frames. Sample the *same*
// stack for the disc so the frames bend where they cross its edge.
class FilmArt final : public QWidget {
public:
    FilmArt(){setFixedSize(200,133);}
    void paintEvent(QPaintEvent *) override {
        const qreal dpr=devicePixelRatioF();
        QImage stack(size()*dpr,QImage::Format_ARGB32_Premultiplied);
        stack.setDevicePixelRatio(dpr);stack.fill(Qt::transparent);
        QPainter p(&stack);p.setRenderHint(QPainter::Antialiasing);
        p.translate(100,67);
        auto frame=[&](int x,int y,qreal angle,QColor start,QColor end){
            p.save();p.translate(x,y);p.rotate(angle);
            QLinearGradient film(-50,-38,29,44);
            film.setColorAt(0,start);film.setColorAt(1,end);
            p.setBrush(film);p.setPen(Qt::NoPen);
            p.drawRoundedRect(QRectF(-50,-36,100,72),15,15);
            p.setBrush(QColor(255,250,228,171));
            for(int j=-3;j<=3;++j)p.drawRoundedRect(QRectF(j*11-2.5,-30,5,3.5),1,1);
            p.restore();
        };
        frame(-14,-5,-14,QColor("#ffde99"),QColor("#f08728"));
        frame(14,-3,12,QColor("#ffb556"),QColor("#e34711"));
        p.end();
        QPainter face(this);face.setRenderHint(QPainter::Antialiasing);
        face.drawImage(QPointF(),stack);
        QRectF disc(60,36,80,80);
        shadow(face,disc,40,darkMode());
        auto behind=GlassCanvas::sample(this,disc);
        if(!behind.isNull()){
            QPainter scene(&behind);
            scene.drawImage(QRectF(behind.rect()),stack,QRectF(48*dpr,24*dpr,104*dpr,104*dpr));
        }
        paintGlass(face,disc,40,GlassRole::Capsule,behind);
        QPainterPath play;
        play.moveTo(91,59);play.quadTo(88,58,88,63);play.lineTo(88,89);
        play.quadTo(88,94,93,92);play.lineTo(116,79);
        play.quadTo(121,76,116,73);play.lineTo(91,59);play.closeSubpath();
        face.fillPath(play.translated(0,1),QColor(110,42,4,65));
        face.fillPath(play,reduceTransparency()&&!darkMode()?QColor("#b44508"):QColor(Qt::white));
    }
};
} // namespace
QWidget *welcomeArt(){return new FilmArt;}
} // namespace oe
