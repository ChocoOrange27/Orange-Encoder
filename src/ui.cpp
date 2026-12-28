// SPDX-License-Identifier: GPL-3.0-only
#include "ui.h"
#include "media.h"
#include "glass.h"
#ifdef Q_OS_WIN
#include "fluent.h"
#include "contentdialog.h"
#endif

namespace oe {
namespace {
#ifndef Q_OS_WIN
// Keep the native label, accessibility and hit area fixed during compression.
class GlassButton final : public QPushButton {
public:
    GlassButton(const QString &label,QWidget *parent):QPushButton(label,parent){
        connect(this,&QPushButton::pressed,this,[this]{response.setPressed(true);});
        connect(this,&QPushButton::released,this,[this]{response.setPressed(false);});
    }
protected:
    void paintEvent(QPaintEvent *e) override {
        if(isEnabled()){
            QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
            const bool amber=objectName()=="primary";
            const qreal pressure=response.press();
            const qreal dx=1.5+pressure*2.2,dy=1.5+pressure*1.4;
            const auto r=QRectF(rect()).adjusted(dx,dy,-dx,-dy);
            const qreal radius=r.height()*.5;
            const auto role=amber?GlassRole::Accent:GlassRole::Capsule;
            auto scene=(objectName()=="secondary"||amber)?GlassCanvas::sample(this,r):QImage();
            paintGlass(p,r,radius,role,scene,response.focus(),response.hover(),pressure);
            if(hasFocus()&&window()->testAttribute(Qt::WA_KeyboardFocusChange)){
                p.setPen(QPen(palette().color(QPalette::Highlight),1.4));p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(r.adjusted(-.9,-.9,.9,.9),radius+.9,radius+.9);
            }
        }
        QPushButton::paintEvent(e);
    }
private:
    GlassResponse response{this};
};
#endif

#ifdef Q_OS_WIN
class UpdateButton final : public QPushButton {
public:
    using QPushButton::QPushButton;
    void paintEvent(QPaintEvent *event) override{
        QPushButton::paintEvent(event);
        if(objectName()!="link")return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(fluent::accent());
        p.drawEllipse(QRectF(width()-8,4,6,6));
    }
};

void syncThemeButton(QPushButton *item){
    setGlyph(item,darkMode()?"moon":"sun");
    item->setAccessibleName(darkMode()?"浅色模式":"深色模式");
    item->setToolTip("切换到"+item->accessibleName());
}
#endif

class SectionButton final : public QPushButton {
public:
    using QPushButton::QPushButton;
protected:
    void paintEvent(QPaintEvent *event) override {
        QPushButton::paintEvent(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(palette().color(QPalette::PlaceholderText),1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
#ifdef Q_OS_WIN
        p.translate(width()-18,height()/2.);
#else
        p.translate(width()-12,height()/2.);
#endif
        if(isChecked())p.rotate(180);
        p.drawPolyline(QPolygonF{{-4.,-2.},{0.,2.},{4.,-2.}});
    }
};
}
QIcon symbol(const QString &name, const QColor &tint) {
#ifdef Q_OS_WIN
    const QColor color=tint.isValid()?tint:fluent::muted();
    const auto icon=fluent::glyph(name,color);
    if(!icon.isNull())return icon;
#else
    const QColor color=tint.isValid()?tint:QColor(darkMode()?"#c5cbd8":"#475067");
#endif
    QPixmap px(48,48);
    px.fill(Qt::transparent);
    QPainter p(&px);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(2,2);
    p.setPen(QPen(color,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    auto line = [&](int x,int y,int x2,int y2){p.drawLine(x,y,x2,y2);};
    if(name=="sun"){
        p.drawEllipse(QPointF(12,12),4,4);
        p.translate(12,12);
        for(int i=0;i<8;++i){line(0,-8,0,-10);p.rotate(45);}
    }
    if(name=="moon"){
        QPainterPath path;
        path.moveTo(21,14);path.cubicTo(17,26,0,21,3,10);
        path.quadTo(4,4,11,3);path.cubicTo(6,10,14,18,21,14);
        p.drawPath(path);
    }
    if(name=="compare"){p.drawRoundedRect(QRectF(2,5,20,14),3,3);line(12,2,12,22);}
    if(name=="branch"){line(5,4,5,14);line(5,14,19,14);line(14,9,19,14);line(14,19,19,14);}
    if(name=="video"){p.drawRoundedRect(QRectF(2,5,14,14),3,3);p.drawPolyline(QPolygon{{16,10},{22,6},{22,18},{16,14}});}
    if(name=="audio"){line(3,10,3,14);line(7,6,7,18);line(12,3,12,21);line(17,7,17,17);line(21,10,21,14);}
    if(name=="plus"){line(5,12,19,12);line(12,5,12,19);}
    if(name=="close"){line(6,6,18,18);line(6,18,18,6);}
    if(name=="back"){line(4,10,10,4);line(4,10,10,16);p.drawArc(QRect(4,10,16,10),-1440,2880);line(4,10,12,10);}
    if(name=="sliders"){
        for (int n=0;n<3;++n) {
            int x=n==1?15:8,y=5+7*n;
            line(3,y,x-2,y);line(x+2,y,21,y);p.drawEllipse(QPoint(x,y),2,2);
        }
    }
    if(name=="folder"){
        QPainterPath f;f.moveTo(3,19);f.lineTo(3,5);f.lineTo(10,5);f.lineTo(12,8);
        f.lineTo(21,8);f.lineTo(21,19);f.closeSubpath();p.drawPath(f);
    }
#ifdef Q_OS_WIN
    if(name=="play"||name=="stop")p.setPen(Qt::NoPen);
#endif
    if(name=="play"){p.setBrush(color);p.drawPolygon(QPolygon{{7,5},{19,12},{7,19}});}
    if(name=="stop"){p.setBrush(color);p.drawRoundedRect(QRectF(6,6,12,12),1,1);}
    if(name=="info"){p.drawEllipse(QPoint(12,12),9,9);line(12,11,12,16);line(12,7,12,7);}
    if(name=="update"){
        p.drawArc(QRectF(3.5,3.5,17,17),45*16,285*16);
        p.drawPolyline(QPolygon{{14,3},{18,6},{14,9}});
        line(12,9,12,16);line(9,13,12,16);line(15,13,12,16);
    }
    if(name=="trash"){line(4,6,20,6);line(9,3,15,3);line(6,6,7,20);line(7,20,17,20);line(17,20,18,6);line(10,10,10,16);line(14,10,14,16);}
    if(name=="film"){p.drawRoundedRect(QRectF(2,4,20,16),2,2);line(6,4,6,20);line(18,4,18,20);for(int y:{9,15}){line(2,y,6,y);line(18,y,22,y);}}
    p.end();
    return QIcon(px);
}
void setGlyph(QPushButton *b,const QString &glyph) {
    b->setProperty("glyph",glyph);
    const auto role=b->objectName();
#ifdef Q_OS_WIN
    const auto tint=role=="primary"?fluent::onAccent():
        role=="link"?qApp->palette().color(QPalette::Link):
        role=="tool"||role=="small"||role=="theme"||role=="ghost"?fluent::muted():fluent::text();
    b->setIcon(symbol(glyph,tint));
#else
    if(role=="primary"){
        auto icon=symbol(glyph,QColor("#341803"));
        icon.addPixmap(symbol(glyph,QColor(darkMode()?"#989fad":"#737a88")).pixmap(40),QIcon::Disabled);
        b->setIcon(icon);
    }
    else if(role=="link")b->setIcon(symbol(glyph,QColor(darkMode()?"#ffad67":"#ad3f02")));
    else if(role=="theme"){
        auto icon=symbol(glyph);
        icon.addPixmap(symbol(glyph,QColor("#321807")).pixmap(40),QIcon::Normal,QIcon::On);
        b->setIcon(icon);
    }else b->setIcon(symbol(glyph));
#endif
}
QPushButton *button(const QString &label,const QString &style,const QString &glyph,QWidget *parent) {
    QPushButton *b;
    if(style=="section")b=new SectionButton(label,parent);
#ifdef Q_OS_WIN
    else if(glyph=="update")b=new UpdateButton(label,parent);
#else
    else if(style=="primary"||style=="secondary"||style=="plain")b=new GlassButton(label,parent);
#endif
    else b=new QPushButton(label,parent);
    b->setObjectName(style);
    b->setCursor(Qt::PointingHandCursor);
    b->setAutoDefault(false);
    if(!glyph.isEmpty())setGlyph(b,glyph);
#ifdef Q_OS_WIN
    const int size=style=="tool"||style=="small"||style=="link"?14:16;
    b->setIconSize({size+(!label.isEmpty()&&glyph!="info"?4:0),size});
#else
    b->setIconSize({17,17});
#endif
    return b;
}
QLabel *text(const QString &s,const QString &role) {
    auto *l=new QLabel(s);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(role);
    return l;
}
QFrame *rule(){
    auto *r=new QFrame;
    r->setObjectName("rule");
    r->setFixedHeight(1);
    return r;
}
void setEstimateTone(QLabel *label,double percent){
    const QString tone=percent>=100.5?"growing":percent<=99.5?"saving":"neutral";
    if(label->property("tone").toString()==tone)return;
    label->setProperty("tone",tone);
    label->style()->unpolish(label);label->style()->polish(label);label->update();
}
void clearLayout(QLayout *layout){
    while(auto *child=layout->takeAt(0)){
        if(auto *widget=child->widget()){widget->hide();widget->deleteLater();}
        else if(child->layout()) clearLayout(child->layout());
        delete child;
    }
}
QIcon brandIcon(){return QIcon(":/assets/orange.ico");}
#ifdef Q_OS_WIN
TaskAction showTaskDetails(QWidget *parent,const QString &item,const QString &reason,
                           const QString &details,bool canRetry,bool canEdit){
    ContentDialog dialog(parent);
    dialog.setObjectName("taskDetails");
    dialog.setWindowTitle("任务详情");
    dialog.addHeading("任务失败详情",item,0);
    auto *message=text(reason,"help");
    message->setWordWrap(true);
    message->setTextInteractionFlags(Qt::TextSelectableByMouse|Qt::TextSelectableByKeyboard);
    dialog.dialogBody->addWidget(message);
    if(!details.isEmpty())dialog.addLog(details,"任务日志");
    auto *edit=button("修改设置","ghost");
    auto *close=button("关闭");
    auto *retry=button("重试此任务","primary");
    edit->setEnabled(canEdit);
    retry->setEnabled(canRetry);
    dialog.dialogButtons->addWidget(edit);
    dialog.dialogButtons->addStretch();
    dialog.dialogButtons->addWidget(close);
    dialog.dialogButtons->addWidget(retry);
    QObject::connect(close,&QPushButton::clicked,&dialog,&QDialog::reject);
    QObject::connect(edit,&QPushButton::clicked,&dialog,[&dialog]{dialog.done(int(TaskAction::Edit));});
    QObject::connect(retry,&QPushButton::clicked,&dialog,[&dialog]{dialog.done(int(TaskAction::Retry));});
    close->setFocus();
    return TaskAction(dialog.exec());
}
#endif
void showAbout(QWidget *parent){
#ifdef Q_OS_WIN
    ContentDialog dialog(parent);
    dialog.setObjectName("about");
    dialog.setWindowTitle("关于 Orange Encoder");
    dialog.setContentSize(430);
    dialog.addHeading("Orange Encoder","版本 " OE_VERSION "  ·  GPL-3.0-only",44);
    auto *description=text("本地视频转码与压缩工具。使用 Qt "+QString(qVersion())+
                           "、FFmpeg 和 ffprobe，所有媒体文件仅在本机处理。","help");
    description->setWordWrap(true);
    dialog.dialogBody->addWidget(description);
    if(QFontInfo(qApp->font()).family().startsWith("MiSans",Qt::CaseInsensitive))
        dialog.dialogBody->addWidget(text("界面使用 MiSans 字体，版权归小米科技有限责任公司所有。","muted"));
    dialog.addLog("FFmpeg   "+QDir::toNativeSeparators(tool("ffmpeg"))+"\nffprobe  "+
                  QDir::toNativeSeparators(tool("ffprobe"))+"\nRepo     https://github.com/ChocoOrange27/Orange-Encoder",
                  "转码组件与源码地址");
    const auto folder=QDir(QCoreApplication::applicationDirPath()).filePath("licenses");
    auto *licenses=button("查看第三方许可","link");
    licenses->setEnabled(QDir(folder).exists());
    auto *close=button("关闭","primary");
    dialog.dialogButtons->addWidget(licenses);
    dialog.dialogButtons->addStretch();
    dialog.dialogButtons->addWidget(close);
    QObject::connect(licenses,&QPushButton::clicked,&dialog,[folder]{QDesktopServices::openUrl(QUrl::fromLocalFile(folder));});
    QObject::connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);
    close->setDefault(true);
    close->setFocus();
    dialog.exec();
#else
    QMessageBox box(parent);
    box.setWindowTitle("关于 Orange Encoder");
    box.setIconPixmap(brandIcon().pixmap(56));
    box.setText("Orange Encoder  " OE_VERSION);
#ifdef Q_OS_MACOS
    const QString licenses="Contents/Resources/licenses";
    const QDir package(QCoreApplication::applicationDirPath()+"/../..");
#else
    const QString licenses="licenses";
    const QDir package(QCoreApplication::applicationDirPath());
#endif
    const QString folder=QDir::cleanPath(package.filePath(licenses));
    box.setInformativeText("本地视频转码与压缩  ·  GPL-3.0-only\n\n使用 Qt " + QString(qVersion())
        + " 和 FFmpeg。视频仅在本机处理。\n\n第三方许可及对应源码信息见 "+licenses+" 目录。");
    box.setDetailedText("FFmpeg    "+QDir::toNativeSeparators(tool("ffmpeg"))+"\nffprobe    "
        +QDir::toNativeSeparators(tool("ffprobe"))+"\nhttps://github.com/ChocoOrange27/Orange-Encoder");
    auto *showLicenses=QDir(folder).exists()?box.addButton("查看许可",QMessageBox::ActionRole):nullptr;
    box.addButton("关闭",QMessageBox::AcceptRole);
    box.exec();
    if(showLicenses&&box.clickedButton()==showLicenses)QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
#endif
}

void installStyle(QApplication &app){
#ifdef Q_OS_WIN
    fluent::installControls(app);
#else
    app.setStyle("Fusion");
    QFont font;
    font.setPixelSize(13);
    app.setFont(font);
#endif
    app.setEffectEnabled(Qt::UI_AnimateCombo,false);
#ifndef Q_OS_MACOS
    // Finder and the Dock use the app bundle's high-resolution ICNS.
    app.setWindowIcon(brandIcon());
#endif
    setDarkMode(QSettings(QSettings::IniFormat,QSettings::UserScope,
        "Orange Encoder","Appearance").value("dark",true).toBool());
}

bool darkMode(){return qApp->property("dark").toBool();}

QWidget *themeControl(){
#ifdef Q_OS_WIN
    auto *item=button({},"theme");
    item->setFixedSize(32,30);
    item->setIconSize({14,14});
    syncThemeButton(item);
    auto *settings=new QSettings(QSettings::IniFormat,QSettings::UserScope,
                                 "Orange Encoder","Appearance",item);
    QObject::connect(item,&QPushButton::clicked,item,[settings]{
        setDarkMode(!darkMode());
        settings->setValue("dark",darkMode());
    });
    return item;
#else
    auto *modes=new Segments(true);
    constexpr int width=38;
    modes->setFixedSize(width*2+6,34);
    for(int id=0;id<2;++id){
        auto *item=button({},"theme",id?"moon":"sun");
        item->setAccessibleName(id?"深色模式":"浅色模式");
        item->setToolTip(item->accessibleName());
        item->setFixedSize(width,28);
        modes->add(item,id);
        item->setChecked(id==int(darkMode()));
    }
    QObject::connect(modes->group,&QButtonGroup::idClicked,modes,[](int id){
        if(bool(id)==darkMode())return;
        setDarkMode(bool(id));
        QSettings(QSettings::IniFormat,QSettings::UserScope,"Orange Encoder","Appearance")
            .setValue("dark",darkMode());
    });
    return modes;
#endif
}

void setDarkMode(bool dark){
    auto &app=*qApp;
#ifdef Q_OS_WIN
    if(app.property("dark").isValid()&&dark!=darkMode())fluent::beginThemeTransition();
#endif
    app.setProperty("dark",dark);
#ifdef Q_OS_WIN
    // Resolve the new Qt surfaces before asking Windows to start its Mica
    // animation. Repolishing a populated queue can take several frames.
    fluent::applyStyle(app);
#endif
#if QT_VERSION >= QT_VERSION_CHECK(6,8,0)
    auto scheme=dark?Qt::ColorScheme::Dark:Qt::ColorScheme::Light;
#ifdef Q_OS_WIN
    if(fluent::highContrast())scheme=Qt::ColorScheme::Unknown;
#endif
    app.styleHints()->setColorScheme(scheme);
#endif
#ifndef Q_OS_WIN
    const QColor ink(dark?"#f5f6fa":"#1d2435");
    const QColor base(dark?"#20232e":"#fafbff");
    const QColor muted(dark?"#c6cddd":"#4b556c");
    const QColor accent(dark?"#ffbc7f":"#9d3904");
    QPalette pal;
    for(auto role:{QPalette::Window,QPalette::Base,QPalette::Button,QPalette::ToolTipBase})pal.setColor(role,base);
    for(auto role:{QPalette::WindowText,QPalette::ButtonText,QPalette::Text,QPalette::ToolTipText}){
        pal.setColor(role,ink);
        pal.setColor(QPalette::Disabled,role,dark?QColor("#888d9c"):QColor("#7e8390"));
    }
    pal.setColor(QPalette::PlaceholderText,muted);
    pal.setColor(QPalette::Highlight,accent);
    pal.setColor(QPalette::HighlightedText,dark?QColor("#291707"):QColor(Qt::white));
    pal.setColor(QPalette::Link,accent);
    pal.setColor(QPalette::AlternateBase,dark?QColor("#282c39"):QColor("#ecf0f9"));
    app.setPalette(pal);
    QString sheet=R"(
QDialog,QMessageBox {background:@base;}
QMainWindow,QFrame#header,QFrame#panel,QFrame#footer,QFrame#queue,QStackedWidget,QScrollArea,
QScrollArea > QWidget > QWidget,QWidget#panelBody {background:transparent;border:0;}
QFrame#rule {background:@line;border:none;}
QFrame#stack {background:@card;border-radius:18px;border:none;}
QFrame#card {background:transparent;border:none;}
QFrame#version {border:none;background:transparent;border-radius:13px;}
QFrame#version[selected="true"] {background:@tint;border:1px solid @focus;}
QFrame#drop {background:transparent;border:1px solid transparent;border-radius:15px;}
QFrame#drop[dragging="true"] {background:@tint;border:2px dashed @accent;}
QFrame#estimate {background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 @row,stop:1 @field);
    border:1px solid @edge;border-radius:13px;}
QLabel {background:transparent;border:none;color:@ink;}
QLabel#brand {font-weight:700;font-size:19px;letter-spacing:-0.6px;}
QLabel#hero {font-size:26px;font-weight:650;letter-spacing:-0.5px;}
QLabel#heading {font-size:17px;font-weight:650;}
QLabel#name {font-weight:600;font-size:14px;}
QLabel#estimateAfter {font-weight:650;font-size:19px;}
QLabel#estimateChange {font-size:13px;font-weight:600;color:@muted;}
QLabel[tone="saving"],QLabel#estimateChange[tone="saving"] {color:@green;}
QLabel[tone="growing"],QLabel#estimateChange[tone="growing"] {color:@accent;}
QLabel#estimateRatio,QLabel#muted,QLabel#caption,QLabel#estimateTitle,QLabel#tiny {font-size:12px;color:@muted;}
QLabel#help {font-size:14px;color:@detail;}
QLabel#tiny {color:@detail;}
QLabel#accent {color:@accent;font-size:12px;font-weight:600;}
QLabel#ok {color:@green;font-size:12px;}
QLabel#err {color:@red;font-size:12px;}
QLabel#poster {background:@field;border-radius:8px;}
QLabel#count {background:@hover;color:@ink;font-size:12px;font-weight:600;padding:2px 8px;border-radius:9px;}
QLabel#badge {color:@accent;background:@tint;border:1px solid @warmline;border-radius:10px;
    padding:2px 9px;font-size:12px;font-weight:600;}
QPushButton {border:1px solid @edge;background:@field;border-top-color:@highlight;
    border-radius:16px;color:@ink;padding:7px 13px;min-height:17px;}
QPushButton:hover {background:@hover;border-color:@highlight;}
QPushButton:pressed {background:@line;}
QPushButton:focus {border-color:@focus;}
QPushButton#primary,QPushButton#secondary {font-size:14px;min-height:20px;padding:11px 21px;border-radius:22px;}
QPushButton#primary {color:#321603;font-weight:650;}
QPushButton#plain:enabled,QPushButton#primary:enabled,QPushButton#secondary:enabled {
    background:transparent;border:1px solid transparent;}
QPushButton#ghost,QPushButton#link,QPushButton#small,QPushButton#tool {
    border:1px solid transparent;border-radius:13px;background:transparent;padding:5px 7px;color:@muted;}
QPushButton#small {font-size:12px;padding:5px 4px;}
QPushButton#tool {padding:5px 4px;min-width:19px;max-width:19px;}
QPushButton#ghost:hover,QPushButton#small:hover,QPushButton#tool:hover {background:@hover;color:@ink;}
QPushButton#link {color:@accent;font-size:12px;}
QPushButton#link:hover,QPushButton#tool:checked {background:@tint;color:@accent;}
QPushButton:disabled,QPushButton#ghost:disabled,QPushButton#small:disabled,QPushButton#link:disabled {color:@faint;}
QPushButton#primary:disabled {color:@faint;background:@field;border:1px solid @line;}
QPushButton#ghost:focus,QPushButton#small:focus,QPushButton#link:focus,QPushButton#tool:focus {border-color:@focus;}
QPushButton#segment,QPushButton#theme {background:transparent;border:1px solid transparent;border-radius:15px;
    padding:6px 1px;color:@muted;}
