// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QtWidgets>

namespace oe::fluent {
class ClipCard;
// Each source owns the outline. Each output owns its controls and progress.
class VersionRow final : public QFrame {
public:
    VersionRow(bool subrow,bool locked,bool hasResults);
    void setAction(const QString &label);
    QHBoxLayout *line;
    QVBoxLayout *plan;
    QHBoxLayout *tools;
    QLabel *poster=nullptr;
    QPushButton *extra=nullptr;
    QPushButton *action=nullptr;
    ClipCard *owner=nullptr;
private:
    friend class ClipCard;
    void resizeEvent(QResizeEvent *event) override;
    bool compact() const;
    bool subrow,locked,hasResults;
    QWidget *output,*commands;
    QProgressBar *progress=nullptr;
    QString actionLabel;
};

class ClipCard final : public QFrame {
public:
    explicit ClipCard(bool encoding);
    void add(VersionRow *row);
    void setRunning(VersionRow *row,bool active);
    void setProgress(VersionRow *row,int percent);
private:
    void paintEvent(QPaintEvent *) override;
    QVBoxLayout *stack;
    QList<VersionRow*> rows;
    bool encoding;
};

void paintStatusIcon(QPainter &p,const QRectF &box,bool error);
QWidget *infoBar(QLabel *label);
} // namespace oe::fluent
