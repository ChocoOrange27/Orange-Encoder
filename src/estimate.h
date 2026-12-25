// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "encode.h"
#include <QMap>

namespace oe {
// In memory, per input. Audio is deliberately not part of a video sample.
struct VideoSamples {
    Options settings;
    QMap<int,double> bitsPerSecond;
    bool matches(const Options &o) const;
    void record(const Options &o,double bitRate);
};

struct SizeEstimate {
    double original=0, expected=0, low=0, high=0;
    int outputs=0, unavailable=0, sampled=0;
    bool valid() const {return outputs>0 && unavailable==0 && original>0 && expected>0;}
    void include(const SizeEstimate &part,bool includeSource=true);
    double percentage() const {return valid()?100.*expected/original:0.;}
    QString change() const;
    QString relativeSize() const;
};

SizeEstimate estimateSize(const Media &m,const Options &o,const VideoSamples &samples={});
double previewVideoRate(const QByteArray &json,const Media &m,const Options &o);
QString estimateLabel(double bytes);
} // namespace oe