QPushButton#theme {padding:0;min-height:0;border-radius:13px;}
QPushButton#segment:hover {color:@ink;}
QPushButton#segment:checked {color:@ink;font-weight:600;}
QPushButton#segment:focus,QPushButton#theme:focus,QPushButton#section:focus {border-color:@focus;}
QPushButton#section {border:1px solid transparent;background:transparent;border-radius:9px;
    padding:3px 3px;min-height:23px;text-align:left;font-weight:600;color:@ink;}
QPushButton#section:hover {color:@accent;background:@field;}
QPushButton#step {padding:0;min-height:0;min-width:0;font-weight:600;font-size:15px;color:@ink;background:@hover;border:0;border-radius:8px;}
QPushButton#step:hover,QPushButton#step:focus {background:@tint;color:@accent;}
QPushButton#step:pressed {background:@edge;}
QComboBox,QSpinBox,QDoubleSpinBox {border:1px solid @line;background:@field;
    border-radius:10px;min-height:24px;padding:5px 8px;color:@ink;}
QComboBox#preset {min-height:28px;font-weight:550;padding-left:12px;border-radius:12px;}
QComboBox#inline {background:transparent;border:1px solid transparent;min-height:20px;
    padding:2px 4px;font-weight:600;color:@ink;border-radius:8px;}
