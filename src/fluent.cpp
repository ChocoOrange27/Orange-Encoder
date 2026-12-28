// SPDX-License-Identifier: GPL-3.0-only
#include "fluent.h"
#include "glass.h"
#include "ui.h"

namespace oe::fluent {
Canvas::Canvas(QWidget *parent):QWidget(parent){
    prepareFrame(this);
    fade.setDuration(165);
    fade.setEasingCurve(QEasingCurve::OutCubic);
    connect(&fade,&QVariantAnimation::valueChanged,this,[this](const QVariant &v){
        artOpacity=v.toReal();
        if(queue)update(queue->geometry());
    });
    connect(&fade,&QVariantAnimation::finished,this,[this]{
        if(artOpacity<=0)artwork={};
    });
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
        if(end==0)artwork={};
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
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(),mica&&!snapshot?QColor(Qt::transparent):base());
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    for(auto *pane:{queue.data(),settings.data()}){
        if(!pane||pane->isHidden())continue;
        const auto bounds=QRectF(pane->geometry()).adjusted(.5,.5,-.5,-.5);
        QPainterPath path;
        path.addRoundedRect(bounds,8,8);
        p.fillPath(path,card());
        if(pane==queue&&artOpacity>0&&!highContrast()){
            if(artwork.isNull()||artDark!=darkMode()){
                artDark=darkMode();
                artwork=landscape(artDark);
            }
            p.save();
            p.setClipPath(path,Qt::IntersectClip);
            // Keep the mountain horizon below the actions. The sky blends
            // into the reading surface rather than tinting the entire app.
            const qreal h=qMin(bounds.height()*.84,bounds.width()*.69);
            const qreal w=qMax(bounds.width(),h*artwork.width()/artwork.height());
            QRectF scene(bounds.center().x()-w/2,bounds.bottom()-h,w,h);
            p.setOpacity(artOpacity);
            p.drawImage(scene,artwork);
            p.setOpacity(1.);
            QLinearGradient veil(scene.topLeft(),scene.bottomLeft());
            auto tone=card();
            veil.setColorAt(0,tone);
            tone.setAlpha(235);veil.setColorAt(.25,tone);
            tone.setAlpha(182);veil.setColorAt(.49,tone);
            tone.setAlpha(56);veil.setColorAt(.78,tone);
            tone.setAlpha(15);veil.setColorAt(1,tone);
            p.fillRect(bounds,veil);
            p.restore();
        }
        p.strokePath(path,QPen(line(),1));
    }
    if(bar&&!bar->isHidden())p.fillRect(0,bar->y(),width(),1,line());
}
} // namespace oe::fluent
