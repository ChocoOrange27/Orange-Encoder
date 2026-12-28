// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QtWidgets>

namespace oe::fluent {
class ClipCard;
// Each source owns the outline and progress strip. Rows only own their controls.
class VersionRow final : public QFrame {
public:
    VersionRow(bool subrow,bool encoding,bool hasResults);
    void setAction(const QString &label);
    QHBoxLayout *line;
    QVBoxLayout *plan;
    QHBoxLayout *tools;
    QLabel *poster=nullptr;
    QPushButton *extra=nullptr;
    QPushButton *action=nullptr;
    ClipCard *owner=nullptr;
private:
    void resizeEvent(QResizeEvent *event) override;
    bool subrow,encoding,hasResults;
    QWidget *output,*commands;
    QString actionLabel;
};

class ClipCard final : public QFrame {
public:
    explicit ClipCard(bool encoding);
    void add(VersionRow *row);
    void setRunning(VersionRow *row,bool active);
    void setProgress(int percent);
private:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *event) override;
    QVBoxLayout *stack;
    QList<VersionRow*> rows;
    VersionRow *selected=nullptr;
    QProgressBar *progress=nullptr;
};

void paintStatusIcon(QPainter &p,const QRectF &box,bool error);
QWidget *infoBar(QLabel *label);
} // namespace oe::fluent
