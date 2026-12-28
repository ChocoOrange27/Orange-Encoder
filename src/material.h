// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QImage>
#include <QPainter>
#include <QVariantAnimation>
#include <QWidget>

namespace oe {
bool reduceTransparency();
#ifndef Q_OS_WIN
enum class GlassRole { Panel, Bar, Capsule, Selection, Thumb, Menu, Accent };
// If provided, the image covers rect plus a 12 point margin on all sides.
void paintGlass(QPainter &p,const QRectF &rect,qreal radius,GlassRole role,
                const QImage &behind={},QPointF focus={},qreal hover=0,qreal press=0);
#endif

// Track the visual state separately from the button value and hit target.
class GlassResponse final : public QObject {
public:
    explicit GlassResponse(QWidget *target);
    void setPressed(bool pressed);
    qreal hover() const {return highlight.currentValue().toReal();}
    qreal press() const {return compression.currentValue().toReal();}
    QPointF focus() const {return point;}
private:
    bool eventFilter(QObject *object,QEvent *event) override;
    void animate(QVariantAnimation &track,bool on,int ms);
    QWidget *owner;
    QVariantAnimation highlight,compression;
    QPointF point;
};
} // namespace oe
