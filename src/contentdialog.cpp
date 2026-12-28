// SPDX-License-Identifier: GPL-3.0-only
#include "contentdialog.h"
#include "fluent.h"
#include "glass.h"
#include "ui.h"

namespace oe {
namespace {
class FailureIcon final : public QWidget {
public:
    FailureIcon(){setFixedSize(36,36);}
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto tile=fluent::highContrast()?fluent::base():darkMode()?QColor(255,153,164,31):QColor("#fde7e9");
        p.setPen(Qt::NoPen);
        p.setBrush(tile);p.drawRoundedRect(rect(),8,8);
        p.setBrush(fluent::danger());p.drawEllipse(QPointF(18,18),9.,9.);
        p.setPen(QPen(fluent::base(),2,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(18,14,18,18);p.drawPoint(18,22);
    }
};
} // namespace

ContentDialog::ContentDialog(QWidget *parent)
    :QDialog(parent,Qt::Dialog|Qt::FramelessWindowHint|Qt::NoDropShadowWindowHint),
      panel(new QFrame(this)),entrance(this,"windowOpacity"){
    setWindowModality(Qt::WindowModal);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DontShowOnScreen,parent->testAttribute(Qt::WA_DontShowOnScreen));
    setProperty("orangeContent",true);
    panel->setObjectName("dialogPanel");
    panel->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Maximum);
    auto *center=new QVBoxLayout(this);
    center->setSizeConstraint(QLayout::SetNoConstraint);
    center->setContentsMargins(0,0,0,0);
    center->addWidget(panel,0,Qt::AlignCenter);
    auto *column=new QVBoxLayout(panel);
    column->setContentsMargins(1,1,1,1);column->setSpacing(0);
    dialogBody=new QVBoxLayout;
    dialogBody->setContentsMargins(24,22,24,20);dialogBody->setSpacing(14);
    column->addLayout(dialogBody,1);
    auto *footer=new QFrame;
    footer->setObjectName("dialogActions");
    dialogButtons=new QHBoxLayout(footer);
    dialogButtons->setContentsMargins(24,14,24,14);dialogButtons->setSpacing(8);
    column->addWidget(footer);
    panel->installEventFilter(this);
    parent->installEventFilter(this);
    entrance.setDuration(180);
    QEasingCurve easing(QEasingCurve::BezierSpline);
    easing.addCubicBezierSegment({.1,.9},{.2,1.},{1.,1.});
    entrance.setEasingCurve(easing);
    entrance.setStartValue(0.);
    entrance.setEndValue(1.);
}

void ContentDialog::applyColors(){
    const bool dark=darkMode(),hc=fluent::highContrast();
    QString qss=R"(
QDialog[orangeContent="true"] {background:transparent;}
QFrame#dialogPanel {background:@surface;border:1px solid @rim;border-radius:8px;}
QFrame#dialogActions {background:@footer;border:none;border-top:1px solid @divider;
    border-bottom-left-radius:7px;border-bottom-right-radius:7px;}
QLabel#heading {font-size:18px;font-weight:600;}
QLabel#help {font-size:13px;color:@muted;}
QLabel#badge {font-size:13px;font-weight:600;color:palette(link);}
QLabel#previewEstimate {font-size:12px;font-weight:600;}
QLabel#previewEstimate[tone="saving"] {color:@success;}
QLabel#previewEstimate[tone="growing"] {color:palette(link);}
QPlainTextEdit#dialogLog {background:@input;color:@muted;padding:7px 9px;
    border:1px solid @divider;border-radius:4px;font-size:12px;}
QPlainTextEdit#dialogLog:focus {border-color:palette(link);}
)";
    qss.replace("@surface",hc?"palette(window)":dark?"#2b2b2b":"#ffffff");
    qss.replace("@footer",fluent::base().name());
    qss.replace("@rim",hc?"palette(text)":dark?"rgba(255,255,255,31)":"rgba(0,0,0,23)");
    qss.replace("@divider",hc?"palette(text)":dark?"rgba(255,255,255,21)":"rgba(0,0,0,18)");
    qss.replace("@input",hc?"palette(base)":dark?"#1e1e1e":"#fafafa");
    qss.replace("@muted",fluent::muted().name());
    qss.replace("@success",fluent::success().name());
    if(styleSheet()!=qss)setStyleSheet(qss);
}

