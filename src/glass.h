// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QtWidgets>

namespace oe {
bool reduceGlassMotion();
// The artwork is generated locally. Only the material between it and the Qt
// controls differs between AppKit and the portable renderer.
class GlassCanvas final : public QWidget {
public:
    explicit GlassCanvas(QWidget *parent);
    void frost(QWidget *pane);
protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
private:
    QPixmap render(bool native) const;
#ifdef Q_OS_MACOS
    void prepareGlass();
    bool syncGlass(qreal radius);
#endif
    QList<QPointer<QWidget>> panes;
    QImage art;
    QPixmap cache;
    QSize cachedSize;
    qreal screenScale=0;
    bool wasDark=false,nativeActive=false,opaque=false;
    QPointF pointer;
    QPointer<QWidget> hovered;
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
    bool compact;
    QRectF current;
};
void drawLens(QPainter &p,const QRectF &rect,qreal radius,bool amber=false);
} // namespace oe
