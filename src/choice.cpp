// SPDX-License-Identifier: GPL-3.0-only
#include "ui.h"
#include "encode.h"
#include "glass.h"
#include "material.h"
#ifdef Q_OS_WIN
#include "fluent.h"
#include <QRandomGenerator>
#endif

namespace oe {
namespace {
constexpr int presetRole=Qt::UserRole+2;
#ifdef Q_OS_WIN
constexpr int shadow=10, padding=4, margin=shadow+padding;
constexpr int presetHeight=36, optionHeight=32;
#else
constexpr int shadow=10, padding=6, margin=shadow+padding;
constexpr int presetHeight=41, optionHeight=34;

QColor tone(const char *night,const char *day){return QColor(darkMode()?night:day);}
#endif

void presetIcon(QPainter &p,QPointF center,const QString &key,bool field){
    p.save();
    p.translate(center);
#ifdef Q_OS_WIN
    const auto color=field?fluent::text():fluent::muted();
    p.scale(.9,.9);
#else
    QColor color=tone("#ffb068","#c5510b");
    if(key=="mp4hevc")color=tone("#6fdec3","#058067");
    if(key.startsWith("mkv"))color=tone("#c9adff","#7b50c8");
    if(key.startsWith("webm"))color=tone("#87c9ff","#176bb9");
    if(key.startsWith("mov"))color=tone("#ffabc1","#b94065");
    if(key.isEmpty())color=tone("#c2c7d9","#535e75");
    if(!field){
        auto tile=color;tile.setAlpha(darkMode()?31:24);
        p.setBrush(tile);p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(-14,-14,28,28),8,8);
    }
#endif
    p.setPen(QPen(color,1.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    auto line=[&](int x,int y,int x2,int y2){p.drawLine(x,y,x2,y2);};
    if(key=="mp4h264"){
        p.drawPolygon(QPolygon{{-8,-1},{7,-7},{2,8},{-1,2}});
        line(-1,2,6,-6);
    }else if(key=="mp4hevc"){
        for(int i=0;i<2;++i){
            line(-7,-7,-2,-2);line(-7,-2,-2,-2);line(-2,-7,-2,-2);p.rotate(180);
        }
    }else if(key.startsWith("mkv")){
        p.drawPolygon(QPolygon{{-8,-3},{0,-7},{8,-3},{0,1}});
        for(int i:{0,4})p.drawPolyline(QPolygon{{-7,i},{0,i+4},{7,i}});
    }else if(key.startsWith("webm")){
        p.drawEllipse(QPointF(),7.5,7.5);
        p.drawEllipse(QPointF(),3.2,7.5);line(-7,0,7,0);
    }else if(key=="movprores"){
        p.drawRoundedRect(QRectF(-7,-6,14,13),2,2);
        line(-7,-1,7,-1);line(-4,-6,-1,-1);line(1,-6,4,-1);
    }else if(key=="movh264"){
        for(int i=0;i<2;++i){
            line(-7,-3,7,-3);line(4,-6,7,-3);p.rotate(180);
        }
    }else {
        for(int y:{-5,0,5}){
            const int x=y?3:-3;
            line(-7,y,x-2,y);line(x+2,y,7,y);p.drawEllipse(QPoint(x,y),2,2);
        }
    }
    p.restore();
}

// Keep a single label for Qt and screen readers, and align the menu columns
// for quick visual comparison.
void paintPreset(QPainter &p,QRect r,const QStringList &data,bool selected,bool field){
    const int mid=r.center().y();
#ifdef Q_OS_WIN
    presetIcon(p,QPointF(r.left()+10,mid),data.at(3),field);
    QFont f=p.font();
    f.setPixelSize(13);f.setWeight(selected?QFont::DemiBold:QFont::Normal);
    p.setFont(f);p.setPen(fluent::text());
    const auto name=r.adjusted(28,0,-102,0);
    p.drawText(name,Qt::AlignVCenter|Qt::AlignLeft,p.fontMetrics().elidedText(data.at(0),Qt::ElideRight,name.width()));
    f.setPixelSize(12);f.setWeight(QFont::Normal);p.setFont(f);
    p.setPen(fluent::muted());
    if(field){
        p.drawText(r,Qt::AlignVCenter|Qt::AlignRight,data.at(1)+" · "+data.at(2));
    }else{
        const QRect codec(r.right()-48,r.top(),49,r.height());
        p.drawText(codec.translated(-49,0),Qt::AlignLeft|Qt::AlignVCenter,data.at(1));
        p.drawText(codec,Qt::AlignLeft|Qt::AlignVCenter,data.at(2));
    }
#else
    const auto ink=selected?tone("#ffc288","#a13d02"):tone("#f6f7fd","#1e2739");
    const auto secondary=selected?tone("#ffcc9e","#99400a"):tone("#c3cadb","#546078");
    const int iconX=r.left()+(field?11:16);
    presetIcon(p,QPointF(iconX,mid),data.at(3),field);
    QFont f=p.font();
    f.setPixelSize(13);f.setWeight(QFont::DemiBold);p.setFont(f);
    p.setPen(ink);
    const int start=iconX+(field?19:25);
    const int codecX=r.right()-54;
    const QRect pill(codecX-58,mid-10,48,21);
    const QRect name(start,r.y(),pill.left()-start-5,r.height());
    p.drawText(name,Qt::AlignVCenter|Qt::AlignLeft,p.fontMetrics().elidedText(data.at(0),Qt::ElideRight,name.width()));
    QColor tint=secondary;tint.setAlpha(darkMode()?26:18);
    p.setPen(Qt::NoPen);p.setBrush(tint);p.drawRoundedRect(pill,6,6);
    f.setPixelSize(12);p.setFont(f);
    p.setPen(secondary);p.drawText(pill,Qt::AlignCenter,data.at(1));
    f.setWeight(QFont::Medium);p.setFont(f);
    p.drawText(QRect(codecX,r.y(),56,r.height()),Qt::AlignLeft|Qt::AlignVCenter,data.at(2));
#endif
}

class OptionsDelegate final : public QStyledItemDelegate {
public:
    explicit OptionsDelegate(QComboBox *c):QStyledItemDelegate(c),box(c){}
    qreal lift=0;
    QSize sizeHint(const QStyleOptionViewItem &o,const QModelIndex &index) const override {
        if(index.data(presetRole).isValid())return {244,presetHeight};
        return {o.fontMetrics.horizontalAdvance(index.data().toString())+43,optionHeight};
    }
    void paint(QPainter *p,const QStyleOptionViewItem &o,const QModelIndex &index) const override {
        p->save();p->setRenderHint(QPainter::Antialiasing);
        if(lift){
            p->translate(0,4*lift);
            p->setOpacity(1-.45*qAbs(lift));
        }
        const bool checked=index.row()==box->currentIndex();
        const bool active=o.state.testFlag(QStyle::State_Selected);
        const auto r=o.rect.adjusted(0,1,0,-1);
#ifdef Q_OS_WIN
        const auto ink=fluent::text();
        const auto accent=ink;
        if(checked||active){
            const bool contrast=fluent::highContrast();
            auto tint=contrast?fluent::card():fluent::hover();
            if(!contrast&&active)tint.setAlpha(qMin(255,tint.alpha()+10));
            p->setBrush(tint);
            p->setPen(active&&contrast?QPen(ink,2):QPen(Qt::NoPen));
            p->drawRoundedRect(r,4,4);
        }
        if(checked){
            p->setBrush(fluent::accent());p->setPen(Qt::NoPen);
            p->drawRoundedRect(QRectF(r.x(),r.center().y()-8,3,16),1.5,1.5);
        }
#else
        const auto accent=tone("#ffbd83","#933600");
        const auto ink=checked?accent:tone("#ecf0fa","#242b3b");
        if(checked||active){
            const bool dark=darkMode();
            // Only the menu surface refracts. The focus and selection bands
            // sit inside it, with the checkmark identifying the chosen item.
            QColor tint=checked?tone("#ff9548","#ff8a30"):tone("#e4ecff","#365776");
            tint.setAlpha(checked?(active?51:31):(dark?31:24));
            p->setBrush(tint);p->setPen(Qt::NoPen);
            p->drawRoundedRect(r,12,12);
        }
#endif
        const auto data=index.data(presetRole).toStringList();
        if(!index.flags().testFlag(Qt::ItemIsEnabled))p->setOpacity(p->opacity()*.48);
        if(!data.isEmpty()){
            paintPreset(*p,r.adjusted(7,0,-31,0),data,checked,false);
        }else{
            p->setPen(ink);
            auto font=o.font;
            font.setWeight(checked?QFont::DemiBold:QFont::Normal);p->setFont(font);
            const auto label=r.adjusted(10,0,-26,0);
            p->drawText(label,Qt::AlignVCenter|Qt::AlignLeft,
                p->fontMetrics().elidedText(index.data().toString(),Qt::ElideRight,label.width()));
        }
        if(checked){
            p->translate(r.right()-15,r.center().y());
            p->setPen(QPen(accent,2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p->drawPolyline(QPolygonF{{-5,0},{-1.5,3.5},{5,-4}});
        }
        p->restore();
    }
private:
    QComboBox *box;
};

#ifdef Q_OS_WIN
// The layered Qt popup must keep its transparent shadow margins. Build the
// in-app acrylic inside that surface once on opening, in logical pixels.
void paintAcrylic(QPainter &p,const QRect &edge,const QImage &behind){
    constexpr int radius=8;
    if(!fluent::highContrast()){
        for(int i=shadow-3;i>0;--i){
            p.setBrush(QColor(0,0,0,12-i));
            p.drawRoundedRect(edge.adjusted(-i,2-i,i,2+i),radius+i,radius+i);
        }
    }
    QPainterPath panel;
    panel.addRoundedRect(QRectF(edge),radius,radius);
    auto tint=fluent::card();
    if(!behind.isNull()){
        const auto reduced=(behind.size()/14).expandedTo(QSize(2,2));
        const auto blur=behind.scaled(reduced,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        p.save();
        p.setClipPath(panel);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(edge.adjusted(-12,-12,12,12),blur);
        tint.setAlpha(darkMode()?193:209);
        p.fillPath(panel,tint);
        // A constant fine grain avoids shimmer while navigating menu rows.
        static const QImage grain=[]{
            QImage tile(64,64,QImage::Format_ARGB32_Premultiplied);
            QRandomGenerator rng(1234);
            for(int y=0;y<tile.height();++y)
                for(int x=0;x<tile.width();++x){
                    const int shade=rng.bounded(-4,5);
                    const int white=qMax(0,shade);
                    tile.setPixel(x,y,qRgba(white,white,white,qAbs(shade)));
                }
            return tile;
        }();
        p.fillPath(panel,QBrush(grain));
        p.restore();
    }else{
        tint.setAlpha(255);
        p.fillPath(panel,tint);
    }
    p.setPen(QPen(fluent::highContrast()?fluent::text():fluent::line(),1));
    p.setBrush(Qt::NoBrush);
    p.drawPath(panel);
}
#endif

// A popup can extend past the application. Sample only our own widget tree,
// filling any overhang with the base colour. Never sample the user's display.
QPixmap menuSurface(QWidget *owner,QWidget *menu){
    const QRect edge=menu->rect().adjusted(shadow,shadow,-shadow,-shadow);
    QImage behind;
    if(!reduceTransparency()){
        const auto origin=owner->mapFromGlobal(menu->mapToGlobal(QPoint()));
        const auto area=edge.adjusted(-12,-12,12,12).translated(origin);
        const auto overlap=owner->rect().intersected(area);
        behind=QImage(area.size(),QImage::Format_RGB32);
#ifdef Q_OS_WIN
        behind.fill(fluent::base());
#else
        behind.fill(owner->palette().color(QPalette::Window));
#endif
        if(!overlap.isEmpty()){
            QPainter sample(&behind);
            sample.setRenderHint(QPainter::SmoothPixmapTransform);
            sample.drawPixmap(overlap.topLeft()-area.topLeft(),owner->grab(overlap));
        }
    }
    const qreal scale=qMin(2.,menu->devicePixelRatioF());
    QPixmap surface(menu->size()*scale);
    surface.setDevicePixelRatio(scale);
    surface.fill(Qt::transparent);
    QPainter p(&surface);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
#ifdef Q_OS_WIN
    paintAcrylic(p,edge,behind);
#else
    for(int i=shadow-3;i>0;--i){
        p.setBrush(QColor(5,17,35,darkMode()?10:6));
        p.drawRoundedRect(edge.adjusted(-i,2-i,i,2+i),18+i,18+i);
    }
    paintGlass(p,edge,18,GlassRole::Menu,behind);
#endif
    p.end();
    return surface;
}

// Keep Qt's popup, model and selection machinery. Only the panel, row delegate
// and position change, so keyboard navigation and dismissal remain native.
class Choice final : public QComboBox {
    QPointer<QWidget> popup;
    OptionsDelegate *options=nullptr;
    QPixmap surface;
    QVariantAnimation opening;
    void paintMenu(){
        QPainter p(popup);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(popup->rect(),Qt::transparent);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        if(surface.isNull())return;
        // Grow away from the trigger. Only the paint transform changes, so
        // mouse hit testing and keyboard selection work from the first frame.
        const qreal lift=options->lift, inset=4*qAbs(lift);
        QRectF area(popup->rect());
        area.adjust(inset,lift>0?2*inset:0,-inset,lift<0?-2*inset:0);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawPixmap(area,surface,surface.rect());
    }
    void placeMenu(){
        const QPoint anchor=mapToGlobal(QPoint());
        const auto *display=QGuiApplication::screenAt(anchor);
        auto screenRect=(display?display:screen())->availableGeometry();
        // A hidden or virtual test window may exceed the offscreen display.
        if(window()->testAttribute(Qt::WA_DontShowOnScreen)||qApp->platformName()=="offscreen")
            screenRect=QRect(window()->mapToGlobal(QPoint()),window()->size());
        const int above=anchor.y()-screenRect.top();
        const int below=screenRect.bottom()+1-anchor.y()-height();
        const int desired=qMin(count(),maxVisibleItems())*view()->sizeHintForRow(0)+2*margin;
        const bool up=desired>below&&above>below;
        const int h=qMin(desired,qMax(above,below));
        const int w=qMin(screenRect.width(),qMax(width()+shadow*2,view()->sizeHintForColumn(0)+2*margin+9));
        const int x=qBound(screenRect.left(),anchor.x()-shadow,screenRect.right()+1-w);
        popup->setGeometry(x,up?anchor.y()-h+4:anchor.y()+height()-4,w,h);
        surface=menuSurface(window(),popup);
        if(!reduceGlassMotion()&&style()->styleHint(QStyle::SH_Widget_Animate)){
            options->lift=up?1.:-1.;
            opening.setStartValue(options->lift);
            opening.start();
        }
    }
public:
    Choice(){
        opening.setDuration(140);
        opening.setEasingCurve(QEasingCurve::OutCubic);
        opening.setEndValue(0.);
        connect(&opening,&QVariantAnimation::valueChanged,this,[this](const QVariant &amount){
            options->lift=amount.toReal();
            if(popup)popup->update();
            update();
        });
    }
protected:
    void showPopup() override {
        if(!count())return;
        auto *list=view();
        if(!popup){
            popup=list->window();
            auto flags=popup->windowFlags()|Qt::NoDropShadowWindowHint;
#ifdef Q_OS_WIN
            // Qt's Windows backing store needs a frameless window as well as
            // an alpha channel to composite the rounded popup's shadow.
            flags|=Qt::FramelessWindowHint;
#endif
            popup->setWindowFlags(flags);
            popup->setAttribute(Qt::WA_TranslucentBackground);
            popup->setAttribute(Qt::WA_DontShowOnScreen,window()->testAttribute(Qt::WA_DontShowOnScreen));
            popup->installEventFilter(this);
            options=new OptionsDelegate(this);
            setItemDelegate(options);
        }
        if(auto *frame=qobject_cast<QFrame*>(popup.data()))frame->setFrameShape(QFrame::NoFrame);
        popup->setContentsMargins(margin,margin,margin,margin);
        list->setAutoFillBackground(false);
        list->viewport()->setAutoFillBackground(false);
        list->setMouseTracking(true);
        list->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->viewport()->setCursor(Qt::PointingHandCursor);
        QComboBox::showPopup();
    }
    bool eventFilter(QObject *obj,QEvent *e) override {
        if(obj==popup){
            if(e->type()==QEvent::Paint){paintMenu();return true;}
            if(e->type()==QEvent::Show)placeMenu();
            if(e->type()==QEvent::Hide){
                opening.stop();
                options->lift=0;
                surface={};
                update();
            }
        }
        return QComboBox::eventFilter(obj,e);
    }
    void initStyleOption(QStyleOptionComboBox *option) const override {
        QComboBox::initStyleOption(option);
        auto label=currentData(Qt::UserRole+1).toString();
        if(!label.isEmpty())option->currentText=label;
    }
    void paintEvent(QPaintEvent *event) override {
        const auto data=currentData(presetRole).toStringList();
        if(data.isEmpty())QComboBox::paintEvent(event);
        QStylePainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool opened=popup&&popup->isVisible();
        if(!data.isEmpty()){
            QStyleOptionComboBox opt;initStyleOption(&opt);
            p.drawComplexControl(QStyle::CC_ComboBox,opt);
        }
#ifdef Q_OS_WIN
        if(!isEnabled())p.setOpacity(.5);
        if(!data.isEmpty())paintPreset(p,rect().adjusted(10,0,-35,0),data,false,true);
        p.setPen(QPen(opened?fluent::text():fluent::muted(),1.3,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
#else
        if(!data.isEmpty())paintPreset(p,rect().adjusted(16,0,-37,0),data,false,true);
        p.setPen(QPen(opened?palette().color(QPalette::Highlight):palette().color(QPalette::PlaceholderText),
                      1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
#endif
        p.translate(width()-15,height()/2.);
        if(opened)p.rotate(180*(1.-qAbs(options->lift)));
        p.drawPolyline(QPolygonF{{-4.,-2.},{0.,2.},{4.,-2.}});
    }
    void wheelEvent(QWheelEvent *event) override {
        if(popup&&popup->isVisible())QComboBox::wheelEvent(event);
        else event->ignore();
    }
};
} // namespace

QComboBox *combo(){
    auto *c=new Choice;
    c->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    c->setMinimumContentsLength(1);
    c->setMaxVisibleItems(14);
    c->setCursor(Qt::PointingHandCursor);
    c->setFocusPolicy(Qt::StrongFocus);
    return c;
}

void addPresetItem(QComboBox *box,const QString &title,const QString &format,const QString &codec){
    const QString container=formatName(format),encoder=codecName(codec);
    box->addItem(title+"  ·  "+container+" / "+encoder);
    const QString icon=title=="自定义"?QString():format+codec;
    box->setItemData(box->count()-1,QStringList{title,container,encoder,icon},presetRole);
}
} // namespace oe
