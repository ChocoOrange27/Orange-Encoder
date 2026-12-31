// SPDX-License-Identifier: GPL-3.0-only
#include "encode.h"
#include "estimate.h"
#include "runner.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTimer>
#include <QDebug>
using namespace oe;
#define CHECK(x) do { if (!(x)) { qCritical() << "failed" << #x << __LINE__; return 1; } } while (false)

int main(int argc, char **argv) {
    QCoreApplication app(argc,argv);
    QString err;
    auto sample = parseMedia(R"({"format":{"duration":"120.0"},"streams":[
        {"index":0,"codec_type":"video","width":64,"height":64,"disposition":{"attached_pic":1}},
        {"index":1,"codec_type":"video","codec_name":"h264","width":1920,"height":1080,
         "side_data_list":[{"rotation":-90}],"avg_frame_rate":"30000/1001","pix_fmt":"yuv420p","bit_rate":"7500000"},
        {"index":2,"codec_type":"audio","codec_name":"aac","channels":2,"tags":{"BPS":"96000"}},
        {"index":3,"codec_type":"audio","codec_name":"ac3","channels":2,"disposition":{"default":1}},
        {"index":4,"codec_type":"subtitle","codec_name":"hdmv_pgs_subtitle"}
    ]})","D:/测试 空格/样 片.mkv",err);
    CHECK(sample);
    auto m=*sample;
    CHECK(m.width==1080 && m.videoIndex==1 && m.height==1920);
    CHECK(m.defaultAudio()==3 && qAbs(m.fps-29.97)<.01);
    CHECK(!parseMedia("{}","bad.mp4",err));
    // A concatenated transport stream can report only the final segment,
    // even on both the format and video stream. Never budget against it.
    auto ts=parseMedia(R"({"format":{"format_name":"mpegts","duration":"2.02"},"streams":[
        {"index":2,"id":"0x100","codec_type":"video","codec_name":"h264","width":1920,"height":1080,
         "duration":"2","avg_frame_rate":"25/1"}]})","recording.bin",err);
    CHECK(ts);
    ts->bytes=1500000000;
    CHECK(ts->duration==0 && !estimateSize(*ts,Options()).valid());
    const QByteArray partial="frame=1200\nout_time_us=48000000\nprogress=continue\n";
    TransportScan scan;
    CHECK(scan.feed(partial));
    CHECK(!scan.feed(partial)); // Repeated FFmpeg heartbeats must not defeat the stall timeout.
    scan.apply(*ts);
    CHECK(ts->duration==0);
    auto applyScan=[&](const QByteArray &report){
        TransportScan next;
        next.feed(report);
        next.apply(*ts);
    };
    applyScan(partial+"frame=67525\nout_time_us=N/A\nprogress=end\n");
    CHECK(ts->duration==0);
    CHECK(!scan.feed("fra"));
    CHECK(scan.feed("me=67525\r\nout_time_us=2700"));
    scan.feed("818000\r\nprogress=end\r\n");
    scan.apply(*ts);
    CHECK(ts->duration==2701 && !ts->canSeekByTime() && clockLabel(ts->duration)=="45:01");
    CHECK(ts->videoPid==256);
    Options budget;
    budget.mode=Mode::Size;
    CHECK(commandFor(*ts,budget,"libx264","out.mp4").videoKbps==292);
    VideoSamples calibrated;
    calibrated.record(Options(),800000);
    auto measured=estimateSize(*ts,Options(),calibrated);
    CHECK(measured.valid() && measured.expected>272e6 && measured.expected<273e6);
    // A positive jump can overstate the endpoint. A per-frame average can
    // also understate variable-rate material. Use the corrected muxer clock.
    ts->reportedTsDuration=3602;
    applyScan("frame=100\nout_time_us=6968000\nprogress=end\n");
    CHECK(ts->duration==6.968 && !ts->canSeekByTime());
    ts->reportedTsDuration=4.02;
    applyScan("frame=100\nout_time_us=3920000\nprogress=end\n");
    CHECK(ts->duration==4.02 && ts->canSeekByTime());
    CHECK(m.videoBitRate==7500000&&m.audio[0].bitRate==96000);
    m.bytes=120000000;
    {
        Options opt;
        auto normal=estimateSize(m,opt);
        CHECK(normal.valid()&&normal.low<normal.expected&&normal.high>normal.expected);
        opt.quality=34;
        auto small=estimateSize(m,opt);
        opt.quality=14;
        auto large=estimateSize(m,opt);
        CHECK(small.expected<normal.expected&&normal.expected<large.expected);
        CHECK(small.change().startsWith("节省")&&large.change().startsWith("增大"));
        opt.quality=22;
        opt.audioTracks.clear();
        CHECK(estimateSize(m,opt).expected<normal.expected);
        opt.audioTracks={2,3};
        CHECK(estimateSize(m,opt).expected>normal.expected);
        opt.audioTracks={2};
        opt.audioCodec="copy";
        CHECK(estimateSize(m,opt).expected<normal.expected);
        opt.audioCodec="pcm_s24le";opt.format="mkv";
        CHECK(estimateSize(m,opt).expected>normal.expected);
        opt=Options();opt.height=720;opt.fps=24;
        CHECK(estimateSize(m,opt).expected<normal.expected);
        VideoSamples samples;
        const auto rate=previewVideoRate(R"({"format":{"duration":"1.4"},"packets":[
            {"size":"60000","flags":"K__"},{"size":"10000","flags":"___"}]})",m,opt);
        CHECK(rate>0&&rate<400000);
        samples.record(opt,rate);
        CHECK(estimateSize(m,opt,samples).sampled==1);
        opt.height=1080;
        CHECK(!samples.matches(opt)&&!estimateSize(m,opt,samples).sampled);
        SizeEstimate sum;
        sum.include(small);sum.include(large,false);
        CHECK(sum.original==m.bytes&&sum.outputs==2);
        CHECK(qAbs(sum.percentage()-(small.percentage()+large.percentage()))<.0001);
        auto bad=m;bad.duration=0;
        sum.include(estimateSize(bad,opt));
        CHECK(!sum.valid()&&sum.unavailable==1);
        opt.mode=Mode::Bitrate;
        CHECK(!estimateSize(m,opt).valid());
        CHECK(!estimateSize(m,fromPreset(5)).valid());
    }
    Options o;
    o.mode=Mode::Size;
    auto plan=commandFor(m,o,"libx264","out.mp4");
    CHECK(plan.videoKbps==6407);
    CHECK(plan.args.contains(m.path) && plan.args.contains("0:3") && plan.args.contains("-n"));
    CHECK(!plan.args.contains("-fs"));
    CHECK(commandFor(m,o,"h264_nvenc","out").args.contains("-bufsize"));
    CHECK(candidates(m,o).last()=="libx264");
    o.depth=10;
    CHECK(candidates(m,o)==QStringList{"libx264"});
    o.depth=0;
    o.targetMB=5;
    CHECK(candidates(m,o)==QStringList{"libx264"});
    o.targetMB=100;
    o.audioTracks={2,3};
    CHECK(commandFor(m,o,"libx264","out").videoKbps==6247);
    o.targetMB=1;
    CHECK(!commandFor(m,o,"libx264","out").error.isEmpty());
    o.mode=Mode::Quality; o.subtitles={4};
    CHECK(!commandFor(m,o,"libx264","out").error.isEmpty());
    o.format="mkv";
    CHECK(commandFor(m,o,"libx264","out").error.isEmpty());
    for (int i=0;i<presets().size();++i) {
        o=fromPreset(i);
        CHECK(!candidates(m,o).isEmpty());
        CHECK(commandFor(m,o,candidates(m,o).last(),"out").error.isEmpty());
    }