QComboBox#inline:hover {border-color:@edge;background:@field;}
QComboBox:hover,QSpinBox:hover,QDoubleSpinBox:hover {border-color:@highlight;}
QComboBox:focus,QSpinBox:focus,QDoubleSpinBox:focus,QComboBox#inline:focus {border-color:@focus;}
QComboBox::drop-down {border:none;width:21px;}
QComboBox::down-arrow {image:none;width:0;height:0;}
QComboBox:disabled,QSpinBox:disabled,QDoubleSpinBox:disabled {color:@faint;background:@row;}
QComboBox {combobox-popup:0;}
QComboBox:on,QComboBox#inline:on {border-color:@focus;background:@field;}
QComboBox QAbstractItemView {background:transparent;border:0;outline:0;padding:0;}
QCheckBox {spacing:7px;color:@ink;}
QScrollArea {border:0;}
QScrollBar:vertical {background:transparent;width:8px;margin:0 2px 9px 0;}
QScrollBar::handle:vertical {background:@edge;min-height:24px;border-radius:4px;}
QScrollBar::handle:vertical:hover {background:@muted;}
QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0;}
QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical {background:transparent;}
QProgressBar {background:@line;border:0;border-radius:2px;text-align:center;}
QProgressBar::chunk {background:#ff872f;border-radius:2px;}
QToolTip {padding:5px;color:@ink;background:@base;border:1px solid @edge;}
)";
    const auto put=[&](const char *key,QColor color){sheet.replace(key,color.name());};
    put("@base",base);put("@ink",ink);put("@muted",muted);put("@accent",accent);
    struct Swatch {const char *key,*night,*day;};
    static const Swatch colors[]={
        {"@faint","#9499a8","#737a88"},{"@green","#64e5bc","#00654d"},{"@red","#ff998f","#a4201a"},
        {"@focus","#ffad65","#c45410"},
        {"@row","rgba(247,248,255,11)","rgba(255,255,255,118)"},
        {"@card","rgba(13,29,45,183)","rgba(250,253,255,196)"},
        {"@field","rgba(244,246,255,17)","rgba(255,255,255,167)"},
        {"@hover","rgba(244,246,255,27)","rgba(255,255,255,225)"},
        {"@line","rgba(220,226,255,23)","rgba(52,62,92,25)"},
        {"@edge","rgba(231,237,255,41)","rgba(52,62,92,39)"},
        {"@detail","#edf5fc","#364558"},
        {"@highlight","rgba(244,249,255,77)","rgba(52,62,92,65)"},
        {"@tint","rgba(255,133,47,34)","rgba(255,143,55,40)"},
        {"@warmline","rgba(255,171,92,46)","rgba(212,86,21,33)"}
    };
    for(const auto &c:colors)sheet.replace(c.key,dark?c.night:c.day);
    app.setStyleSheet(sheet);
#endif
    for(auto *w:QApplication::allWidgets()){
        auto *b=qobject_cast<QPushButton*>(w);
#ifdef Q_OS_WIN
        if(b&&b->objectName()=="theme"){syncThemeButton(b);continue;}
#endif
        if(b&&b->property("glyph").isValid())setGlyph(b,b->property("glyph").toString());
    }
    for(auto *w:QApplication::topLevelWidgets())w->update();
}
} // namespace oe
