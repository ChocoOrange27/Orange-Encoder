// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "media.h"

namespace oe {
enum class Mode { Quality, Size, Bitrate };
struct Options {
    QString format = "mp4", codec = "h264", device = "auto";
    Mode mode = Mode::Quality;
    int quality = 22, bitrate = 4000, height = 0;
    double targetMB = 100, fps = 0;
    QString audioCodec = "auto";
    int audioKbps = 160, sampleRate = 0, channels = 0;
    QList<int> audioTracks{-1}; // -1 selects the preferred track independently for each source
    QList<int> subtitles;
    QString matrix, chroma = "420", prores = "2";
    int depth = 0, gop = 0, speed = 1; // speed: fast, balanced, slow
};
struct Preset { QString title, format, codec; };
const QList<Preset> &presets();
Options fromPreset(int i);
int balancedQuality(const QString &codec);
QString effectiveAudioCodec(const Options &o);
double audioBitRate(const Track &track, const Options &o, const QString &codec);
QString formatName(QString format);
QString codecName(const QString &codec);
QStringList codecsFor(const QString &format);
QStringList devicesFor(const Options &o);
QStringList chromasFor(const Options &o);
QStringList audioFor(const Options &o);
int depthFor(const Media &m, const Options &o);
QString pixelFormat(const Media &m, const Options &o);
QString planLabel(const Options &o);
QStringList candidates(const Media &m, const Options &o);
QString defaultStem(const Media &m, const Options &o);
QString outputPath(const QString &folder, const QString &stem, const QString &extension);
struct Command {
    QStringList args;
    QString error, warning;
    int videoKbps = 0;
};
Command commandFor(const Media &m, const Options &o, const QString &encoder, const QString &destination);
} // namespace oe