void ContentDialog::setContentSize(int width,int height){preferred={width,height};}

QLabel *ContentDialog::addHeading(const QString &title,const QString &subtitle,int iconSize){
    auto *row=new QHBoxLayout;
    row->setSpacing(14);
    if(iconSize){
        auto *icon=text({});
        icon->setPixmap(brandIcon().pixmap(QSize(iconSize,iconSize),devicePixelRatioF()));
        row->addWidget(icon);
    }else row->addWidget(new FailureIcon);
    auto *lines=new QVBoxLayout;
    lines->setSpacing(2);
    auto *heading=text(title,"heading");
    lines->addWidget(heading);
    auto *sub=text({},"muted");
    sub->ensurePolished();
    sub->setText(sub->fontMetrics().elidedText(subtitle,Qt::ElideMiddle,preferred.width()-64-(iconSize?iconSize:36)));
    if(sub->text()!=subtitle){sub->setToolTip(subtitle);sub->setAccessibleName(subtitle);}
    lines->addWidget(sub);
    row->addLayout(lines,1);
    dialogBody->addLayout(row);
    return heading;
}

void ContentDialog::addLog(const QString &content,const QString &description){
    auto *log=new QPlainTextEdit;
    log->setObjectName("dialogLog");log->setAccessibleName(description);
    log->setReadOnly(true);
    log->setTabChangesFocus(true);
    log->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    log->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    QFont mono;
    mono.setFamilies({"Cascadia Mono","Consolas","Microsoft YaHei UI"});
    mono.setPixelSize(12);log->setFont(mono);
    log->setPlainText(content);
    log->setFixedHeight(124);
    dialogBody->addWidget(log);
}

void ContentDialog::fitOwner(){
    auto *owner=parentWidget();
    panel->setFixedWidth(qMin(preferred.width(),qMax(400,owner->width()-48)));
    if(preferred.height())panel->setFixedHeight(qMin(preferred.height(),qMax(410,owner->height()-48)));
    setGeometry(QRect(owner->mapToGlobal(QPoint()),owner->size()));
    layout()->activate();
}
bool ContentDialog::eventFilter(QObject *object,QEvent *event){
    if(isVisible()){
        // A download changing state can also resize the panel and its shadow.
        if(event->type()==QEvent::Resize||event->type()==QEvent::Move){
            if(object==parentWidget())fitOwner();
            if(object==panel)update();
        }
        if(object==parentWidget()&&event->type()==QEvent::PaletteChange){blur={};applyColors();update();}
    }
    return QDialog::eventFilter(object,event);
}
void ContentDialog::showEvent(QShowEvent *event){
    applyColors();
    fitOwner();
    auto *owner=parentWidget();
    if(!reduceTransparency()&&owner->isVisible()){
        // Blur only this application's widget tree, once per opening.
        blur=owner->grab().scaled(size()/7,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    }
    QDialog::showEvent(event);
    if(QGuiApplication::platformName()=="windows"&&!reduceGlassMotion()&&!testAttribute(Qt::WA_DontShowOnScreen))
        entrance.start();
}
void ContentDialog::hideEvent(QHideEvent *event){
    entrance.stop();
    if(windowOpacity()!=1.)setWindowOpacity(1.);
    blur={};
    QDialog::hideEvent(event);
}
void ContentDialog::mousePressEvent(QMouseEvent *event){
    if(event->button()==Qt::LeftButton&&!panel->geometry().contains(event->pos()))reject();
    else QDialog::mousePressEvent(event);
}
void ContentDialog::paintEvent(QPaintEvent *){
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
    const bool dark=darkMode();
    if(!parentWidget()->isMaximized()){
        QPainterPath mask;
        mask.addRoundedRect(QRectF(rect()),8,8);
        p.setClipPath(mask);
    }
    if(!blur.isNull())p.drawPixmap(rect(),blur);
    if(fluent::highContrast())return;
    p.fillRect(rect(),QColor(0,0,0,dark?117:71));
    const QRectF box=panel->geometry();
    p.setPen(Qt::NoPen);
    for(int i=24;i>0;--i){
        p.setBrush(QColor(0,0,0,(25-i)*(dark?4:2)/6));
        p.drawRoundedRect(box.adjusted(-i,5-i,i,5+i),8+i,8+i);
    }
}
} // namespace oe
