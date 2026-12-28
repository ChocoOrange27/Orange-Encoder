// SPDX-License-Identifier: GPL-3.0-only
#include "packagedownload.h"
#include "updateclient.h"
#include "update-network.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <algorithm>

#define REQUIRE(expr) do{if(!(expr)){qCritical()<<"Failed at line"<<__LINE__<<#expr;return 1;}}while(false)

namespace {
constexpr qint64 block=2*1024*1024;
constexpr qint64 size=5*block+137;
QByteArray span(int part){
    const auto begin=part*block;
    return QByteArray::number(begin)+"-"+QByteArray::number(qMin(begin+block,size)-1);
}
QByteArray contentRange(int part){
    return "bytes "+span(part)+"/"+QByteArray::number(size);
}
template<class Predicate> bool waitFor(Predicate ready){
    QElapsedTimer clock;
    clock.start();
    while(!ready()&&clock.elapsed()<5000){
        QCoreApplication::processEvents();
        QThread::msleep(5);
    }
    return ready();
}

// The package transport receives an already authenticated digest. Give each
// range different bytes so a misplaced or duplicated part changes that digest.
struct Trial {
    QTemporaryDir dir;
    const QString path=dir.filePath("update.bin");
    test::Network net;
    QList<qint64> progress;
    QList<int> modes;
    int errors=0,done=0;
    oe::PackageDownload download{&net};
    explicit Trial(const oe::Release &release,int limit=4){
        QObject::connect(&download,&oe::PackageDownload::progress,[this](qint64 n){progress.append(n);});
        QObject::connect(&download,&oe::PackageDownload::transferMode,[this](int n){modes.append(n);});
        QObject::connect(&download,&oe::PackageDownload::failed,[this](const QString &){++errors;});
        QObject::connect(&download,&oe::PackageDownload::downloaded,[this]{++done;});
        download.setMaxConnections(limit);
        download.start(release,path);
    }
    test::Reply *part(int index) const {
        for(auto *r:net.pending())
            if(r->request().rawHeader("Range")=="bytes="+span(index))return r;
        return nullptr;
    }
    bool deliver(int index,const QByteArray &payload){
        auto *r=part(index);
        if(!r||net.pending().size()>4)return false;
        const auto bytes=payload.mid(index*block,block);
        r->headers(206,contentRange(index),bytes.size());
        r->chunk(bytes.left(71));
        r->finish(bytes.mid(71));
        return true;
    }
    bool success(const QByteArray &payload) const {
        QFile f(path);
        return done==1&&!errors&&net.pending().isEmpty()&&!progress.isEmpty()
            &&progress.last()==size&&f.open(QIODevice::ReadOnly)&&f.readAll()==payload;
    }
    bool clean() const {
        return !done&&net.pending().isEmpty()&&QDir(dir.path()).isEmpty();
    }
};
}

