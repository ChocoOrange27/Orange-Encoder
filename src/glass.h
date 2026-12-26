// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "material.h"
#include <QtWidgets>

namespace oe {
bool reduceGlassMotion();
QImage landscape(bool dark);

// Only the inspector and the action bar float over the content plane.
class GlassCanvas final : public QWidget {
public:
    explicit GlassCanvas(QWidget *parent);
    void addSurface(QWidget *pane,GlassRole role);
    void followQueue(QScrollArea *area);
    static QImage sample(const QWidget *widget,const QRectF &rect);
#ifdef Q_OS_WIN
    static QImage underControl(const QWidget *widget,const QRectF &rect);
#endif
protected:
    bool eventFilter(QObject *object,QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
private:
    struct Surface {
        QPointer<QWidget> pane;
        GlassRole role;
        qreal radius() const {return role==GlassRole::Bar?pane->height()*.5:29.;}
    };
    QPixmap render(bool native) const;
    void scheduleSpill();
    void refreshSpill();
#ifdef Q_OS_WIN
    void prepareWindowsGlass();
    void refreshWindowsGlass();
    void renderBar();
    QImage barLens;
    QPixmap previous;
    QVariantAnimation appearance;
#endif
#ifdef Q_OS_MACOS
    void prepareGlass();
    bool syncGlass();
    void syncSpill();
#endif
    QList<Surface> surfaces;
    QPointer<QScrollArea> queue;
    QPointer<QWidget> bar;
    QImage spill;
    bool spillPending=false;
    QImage art;
    QPixmap cache;
    QSize cachedSize;
    qreal screenScale=0;
    bool wasDark=false,nativeActive=false,opaque=false;
    QPointF pointer;
    QPointer<QWidget> hovered;
    QVariantAnimation glint;
};

class Segments final : public QFrame {
public:
    explicit Segments(bool icons=false);
    void add(QPushButton *item,int id);
    QButtonGroup *group;
protected:
    void paintEvent(QPaintEvent *event) override;
private:
    QVariantAnimation motion;
    GlassResponse response{this};
    bool compact;
    QRectF current;
};
} // namespace oe
