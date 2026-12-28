// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QtWidgets>
namespace oe {
#ifdef Q_OS_WIN
namespace fluent {
void installControls(QApplication &app);
QIcon glyph(const QString &name,const QColor &tint);
}
#endif
void installStyle(QApplication &app);
QIcon brandIcon();
bool darkMode();
void setDarkMode(bool dark);
QIcon symbol(const QString &name, const QColor &color = {});
void setGlyph(QPushButton *button, const QString &glyph);
void setEstimateTone(QLabel *label, double percent);
QPushButton *button(const QString &label, const QString &style = "plain",
                    const QString &glyph = {}, QWidget *parent = nullptr);
QLabel *text(const QString &s, const QString &role = {});
QFrame *rule();
QWidget *welcomeArt();
QWidget *themeControl();
QComboBox *combo();
void addPresetItem(QComboBox *box,const QString &title,const QString &format,const QString &codec);
void clearLayout(QLayout *layout);
void showAbout(QWidget *parent);
#ifdef Q_OS_WIN
enum class TaskAction { Close, Retry, Edit };
TaskAction showTaskDetails(QWidget *parent,const QString &item,const QString &reason,
                           const QString &details,bool canRetry,bool canEdit);
#endif
} // namespace oe
