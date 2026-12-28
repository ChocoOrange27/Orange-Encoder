// SPDX-License-Identifier: GPL-3.0-only
#include "fluent.h"
#include "glass.h"
#include "ui.h"
#include "mainwindow.h"

namespace oe::fluent {
// Composite two cached appearances. Redrawing the entire queue and the
// high-DPI landscape every animation tick is expensive on a maximized window.
class Canvas::ThemeFade final : public QWidget {
public:
    explicit ThemeFade(QWidget *parent):QWidget(parent){
        setObjectName("themeFade");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setFocusPolicy(Qt::NoFocus);
        hide();
        transition.setDuration(180);
        transition.setEasingCurve(QEasingCurve::InOutSine);
        transition.setStartValue(1.);
        transition.setEndValue(0.);
        connect(&transition,&QVariantAnimation::valueChanged,this,[this]{update();});
        connect(&transition,&QVariantAnimation::finished,this,[this]{clear();});
        prepare.setSingleShot(true);
        connect(&prepare,&QTimer::timeout,this,[this]{
            // Wait until the style change has finished, then take one clean
            // render without this layer. No intermediate frame is presented.
            hide();
            next=parentWidget()->grab();
            if(previous.isNull()||next.size()!=previous.size()){clear();return;}
            show();
            transition.start();
        });
        parent->installEventFilter(this);
    }
    void start(){
        if(reduceGlassMotion()||highContrast()||!parentWidget()->isVisible()){
            clear();
            return;
        }
        // A second click must start at the presently visible blend.
        auto frame=parentWidget()->grab();
        transition.stop();
        next={};
        previous=std::move(frame);
        setGeometry(parentWidget()->rect());
        // Keep the live theme toggle and the native caption outside the fade.
        if(auto *header=parentWidget()->findChild<QWidget*>("header")){
            QRegion area(rect());
            if(auto *toggle=header->findChild<QWidget*>("theme"))
                area-=QRect(toggle->mapTo(parentWidget(),QPoint()),toggle->size());
            const auto reserved=header->layout()->contentsMargins().right();
            area-=QRect(width()-reserved,0,reserved,header->height());
            setMask(area);
        }
        raise();
        show();
        prepare.start(0);
    }
private:
    QVariantAnimation transition;
    QTimer prepare;
    QPixmap previous,next;
    void clear(){
        prepare.stop();
        transition.stop();
        hide();
        previous={};
        next={};
    }
    bool eventFilter(QObject *,QEvent *event) override{
        if(!previous.isNull()&&(event->type()==QEvent::Resize||event->type()==QEvent::Hide
#if QT_VERSION >= QT_VERSION_CHECK(6,6,0)
                                ||event->type()==QEvent::DevicePixelRatioChange
#endif
                                ))clear();
        return false;
    }
    void paintEvent(QPaintEvent *) override{
        QPainter painter(this);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        if(!next.isNull()){
            painter.drawPixmap(0,0,next);
            painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
            painter.setOpacity(transition.currentValue().toReal());
        }
        painter.drawPixmap(0,0,previous);
    }
};

void beginThemeTransition(){
    for(auto *w:QApplication::topLevelWidgets()){
        if(auto *main=qobject_cast<MainWindow*>(w);main&&main->centralWidget()&&main->isVisible()&&!main->isMinimized()){
            auto *canvas=static_cast<Canvas*>(main->centralWidget());
            canvas->transitionTheme();
        }
    }
}

Canvas::Canvas(QWidget *parent):QWidget(parent){
    prepareFrame(this);
    fade.setDuration(180);
    fade.setEasingCurve(QEasingCurve::OutCubic);
    connect(&fade,&QVariantAnimation::valueChanged,this,[this](const QVariant &v){
        artOpacity=v.toReal();
        if(queue)update(queue->geometry());
    });
}
void Canvas::transitionTheme(){
    if(!overlay)overlay=new ThemeFade(this);
    overlay->start();
}
void Canvas::bind(QWidget *queuePane,QWidget *settingsPane,QWidget *footer,QStackedWidget *contents){
    queue=queuePane;
    drop=contents->widget(0);
    drop->installEventFilter(this);
    settings=settingsPane;
    bar=footer;
    for(auto *w:{queuePane,settingsPane,footer})w->installEventFilter(this);
    connect(contents,&QStackedWidget::currentChanged,this,&Canvas::changePage);
    changePage(contents->currentIndex());
}
bool Canvas::eventFilter(QObject *object,QEvent *event){
    switch(event->type()){
    case QEvent::DynamicPropertyChange:
    case QEvent::Move:case QEvent::Resize:case QEvent::Hide:case QEvent::Show:
        update();break;
    default:break;
    }
    return QWidget::eventFilter(object,event);
}
void Canvas::setBackdrop(bool enabled){
    mica=enabled;
    if(reduceGlassMotion()&&fade.state()==QAbstractAnimation::Running)
        fade.setCurrentTime(fade.duration());
    update();
}
void Canvas::changePage(int index){
    fade.stop();
    const qreal end=index==0?1.:0.;
    if(!isVisible()||reduceGlassMotion()||highContrast()||qFuzzyCompare(artOpacity,end)){
        artOpacity=end;
        update();
        return;
    }
    fade.setStartValue(artOpacity);
    fade.setEndValue(end);
    fade.start();
}
// The welcome artwork is anchored to the bottom of the drop target. Keeping
// its geometry in design units gives crisp edges even on a scaled display.
static void horizon(QPainter &p,const QRectF &bounds,bool dark){
    p.translate(bounds.center().x(),bounds.bottom());
    const double scale=qMax(bounds.width()/760.,bounds.height()/580.);
    p.scale(scale,scale);
    p.translate(-380,-580);
    auto sun=QColor(dark?"#ffaa5c":"#ffba75");
    QRadialGradient glow(426,360,334);
    sun.setAlpha(87);glow.setColorAt(0,sun);
    sun.setAlpha(28);glow.setColorAt(.48,sun);
    sun.setAlpha(0);glow.setColorAt(1,sun);
    p.fillRect(0,0,760,580,glow);
    auto gradient=[](int start,int end,QColor a,QColor b){
        QLinearGradient g(0,start,0,end);
        g.setColorAt(0,a);g.setColorAt(1,b);
        return g;
    };
    p.setPen(Qt::NoPen);
    p.setBrush(gradient(360,520,dark?QColor(83,114,146,92):QColor(154,186,212,122),
                                dark?QColor(44,68,92,26):QColor(196,218,235,41)));
    p.drawPolygon(QPolygonF{{0,448},{95,408},{185,436},{290,388},{398,442},{516,376},
                            {630,416},{760,368},{760,580},{0,580}});
    p.setBrush(gradient(400,560,dark?QColor(38,64,89,153):QColor(124,162,194,122),
                                dark?QColor(23,40,56,107):QColor(168,196,218,71)));
    p.drawPolygon(QPolygonF{{0,472},{130,426},{254,468},{372,448},{480,486},
                            {615,418},{760,452},{760,580},{0,580}});
    auto water=gradient(485,580,dark?QColor(36,56,76,71):QColor(182,208,228,61),
                                dark?QColor(17,29,42,143):QColor(132,166,196,97));
    sun.setAlpha(31);water.setColorAt(.5,sun);
    p.fillRect(0,486,760,94,water);
    p.setBrush(gradient(440,580,dark?QColor(20,35,50,189):QColor(94,134,168,112),
                                dark?QColor(15,27,39,214):QColor(74,112,146,133)));
    p.drawPolygon(QPolygonF{{0,462},{148,510},{276,544},{0,580}});
    p.drawPolygon(QPolygonF{{760,448},{602,512},{478,552},{760,580}});
}

void Canvas::paintEvent(QPaintEvent *){
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
    // A widget snapshot has no DWM layer. Give it the same opaque foundation
    // as Windows without transparency, including when a menu samples its owner.
    auto *target=redirected(nullptr);
    const bool snapshot=target&&target->devType()==QInternal::Pixmap;
    const bool dark=darkMode(),solid=reduceTransparency();
    const bool caption=!snapshot&&window()->property("integratedCaption").toBool();
    const bool translucent=mica&&!snapshot&&!solid;
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(),translucent?QColor(Qt::transparent):base());
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    if(!solid){
        // Let DWM supply the wallpaper colour. The two faint washes remain
        // visible with the neutral fallback and in offscreen snapshots.
        auto wash=[&](double x,double y,double rx,double ry,QColor tint){
            p.save();
            p.translate(x*width(),y*height());
            p.scale(rx*width(),ry*height());
            QRadialGradient g(0,0,1);
            g.setColorAt(0,tint);tint.setAlpha(0);g.setColorAt(1,tint);
            p.fillRect(QRectF(-1,-1,2,2),g);
            p.restore();
        };
        wash(.18,.12,.525,.455,dark?QColor(74,110,152,23):QColor(145,186,224,28));
        wash(.86,.88,.442,.408,dark?QColor(235,140,64,15):QColor(240,174,124,20));
    }
    if(caption){
        // DWM paints its glyphs below the client surface. Leave the top
        // transparent so the non-client buttons retain their full contrast.
        QLinearGradient top(0,0,0,112);
        top.setColorAt(0,Qt::transparent);
        top.setColorAt(.30,Qt::transparent);
        top.setColorAt(1,Qt::black);
        p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        p.fillRect(0,0,width(),112,top);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    }
    auto layer=[&](const QRect &rect,bool welcome){
        const auto bounds=QRectF(rect).adjusted(.5,.5,-.5,-.5);
        QPainterPath path;
        path.addRoundedRect(bounds,8,8);
        p.save();
        if(welcome)p.setOpacity(artOpacity);
        const bool dragging=welcome&&drop&&drop->property("dragging").toBool();
        const QColor fill=solid?card():dark?QColor(44,44,44,158):QColor(255,255,255,158);
        p.fillPath(path,dragging?selection():fill);
        if(welcome&&!highContrast()){
            p.save();
            p.setClipPath(path,Qt::IntersectClip);
            p.setOpacity(artOpacity*(dragging?.25:dark?.72:.52));
            horizon(p,bounds,dark);
            p.restore();
        }
        if(!dragging)p.strokePath(path,QPen(line(),1));
        p.restore();
    };
    if(settings&&!settings->isHidden())layer(settings->geometry(),false);
    if(queue&&drop&&artOpacity>0){
        // A hidden stacked page keeps its previous height. When the queue
        // toolbar appears the stack moves down, so that stale height would
        // leave a strip of the fading artwork outside the invalidated area.
        const auto target=drop->isVisible()
            ?QRect(drop->mapTo(this,QPoint()),drop->size()):queue->geometry();
        p.save();
        p.setClipRect(queue->geometry(),Qt::IntersectClip);
        layer(target,true);
        p.restore();
    }
    if(bar&&!bar->isHidden()){
        if(!solid)p.fillRect(bar->geometry(),dark?QColor(32,32,32,199):QColor(249,249,249,209));
        p.fillRect(0,bar->y(),width(),1,line());
    }
}
} // namespace oe::fluent
