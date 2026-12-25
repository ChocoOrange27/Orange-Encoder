// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QtWidgets>
namespace oe {
void installStyle(QApplication &app);
QIcon symbol(const QString &name, const QColor &color = QColor("#5d6169"));
QPushButton *button(const QString &label, const QString &style = "plain",
                    const QString &glyph = {}, QWidget *parent = nullptr);
QLabel *text(const QString &s, const QString &role = {});
QFrame *rule();
QPixmap welcomeArt();
QComboBox *combo();
void clearLayout(QLayout *layout);
void showAbout(QWidget *parent);
} // namespace oe
