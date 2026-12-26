// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "encode.h"
#include <QSlider>
#include <QVariantAnimation>

namespace oe {
int qualityAt(const QString &codec, int step);
int qualityStep(const Options &options);
QString qualityName(const Options &options);
QString qualityHint(const Options &options);

// Steps go from smaller to clearer. Only the professional input exposes the
// encoder's inverse numeric scale.
class QualitySlider final : public QSlider {
public:
    QualitySlider();
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
private:
    int stepAt(double x) const;
    QVariantAnimation motion;
};
} // namespace oe
