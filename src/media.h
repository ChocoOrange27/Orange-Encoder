// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QList>
#include <QStringList>
#include <QByteArray>
#include <optional>

namespace oe {
struct Track {
    int index = -1;
    QString codec, lang, title;
    bool preferred = false;
    int channels = 0;
    double bitRate = 0;
    int sampleRate = 0;
    QString label() const;
};
struct Media {
    QString path, codec, pixelFormat, matrix, transfer;
    qint64 bytes = 0;
    double duration = 0, fps = 0, videoBitRate = 0;
    // MPEG-TS endpoints may describe just one segment of a recording.
    std::optional<double> reportedTsDuration;
    int videoPid = -1;
    bool canSeekByTime() const;
    // Fraction of pixels changing appreciably across the two import thumbnails.
    double changedFraction = -1;
    int width = 0, height = 0, videoIndex = -1, depth = 8;
    QList<Track> audio, subtitles;
    int defaultAudio() const;
};
QString tool(const QString &name);
QStringList probeArguments(const QString &path);
std::optional<Media> parseMedia(const QByteArray &json, const QString &path, QString &error);
QStringList transportScanArguments(const Media &media);
class TransportScan {
public:
    bool feed(const QByteArray &data); // True only when the scan advances.
    void apply(Media &media) const;
private:
    QByteArray pending;
    qint64 frames = 0, micros = -1, lastFrame = 0;
    bool complete = false;
};
QString sizeLabel(qint64 bytes);
QString clockLabel(double seconds);
QString fileLabel(const QString &path);
} // namespace oe
