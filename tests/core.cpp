// SPDX-License-Identifier: GPL-3.0-only
#include "encode.h"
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
         "side_data_list":[{"rotation":-90}],"avg_frame_rate":"30000/1001","pix_fmt":"yuv420p"},
        {"index":2,"codec_type":"audio","codec_name":"aac","channels":2},
        {"index":3,"codec_type":"audio","codec_name":"ac3","channels":2,"disposition":{"default":1}},
        {"index":4,"codec_type":"subtitle","codec_name":"hdmv_pgs_subtitle"}
    ]})","D:/测试 空格/样 片.mkv",err);
    CHECK(sample);
    auto m=*sample;
    CHECK(m.width==1080 && m.videoIndex==1 && m.height==1920);
    CHECK(m.defaultAudio()==3 && qAbs(m.fps-29.97)<.01);
    CHECK(!parseMedia("{}","bad.mp4",err));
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
    Runner worker;
    QObject::connect(&worker,&Runner::completed,&app,[&](bool ok,QString msg,QString dest){
        qInfo().noquote()<<msg<<dest<<worker.diagnostics();
        app.exit(ok ? 0 : 1);
    });
    o=fromPreset(argc>=4 ? app.arguments()[3].toInt() : 0);
    o.device=argc>=5 ? app.arguments()[4] : "cpu";
    if (argc>=6 && app.arguments()[5]=="tracks") {
        o.audioTracks.clear();
        for(const auto &a:real->audio) o.audioTracks<<a.index;
        for(const auto &s:real->subtitles) o.subtitles<<s.index;
    }
    if (argc>=6 && app.arguments()[5]=="size") {o.mode=Mode::Size;o.targetMB=1;}
    if (argc>=6 && app.arguments()[5]=="deep") {o.depth=10;o.height=240;o.fps=24;o.matrix="bt709";o.gop=24;}
    if (argc>=6 && app.arguments()[5]=="mov") o.format="mov";
    if (argc>=6 && app.arguments()[5]=="mkv") o.format="mkv";
    if (argc>=6 && app.arguments()[5]=="copy") {o.codec="copy";o.audioCodec="copy";}
    if (argc>=6 && app.arguments()[5]=="4444") {o.prores="4";o.chroma="444";}
    if (argc>=6 && app.arguments()[5]=="bitrate") {o.mode=Mode::Bitrate;o.bitrate=750;o.audioTracks.clear();}
    worker.start(*real,o,app.arguments()[2]);
    QTimer::singleShot(120000,&app,[&]{app.exit(2);});
    return app.exec();
}
