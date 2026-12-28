// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "quality.h"
#include "estimate.h"
#include "ui.h"

namespace oe {
class SizeBar;
class SettingsPanel final : public QFrame {
    Q_OBJECT
public:
    explicit SettingsPanel(QWidget *parent=nullptr);
    void edit(const Options &o, const Media *media, const QString &title);
    void setPreviewSource(const QString &file);
    void showEstimate(const SizeEstimate &estimate,bool hasFiles);
    bool adjustingQuality() const {return quality->isSliderDown();}
    void useQuality(int number) { factor->setValue(number); }
signals:
    void changed(const oe::Options &options);
    void dismissed();
    void compareRequested();
    void adjustingChanged();
private:
    void refresh();
    void commit();
    void trackList();
#ifdef Q_OS_WIN
    void paintEvent(QPaintEvent *event) override;
    void refreshSummaries();
    bool batchAudioExpanded=false;
#endif
    Options value;
    std::optional<Media> source;
    bool loading = false;
    QLabel *subject, *hint, *heading, *qualityTitle, *qualityHelp;
    QFrame *estimateBox;
    SizeBar *sizeBar;
    QLabel *estimateTitle,*estimateBefore,*estimateAfter,*estimateChange,*estimateRatio,*estimateRange;
    QWidget *advanced, *tracks, *qualityArea, *modes;
    QPushButton *back, *preview;
    QPushButton *videoToggle, *audioToggle, *proToggle;
    QHBoxLayout *head;
    QualitySlider *quality;
    QButtonGroup *mode;
    QScrollArea *scroll;
    QComboBox *preset,*format, *codec, *device, *height, *fps, *profile;
    QComboBox *audio, *channels, *sample, *audioRate, *depth, *chroma, *matrix, *speed;
    QDoubleSpinBox *target;
    QSpinBox *rate, *gop, *factor;
    QVBoxLayout *content;
};
} // namespace oe
