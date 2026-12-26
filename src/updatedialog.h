// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <functional>
class QNetworkAccessManager;
class QPushButton;
class QWidget;

namespace oe {
QPushButton *updateControl(QWidget *parent,std::function<bool()> busy,QNetworkAccessManager *manager=nullptr);
}