#ifdef Q_OS_MACOS
    {
        auto argument=[](const Command &cmd,const QString &key) {
            const auto i=cmd.args.indexOf(key);
            return i<0?QString():cmd.args.value(i+1);
        };
        Options vt;
        const QString avc="h264_videotoolbox", hevc="hevc_videotoolbox";
#ifdef Q_PROCESSOR_ARM_64
        CHECK(candidates(m,vt)==QStringList({avc,"libx264"}));
        vt.device="videotoolbox";
        CHECK(candidates(m,vt)==QStringList{avc});
        int previous=0;
        for(int q:{34,28,22,18,14}){
            vt.quality=q;
            const auto cmd=commandFor(m,vt,avc,"out");
            const int value=argument(cmd,"-q:v").toInt();
            CHECK(value>previous&&value<=100&&!cmd.args.contains("-b:v"));
            previous=value;
        }
#else
        CHECK(candidates(m,vt)==QStringList{"libx264"});
#endif
        vt.mode=Mode::Bitrate;vt.bitrate=750;vt.speed=0;
        const auto fast=commandFor(m,vt,avc,"out");
        CHECK(argument(fast,"-b:v")=="750k"&&!fast.args.contains("-q:v"));
        CHECK(argument(fast,"-prio_speed")=="1");
        vt.depth=10;
        CHECK(!commandFor(m,vt,avc,"out").error.isEmpty());
        vt.device="auto";vt.codec="hevc";vt.format="mov";vt.speed=2;
        const auto deep=commandFor(m,vt,hevc,"out");
        CHECK(argument(deep,"-pix_fmt")=="p010le"&&argument(deep,"-profile:v")=="main10");
        CHECK(argument(deep,"-tag:v")=="hvc1"&&argument(deep,"-prio_speed")=="0");
        vt.chroma="422";
        CHECK(candidates(m,vt)==QStringList({hevc,"libx265"}));
        const auto studio=commandFor(m,vt,hevc,"out");
        CHECK(argument(studio,"-pix_fmt")=="p210le"&&argument(studio,"-profile:v")=="main42210");
        vt.depth=8;
        CHECK(candidates(m,vt)==QStringList{"libx265"});
        auto av1=fromPreset(4);
        CHECK(candidates(m,av1)==QStringList{"libsvtav1"});
        const auto autoSize=estimateSize(m,av1);
        av1.device="cpu";
        CHECK(autoSize.valid()&&autoSize.expected==estimateSize(m,av1).expected);
    }
