// SPDX-License-Identifier: GPL-3.0-only
#include "ui.h"
#include "fluent.h"
#include "material.h"
#include <qt_windows.h>

namespace oe::fluent {
namespace {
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
        font.setStyleStrategy(QFont::NoFontMerging);
        font.setPixelSize(qMax(1,qMin(r.width(),r.height())));
        p->setFont(font);
        p->setPen(mode==QIcon::Disabled?qApp->palette().color(QPalette::Disabled,QPalette::ButtonText)
                  :state==QIcon::On?text():tint);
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
    return QColor(darkMode()?"#a4afbf":"#697485");
}
}

QIcon glyph(const QString &name,const QColor &tint){
    // Installed Windows 11 font, never bundled. Fall back to our vector art on
    // other systems or when the installed font lacks this particular glyph.
    static const QHash<QString,char16_t> codes={
        {"sun",0xe706},{"moon",0xe708},{"video",0xe714},{"audio",0xed1f},
        {"plus",0xe710},{"close",0xe711},{"back",0xe72b},{"sliders",0xe9e9},
        {"folder",0xe838},{"play",0xe768},{"stop",0xe71a},{"info",0xe946},
        {"update",0xe895},{"trash",0xe74d},{"film",0xe8b2},{"compare",0xe89a}
    };
    static const bool installed=QFontDatabase::families().contains("Segoe Fluent Icons");
    if(!installed||!codes.contains(name))return {};
    const QChar code(codes.value(name));
    QFont font("Segoe Fluent Icons");
    font.setStyleStrategy(QFont::NoFontMerging);
    if(!QFontMetrics(font).inFont(code))return {};
    return QIcon(new FontIcon(code,tint));
}

void installControls(QApplication &app){
    app.setStyle(new Controls);
    QFont font;
    font.setFamilies({"Segoe UI Variable Text","Segoe UI Variable","Segoe UI","Microsoft YaHei UI"});
    font.setStyleStrategy(QFont::StyleStrategy(QFont::PreferAntialias|QFont::NoSubpixelAntialias));
    font.setPixelSize(13);
    app.setFont(font);
}

void applyStyle(QApplication &app){
    const bool contrast=highContrast(),dark=darkMode(),solid=reduceTransparency();
    const QColor ink=text();
    const auto link=contrast?ink:QColor(dark?"#ffb369":"#a44104");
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
QDialog,QMessageBox {background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 @card,stop:1 @base);}
QFrame#updateActions {background:@base;border:none;border-top:1px solid @line;}
QFrame#rule {background:@line;border:none;}
QFrame#version {border:1px solid transparent;background:transparent;border-radius:7px;}
QFrame#version:hover {background:@row;}
QFrame#version[selected="true"] {background:@selected;border-color:@edge;}
QFrame#drop {background:transparent;border:2px solid transparent;border-radius:8px;}
QFrame#drop[dragging="true"] {background:@selected;border:2px dashed @accent;}
QFrame#estimate {background:@estimate;border:1px solid @edge;border-radius:8px;}
QFrame#expander {background:@estimate;border:1px solid @edge;border-radius:8px;}
QFrame#appearance {background:@row;border:1px solid @edge;border-radius:9px;}
QLabel {background:transparent;border:none;color:@ink;}
QLabel#brand {font-size:13px;font-weight:500;}
QLabel#hero {font-size:25px;font-weight:600;}
QLabel#heading {font-size:17px;font-weight:600;}
QLabel#name,QLabel#previewEstimate {font-size:14px;font-weight:600;}
QLabel#estimateAfter {font-size:19px;font-weight:600;}
QLabel#estimateChange {font-size:12px;font-weight:600;color:@muted;}
QLabel#estimateChange[tone="saving"],QLabel#ok {color:@green;}
QLabel#estimateChange[tone="growing"],QLabel#accent {color:@link;}
QLabel#err {color:@red;}
QLabel#ok,QLabel#err,QLabel#accent {font-size:12px;}
QLabel#estimateRatio,QLabel#muted,QLabel#caption,QLabel#estimateTitle,QLabel#tiny {font-size:12px;color:@muted;}
QLabel#help {font-size:14px;color:@ink;}
QLabel#poster {background:@estimate;border-radius:5px;}
QLabel#count {background:@estimate;color:@ink;font-size:12px;padding:1px 7px;border-radius:8px;}
QLabel#badge {font-size:13px;color:@muted;font-weight:500;}

