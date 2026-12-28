// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QtWidgets>

namespace oe {
#ifdef Q_OS_WIN
// Keep QDialog focus, Escape, accessibility and parent modality. The window
// covers only the owner so clicks on the dimmed area can dismiss the dialog.
class ContentDialog : public QDialog {
public:
    explicit ContentDialog(QWidget *parent);
    QVBoxLayout *dialogBody;
    QHBoxLayout *dialogButtons;
    void setContentSize(int width,int height=0);
    QLabel *addHeading(const QString &title,const QString &subtitle,int iconSize=40);
    void addLog(const QString &content,const QString &description);
protected:
    bool eventFilter(QObject *object,QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
private:
    void fitOwner();
    void applyColors();
    QFrame *panel;
    QSize preferred{460,0};
    QPixmap blur;
    QPropertyAnimation entrance;
};
#else
using ContentDialog=QDialog;
#endif
} // namespace oe