#endif
    QTemporaryDir d;
    CHECK(d.isValid());
    QFile original(d.filePath("视频.mp4"));
    CHECK(original.open(QIODevice::WriteOnly));original.close();
    CHECK(outputPath(d.path(),"视频","mp4")==d.filePath("视频 (2).mp4"));
    if (argc < 3) return 0;
    QProcess probe;
    const QString path=app.arguments()[1];
    probe.start(tool("ffprobe"),probeArguments(path));
    CHECK(probe.waitForFinished(15000));
    auto real=parseMedia(probe.readAllStandardOutput(),path,err);
    CHECK(real);
    if (real->reportedTsDuration) {
        probe.start(tool("ffmpeg"),transportScanArguments(*real));
        CHECK(probe.waitForFinished(120000) && probe.exitCode()==0);
        TransportScan timeline;
        timeline.feed(probe.readAllStandardOutput());
        timeline.apply(*real);
    }
    const auto mode=app.arguments().value(5);
    const bool checkTimeline=mode.startsWith("duration=");
    if (checkTimeline) {
        const double expected=mode.mid(9).toDouble();
        qInfo()<<"duration"<<real->duration<<"expected"<<expected;
        CHECK(expected>0 && qAbs(real->duration-expected)<.25);
    }
    Runner worker;
    const bool uncertain=mode=="unknown" || mode=="underreported";
    if (uncertain) real->duration=mode=="unknown"?0:2;
    bool elapsedShown=false;
    QObject::connect(&worker,&Runner::progress,&app,[&](int pct,const QString &detail){
        if (checkTimeline) qInfo().noquote()<<pct<<detail;
        if (pct<0 && detail.contains("00:")) elapsedShown=true;
    });
    QObject::connect(&worker,&Runner::completed,&app,[&](bool ok,QString msg,QString dest){
        qInfo().noquote()<<msg<<dest<<worker.diagnostics();
        if (uncertain && !elapsedShown) qCritical()<<"Missing elapsed-time fallback";
        app.exit(ok && (!uncertain || elapsedShown) ? 0 : 1);
    });
    o=fromPreset(argc>=4 ? app.arguments()[3].toInt() : 0);
    o.device=argc>=5 ? app.arguments()[4] : "cpu";
    if (argc>=6 && app.arguments()[5]=="tracks") {
        o.audioTracks.clear();
        for(const auto &a:real->audio) o.audioTracks<<a.index;
        for(const auto &s:real->subtitles) o.subtitles<<s.index;
    }
    if (argc>=6 && app.arguments()[5]=="size") {o.mode=Mode::Size;o.targetMB=1;}
    if (argc>=6 && (app.arguments()[5]=="deep" || app.arguments()[5]=="deep422")) {
        o.depth=10;o.height=240;o.fps=24;o.matrix="bt709";o.gop=24;
        if (app.arguments()[5]=="deep422") o.chroma="422";
    }
    if (argc>=6 && app.arguments()[5]=="mov") o.format="mov";
    if (argc>=6 && app.arguments()[5]=="mkv") o.format="mkv";
    if (argc>=6 && app.arguments()[5]=="copy") {o.codec="copy";o.audioCodec="copy";}
    if (argc>=6 && app.arguments()[5]=="4444") {o.prores="4";o.chroma="444";}
    if (argc>=6 && app.arguments()[5]=="bitrate") {o.mode=Mode::Bitrate;o.bitrate=750;o.audioTracks.clear();}
    if (argc>=6 && app.arguments()[5].startsWith("quality=")){
        o.quality=app.arguments()[5].mid(8).toInt();
        const auto estimate=estimateSize(*real,o);
        CHECK(estimate.valid());
        fprintf(stdout,"%.0f %.0f %.0f\n",estimate.expected,estimate.low,estimate.high);
    }
    worker.start(*real,o,app.arguments()[2]);
    QTimer::singleShot(checkTimeline?600000:120000,&app,[&]{app.exit(2);});
    return app.exec();
}
