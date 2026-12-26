// SPDX-License-Identifier: GPL-3.0-only
#include "estimate.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>

namespace oe {
bool VideoSamples::matches(const Options &o) const {
    const auto &s=settings;
    return !bitsPerSecond.isEmpty() && s.codec==o.codec && s.device==o.device &&
        s.height==o.height && s.fps==o.fps && s.depth==o.depth && s.chroma==o.chroma &&
        s.gop==o.gop && s.speed==o.speed && s.matrix==o.matrix;
}
void VideoSamples::record(const Options &o,double bitRate) {
    if(!std::isfinite(bitRate)||bitRate<=0)return;
    if(!matches(o))bitsPerSecond.clear();
    settings=o;
    bitsPerSecond.insert(o.quality,bitRate);
}

double previewVideoRate(const QByteArray &json,const Media &m,const Options &o){
    const auto doc=QJsonDocument::fromJson(json);
    const double duration=doc["format"]["duration"].toVariant().toDouble();
    const auto frames=doc["packets"].toArray();
    if(frames.isEmpty()||!std::isfinite(duration)||duration<=0||m.duration<=0)return 0;
    // The preview starts on a keyframe. Charging that whole keyframe every
    // 1.4 seconds overstates the rate for long, relatively static material.
    const double first=frames.first()["size"].toVariant().toDouble();
    double other=0;
    int keys=0;
    for(int i=0;i<frames.size();++i){
        const auto p=frames[i];
        if(p["flags"].toString().contains('K'))++keys;
        if(i)other+=p["size"].toVariant().toDouble();
    }
    if(keys!=1||frames.size()<2||m.duration<=duration||o.gop==1)
        return 8*(first+other)/duration;
    const double fps=frames.size()/duration;
    const double interval=o.gop>0?o.gop:qMin(250.,fps*6.);
    const double regular=other/(frames.size()-1);
    const double keyShare=qMin(1.,1./qMin(interval,m.duration*fps));
    return 8*fps*(regular+keyShare*(first-regular));
}

namespace {
// Heuristics for the first, instant estimate. These are not codec guarantees.
// Keep all rates in bits/s and convert to decimal bytes only at the end.
double relativeRate(const QString &codec) {
    if(codec=="hevc")return .72;
    if(codec=="av1")return .56;
    if(codec=="vp9")return .76;
    if(codec=="prores"||codec=="dnxhd"||codec=="rawvideo")return 18;
    if(codec=="mpeg2video"||codec=="mjpeg")return 2.5;
    return 1;
}
double trackRate(const Track &track){
    if(track.bitRate>0)return track.bitRate;
    const int channels=qBound(1,track.channels,32);
    if(track.codec.startsWith("pcm"))
        return (track.codec.contains("24")?24.:16.)*channels*(track.sampleRate>0?track.sampleRate:48000);
    return 80000.*channels;
}
double curve(int delta){
    return std::exp2(delta/(delta>0?8.7:7.));
}
double videoRate(const Media &m,const Options &o,double sourceRate) {
    const double fps=m.fps>0?m.fps:30.;
    const double pixels=double(m.width)*m.height;
    const double ref=5200000.*std::pow(pixels/(1920.*1080),.77)*std::pow(fps/30.,.66);
    const double normalized=sourceRate/relativeRate(m.codec);
    // Temper the influence of a very high source bitrate and avoid inflating
    // low-motion clips solely because they have a large frame size.
    const double base=qMin(normalized*1.20,ref*std::pow(qMin(4.,normalized/ref),.55));
    const double scale=o.height>0?qMin(1.,double(o.height)/m.height):1.;
    const double speed=o.fps>0?o.fps/fps:1.;
    // Auto can be software-only, e.g. AV1 on macOS.
    const bool cpu=o.device=="cpu"||(o.device=="auto"&&candidates(m,o).size()==1);
    const double hardware=cpu?.84:o.device=="qsv"?.96:o.device=="nvenc"?1.24:1.10;
    const double chroma=o.chroma=="444"?1.45:o.chroma=="422"?1.22:1.;
    const double precision=depthFor(m,o)>8?1.09:1.;
    const double intra=o.gop>0?1.+qMin(3.,4./o.gop):1.;
    const double preset=o.speed==0?1.10:o.speed==2?.95:1.;
    // A high input rate can be mostly grain in a nearly still scene. Coarse
    // quantization removes much of it. Downweight a single observation for
    // longer clips and for sources that are already very compact.
    double texture=1.;
    if(m.changedFraction>=0&&m.changedFraction<.012&&m.duration>=1.){
        const double weight=(1.-m.changedFraction/.012)*qMin(1.,normalized/(ref*.20))*
            qMin(1.,std::sqrt(8./m.duration));
        const double detail=1./(1.+std::exp((o.quality-balancedQuality(o.codec)+.5)/2.1));
        texture-=weight*.96*(1.-detail);
    }
    return base*relativeRate(o.codec)*curve(balancedQuality(o.codec)-o.quality)*
        std::pow(scale,1.54)*std::pow(speed,.66)*hardware*chroma*precision*intra*preset*texture;
}
double calibratedRate(const Media &m,const Options &o,double sourceRate,const QMap<int,double> &samples) {
    const int q=o.quality;
    if(samples.contains(q))return samples.value(q);
    const auto upper=samples.lowerBound(q);
    if(upper==samples.begin()||upper==samples.end()){
        // Keep the source's quality response outside the sampled interval.
        auto nearest=upper;
        if(nearest==samples.end())--nearest;
        Options anchor=o;anchor.quality=nearest.key();
        const double scale=videoRate(m,o,sourceRate)/videoRate(m,anchor,sourceRate);
        return nearest.value()*scale;
    }
    auto lower=upper;--lower;
    const double t=double(q-lower.key())/(upper.key()-lower.key());
    return lower.value()*std::pow(upper.value()/lower.value(),t);
}

QString percentText(double n){
    if(n>0 && n<.1)return "<0.1%";
    return QString::number(n,'f',n<10?1:0)+"%";
}
} // namespace

SizeEstimate estimateSize(const Media &m,const Options &o,const VideoSamples &samples){
    SizeEstimate result;
    if(o.mode!=Mode::Quality||o.codec=="copy"||o.codec=="prores")return result;
    result.outputs=1;
    result.original=m.bytes;
    result.unavailable=1;
    if(m.bytes<=0||!std::isfinite(m.duration)||m.duration<=0||m.width<=0||m.height<=0)
        return result;
    double inputAudio=0,outputAudio=0,subs=0;
    const auto ac=effectiveAudioCodec(o);
    const int preferred=m.defaultAudio();
    for(const auto &track:m.audio){
        const double rate=trackRate(track);
        inputAudio+=rate;
        if(o.audioTracks.contains(track.index)||(o.audioTracks.contains(-1)&&preferred==track.index)){
            if(ac=="copy" && o.format=="webm"&&track.codec!="vorbis"&&track.codec!="opus")return result;
            outputAudio+=ac=="copy"?rate:audioBitRate(track,o,ac);
        }
    }
    for(const auto &track:m.subtitles){
        if(!o.subtitles.contains(track.index))continue;
        const bool image=track.codec=="hdmv_pgs_subtitle"||track.codec=="dvd_subtitle"||track.codec=="dvb_subtitle";
        if(image&&o.format!="mkv")return result;
        subs+=track.bitRate>0?track.bitRate:(image?48000:1000);
    }
    const double total=m.bytes*8./m.duration;
    const double input=m.videoBitRate>0?m.videoBitRate:qMax(total*.05,total*.99-inputAudio);
    const bool calibrated=samples.matches(o);
    const double video=calibrated?calibratedRate(m,o,input,samples.bitsPerSecond):videoRate(m,o,input);
    const double videoBytes=video*m.duration/8.;
    const double fixed=(outputAudio+subs)*m.duration/8.+1024.;
    const double factor=o.format=="webm"||o.format=="mkv"?1.015:1.01;
    const double margin=calibrated?(samples.bitsPerSecond.contains(o.quality)?.30:.45):.58;
    result.expected=(videoBytes+fixed)*factor;
    result.low=(videoBytes*(1.-margin)+fixed*.92)*factor;
    result.high=(videoBytes*(1.+margin)+fixed*1.08)*factor;
    if(!std::isfinite(result.high)||result.low<=0||result.high>9.e18)return result;
    result.sampled=calibrated?1:0;
    result.unavailable=0;
    return result;
}
void SizeEstimate::include(const SizeEstimate &s,bool includeSource) {
    if(includeSource)original+=s.original;
    expected+=s.expected;low+=s.low;high+=s.high;
    outputs+=s.outputs;unavailable+=s.unavailable;sampled+=s.sampled;
}
QString SizeEstimate::change() const {
    if(!valid())return {};
    const double delta=percentage()-100;
    if(std::abs(delta)<.5)return "大小相近";
    return (delta<0?"节省 ":"增大 ")+percentText(std::abs(delta));
}
QString SizeEstimate::relativeSize() const {
    return valid()?"占原片 "+percentText(percentage()):QString();
}
QString estimateLabel(double bytes){
    if(!std::isfinite(bytes)||bytes<=0||bytes>9.e18)return "—";
    static const QStringList units{"B","KB","MB","GB","TB","PB","EB"};
    int i=0;while(bytes>=1000&&i<units.size()-1){bytes/=1000.;++i;}
    return QString::number(bytes,'f',i==0||bytes>=100?0:bytes<10?2:1)+" "+units[i];
}
} // namespace oe
