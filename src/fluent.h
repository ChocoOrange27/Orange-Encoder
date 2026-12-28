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
bool highContrast();
void applyStyle(QApplication &app);
void styleWindow(QWidget *window);

class Canvas final : public QWidget {
public:
    explicit Canvas(QWidget *parent);
    void bind(QWidget *queuePane,QWidget *settingsPane,QWidget *footer,QStackedWidget *contents);
    void setBackdrop(bool enabled);
protected:
    void paintEvent(QPaintEvent *) override;
    bool eventFilter(QObject *,QEvent *) override;
private:
    void changePage(int index);
    QPointer<QWidget> queue,settings,bar;
    QImage artwork;
    QVariantAnimation fade;
    qreal artOpacity=1.;
    bool artDark=false,mica=false;
};
void prepareFrame(Canvas *canvas);
} // namespace oe::fluent
