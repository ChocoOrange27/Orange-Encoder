// SPDX-License-Identifier: GPL-3.0-only
#include "ui.h"
#include "fluent.h"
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
        auto fill=checked?active:((opt->state&State_MouseOver)&&!highContrast()?hover():control());
        if(enabled&&!highContrast()&&(opt->state&State_Sunken))fill=fill.darker(110);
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
    return QColor(darkMode()?"#97979b":"#727276");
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
    font.setStyleStrategy(QFont::NoSubpixelAntialias);
    font.setPixelSize(13);
    app.setFont(font);
}

void applyStyle(QApplication &app){
    const bool contrast=highContrast(),dark=darkMode();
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
QDialog,QMessageBox {background:@card;}
QFrame#updateActions {background:@base;border:none;border-top:1px solid @line;}
QFrame#rule {background:@line;border:none;}
QFrame#version {border:1px solid transparent;background:transparent;border-radius:5px;}
QFrame#version:hover {background:@row;}
QFrame#version[selected="true"] {background:@selected;}
QFrame#drop {background:transparent;border:2px solid transparent;border-radius:8px;}
QFrame#drop[dragging="true"] {background:@selected;border:2px dashed @accent;}
QFrame#estimate {background:@estimate;border:1px solid @outline;border-radius:8px;}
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
QLabel#count {background:@estimate;color:@ink;font-size:12px;padding:1px 7px;border-radius:6px;}
QLabel#badge {font-size:13px;color:@muted;font-weight:500;}

QPushButton,QComboBox,QSpinBox,QDoubleSpinBox {
    border:1px solid @edge;border-bottom-color:@bottom;border-radius:4px;
    background:@control;color:@ink;min-height:20px;padding:5px 12px;
}
QPushButton:hover,QComboBox:hover,QSpinBox:hover,QDoubleSpinBox:hover {background:@hover;}
QPushButton:pressed,QComboBox:on {background:@pressed;border-color:@line;}
QPushButton#primary,QPushButton#secondary {padding:7px 20px;}
QPushButton#primary {font-weight:600;background:@accent;color:@on;border-color:@outline;}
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
QPushButton#section {text-align:left;min-height:26px;padding:4px;}
QPushButton#step {padding:0;min-height:0;font-size:15px;}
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
QSpinBox,QDoubleSpinBox {border-bottom-color:@muted;selection-color:@on;selection-background-color:@accent;}
QSpinBox:focus,QDoubleSpinBox:focus {background:@control;border-bottom:2px solid @accent;padding-bottom:4px;}
QComboBox {combobox-popup:0;}
QComboBox#preset {min-height:25px;padding-left:12px;}
QComboBox#inline {background:transparent;border:1px solid transparent;padding:2px 4px;}
QComboBox#inline:hover,QComboBox#inline:on {background:@control;border-color:@edge;}
QComboBox::drop-down {border:none;width:21px;}
QComboBox::down-arrow {image:none;width:0;height:0;}
QComboBox QAbstractItemView {background:transparent;border:0;outline:0;padding:0;}
QComboBox:disabled,QSpinBox:disabled,QDoubleSpinBox:disabled {color:@disabled;background:@estimate;}
QCheckBox {spacing:8px;color:@ink;}
QCheckBox:disabled {color:@disabled;}
QPushButton:focus,QPushButton#primary:focus,QPushButton#ghost:focus,QPushButton#link:focus,
QPushButton#small:focus,QPushButton#tool:focus,QPushButton#segment:focus,QPushButton#theme:focus,
QPushButton#section:focus,QPushButton#step:focus,QComboBox:focus,QComboBox#inline:focus {
    border-color:@ink;
}
QScrollBar:vertical {background:transparent;width:8px;margin:2px 2px 3px 1px;}
QScrollBar::handle:vertical {background:@scroll;min-height:24px;border-radius:2px;}
QScrollBar::handle:vertical:hover {background:@muted;}
QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0;}
QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical {background:transparent;}
QProgressBar {background:@line;border:0;border-radius:2px;text-align:center;}
QProgressBar::chunk {background:@accent;border-radius:2px;}
QToolTip {padding:5px 8px;color:@ink;background:@card;border:1px solid @edge;border-radius:4px;}
)";
    // Serialize alpha explicitly. QColor::name() would turn translucent strokes opaque.
    const auto put=[&](const char *key,const QColor &c){
        sheet.replace(key,QString("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha()));
    };
    put("@base",base());put("@card",card());put("@control",control());put("@line",line());
    put("@ink",ink);put("@muted",muted());put("@disabled",dim);put("@link",link);
    put("@accent",accent());put("@on",onAccent());
    put("@hover",contrast?control():QColor(dark?"#404145":"#f6f6f7"));
    put("@green",contrast?ink:QColor(dark?"#79e4bb":"#097858"));
    put("@red",contrast?ink:QColor(dark?"#ff999d":"#b01c22"));
    put("@edge",contrast?ink:(dark?QColor(255,255,255,22):QColor(0,0,0,26)));
    put("@bottom",contrast?ink:QColor(0,0,0,dark?88:47));
    put("@outline",contrast?ink:QColor(Qt::transparent));
    put("@estimate",contrast?card():QColor(dark?"#37383c":"#eff1f5"));
    put("@row",contrast?card():(dark?QColor(255,255,255,12):QColor(0,0,0,9)));
    put("@pressed",contrast?card():(dark?QColor(255,255,255,23):QColor(0,0,0,17)));
    QColor tint=accent();
    tint.setAlpha(contrast?0:24);put("@selected",tint);
    tint=muted();tint.setAlpha(contrast?255:140);put("@scroll",tint);
    put("@hot",contrast?accent():accent().lighter(106));
    put("@down",contrast?accent():accent().darker(107));
    app.setStyleSheet(sheet);
}
} // namespace oe::fluent