QPushButton,QComboBox,QSpinBox,QDoubleSpinBox {
    border:1px solid @edge;border-top-color:@top;border-bottom-color:@bottom;border-radius:6px;
    background:@surface;color:@ink;min-height:20px;padding:5px 12px;
}
QPushButton:hover,QComboBox:hover,QSpinBox:hover,QDoubleSpinBox:hover {background:@hover;border-color:@highlight;}
QPushButton:pressed,QComboBox:on {background:@pressed;border-color:@line;}
QPushButton#primary,QPushButton#secondary {padding:7px 20px;border-radius:7px;}
QPushButton#primary {font-weight:600;background:@accent;color:@on;border-color:@outline;border-top-color:@glint;}
QPushButton#primary:hover {background:@hot;}
QPushButton#primary:pressed {background:@down;}
QDialog QPushButton#primary {padding:5px 15px;}
QPushButton#ghost,QPushButton#link,QPushButton#small,QPushButton#tool,
QPushButton#segment,QPushButton#theme,QPushButton#section,QPushButton#step {
    border:1px solid transparent;background:transparent;padding:4px 7px;
}
QFrame#header QPushButton {font-size:12px;}
QPushButton#small,QPushButton#tool {padding:4px;color:@muted;font-size:12px;}
QPushButton#tool {min-width:18px;max-width:18px;}
QPushButton#link {font-size:12px;color:@link;}
QPushButton#section {text-align:left;min-height:28px;padding:5px 10px;}
QPushButton#section:checked {background:@row;font-weight:600;}
QPushButton#step {padding:0;min-height:0;font-size:15px;border-radius:4px;}
QPushButton#theme {padding:0;min-height:0;}
QPushButton#segment {padding:5px 1px;color:@muted;}
QPushButton#segment:checked,QPushButton#theme:checked {font-weight:600;color:@ink;}
QPushButton#ghost:hover,QPushButton#link:hover,QPushButton#small:hover,QPushButton#tool:hover,
QPushButton#segment:hover,QPushButton#theme:hover,QPushButton#section:hover,QPushButton#step:hover {
    background:@row;color:@ink;
}
QPushButton#tool:checked {background:@selected;}
QPushButton#ghost:pressed,QPushButton#link:pressed,QPushButton#small:pressed,QPushButton#tool:pressed,
QPushButton#segment:pressed,QPushButton#theme:pressed,QPushButton#section:pressed,QPushButton#step:pressed {
    background:@pressed;
}
QPushButton:disabled,QPushButton#primary:disabled,QPushButton#secondary:disabled {
    background:@estimate;border-color:@line;color:@disabled;
}
QPushButton#ghost:disabled,QPushButton#small:disabled,QPushButton#tool:disabled,QPushButton#link:disabled,
QPushButton#section:disabled,QPushButton#step:disabled,QPushButton#segment:disabled {
    background:transparent;color:@disabled;
}
QComboBox,QSpinBox,QDoubleSpinBox {padding:5px 8px;}
QSpinBox,QDoubleSpinBox {border-bottom-color:@underline;selection-color:@on;selection-background-color:@accent;}
QSpinBox:focus,QDoubleSpinBox:focus {background:@editing;border-bottom:2px solid @accent;padding-bottom:4px;}
QComboBox {combobox-popup:0;}
QComboBox#preset {min-height:25px;padding-left:12px;}
QComboBox#inline {background:transparent;border:1px solid transparent;padding:2px 4px;}
QComboBox#inline:hover,QComboBox#inline:on {background:@surface;border-color:@edge;}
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
QScrollBar:vertical {background:transparent;width:8px;margin:2px 2px 3px 1px;}
QScrollBar::handle:vertical {background:@scroll;min-height:24px;border-radius:2px;}
QScrollBar::handle:vertical:hover {background:@muted;}
QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0;}
QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical {background:transparent;}
QProgressBar {background:@track;border:0;border-radius:2px;text-align:center;}
QProgressBar::chunk {background:@accent;border-radius:2px;}
QToolTip {padding:5px 8px;color:@ink;background:@card;border:1px solid @edge;border-radius:4px;}
)";
    // Serialize alpha explicitly. QColor::name() would turn translucent strokes opaque.
    const auto rgba=[](const QColor &c){
        return QString("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
    };
    const auto put=[&](const char *key,const QColor &c){sheet.replace(key,rgba(c));};
    // The canvas already diffuses the artwork. A light wash lets each field
    // inherit that local colour without capturing or blurring it a second time.
    const auto surface=[&](const char *key,int top,int bottom,const QColor &opaque){
        if(solid){put(key,opaque);return;}
        const auto wash=[dark](int a){return dark?QColor(241,247,255,a):QColor(255,255,255,a);};
        sheet.replace(key,QString("qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 %1,stop:1 %2)")
                          .arg(rgba(wash(top)),rgba(wash(bottom))));
    };
    surface("@surface",dark?24:196,dark?15:143,control());
    surface("@hover",dark?35:232,dark?25:192,
            contrast?control():dark?control().lighter(114):control().darker(103));
    put("@base",base());put("@card",card());put("@line",line());
    put("@ink",ink);put("@muted",muted());put("@disabled",dim);put("@link",link);
    put("@accent",accent());put("@on",onAccent());
    put("@focus",contrast?ink:link);
    put("@editing",solid?control():dark?QColor(15,23,35,148):QColor(255,255,255,221));
    put("@green",contrast?ink:QColor(dark?"#79e4bb":"#097858"));
    put("@red",contrast?ink:QColor(dark?"#ff999d":"#b01c22"));
    put("@edge",contrast?ink:dark?QColor(242,248,255,24):QColor(31,55,81,29));
    put("@top",contrast?ink:dark?QColor(255,255,255,40):QColor(31,55,81,19));
    put("@bottom",contrast?ink:dark?QColor(2,8,17,63):QColor(31,55,81,48));
    put("@highlight",contrast?ink:dark?QColor(242,248,255,43):QColor(31,55,81,45));
    put("@underline",contrast?ink:dark?QColor(225,236,255,122):QColor(31,55,81,128));
    put("@track",contrast?ink:dark?QColor(225,236,255,47):QColor(31,55,81,38));
    put("@outline",contrast?ink:QColor(Qt::transparent));
    put("@glint",contrast?ink:QColor(255,255,255,dark?65:40));
    put("@estimate",solid?control():dark?QColor(236,245,255,15):QColor(255,255,255,113));
    put("@row",solid?control():dark?QColor(236,245,255,16):QColor(31,55,81,12));
    put("@pressed",solid?card():dark?QColor(236,245,255,11):QColor(31,55,81,21));
    QColor tint=accent();
    tint.setAlpha(contrast?0:27);put("@selected",tint);
    tint=muted();tint.setAlpha(contrast?255:140);put("@scroll",tint);
    put("@hot",contrast?accent():accent().lighter(106));
    put("@down",contrast?accent():accent().darker(107));
    app.setStyleSheet(sheet);
}
} // namespace oe::fluent
