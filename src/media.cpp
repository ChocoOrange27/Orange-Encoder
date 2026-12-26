// SPDX-License-Identifier: GPL-3.0-only
#include "media.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QRegularExpression>
#include <cmath>

namespace oe {
QString tool(const QString &name) {
    const QString base = QCoreApplication::applicationDirPath();
    QString bin = name;
#ifdef Q_OS_WIN
    bin += ".exe";
#endif
    // In a portable distribution never silently switch to a different engine.
#ifdef Q_OS_MACOS
    const QString contents = QDir::cleanPath(base + "/..");
    const QStringList folders{contents + "/Helpers/engine", base + "/engine"};
#else
    const QStringList folders{base + "/engine"};
#endif
    for (const auto &folder : folders) {
        if (!QDir(folder).exists()) continue;
        const QFileInfo candidate(QDir(folder).filePath(bin));
        return candidate.isFile() && candidate.isExecutable() ? candidate.absoluteFilePath() : QString();
    }
#ifdef Q_OS_MACOS
    if (QFileInfo::exists(contents + "/Resources/qt.conf")) return {};
#endif
    if (QFileInfo::exists(base + "/qt.conf")) return {};
    return QStandardPaths::findExecutable(bin);
}
QString sizeLabel(qint64 bytes) {
    if (bytes < 1000) return QString::number(bytes) + " B";
    if (bytes < 1000000) return QString::number(bytes / 1000., 'f', 1) + " KB";
    if (bytes < 1000000000) return QString::number(bytes / 1000000., 'f', 2) + " MB";
    return QString::number(bytes / 1000000000., 'f', 2) + " GB";
}
QString clockLabel(double seconds) {
    if (seconds <= 0 || !std::isfinite(seconds)) return "--:--";
    int n = qRound(qMin(seconds, 2147483646.0));
    return (n >= 3600 ? QString::number(n / 3600) + ":" : QString())
        + QString("%1:%2").arg(n / 60 % 60, 2, 10, QChar('0')).arg(n % 60, 2, 10, QChar('0'));
}
QString fileLabel(const QString &path) { return QFileInfo(path).fileName(); }
QString Track::label() const {
    QStringList parts{QString("#%1").arg(index)};
    if (!lang.isEmpty() && lang != "und") parts << lang;
    if (!title.isEmpty()) parts << title.left(24);
    parts << codec.toUpper();
    if (channels > 0) parts << QString("%1 声道").arg(channels);
    if (preferred) parts << "默认";
    return parts.join(" · ");
}
int Media::defaultAudio() const {
    for (const auto &t : audio) if (t.preferred) return t.index;
    return audio.isEmpty() ? -1 : audio.first().index;
}
QStringList probeArguments(const QString &path) {
    return {"-v","error","-protocol_whitelist","file,pipe","-of","json","-show_entries",
        "format=duration,size:stream=index,codec_type,codec_name,width,height,duration,bit_rate,sample_rate,avg_frame_rate,r_frame_rate,pix_fmt,color_space,color_transfer,bits_per_raw_sample,channels:stream_tags=language,title,BPS,NUMBER_OF_BYTES:stream_disposition=default,attached_pic:stream_side_data=rotation",
        "-i",path};
}
static double ratio(const QString &s) {
    const auto parts = s.split('/');
    double den = parts.size() == 2 ? parts[1].toDouble() : 1;
    return den > 0 ? parts[0].toDouble() / den : 0;
}
std::optional<Media> parseMedia(const QByteArray &json, const QString &path, QString &error) {
    error.clear();
    const auto doc = QJsonDocument::fromJson(json);
    if (!doc.isObject()) { error = "没有读到有效的媒体信息"; return {}; }
    Media m;
    m.path = path;
    m.bytes = QFileInfo(path).size();
    m.duration = doc["format"]["duration"].toVariant().toDouble();
    bool pickedDefault = false;
    for (const QJsonValue s : doc["streams"].toArray()) {
        const auto type = s["codec_type"].toString();
        const auto codec = s["codec_name"].toString();
        const int index = s["index"].toInt(-1);
        double bitRate = s["bit_rate"].toVariant().toDouble();
        if (bitRate<=0) bitRate = s["tags"]["BPS"].toVariant().toDouble();
        if (bitRate<=0 && m.duration>0) bitRate = s["tags"]["NUMBER_OF_BYTES"].toVariant().toDouble()*8/m.duration;
        if (!std::isfinite(bitRate) || bitRate<0 || bitRate>1e13) bitRate=0;
        const bool preferred = s["disposition"]["default"].toInt() == 1;
        if (type == "video" && !s["disposition"]["attached_pic"].toInt()
                && s["width"].toInt() > 0 && s["height"].toInt() > 0
                && (m.videoIndex < 0 || (preferred && !pickedDefault))) {
            m.videoIndex = index;
            m.videoBitRate = bitRate;
            pickedDefault = preferred;
            m.width = s["width"].toInt();
            m.height = s["height"].toInt();
            for (const QJsonValue sd : s["side_data_list"].toArray())
                if (qAbs(sd["rotation"].toInt() % 180) == 90) std::swap(m.width,m.height);
            m.codec = codec;
            m.pixelFormat = s["pix_fmt"].toString();
            m.matrix = s["color_space"].toString();
            m.transfer = s["color_transfer"].toString();
            m.depth = s["bits_per_raw_sample"].toVariant().toInt();
            if (m.depth < 8) {
                static const QRegularExpression hi("(10|12|16)(?:le|be)$");
                auto match = hi.match(m.pixelFormat);
                m.depth = match.hasMatch() ? match.captured(1).toInt() : 8;
            }
            m.fps = ratio(s["avg_frame_rate"].toString());
            if (m.fps <= 0) m.fps = ratio(s["r_frame_rate"].toString());
            if (m.duration <= 0) m.duration = s["duration"].toVariant().toDouble();
        } else if (type == "audio" || type == "subtitle") {
            Track t{index,codec,s["tags"]["language"].toString(),s["tags"]["title"].toString(),
                    preferred,s["channels"].toInt(),bitRate,s["sample_rate"].toVariant().toInt()};
            (type == "audio" ? m.audio : m.subtitles).append(t);
        }
    }
    if (m.videoIndex < 0) { error = "未找到视频画面，请选择视频文件"; return {}; }
    if (!std::isfinite(m.duration) || m.duration < 0) m.duration = 0;
    return m;
}
} // namespace oe
