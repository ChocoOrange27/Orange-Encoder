// SPDX-License-Identifier: GPL-3.0-only
#include "ui.h"
#include "fluent.h"
#include "material.h"
#include <qt_windows.h>

#ifdef OE_EMBED_MISANS
static void initFonts(){Q_INIT_RESOURCE(orange_misans);}
#endif

namespace oe::fluent {
namespace {
// GDI exposes each static MiSans weight as a separate family. Other Qt
// backends group them by typographic family. Use the reported family and
// the actual OS/2 weight to avoid synthesizing bold or matching Heavy.
struct Face {
    const char *style;
    QFont::Weight requested,actual;
    QString family;
};
Face faces[]={{"Regular",QFont::Normal,QFont::Weight(330),{}},
              {"Medium",QFont::Medium,QFont::Weight(380),{}},
              {"Demibold",QFont::DemiBold,QFont::Weight(450),{}}};

// Let Qt keep native checkbox semantics, focus, labels and hit testing.
class Controls final : public QProxyStyle {
public:
    Controls():QProxyStyle("Fusion"){}
    int pixelMetric(PixelMetric metric,const QStyleOption *opt,const QWidget *w) const override {
        if(metric==PM_IndicatorWidth||metric==PM_IndicatorHeight)return 18;
        return QProxyStyle::pixelMetric(metric,opt,w);
    }
    void drawPrimitive(PrimitiveElement element,const QStyleOption *opt,QPainter *p,
                       const QWidget *w) const override {
        if(element!=PE_IndicatorCheckBox){
            QProxyStyle::drawPrimitive(element,opt,p,w);
            return;
        }
        const bool enabled=opt->state.testFlag(State_Enabled);
        const bool checked=opt->state.testAnyFlags(State_On|State_NoChange);
        const auto active=enabled?accent():opt->palette.color(QPalette::Disabled,QPalette::Text);
        auto fill=checked?active:control();
        const bool pressed=enabled&&(opt->state&State_Sunken);
        const bool hovered=enabled&&(opt->state&State_MouseOver);
        if(!checked&&!reduceTransparency()){
            fill=darkMode()?QColor(241,247,255,pressed?12:hovered?34:18)
                           :QColor(255,255,255,pressed?115:hovered?197:158);
        }else if(!highContrast()){
            if(pressed)fill=fill.darker(110);
            else if(hovered)fill=darkMode()||checked?fill.lighter(106):fill.darker(104);
        }
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->translate(opt->rect.topLeft());
        p->scale(opt->rect.width()/18.,opt->rect.height()/18.);
        p->setBrush(fill);
        p->setPen(QPen(checked?fill:opt->palette.color(QPalette::PlaceholderText),1.2));
        p->drawRoundedRect(QRectF(.75,.75,16.5,16.5),4,4);
        if(checked){
            p->setPen(QPen(enabled?onAccent():base(),1.7,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            if(opt->state&State_NoChange)p->drawLine(5,9,13,9);
            else p->drawPolyline(QPolygonF{{4.5,9.},{7.5,12.},{13.5,6.}});
        }
        p->restore();
    }
};

// Render at the target DPI, including fractional scales and moves between screens.
class FontIcon final : public QIconEngine {
public:
    FontIcon(QChar code,QColor tint):code(code),tint(tint){}
    QIconEngine *clone() const override {return new FontIcon(code,tint);}
    QPixmap pixmap(const QSize &size,QIcon::Mode mode,QIcon::State state) override {
        // The default engine's buffer is uninitialised outside the glyph.
        QPixmap result(size);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        paint(&painter,result.rect(),mode,state);
        return result;
    }
    void paint(QPainter *p,const QRect &r,QIcon::Mode mode,QIcon::State state) override {
        p->save();
        p->setRenderHint(QPainter::TextAntialiasing);
        QFont font("Segoe Fluent Icons");
        font.setStyleStrategy(QFont::StyleStrategy(QFont::NoFontMerging|QFont::PreferAntialias|QFont::NoSubpixelAntialias));
        font.setHintingPreference(QFont::PreferNoHinting);
        font.setPixelSize(qMax(1,qMin(r.width(),r.height())));
        p->setFont(font);
        p->setPen(mode==QIcon::Disabled?qApp->palette().color(QPalette::Disabled,QPalette::ButtonText)
                  :state==QIcon::On?qApp->palette().color(QPalette::Link):tint);
        const auto iconRect=r.adjusted(0,0,-qMax(0,r.width()-r.height()),0);
        p->drawText(iconRect,Qt::AlignCenter,QString(code));
        p->restore();
    }
private:
    QChar code;
    QColor tint;
};

QColor disabledText(){
    if(highContrast()){
        const auto c=GetSysColor(COLOR_GRAYTEXT);
        return QColor(GetRValue(c),GetGValue(c),GetBValue(c));
    }
    return QColor(darkMode()?"#797979":"#9c9c9c");
}
}

QIcon glyph(const QString &name,const QColor &tint){
    // Installed Windows 11 font, never bundled. Fall back to our vector art on
    // other systems or when the installed font lacks this particular glyph.
    static const QHash<QString,char16_t> codes={
        {"sun",0xe706},{"moon",0xe708},{"video",0xe714},
        {"plus",0xe710},{"close",0xe711},{"back",0xe72b},{"sliders",0xe9e9},
        {"folder",0xe838},{"info",0xe946},
        {"update",0xe895},{"trash",0xe74d},{"film",0xe8b2}
    };
    static const bool installed=QFontDatabase::families().contains("Segoe Fluent Icons");
    if(!installed||!codes.contains(name))return {};
    const QChar code(codes.value(name));
    QFont font("Segoe Fluent Icons");
    font.setStyleStrategy(QFont::NoFontMerging);
    if(!QFontMetrics(font).inFont(code))return {};
    return QIcon(new FontIcon(code,tint));
}

void setUiWeight(QFont &font,QFont::Weight weight){
    for(const auto &face:faces){
        if(face.requested!=weight||face.family.isEmpty())continue;
        font.setFamilies({face.family,"Segoe UI Variable Text","Segoe UI","Microsoft YaHei UI"});
        font.setWeight(face.actual);
        return;
    }
    font.setWeight(weight);
}

void applyFontWeights(QString &sheet){
    for(const auto &face:faces){
        if(face.family.isEmpty())continue;
        sheet.replace(QString("font-weight:%1;").arg(int(face.requested)),
                      QString("font-family:'%1';font-weight:%2;").arg(face.family).arg(int(face.actual)));
    }
}

void installControls(QApplication &app){
    app.setStyle(new Controls);
#ifdef OE_EMBED_MISANS
    initFonts();
    for(auto &face:faces){
        const auto file=QString(":/fonts/MiSans-%1.ttf").arg(face.style);
        const int id=QFontDatabase::addApplicationFont(file);
        face.family=QFontDatabase::applicationFontFamilies(id).value(0);
        if(face.family.isEmpty())qWarning()<<"Failed to register"<<file;
    }
#endif
    QFont font;
    font.setFamilies({"MiSans","Segoe UI Variable Text","Segoe UI","Microsoft YaHei UI"});
    setUiWeight(font,QFont::Normal);
    font.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias|QFont::NoSubpixelAntialias));
    font.setHintingPreference(QFont::PreferNoHinting);
    font.setPixelSize(13);
#if QT_VERSION >= QT_VERSION_CHECK(6,7,0)
    font.setFeature("tnum",1);
#endif
    app.setFont(font);
}

void applyStyle(QApplication &app){
    const bool contrast=highContrast(),dark=darkMode(),solid=reduceTransparency();
    const QColor ink=text();
    const auto link=contrast?ink:QColor(dark?"#ffb16b":"#b24400");
    const auto dim=disabledText();
    QPalette palette;
    palette.setColor(QPalette::Window,base());
    palette.setColor(QPalette::Base,card());
    palette.setColor(QPalette::Button,control());
    palette.setColor(QPalette::ToolTipBase,card());
    palette.setColor(QPalette::AlternateBase,control());
    for(auto role:{QPalette::WindowText,QPalette::Text,QPalette::ButtonText,QPalette::ToolTipText}){
        palette.setColor(role,ink);
        palette.setColor(QPalette::Disabled,role,dim);
    }
    palette.setColor(QPalette::PlaceholderText,muted());
    palette.setColor(QPalette::Highlight,accent());
    palette.setColor(QPalette::HighlightedText,onAccent());
    palette.setColor(QPalette::Link,link);
#if QT_VERSION >= QT_VERSION_CHECK(6,6,0)
    palette.setColor(QPalette::Accent,accent());
#endif
    app.setPalette(palette);

    QString sheet=R"(
QMainWindow,QFrame#header,QFrame#panel,QFrame#queue,QFrame#footer,QFrame#stack,QFrame#card,
QStackedWidget,QScrollArea,QScrollArea > QWidget > QWidget,QWidget#panelBody {
    background:transparent;border:none;
}
QDialog,QMessageBox {background:@card;}
QFrame#rule {background:@line;border:none;}
QFrame#version {background:transparent;border:none;}
QFrame#drop {background:transparent;border:2px solid transparent;border-radius:8px;}
QFrame#drop[dragging="true"] {border:2px dashed @accent;}
QFrame#estimate,QFrame#expander,QFrame#infoBar {background:transparent;border:1px solid transparent;}
QFrame#expanderBody {background:transparent;border:0;border-top:1px solid transparent;}
QLabel {background:transparent;border:none;color:@ink;}
QLabel#brand {font-size:13px;font-weight:500;}
QLabel#hero {font-size:22px;font-weight:600;}
QLabel#heading {font-size:18px;font-weight:600;}
QFrame#panel QLabel#heading {font-size:16px;}
QLabel#name,QLabel#previewEstimate {font-size:14px;font-weight:600;}
QLabel#plan {font-size:13px;font-weight:600;}
QLabel#estimateAfter {font-size:20px;font-weight:600;}
QLabel#estimateBefore {font-size:13px;color:@tertiary;}
QLabel#estimateRange,QLabel#tiny {font-size:12px;color:@tertiary;}
QLabel#qualityStop {font-size:13px;font-weight:600;color:@link;}
QLabel#estimateChange {font-size:12px;font-weight:600;color:@muted;}
QLabel#estimateChange[tone="saving"],QLabel#ok {color:@green;}
QLabel#estimateChange[tone="growing"],QLabel#accent {color:@link;}
QLabel#err {color:@red;}
QLabel#ok,QLabel#err,QLabel#accent {font-size:12px;}
QLabel#estimateRatio,QLabel#muted,QLabel#caption,QLabel#estimateTitle {font-size:12px;color:@muted;}
QFrame#infoBar QLabel {color:@ink;font-size:13px;}
QLabel#help {font-size:14px;color:@muted;}
QLabel#poster {background:@estimate;border-radius:6px;}
QLabel#count {background:@estimate;color:@muted;border:1px solid @edge;font-size:12px;font-weight:600;padding:0 7px;border-radius:10px;}
QLabel#badge {font-size:13px;color:@muted;font-weight:500;}

QPushButton,QComboBox,QSpinBox,QDoubleSpinBox {
    border:1px solid @edge;border-radius:6px;
    background:@surface;color:@ink;min-height:20px;padding:5px 12px;
}
QPushButton:hover,QComboBox:hover,QSpinBox:hover,QDoubleSpinBox:hover {background:@hover;}
QPushButton:pressed,QComboBox:on {background:@pressed;}
QPushButton#primary,QPushButton#secondary {padding:7px 18px;font-size:14px;}
QPushButton#primary {font-weight:600;background:@accent;color:@on;border-color:@outline;}
QPushButton#primary:hover {background:@hot;}
QPushButton#primary:pressed {background:@down;}
QDialog QPushButton#primary {padding:5px 15px;}
QPushButton#ghost,QPushButton#link,QPushButton#small,QPushButton#tool,
QPushButton#segment,QPushButton#theme,QPushButton#section,QPushButton#step {
    border:1px solid transparent;background:transparent;padding:4px 7px;
}
QPushButton#ghost,QPushButton#theme {color:@muted;border-radius:4px;}
QFrame#header QPushButton {font-size:12px;padding:4px 9px;border-radius:4px;}
QFrame#header QPushButton#theme,QFrame#header QPushButton[glyph="info"] {
    padding:0;min-height:28px;min-width:30px;border-radius:4px;
}
QFrame#infoBar QPushButton {padding:0;min-height:22px;min-width:22px;border-radius:4px;}
QPushButton#addFolder {padding:0;min-height:30px;min-width:30px;border-radius:4px;}
QPushButton#small,QPushButton#tool {padding:3px 7px;color:@muted;font-size:12px;border-radius:4px;}
QPushButton#tool {padding:0;min-width:30px;max-width:30px;min-height:30px;}
QPushButton#link {font-size:12px;color:@link;border-radius:4px;padding:3px 7px;}
QPushButton#cancelItem {font-size:12px;padding:3px 9px;border-radius:4px;}
QPushButton#section {text-align:left;min-height:28px;padding:5px 10px;}
QPushButton#section:checked {background:@row;font-weight:600;}
QPushButton#step {padding:0;min-height:0;font-size:15px;border-radius:4px;}
QPushButton#theme {padding:0;min-height:0;}
QPushButton#segment {padding:4px 1px;color:@muted;border-radius:4px;}
QPushButton#segment:checked,QPushButton#theme:checked {font-weight:600;color:@ink;}
QPushButton#ghost:hover,QPushButton#link:hover,QPushButton#small:hover,QPushButton#tool:hover,
QPushButton#segment:hover,QPushButton#theme:hover,QPushButton#section:hover,QPushButton#step:hover {
    background:@row;color:@ink;
}
QPushButton#segment:checked:hover {background:transparent;}
QPushButton#tool:checked,QPushButton#link:hover {background:@selected;color:@link;}
QPushButton#tool[glyph="close"]:hover,QPushButton#small[glyph="close"]:hover {background:@dangerBg;color:@red;}
QPushButton#ghost:pressed,QPushButton#link:pressed,QPushButton#small:pressed,QPushButton#tool:pressed,
QPushButton#segment:pressed,QPushButton#theme:pressed,QPushButton#section:pressed,QPushButton#step:pressed {
    background:@pressed;
}
QPushButton:disabled,QPushButton#primary:disabled,QPushButton#secondary:disabled {
    background:@inactive;border-color:@line;color:@disabled;
}
QPushButton#ghost:disabled,QPushButton#small:disabled,QPushButton#tool:disabled,QPushButton#link:disabled,
QPushButton#section:disabled,QPushButton#step:disabled,QPushButton#segment:disabled {
    background:transparent;color:@disabled;
}
QComboBox,QSpinBox,QDoubleSpinBox {padding:5px 8px;}
QSpinBox,QDoubleSpinBox {background:@input;border-bottom-color:@underline;selection-color:@on;selection-background-color:@accent;}
QSpinBox:focus,QDoubleSpinBox:focus {background:@editing;border-bottom:2px solid @accent;padding-bottom:4px;}
QComboBox {combobox-popup:0;padding:5px 9px;}
QComboBox#preset {min-height:32px;padding-left:12px;}
QComboBox#inline {background:transparent;border:1px solid transparent;padding:3px 7px;font-weight:600;border-radius:4px;}
QComboBox#inline:hover {background:@surface;border-color:@edge;}
QComboBox:on,QComboBox#inline:on {background:@editing;border-color:@accent;}
QComboBox::drop-down {border:none;width:21px;}
QComboBox::down-arrow {image:none;width:0;height:0;}
QComboBox QAbstractItemView {background:transparent;border:0;outline:0;padding:0;}
QComboBox:disabled,QSpinBox:disabled,QDoubleSpinBox:disabled {color:@disabled;background:@estimate;}
QCheckBox {spacing:8px;color:@ink;}
QCheckBox:disabled {color:@disabled;}
QPushButton:focus,QPushButton#ghost:focus,QPushButton#link:focus,
QPushButton#small:focus,QPushButton#tool:focus,QPushButton#segment:focus,QPushButton#theme:focus,
QPushButton#section:focus,QPushButton#step:focus,QComboBox:focus,QComboBox#inline:focus {
    border-color:@focus;
}
QPushButton#primary:focus {border-color:@ink;}
QScrollBar:vertical {background:transparent;width:7px;margin:2px;}
QScrollBar::handle:vertical {background:@scroll;min-height:24px;border-radius:1px;}
QScrollBar::handle:vertical:hover {background:@strongScroll;}
QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0;}
QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical {background:transparent;}
QProgressBar {background:@track;border:0;border-radius:2px;text-align:center;}
QProgressBar::chunk {background:@accent;border-radius:2px;}
QProgressBar#queueProgress,QProgressBar#queueProgress::chunk {border-radius:0;}
QProgressBar#clipProgress {background:transparent;border:none;}
QToolTip {padding:5px 8px;color:@ink;background:@card;border:1px solid @edge;border-radius:4px;}
)";
    // Serialize alpha explicitly. QColor::name() would turn translucent strokes opaque.
    const auto rgba=[](const QColor &c){
        return QString("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
    };
    const auto put=[&](const char *key,const QColor &c){sheet.replace(key,rgba(c));};
    auto neutral=[&](int night,int day){
        return contrast?ink:dark?QColor(255,255,255,night):QColor(0,0,0,day);
    };
    auto status=[&](QColor color,int alpha){
        if(contrast)return ink;
        color.setAlpha(alpha);return color;
    };
    put("@surface",solid?control():QColor(255,255,255,dark?15:199));
    put("@hover",solid?(contrast?control():dark?control().lighter(114):control().darker(103)):
        dark?QColor(255,255,255,21):QColor(249,249,249,235));
    put("@base",base());put("@card",card());put("@line",line());
    put("@ink",ink);put("@muted",muted());put("@disabled",dim);put("@link",link);
    put("@tertiary",contrast?ink:QColor(dark?"#a0a0a0":"#737373"));
    put("@accent",accent());put("@on",onAccent());
    put("@focus",contrast?ink:link);
    put("@input",solid?control():dark?QColor(20,20,20,143):QColor(255,255,255,217));
    put("@editing",solid?control():dark?QColor(26,26,26,224):QColor(Qt::white));
    put("@green",success());put("@red",danger());
    put("@dangerBg",contrast?base():dark?status(danger(),31):QColor("#fde7e9"));
    put("@edge",neutral(18,19));
    put("@underline",neutral(107,107));put("@track",neutral(61,51));
    put("@outline",contrast?ink:QColor(Qt::transparent));
    put("@estimate",cardFill());
    put("@inactive",solid?control():dark?QColor(255,255,255,11):QColor(249,249,249,115));
    put("@row",solid?control():hover());
    put("@pressed",solid?card():dark?QColor(255,255,255,8):QColor(242,242,242,184));
    put("@selected",selection());
    put("@scroll",neutral(61,51));put("@strongScroll",neutral(107,97));
    put("@hot",contrast?accent():QColor(dark?"#ffaa60":"#b44702"));
    put("@down",contrast?accent():QColor(dark?"#e68634":"#9b3c02"));
    applyFontWeights(sheet);
    app.setStyleSheet(sheet);
}
} // namespace oe::fluent
