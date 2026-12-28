// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QtWidgets>

namespace oe::fluent {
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
    bool mica=false;
};
void prepareFrame(Canvas *canvas);
} // namespace oe::fluent
