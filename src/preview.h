// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "estimate.h"
#include <functional>

class QWidget;

namespace oe {
void compareFrames(QWidget *parent,const Media &source,const Options &settings,
                   const VideoSamples &samples,std::function<void(int,const VideoSamples &)> apply);
}
