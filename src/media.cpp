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
        "format=format_name,duration,size:stream=index,id,codec_type,codec_name,width,height,duration,bit_rate,sample_rate,avg_frame_rate,r_frame_rate,pix_fmt,color_space,color_transfer,bits_per_raw_sample,channels:stream_tags=language,title,BPS,NUMBER_OF_BYTES:stream_disposition=default,attached_pic:stream_side_data=rotation",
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
            bool validPid = false;
            const int pid = s["id"].toString().toInt(&validPid,0);
            m.videoPid = validPid && pid > 0 && pid < 8191 ? pid : -1;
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
    if (doc["format"]["format_name"].toString().split(',').contains("mpegts")) {
        m.reportedTsDuration = m.duration;
        m.duration = 0;
    }
    return m;
}

QStringList transportScanArguments(const Media &m) {
    // Follow FFmpeg's normal discontinuity correction without decoding frames
    // or writing a second copy. Use the selected video as the clock: a
    // longer audio track may not even be selected for the final output.
    return {"-v","quiet","-nostdin","-nostats","-progress","pipe:1",
            "-protocol_whitelist","file,pipe","-i",m.path,
            "-map","0:"+QString::number(m.videoIndex),"-c","copy","-f","null","-"};
}

bool TransportScan::feed(const QByteArray &data) {
    const auto before = lastFrame;
    pending += data;
    qsizetype end;
    while ((end = pending.indexOf('\n')) >= 0) {
        const auto line = pending.left(end).trimmed();
        pending.remove(0,end+1);
        if (line.startsWith("frame=")) {
            frames = line.mid(6).toLongLong();
            lastFrame = qMax(lastFrame,frames);
        } else if (line.startsWith("out_time_us=")) {
            bool ok = false;
            micros = line.mid(12).toLongLong(&ok);
            if (!ok) micros = -1;
        } else if (line == "progress=continue") {
            frames = 0;
            micros = -1;
        } else if (line == "progress=end") complete = true;
    }
    return lastFrame > before;
}

void TransportScan::apply(Media &m) const {
    if (!m.reportedTsDuration) return;
    m.duration = 0;
    if (!complete || frames <= 0 || micros < 0) return;
    const double seconds = micros / 1000000.;
    // The last packet's decode timestamp can precede presentation end by
    // several frames. Keep finer precision only when the clocks agree.
    const double tolerance = m.fps > 0 ? qMin(.5, .1 + 3. / m.fps) : .1;
    if (*m.reportedTsDuration > 0 && qAbs(*m.reportedTsDuration-seconds) <= tolerance)
        m.duration = *m.reportedTsDuration;
    else if (m.fps > 0 && qAbs(frames/m.fps-seconds) <= tolerance)
        m.duration = frames/m.fps;
    else m.duration = seconds;
}

bool Media::canSeekByTime() const {
    // An input-side seek uses the original, possibly reset timestamps.
    return !reportedTsDuration || (duration > 0 && duration == *reportedTsDuration);
}
} // namespace oe
