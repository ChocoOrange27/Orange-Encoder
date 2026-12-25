// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "encode.h"
#include "ui.h"

namespace oe {
class SettingsPanel final : public QFrame {
    Q_OBJECT
public:
    explicit SettingsPanel(QWidget *parent=nullptr);
    void edit(const Options &o, const Media *media, const QString &title);
signals:
    void changed(const oe::Options &options);
    void dismissed();
private:
    void refresh();
    void commit();
    void trackList();
    Options value;
    std::optional<Media> source;
    bool loading = false;
    QLabel *subject, *hint;
    QWidget *advanced, *tracks;
    QComboBox *format, *codec, *device, *height, *fps, *mode, *quality, *profile;
    QComboBox *audio, *channels, *sample, *audioRate, *depth, *chroma, *matrix, *speed;
    QDoubleSpinBox *target;
    QSpinBox *rate, *gop;
    QVBoxLayout *content;
};
} // namespace oe
