// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QtWidgets>

namespace oe {
// The glass samples only our own background. No screen capture, native blur,
// shader runtime or periodic refresh is needed.
class GlassCanvas final : public QWidget {
public:
    void frost(QWidget *pane);
protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
private:
    QPixmap render() const;
    QList<QPointer<QWidget>> panes;
    QPixmap cache;
    qreal screenScale=0;
    bool wasDark=false;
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
