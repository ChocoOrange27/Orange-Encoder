// SPDX-License-Identifier: GPL-3.0-only
#include "material.h"

// Place thin, high-contrast features in a known local scene. Compare against
// a neutral render to separate refraction from the surface's own highlights.
bool checkOptics(){
    constexpr int w=144,h=60,padding=12;
    QImage plain(w+padding*2,h+padding*2,QImage::Format_RGB32);
    plain.fill(QColor(20,32,51));
    auto lined=plain.copy();
    QPainter marks(&lined);
    marks.fillRect(padding+7,0,7,lined.height(),QColor("#ee7044"));
    marks.fillRect(padding+70,0,5,lined.height(),QColor("#ee7044"));
    marks.end();
    auto render=[&](const QImage &source,oe::GlassRole role,qreal x=-1){
        QImage target(w,h,QImage::Format_ARGB32_Premultiplied);
        target.fill(Qt::transparent);
        QPainter p(&target);
        oe::paintGlass(p,QRectF(target.rect()),24,role,source,QPointF(x,0),x<0?0:1);
        p.end();
        return target;
    };
    using Role=oe::GlassRole;
    const auto blank=render(plain,Role::Bar),bar=render(lined,Role::Bar);
    if(qAlpha(bar.pixel(0,0))!=0||qAlpha(bar.pixel(70,h/2))!=255)return false;
    if(oe::reduceTransparency())return bar==blank;
    auto red=[](const QImage &img,int x){return qRed(img.pixel(x,h/2));};
    // A mark 7 points in from the edge bends toward the lip. The centre
    // retains its location and the denser popup diffuses the same details.
    if(red(bar,1)-red(blank,1)<25||red(bar,72)-red(blank,72)<50)return false;
    if(qAbs(red(bar,59)-red(blank,59))>3)return false;
    // Sample the same offset from an interior stripe. A uniform blur
    // would diffuse both marks equally, without the extra light at the lip.
    if(red(bar,1)-red(blank,1)<=red(bar,64)-red(blank,64)+20)return false;
    const auto menu=render(lined,Role::Menu);
    if(red(menu,72)-red(menu,50)>=red(bar,72)-red(bar,50))return false;
    auto left=render(plain,Role::Capsule,26),right=render(plain,Role::Capsule,118);
    return qRed(left.pixel(26,1))>qRed(right.pixel(26,1))&&
           qRed(right.pixel(118,1))>qRed(left.pixel(118,1));
}
