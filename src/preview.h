// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "encode.h"
#include <functional>

class QWidget;

namespace oe {
void compareFrames(QWidget *parent,const Media &source,const Options &settings,
                   std::function<void(int)> apply);
}
