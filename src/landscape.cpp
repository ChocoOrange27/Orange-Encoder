// SPDX-License-Identifier: GPL-3.0-only
#include <QtGui/QColorSpace>
#include <QtGui/QPainter>
#include <initializer_list>

namespace oe {
namespace {
constexpr int width=1680,height=1110,shore=822;

// A fixed seed keeps the silhouette registered across appearance changes.
qreal noise(int i) {
    quint32 bits=quint32(i)*0x9e3779b9u;
    bits=(bits^(bits>>16))*0x85ebca6bu;
    return qreal((bits^(bits>>13))&65535)/32768.-1;
}

qreal ridge(int x,int seed){
    qreal sum=0;
    qreal amplitude=46.;
    for(int span=128;span>=1;span>>=1){
        const int index=seed+span*91+x/span;
        const qreal t=qreal(x%span)/span;
        sum+=(noise(index)*(1-t)+noise(index+1)*t)*amplitude;
        amplitude*=.58;
    }
    return sum;
}
} // namespace

QImage landscape(bool dark){
    QImage scene(width,height,QImage::Format_RGB32);
    scene.setColorSpace(QColorSpace::SRgb);
    QPainter p(&scene);
    p.setRenderHint(QPainter::Antialiasing);
    const auto tint=[dark](const char *d,const char *l){return QColor(dark?d:l);};
    QLinearGradient sky(0,0,0,shore);
    sky.setColorAt(0,tint("#0b2236","#b1d4e8"));
    sky.setColorAt(.53,tint("#234867","#deeaf0"));
    sky.setColorAt(.84,tint("#877b83","#fff0dd"));
    sky.setColorAt(1,tint("#f6af77","#ffeacb"));
    p.fillRect(scene.rect(),sky);
    // The low sun also spills onto the nearer slopes, with less diffusion.
    auto haze=[&](int rx,int ry,int strength){
        p.save();p.translate(986,591);p.scale(rx,ry);
        QRadialGradient g(0,0,1);
        g.setColorAt(0,QColor(255,229,163,strength));
        g.setColorAt(.19,QColor(255,173,112,strength*4/5));
        g.setColorAt(.5,QColor(250,144,112,strength/3));
        g.setColorAt(1,QColor(255,180,138,0));
        p.fillRect(QRectF(-1,-1,2,2),g);
        p.restore();
    };
    haze(674,449,dark?199:129);

    // Small soft streaks of haze break up the sky above the sun.
    for(int i=0;i<34;++i){
        p.save();
        p.translate(930+noise(i+104)*415,514+noise(i+237)*169);
        p.scale(149+noise(i+29)*94,11+noise(i+81)*7);
        QRadialGradient g(0,0,1);
        g.setColorAt(0,QColor(255,218,180,17));
        g.setColorAt(1,QColor(255,215,180,0));
        p.fillRect(QRectF(-1,-1,2,2),g);
        p.restore();
    }

    // Draw successive headlands into the haze. The base picks up more
    // scattered light than the crest, especially along the distant shore.
    int seed=0;
    auto range=[&](std::initializer_list<QPoint> points,qreal rough,QColor top,QColor base,int floor){
        seed+=191;
        QPolygonF silhouette;
        QPoint a=*points.begin();
        silhouette<<QPointF(a.x(),floor);
        for(QPoint b:points){
            for(int x=a.x();x<b.x();++x){
                const qreal f=qreal(x-a.x())/(b.x()-a.x());
                const qreal y=a.y()+(b.y()-a.y())*f+rough*ridge(x,seed);
                silhouette<<QPointF(x,qMin(y,qreal(floor)));
            }
            a=b;
        }
        silhouette<<QPointF(a.x(),floor);
        QLinearGradient slope(0,silhouette.boundingRect().top(),0,floor);
        slope.setColorAt(0,top);slope.setColorAt(.42,top);slope.setColorAt(1,base);
        p.setPen(Qt::NoPen);p.setBrush(slope);
        p.drawPolygon(silhouette);
        if(floor>shore&&floor<height){
            p.save();p.translate(0,floor);p.scale(1,-.75);p.translate(0,-floor);
            QLinearGradient echo(0,floor-160,0,floor);
            top.setAlpha(0);echo.setColorAt(0,top);
            top.setAlpha(109);echo.setColorAt(1,top);
            p.setBrush(echo);p.drawPolygon(silhouette);p.restore();
        }
    };
    range({{0,342},{172,410},{237,398},{515,576},{633,620},{730,577},{826,631},{979,597},
           {1156,395},{1218,456},{1415,266},{1680,401}},.78,
          tint("#354e6a","#abc5d6"),tint("#a18b90","#ffebd8"),shore);
    haze(476,218,dark?209:138);
    range({{0,405},{233,558},{436,604},{605,666},{897,737},{1040,711},{1214,584},
           {1334,466},{1550,330},{1680,258}},.51,
          tint("#193e5b","#87adc8"),tint("#758695","#e4e6e4"),shore);
    range({{0,494},{163,532},{299,645},{387,640},{609,765},{825,842}},.38,
          tint("#14344a","#80a4b7"),tint("#426478","#c2d9dd"),shore);
    range({{836,842},{1050,746},{1245,676},{1444,508},{1496,524},{1680,416}},.62,
          tint("#13364e","#608ca9"),tint("#4c7387","#bcd9e2"),shore);
    haze(344,176,dark?111:75);

    // Blue-hour mist settles in the valley and hides the water line.
    QLinearGradient fog(0,shore-165,0,shore);
    QColor mist=tint("#adb4c2","#fff1da");
    mist.setAlpha(0);fog.setColorAt(0,mist);
    mist.setAlpha(dark?67:114);fog.setColorAt(1,mist);
    p.fillRect(0,shore-165,width,165,fog);

    // Reflect the ridges across rippled water. Perspective stretches the
    // reflection towards the viewer and widens the glints in the foreground.
    p.end();
    const auto *pixels=reinterpret_cast<const QRgb*>(scene.constBits());
    for(int y=shore;y<height;++y){
        const qreal depth=qreal(y-shore)/(height-shore);
        const int offset=int(noise(y)*(3+depth*25));
        auto *line=reinterpret_cast<QRgb*>(scene.scanLine(y));
        for(int x=0;x<width;++x){
            const qreal n=noise(x/19+100*y);
            const qreal wave=n+(noise(x/19+100*y+1)-n)*(x%19)/19.;
            const int sample=qBound(0,shore-int((y-shore)*.81+wave*(3+depth*13))+offset,shore-1);
            const QRgb color=pixels[sample*width+x];
            const int v=int((noise(y*7)+wave)*3);
            line[x]=qRgb(qBound(0,qRed(color)+v,255),qBound(0,qGreen(color)+v,255),qBound(0,qBlue(color)+v,255));
        }
    }
    p.begin(&scene);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient water(0,shore,0,height);
    QColor lake=tint("#275270","#9bc3d9");
    lake.setAlpha(19);water.setColorAt(0,lake);
    lake.setAlpha(165);water.setColorAt(1,lake);
    p.fillRect(0,shore,width,height-shore,water);
    range({{0,668},{135,747},{322,830},{405,846},{484,899},{604,924},{752,970}},.26,
          tint("#0b2338","#6291a6"),tint("#193d50","#85afc2"),963);
    range({{942,935},{1223,855},{1304,780},{1427,764},{1551,691},{1680,634}},.34,
          tint("#092336","#6496ae"),tint("#21455b","#9ec1cf"),927);
    range({{0,809},{90,864},{195,938},{261,944},{379,1022},{642,1125}},.35,
          tint("#071926","#486f85"),tint("#0d2432","#6797a8"),height);
    range({{1140,1120},{1261,1026},{1411,973},{1545,865},{1680,812}},.39,
          tint("#091f2e","#517a8e"),tint("#0a1d2a","#689bac"),height);
    // Keep a quiet region for the welcome text, separate from the sunlight.
    p.translate(490,661);p.scale(551,478);
    QRadialGradient shade(0,0,1);
    QColor veil=tint("#07172e","#fff8ef");
    veil.setAlpha(dark?111:58);shade.setColorAt(0,veil);
    veil.setAlpha(dark?95:53);shade.setColorAt(.47,veil);
    veil.setAlpha(0);shade.setColorAt(.96,veil);
    p.fillRect(QRectF(-1,-1,2,2),shade);
    p.end();
    return scene;
}
} // namespace oe
