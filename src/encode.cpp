// SPDX-License-Identifier: GPL-3.0-only
#include "encode.h"
#include <QDir>
#include <QFileInfo>
#include <QMap>
#include <cmath>

namespace oe {
const QList<Preset> &presets() {
    static const QList<Preset> items{
        {"通用分享","mp4","h264"},
        {"高效压缩","mp4","hevc"},
        {"多轨收藏","mkv","hevc"},
        {"网页视频","webm","vp9"},
        {"网页视频","webm","av1"},
        {"剪辑素材","mov","prores"},
        {"视频交换","mov","h264"}
    };
    return items;
}
int balancedQuality(const QString &codec) {
    if(codec=="vp9" || codec=="av1")return 30;
    return codec=="hevc"?25:22;
}
Options fromPreset(int i) {
    const auto &p = presets().at(i);
    Options o;
    o.format = p.format;
    o.codec = p.codec;
    o.quality = balancedQuality(o.codec);
    if (o.codec == "prores") { o.chroma = "422"; o.device = "cpu"; }
    return o;
}
QString formatName(QString s) { return s == "webm" ? "WebM" : s.toUpper(); }
QString codecName(const QString &s) {
    static const QMap<QString,QString> map{{"h264","H.264"},{"hevc","H.265"},{"prores","ProRes"},
        {"vp9","VP9"},{"av1","AV1"},{"copy","直接复制"}};
    return map.value(s,s.toUpper());
}
QStringList codecsFor(const QString &fmt) {
    if (fmt == "mov") return {"h264","hevc","prores","copy"};
    if (fmt == "webm") return {"vp9","av1","copy"};
    if (fmt == "mkv") return {"h264","hevc","av1","vp9","copy"};
    return {"h264","hevc","av1","copy"};
}
QStringList devicesFor(const Options &o) {
#ifdef Q_OS_MACOS
#ifndef Q_PROCESSOR_ARM_64
    // FFmpeg only implements VideoToolbox -q:v on Apple Silicon.
    if (o.mode == Mode::Quality) return {"cpu"};
#endif
    if (o.codec != "h264" && o.codec != "hevc") return {"cpu"};
    if (o.codec == "h264" && o.depth == 10) return {"cpu"};
    // With auto depth a batch can include 8-bit sources. Main 4:2:2 10
    // requires an explicit 10-bit output for every item.
    if (o.chroma != "420" && !(o.codec == "hevc" && o.chroma == "422" && o.depth == 10))
        return {"cpu"};
    return {"auto","cpu","videotoolbox"};
#else
    if (o.codec == "prores" || o.codec == "copy" || o.codec == "vp9" || o.chroma != "420")
        return {"cpu"};
    return {"auto","cpu","nvenc","qsv","amf"};
#endif
}
QStringList chromasFor(const Options &o) {
    if (o.codec == "prores") return {"422","444"};
    if (o.codec == "h264" || o.codec == "hevc" || o.codec == "vp9") return {"420","422","444"};
    return {"420"};
}
QStringList audioFor(const Options &o) {
    if (o.format == "webm") return {"auto","libopus","copy"};
    if (o.format == "mkv") return {"auto","aac","libopus","pcm_s16le","pcm_s24le","copy"};
    if (o.format == "mov") return {"auto","aac","pcm_s16le","pcm_s24le","copy"};
    return {"auto","aac","copy"};
}
int depthFor(const Media &m, const Options &o) {
    if (o.codec == "copy") return m.depth;
    if (o.codec == "prores") return 10;
    if (o.depth) return o.depth;
    return m.depth > 8 && o.codec != "h264" ? 10 : 8;
}
QString pixelFormat(const Media &m, const Options &o) {
    if (o.codec == "copy") return m.pixelFormat;
    return "yuv" + o.chroma + "p" + (depthFor(m,o) == 10 ? "10le" : "");
}
QString planLabel(const Options &o) {
    return formatName(o.format) + "  /  " + codecName(o.codec);
}
QStringList candidates(const Media &m, const Options &o) {
    static const QMap<QString,QString> soft{{"h264","libx264"},{"hevc","libx265"},{"av1","libsvtav1"},
        {"vp9","libvpx-vp9"},{"prores","prores_ks"},{"copy","copy"}};
    if (o.device == "cpu") return {soft.value(o.codec)};
    if (o.device != "auto") return {o.codec + "_" + o.device};
    // At very low bitrates the hardware rate controller can overshoot the
    // entire file budget. Prefer software here, still using a single pass.
    if (o.mode == Mode::Size && (o.codec == "h264" || o.codec == "hevc" || o.codec == "av1")) {
        const auto plan = commandFor(m,o,soft.value(o.codec),QString());
        if (plan.videoKbps > 0 && plan.videoKbps <= 256) return {soft.value(o.codec)};
    }
    QStringList names;
    if (!(o.codec == "h264" && depthFor(m,o) == 10)) {
        for (const auto &dev : devicesFor(o))
            if (dev != "auto" && dev != "cpu") names << o.codec + "_" + dev;
    }
    names << soft.value(o.codec);
    return names;
}
QString defaultStem(const Media &m, const Options &o) {
    const QString name = QFileInfo(m.path).completeBaseName();
    return name.left(130) + "_" + (o.codec == "hevc" ? "H265" : o.codec == "prores" ? "ProRes" : o.codec.toUpper());
}
QString outputPath(const QString &folder, const QString &stem, const QString &ext) {
    QDir dir(folder);
    for (int k = 1; k <= 99999; ++k) {
        QString path = dir.filePath(stem + (k == 1 ? QString() : QString(" (%1)").arg(k)) + "." + ext);
        QFileInfo fi(path);
        if (!fi.exists() && !fi.isSymLink()) return path;
    }
    return {};
}

QString effectiveAudioCodec(const Options &o) {
    return o.audioCodec != "auto" ? o.audioCodec :
        (o.format == "webm" ? "libopus" : o.codec == "prores" ? "pcm_s24le" : "aac");
}
double audioBitRate(const Track &track,const Options &o,const QString &codec) {
    if(codec=="copy")return track.bitRate;
    if(codec.startsWith("pcm"))return (codec=="pcm_s24le"?24.:16.) *
        (o.channels?o.channels:qMax(1,track.channels)) * (o.sampleRate?o.sampleRate:48000);
    return o.audioKbps*1000.;
}
static QStringList audioStreamIds(const Media &m, const Options &o) {
    QStringList ids;
    for (int id : o.audioTracks) {
        if (id == -1) id = m.defaultAudio();
        if (id >= 0 && !ids.contains(QString::number(id))) ids << QString::number(id);
    }
    return ids;
}

static void rateControl(QStringList &args, const Options &o, const QString &encoder, int kbps) {
    const auto q = QString::number(o.quality);
    const auto speed = qBound(0,o.speed,2);
    auto preset = [speed](QStringList list) { return list.at(speed); };
    if (encoder == "libx264" || encoder == "libx265") {
        args << "-preset" << preset({"veryfast","medium","slow"});
        if (encoder == "libx265") args << "-x265-params" << "log-level=error:pools=8";
    } else if (encoder == "libvpx-vp9") {
        args << "-deadline" << "good" << "-cpu-used" << preset({"5","3","1"}) << "-row-mt" << "1";
        if (!kbps) args << "-b:v" << "0";
    } else if (encoder == "libsvtav1") {
        args << "-preset" << preset({"10","7","4"});
    } else if (encoder.endsWith("_nvenc")) {
        args << "-preset" << preset({"p2","p4","p6"});
    } else if (encoder.endsWith("_qsv")) {
        args << "-preset" << preset({"veryfast","medium","slow"});
    } else if (encoder.endsWith("_amf")) {
        args << "-quality" << preset({"speed","balanced","quality"});
    } else if (encoder.endsWith("_videotoolbox")) {
        // Let Runner handle fallback so manual selection stays hardware-only.
        args << "-allow_sw" << "0";
        if (speed != 1) args << "-prio_speed" << (speed == 0 ? "1" : "0");
    }
    if (kbps) {
        args << "-b:v" << QString::number(kbps) + "k";
        if (encoder.endsWith("_nvenc")) {
            args << "-rc" << "vbr";
            // A short VBV limits the initial burst on short clips without requiring a second pass.
            if (o.mode == Mode::Size)
                args << "-maxrate" << QString::number(kbps) + "k"
                     << "-bufsize" << QString::number(qMax(48,kbps/2)) + "k";
        }
    } else if (encoder.endsWith("_nvenc")) {
        args << "-rc" << "vbr" << "-cq" << q << "-b:v" << "0";
    } else if (encoder.endsWith("_qsv")) {
        args << "-global_quality" << q;
    } else if (encoder.endsWith("_amf")) {
        args << "-rc" << "cqp" << "-qp_i" << q << "-qp_p" << q;
    } else if (encoder.endsWith("_videotoolbox")) {
        args << "-q:v" << QString::number(qBound(1,100-2*o.quality,100));
    } else args << "-crf" << q;
}
Command commandFor(const Media &m, const Options &o, const QString &encoder, const QString &destination) {
    Command result;
    auto fail = [](const QString &why) { Command c; c.error = why; return c; };
    auto &a = result.args;
    if (m.videoIndex < 0 || encoder.isEmpty()) return fail("视频轨道或编码器不可用");
    if (!QStringList{"mp4","mkv","mov","webm"}.contains(o.format) || !codecsFor(o.format).contains(o.codec))
        return fail("所选格式不支持这个编码器");
    const bool copy = o.codec == "copy", pro = o.codec == "prores";
    const bool vt = encoder.endsWith("_videotoolbox");
    const bool hardware = encoder.endsWith("_nvenc") || encoder.endsWith("_qsv")
        || encoder.endsWith("_amf") || vt;
    if (copy && !codecsFor(o.format).contains(m.codec) && o.format != "mkv"
            && !(o.format == "webm" && m.codec == "vp8"))
        return fail("当前画面无法直接复制到该格式，请更换编码器或使用 MKV");
    if (!copy && !chromasFor(o).contains(o.chroma)) return fail("像素格式与视频编码器不兼容");
    const int bits = depthFor(m,o);
    if (!copy && (bits != 8 && bits != 10)) return fail("请选择 8 位或 10 位");
    if (vt && !devicesFor(o).contains("videotoolbox"))
        return fail("当前设置不支持 VideoToolbox，请选择软件编码");
    if (hardware && !vt && (o.chroma != "420" || (o.codec == "h264" && bits > 8)))
        return fail("该组合请使用软件编码，或选择 8 位 YUV 4:2:0");
    if (pro && ((o.prores.toInt() >= 4) != (o.chroma == "444")))
        return fail("ProRes 4444 需要 4:4:4，其余规格使用 4:2:2");
    const QString ac = effectiveAudioCodec(o);
    if (!audioFor(o).contains(ac)) return fail("请改用与输出格式匹配的音频编码");
    const auto audio = audioStreamIds(m,o);
    const bool sized = !pro && !copy && o.mode == Mode::Size;
    if (sized && !audio.isEmpty() && ac == "copy") return fail("按体积压缩时请选择自动音频编码，便于估算大小");
    int audioBudget = 0;
    a << "-hide_banner" << "-loglevel" << "error" << "-nostdin" << "-n"
      << "-nostats" << "-progress" << "pipe:1" << "-protocol_whitelist" << "file,pipe"
      << "-i" << m.path << "-map" << "0:" + QString::number(m.videoIndex);
    for (const auto &id : audio) {
        auto track = std::find_if(m.audio.cbegin(),m.audio.cend(),[&](const Track &t){return t.index == id.toInt();});
        if (track == m.audio.cend()) return fail("找不到选中的音轨，请重新选择");
        if (ac == "copy" && o.format == "webm" && track->codec != "opus" && track->codec != "vorbis")
            return fail("WebM 无法复制该音轨，请使用 Opus");
        a << "-map" << "0:" + id;
        if (sized) audioBudget += int(audioBitRate(*track,o,ac)/1000);
    }
    int sn = 0;
    for (int id : o.subtitles) {
        auto it = std::find_if(m.subtitles.cbegin(),m.subtitles.cend(),[&](const Track &t){return t.index == id;});
        if (it == m.subtitles.cend()) return fail("找不到选中的字幕");
        bool text = QStringList{"subrip","ass","ssa","webvtt","mov_text","text","srt"}.contains(it->codec);
        if (o.format != "mkv" && !text) return fail("图片字幕无法转为文本，请改用 MKV 或取消该字幕");
        QString sub = o.format == "mkv" ? (it->codec == "mov_text" ? "srt" : "copy") :
            o.format == "webm" ? "webvtt" : "mov_text";
        a << "-map" << "0:" + QString::number(id) << "-c:s:" + QString::number(sn++) << sub;
        if (sub != "copy" && (it->codec == "ass" || it->codec == "ssa"))
            result.warning = "转换文本字幕时可能丢失字体与样式";
    }
    a << "-c:v" << encoder;
    if (!copy) {
        int kbps = 0;
        if (sized) {
            if (m.duration <= 0) return fail("无法确定时长，请使用按画质压缩");
            const double rate = o.targetMB * 8000. * 0.985 / m.duration - audioBudget;
            if (rate < 48) return fail("目标体积太小，请增加目标大小或降低音频码率");
            if (!std::isfinite(rate) || rate > 1000000) return fail("目标码率过高，请降低目标大小或使用按画质压缩");
            kbps = qRound(rate);
            if (m.duration < 8) result.warning = "短视频的实际大小可能偏离目标";
        } else if (!pro && o.mode == Mode::Bitrate) kbps = o.bitrate;
        result.videoKbps = kbps;
        QStringList filters;
        if (o.height || m.width % 2 || m.height % 2 || !o.matrix.isEmpty()) {
            int h = o.height ? qMin(m.height,o.height) : m.height;
            QString scale = QString("scale=-2:%1:flags=lanczos").arg(qMax(2,h / 2 * 2));
            if (!o.matrix.isEmpty()) {
                scale += ":out_color_matrix=" + o.matrix;
                a << "-colorspace" << o.matrix;
            }
            filters << scale;
        }
        if (o.fps > 0) filters << "fps=" + QString::number(o.fps,'f',3);
        if (!filters.isEmpty()) a << "-vf" << filters.join(',');
        QString pix = pixelFormat(m,o);
        if (hardware && bits == 10) {
            pix = o.chroma == "422" ? "p210le" : "p010le";
            // Without the explicit 4:2:2 profile VideoToolbox can silently
            // encode a P210 input as 4:2:0 Main 10.
            if (vt) a << "-profile:v" << (o.chroma == "422" ? "main42210" : "main10");
        }
        if ((encoder.endsWith("_qsv") || encoder.endsWith("_amf")) && bits == 8) pix = "nv12";
        a << "-pix_fmt" << pix;
        if (pro) a << "-profile:v" << o.prores;
        else {
            rateControl(a,o,encoder,kbps);
            if (o.gop > 0) a << "-g" << QString::number(o.gop);
        }
        if (m.depth > bits && (m.transfer == "smpte2084" || m.transfer == "arib-std-b67"))
            result.warning = "HDR 素材将降低位深。建议用 H.265 10 位，此处不进行 HDR 色调映射";
    }
    if ((o.format == "mp4" || o.format == "mov") && (o.codec == "hevc" || (copy && m.codec == "hevc")))
        a << "-tag:v" << "hvc1";
    if (!audio.isEmpty()) {
        a << "-c:a" << ac;
        if (ac == "aac" || ac == "libopus") a << "-b:a" << QString::number(o.audioKbps) + "k";
        if (ac != "copy") {
            if (o.channels) a << "-ac" << QString::number(o.channels);
            if (ac == "libopus") a << "-ar" << "48000";
            else if (o.sampleRate || ac.startsWith("pcm")) a << "-ar" << QString::number(o.sampleRate ? o.sampleRate : 48000);
        }
    }
    if (o.format == "mov" || o.format == "mp4") a << "-movflags" << "+faststart";
    a << destination;
    return result;
}
} // namespace oe
