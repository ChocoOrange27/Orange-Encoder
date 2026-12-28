// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QtWidgets>

namespace oe::fluent {
// Snap the outside of a stroked path, not its centre line. Both edges stay
// symmetric when the backing store uses a fractional scale or translation.
inline QRectF strokeRect(const QPainter &p,const QRectF &bounds,qreal width=1.){
    const auto t=p.deviceTransform();
    auto box=bounds;
    if(t.type()<=QTransform::TxScale&&t.isInvertible())
        box=t.inverted().mapRect(QRectF(t.mapRect(bounds).toRect()));
    const auto half=width*.5;
    return box.adjusted(half,half,-half,-half);
}
// Surface and content colours are opaque. Lines and hover fills are overlays.
QColor base();
QColor card();
QColor control();
QColor text();
QColor muted();
QColor accent();
QColor onAccent();
QColor line();
QColor hover();
QColor success();
QColor danger();
QColor cardFill(bool hovered=false);
QColor secondaryFill();
QColor selection(bool stroke=false);
bool highContrast();
void setUiWeight(QFont &font,QFont::Weight weight);
void applyFontWeights(QString &sheet);
void applyStyle(QApplication &app);
void styleWindow(QWidget *window);
void beginThemeTransition();

class Canvas final : public QWidget {
public:
    explicit Canvas(QWidget *parent);
    void bind(QWidget *queuePane,QWidget *settingsPane,QWidget *footer,QStackedWidget *contents);
    void setBackdrop(bool enabled);
    void transitionTheme();
protected:
    void paintEvent(QPaintEvent *) override;
    bool eventFilter(QObject *,QEvent *) override;
private:
    void changePage(int index);
    QPointer<QWidget> queue,settings,bar;
    class ThemeFade;
    ThemeFade *overlay=nullptr;
    QPointer<QWidget> drop;
    QVariantAnimation fade;
    qreal artOpacity=1.;
    bool mica=false,capturingTheme=false;
};
void prepareFrame(Canvas *canvas);
} // namespace oe::fluent
