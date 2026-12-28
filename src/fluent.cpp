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
        transition.setDuration(220);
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
        // The selection indicator has its own live slide. Also keep the
        // system caption buttons clear of the cached client image.
        if(auto *header=parentWidget()->findChild<QWidget*>("header")){
            QRegion area(rect());
            if(auto *toggle=header->findChild<QWidget*>("appearance"))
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
    // Generate the other palette once while idle, outside a theme click.
    QTimer::singleShot(350,this,[this]{if(!highContrast())prepareScene(!darkMode());});
    fade.setDuration(165);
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
void Canvas::prepareScene(bool dark){
    if(!artwork[dark].isNull())return;
    artwork[dark]=landscape(dark);
    // Downsample the same sky and water into a low-frequency colour field.
    // No screen capture, background blur pass or per-frame scene generation.
    frost[dark]=artwork[dark].scaled(30,20,Qt::IgnoreAspectRatio,Qt::SmoothTransformation)
        .scaled(240,160,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
}
void Canvas::bind(QWidget *queuePane,QWidget *settingsPane,QWidget *footer,QStackedWidget *contents){
    queue=queuePane;
    settings=settingsPane;
    bar=footer;
    for(auto *w:{queuePane,settingsPane,footer})w->installEventFilter(this);
    connect(contents,&QStackedWidget::currentChanged,this,&Canvas::changePage);
    changePage(contents->currentIndex());
}
bool Canvas::eventFilter(QObject *object,QEvent *event){
    switch(event->type()){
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
    if(!highContrast()&&(!solid||artOpacity>0))prepareScene(dark);
    if(!solid){
        p.save();
        p.setOpacity(dark?.54:.62);
        p.drawImage(rect(),frost[dark]);
        p.restore();
        QLinearGradient tint(0,0,0,height());
        tint.setColorAt(0,dark?QColor(19,27,38,105):QColor(231,242,252,102));
        tint.setColorAt(.57,dark?QColor(22,30,42,64):QColor(239,245,252,55));
        tint.setColorAt(1,dark?QColor(10,24,37,80):QColor(225,239,250,102));
        p.fillRect(rect(),tint);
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
    for(auto *pane:{queue.data(),settings.data()}){
        if(!pane||pane->isHidden())continue;
        const auto bounds=QRectF(pane->geometry()).adjusted(.5,.5,-.5,-.5);
        QPainterPath path;
        path.addRoundedRect(bounds,12,12);
        if(solid){
            p.fillPath(path,card());
        }else{
            QLinearGradient glaze(bounds.topLeft(),bounds.bottomRight());
            glaze.setColorAt(0,dark?QColor(100,128,156,46):QColor(255,255,255,182));
            glaze.setColorAt(.48,dark?QColor(39,53,70,86):QColor(251,253,255,142));
            glaze.setColorAt(1,dark?QColor(24,38,54,78):QColor(241,249,255,111));
            p.fillPath(path,glaze);
        }
        if(pane==queue&&artOpacity>0&&!highContrast()){
            const auto &art=artwork[dark];
            p.save();
            p.setClipPath(path,Qt::IntersectClip);
            const qreal h=qMin(bounds.height()*.92,bounds.width()*.78);
            const qreal w=qMax(bounds.width(),h*art.width()/art.height());
            QRectF scene(bounds.center().x()-w/2,bounds.bottom()-h,w,h);
            p.setOpacity(artOpacity);
            p.drawImage(scene,art);
            QLinearGradient veil(scene.topLeft(),scene.bottomLeft());
            auto tone=solid?card():QColor(dark?"#233448":"#eaf3fb");
            veil.setColorAt(0,tone);
            tone.setAlpha(184);veil.setColorAt(.32,tone);
            tone.setAlpha(dark?171:155);veil.setColorAt(.58,tone);
            tone.setAlpha(32);veil.setColorAt(.78,tone);
            tone.setAlpha(7);veil.setColorAt(1,tone);
            p.fillRect(bounds,veil);
            p.restore();
        }
        if(solid)p.strokePath(path,QPen(line(),1));
        else{
            QLinearGradient rim(bounds.topLeft(),bounds.bottomLeft());
            rim.setColorAt(0,QColor(255,255,255,dark?52:204));
            rim.setColorAt(1,dark?QColor(225,241,255,23):QColor(57,93,123,36));
            p.strokePath(path,QPen(rim,1));
        }
    }
    if(bar&&!bar->isHidden()){
        if(!solid)p.fillRect(bar->geometry(),dark?QColor(18,30,45,68):QColor(250,253,255,91));
        p.fillRect(0,bar->y(),width(),1,line());
    }
}
} // namespace oe::fluent