int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    QByteArray payload;
    for(int i=0;i<6;++i)payload+=QByteArray(qMin(block,size-i*block),char('a'+i));
    const oe::Release release{"1.2.3","update.bin",size,QCryptographicHash::hash(payload,QCryptographicHash::Sha256)};
    {
        Trial t(release,1);
        REQUIRE(!t.net.current->request().hasRawHeader("Range"));
        t.net.current->finish(payload);
        REQUIRE(t.modes==QList<int>{1}&&t.net.requests==1&&t.success(payload));
    }
    for(int status:{416,501}){
        Trial t(release);
        REQUIRE(t.part(0));
        t.part(0)->finish({},status);
        REQUIRE(t.net.requests==2&&!t.net.current->request().hasRawHeader("Range"));
        t.net.current->finish(payload);
        REQUIRE(t.modes.last()==1&&t.success(payload));
    }
    {
        Trial t(release);
        REQUIRE(t.deliver(0,payload)&&t.part(2));
        t.part(2)->finish({},429);
        REQUIRE(t.errors==1&&t.clean());
    }
    {
        Trial t(release);
        REQUIRE(t.dir.isValid()&&t.net.requests==1&&t.part(0));
        REQUIRE(t.deliver(0,payload));
        REQUIRE(t.modes.contains(4)&&t.part(1)&&t.part(2)&&t.part(3));
        REQUIRE(t.deliver(3,payload)&&t.deliver(1,payload)&&t.deliver(2,payload));
        REQUIRE(t.deliver(5,payload));
        REQUIRE(!t.done&&!QFile::exists(t.path));
        REQUIRE(t.deliver(4,payload));
        REQUIRE(t.net.requests==6&&t.success(payload));
        REQUIRE(std::is_sorted(t.progress.begin(),t.progress.end()));
    }
    {
        // A server ignoring the initial Range already sent the whole file.
        Trial t(release);
        REQUIRE(t.part(0));
        auto *r=t.part(0);
        r->headers(200,{},size);
        r->chunk(payload.left(123));
        r->finish(payload.mid(123));
        REQUIRE(t.net.requests==1&&!t.modes.isEmpty()&&t.modes.last()==1&&t.success(payload));
    }
    {
        // If a later range is ignored, discard all partial bytes before retry.
        Trial t(release);
        REQUIRE(t.deliver(0,payload)&&t.part(2));
        t.part(2)->finish(payload,200);
        REQUIRE(t.net.pending().size()==1&&!t.modes.isEmpty()&&t.modes.last()==1);
        auto *whole=t.net.pending().first();
        REQUIRE(!whole->request().hasRawHeader("Range"));
        whole->finish(payload);
        REQUIRE(t.success(payload));
    }
    {
        Trial t(release);
        REQUIRE(t.deliver(0,payload)&&t.part(1)&&t.part(2));
        t.part(2)->headers(206,contentRange(2),block);
        t.part(2)->chunk(payload.mid(2*block,3333));
        const auto active=t.net.pending();
        t.download.cancel();
        REQUIRE(std::all_of(active.begin(),active.end(),[](test::Reply *r){return r->aborted;}));
        REQUIRE(!t.errors&&t.clean());
    }
    {
        Trial t(release);
        REQUIRE(t.deliver(0,payload)&&t.part(1));
        auto *r=t.part(1);
        REQUIRE(r->request().attribute(QNetworkRequest::RedirectPolicyAttribute).toInt()
                ==QNetworkRequest::UserVerifiedRedirectPolicy);
        emit r->redirected(QUrl("https://release-assets.githubusercontent.com.evil.invalid/x"));
        REQUIRE(!r->allowed&&t.errors==1&&t.clean());
    }
    for(const auto &invalid:{QByteArray(),contentRange(2),contentRange(1)+"0",QByteArray("bytes */123")}){
        Trial t(release);
        REQUIRE(t.deliver(0,payload)&&t.part(1));
        auto *r=t.part(1);
        r->headers(206,invalid,block);
        r->finish(payload.mid(block,block));
        REQUIRE(t.errors==1&&t.clean());
    }
    {
        Trial t(release);
        REQUIRE(t.deliver(0,payload)&&t.part(1));
        auto *r=t.part(1);
        r->headers(206,contentRange(1));
        r->finish(payload.mid(block,block+1));
        REQUIRE(t.errors==1&&t.clean());
    }
    {
        Trial t(release);
        auto corrupted=payload;
        corrupted[block+42]='x';
        for(int i=0;i<6;++i)REQUIRE(t.deliver(i,corrupted));
        REQUIRE(t.errors==1&&t.clean());
    }
    {
        Trial t(release);
        REQUIRE(t.deliver(0,payload)&&t.part(1)&&t.part(2));
        auto *failed=t.part(2);
        failed->headers(206,contentRange(2),block);
        failed->chunk(payload.mid(2*block,1337));
        failed->interrupt(QNetworkReply::TimeoutError);
        REQUIRE(t.deliver(1,payload)&&t.deliver(3,payload));
        REQUIRE(waitFor([&]{return t.part(2);}));
        REQUIRE(t.deliver(2,payload)&&t.deliver(4,payload)&&t.deliver(5,payload));
        REQUIRE(t.net.requests==7&&t.success(payload));
        REQUIRE(std::is_sorted(t.progress.begin(),t.progress.end()));
    }
    {
        Trial t(release);
        REQUIRE(t.deliver(0,payload)&&t.part(1));
        const auto initial=t.net.requests;
        for(int attempt=0;attempt<3;++attempt){
            REQUIRE(waitFor([&]{return t.part(1);}));
            t.part(1)->finish("busy",503);
        }
        REQUIRE(t.net.requests==initial+2&&t.errors==1&&t.clean());
    }
    {
        Trial t(release);
        REQUIRE(t.deliver(0,payload)&&t.part(1));
        t.part(1)->interrupt(QNetworkReply::RemoteHostClosedError);
        t.download.cancel();
        t.download.setMaxConnections(1);
        t.download.start(release,t.path);
        const auto requests=t.net.requests;
        QElapsedTimer timer;timer.start();
        REQUIRE(waitFor([&]{return timer.elapsed()>350;}));
        REQUIRE(t.net.requests==requests&&t.net.pending().size()==1);
        t.net.current->finish(payload);
        REQUIRE(!t.errors&&t.success(payload));
    }
    return 0;
}
