// SPDX-License-Identifier: GPL-3.0-only
#include "runner.h"
#include <QDir>
#include <QFile>
#include <QTimer>

namespace oe {
Runner::Runner(QObject *parent) : QObject(parent) {
    connect(&process,&QProcess::readyReadStandardOutput,this,&Runner::readProgress);
    connect(&process,&QProcess::readyReadStandardError,this,[this]{
        errors = (errors + process.readAllStandardError()).right(16384);
    });
    connect(&process,&QProcess::finished,this,&Runner::finished);
    connect(&process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
        if (active && e == QProcess::FailedToStart)
            finish(false,"转码组件启动失败，请检查应用文件是否完整 · " + process.errorString());
    });
}
Runner::~Runner() {
    process.disconnect(this);
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(3000);
    }
}
void Runner::start(const Media &media, const Options &options, const QString &folder) {
    if (active) return;
    source = media; opts = options; directory = folder;
    active = true; stopped = checking = retried = false;
    current.clear(); log.clear();
    remaining = candidates(source,opts);
    QTimer::singleShot(0,this,&Runner::nextEncoder);
}
void Runner::cancel() {
    if (!active) return;
    stopped = true;
    if (process.state() != QProcess::NotRunning) process.kill();
}
void Runner::nextEncoder() {
    if (!active) return;
    if (stopped) return finish(false,"已取消");
    if (tool("ffmpeg").isEmpty() || tool("ffprobe").isEmpty())
        return finish(false,"未找到 FFmpeg 或 ffprobe，请重新安装应用或完整解压便携包");
    if (!QFileInfo(source.path).isFile()) return finish(false,"原视频已移动或不存在");
    if (!QDir(directory).exists()) return finish(false,"输出目录不存在，请重新选择");
    scratch = std::make_unique<QTemporaryDir>(QDir(directory).filePath(".orange-XXXXXX"));
    if (!scratch->isValid()) return finish(false,"无法写入输出目录，请选择有写入权限的文件夹");
    temporary = scratch->filePath("output." + opts.format);
    current = remaining.takeFirst();
    const auto plan = commandFor(source,opts,current,temporary);
    if (!plan.error.isEmpty()) return finish(false,plan.error);
    errors.clear(); pending.clear(); speed.clear(); percent = 0; processed = 0;
    log += QString("%1  ·  %2\n").arg(current,planLabel(opts));
    emit progress(source.duration>0?0:-1,(retried ? "硬件编码失败，切换至 " : "正在启动 ") + current);
    process.start(tool("ffmpeg"),plan.args);
}
void Runner::readProgress() {
    pending += process.readAllStandardOutput();
    if (checking) return;
    qsizetype end;
    while ((end = pending.indexOf('\n')) >= 0) {
        const auto line = pending.left(end).trimmed();
        pending.remove(0,end+1);
        const auto value = line.mid(line.indexOf('=')+1);
        if (line.startsWith("speed=")) speed = QString::fromLatin1(value);
        if (line.startsWith("out_time_us="))
            processed = qMax(processed,value.toLongLong()/1000000.);
        if (line.startsWith("progress=")) {
            const bool timed = source.duration>0 && processed<=source.duration+1.;
            if (timed) percent = int(qMin(99.,100.*processed/source.duration));
            QString message = current;
            if (!timed && processed>0) message = "已转码 "+clockLabel(processed)+"  ·  "+message;
            if (!speed.isEmpty() && speed != "N/A") message += "  ·  " + speed;
            if (retried) message += "  ·  已切换编码器";
            emit progress(timed?percent:-1,message);
        }
    }
}
void Runner::finished(int code, QProcess::ExitStatus status) {
    if (!active) return;
    readProgress();
    errors += process.readAllStandardError();
    QString why = QString::fromUtf8(errors).trimmed();
    if (!why.isEmpty()) log += why + "\n";
    if (stopped) return finish(false,"已取消");
    if (code != 0 || status != QProcess::NormalExit) {
        const QString lower = why.toLower();
        const bool hw = lower.contains("nvenc") || lower.contains("qsv") || lower.contains("amf")
            || lower.contains("videotoolbox") || lower.contains("device failed") || lower.contains("mfx");
        // QSV can report "Invalid data found when processing input" for unsupported
        // dimensions. Distinguish the failing stage from the generic error string.
        // FFmpeg also prints "Error opening output file" for a missing encoder.
        const bool missing = lower.contains("unknown encoder '" + current + "'");
        const bool io = lower.contains("no space") || lower.contains("permission denied")
            || lower.contains("error opening input") || (lower.contains("error opening output") && !missing)
            || lower.contains("error while decoding") || lower.contains("error submitting a packet to the decoder");
        // Audio/subtitles may have advanced out_time_us even though the first
        // video frame failed to open a hardware encoder.
        const bool encoderInit = lower.contains("error while opening encoder") ||
            (current.endsWith("_videotoolbox") && lower.contains("cannot create compression session"));
        if (!checking && !remaining.isEmpty() && hw && !io
                && (percent == 0 || encoderInit || lower.contains("error encoding a frame") || lower.contains("device failed"))) {
            retried = true;
            QTimer::singleShot(0,this,&Runner::nextEncoder);
            return;
        }
        QString message = checking ? "输出校验失败" : "转码失败";
        if (lower.contains("no space")) message = "磁盘空间不足";
        else if (hw && !io) message = "硬件编码失败，请改用软件编码或检查驱动";
        else if (!why.isEmpty()) message += " · " + why.section('\n',0,0).left(160);
        return finish(false,message);
    }
    if (!checking) {
        if (QFileInfo(temporary).size() <= 0) return finish(false,"输出文件为空");
        checking = true;
        pending.clear(); errors.clear();
        emit progress(99,"正在校验");
        process.start(tool("ffprobe"),probeArguments(temporary));
        return;
    }
    QString error;
    auto output = parseMedia(pending,temporary,error);
    if (!output) return finish(false,"输出校验失败 · " + error);
    const QString codec = opts.codec == "copy" ? source.codec : opts.codec;
    int audioCount = opts.audioTracks == QList<int>{-1} ? (source.audio.isEmpty() ? 0 : 1) : opts.audioTracks.size();
    if (output->codec != codec || output->audio.size() != audioCount || output->subtitles.size() != opts.subtitles.size())
        return finish(false,"输出的编码或轨道数量与选择不一致");
    if (source.duration > 0 && output->duration + qMax(1.0,source.duration * .025) < source.duration)
        return finish(false,"输出时长明显偏短，请检查源视频或音轨时长");
    if (opts.codec != "copy" && output->depth != depthFor(source,opts)
            && !(opts.codec == "prores" && opts.prores.toInt() >= 4 && output->depth == 12))
        return finish(false,"实际输出位深不匹配，请检查编码参数");
    if (current == "hevc_videotoolbox" && opts.chroma == "422" && output->pixelFormat != "yuv422p10le") {
        if (remaining.isEmpty()) return finish(false,"硬件未能输出 10 位 4:2:2，请改用软件编码");
        log += "硬件输出的像素格式不符，改用软件编码。\n";
        checking = false;
        retried = true;
        QTimer::singleShot(0,this,&Runner::nextEncoder);
        return;
    }
    const auto target = outputPath(directory,defaultStem(source,opts),opts.format);
    if (target.isEmpty() || !QFile::rename(temporary,target))
        return finish(false,"无法保存文件，目标可能被占用或路径过长");
    QString result = sizeLabel(output->bytes);
    if (opts.mode==Mode::Size && opts.codec!="copy" && opts.codec!="prores")
        result += "  /  目标 " + QString::number(opts.targetMB) + " MB";
    finish(true,result + "  ·  " + current + (retried ? "  ·  硬件不可用，已切换" : ""),target);
}
void Runner::finish(bool ok, const QString &message, const QString &path) {
    scratch.reset();
    active = false;
    emit completed(ok,message,path);
}
} // namespace oe
