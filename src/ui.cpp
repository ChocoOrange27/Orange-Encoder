// SPDX-License-Identifier: GPL-3.0-only
#include "ui.h"
#include "media.h"

namespace oe {
namespace {
class SectionButton final : public QPushButton {
public:
    using QPushButton::QPushButton;
protected:
    void paintEvent(QPaintEvent *event) override {
        QPushButton::paintEvent(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor("#7c8594"),1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.translate(width()-12,height()/2.);
        if(isChecked())p.rotate(180);
        p.drawPolyline(QPolygonF{{-4.,-2.},{0.,2.},{4.,-2.}});
    }
};
class Choice final : public QComboBox {
protected:
    void initStyleOption(QStyleOptionComboBox *option) const override {
        QComboBox::initStyleOption(option);
        auto label=currentData(Qt::UserRole+1).toString();
        if(!label.isEmpty())option->currentText=label;
    }
    void paintEvent(QPaintEvent *event) override {
        QComboBox::paintEvent(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(isEnabled()?QColor("#717783"):QColor("#bdc1ca"),1.6,
                      Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.translate(width()-15,height()/2.);
        p.drawPolyline(QPolygonF{{-4.,-2.},{0.,2.},{4.,-2.}});
    }
    void wheelEvent(QWheelEvent *event) override {
        // Scrolling the inspector should never change a setting under the pointer.
        if (view()->isVisible()) QComboBox::wheelEvent(event);
        else event->ignore();
    }
};
}
QIcon symbol(const QString &name, const QColor &color) {
    QPixmap px(48,48);
    px.fill(Qt::transparent);
    QPainter p(&px);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(2,2);
    p.setPen(QPen(color,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    auto line = [&](int x,int y,int x2,int y2){p.drawLine(x,y,x2,y2);};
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
    if(name=="play"){p.setBrush(color);p.drawPolygon(QPolygon{{7,5},{19,12},{7,19}});}
    if(name=="stop"){p.setBrush(color);p.drawRoundedRect(QRectF(6,6,12,12),1,1);}
    if(name=="info"){p.drawEllipse(QPoint(12,12),9,9);line(12,11,12,16);line(12,7,12,7);}
    if(name=="trash"){line(4,6,20,6);line(9,3,15,3);line(6,6,7,20);line(7,20,17,20);line(17,20,18,6);line(10,10,10,16);line(14,10,14,16);}
    if(name=="film"){p.drawRoundedRect(QRectF(2,4,20,16),2,2);line(6,4,6,20);line(18,4,18,20);for(int y:{9,15}){line(2,y,6,y);line(18,y,22,y);}}
    p.end();
    return QIcon(px);
}
QPushButton *button(const QString &label,const QString &style,const QString &glyph,QWidget *parent) {
    QPushButton *b=style=="section"?new SectionButton(label,parent):new QPushButton(label,parent);
    b->setObjectName(style);
    b->setCursor(Qt::PointingHandCursor);
    b->setAutoDefault(false);
    if(!glyph.isEmpty()) b->setIcon(symbol(glyph,style=="primary"?QColor("white"):style=="link"?QColor("#c44e13"):QColor("#62666f")));
    b->setIconSize({17,17});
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
QComboBox *combo() {
    auto *c=new Choice;
    c->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    c->setMinimumContentsLength(1);
    c->setMaxVisibleItems(14);
    c->setCursor(Qt::PointingHandCursor);
    c->setFocusPolicy(Qt::StrongFocus);
    return c;
}
void clearLayout(QLayout *layout){
    while(auto *child=layout->takeAt(0)){
        if(auto *widget=child->widget()){widget->hide();widget->deleteLater();}
        else if(child->layout()) clearLayout(child->layout());
        delete child;
    }
}
QPixmap welcomeArt(){
    // Draw a small stack of film frames at double resolution for scaled desktops.
    QPixmap px(532,304);px.fill(Qt::transparent);
    QPainter p(&px);p.scale(2,2);p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    auto frame=[&](int x,int y,qreal angle,QColor color){
        p.save();p.translate(x,y);p.rotate(angle);
        p.setBrush(color);p.drawRoundedRect(QRectF(-66,-41,132,82),11,11);
        p.setBrush(QColor(255,255,255,175));
        for(int i=0;i<10;++i)p.drawRoundedRect(QRectF(-59+i*12.4,-36,7,5),1.4,1.4);
        p.restore();
    };
    frame(149,69,14,QColor("#ffb86b"));
    frame(116,73,-14,QColor("#ffdaae"));
    p.save();p.translate(133,81);p.rotate(-4);
    for(int i=11;i>0;--i){
        p.setBrush(QColor(103,60,33,3));
        p.drawRoundedRect(QRectF(-70-i, -40-i,140+i*2,90+i*2),13+i,13+i);
    }
    p.setBrush(Qt::white);p.drawRoundedRect(QRectF(-74,-47,148,94),14,14);
    QPainterPath window;window.addRoundedRect(QRectF(-70,-43,140,86),11,11);
    p.setClipPath(window);
    QLinearGradient sky(0,-43,0,24);
    sky.setColorAt(0,QColor("#ff813b"));sky.setColorAt(.53,QColor("#ffba66"));sky.setColorAt(1,QColor("#ffe7a0"));
    p.fillPath(window,sky);p.setBrush(QColor("#fff4c7"));p.drawEllipse(QPointF(32,-13),15,15);
    QPainterPath hills;
    hills.moveTo(-80,6);hills.cubicTo(-26,-38,10,43,80,-6);hills.lineTo(80,50);hills.lineTo(-80,50);
    p.fillPath(hills,QColor("#f37c3f"));
    QPainterPath near;
    near.moveTo(-80,-8);near.cubicTo(-30,-2,-7,44,80,12);near.lineTo(80,50);near.lineTo(-80,50);
    p.fillPath(near,QColor("#d95135"));
    QPainterPath far;
    far.moveTo(-80,36);far.cubicTo(-8,34,43,1,80,4);far.lineTo(80,50);far.lineTo(-80,50);
    p.fillPath(far,QColor("#913743"));
    p.setBrush(QColor(99,37,15,58));p.drawEllipse(QPointF(0,2),20,20);
    p.setBrush(Qt::white);p.drawEllipse(QPointF(0,0),20,20);
    p.setBrush(QColor("#f46624"));p.setPen(QPen(QColor("#f46624"),2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    p.drawPolygon(QPolygonF{{-4,-8},{8,0},{-4,8}});
    p.restore();
    auto star=[&](int x,int y,int r,QColor c){
        p.save();p.translate(x,y);p.scale(r,r);p.setBrush(c);
        QPainterPath s;s.moveTo(0,-1);s.quadTo(0,0,1,0);s.quadTo(0,0,0,1);
        s.quadTo(0,0,-1,0);s.quadTo(0,0,0,-1);p.drawPath(s);
        p.restore();
    };
    star(35,45,8,QColor("#ffa844"));star(222,99,9,QColor("#fa7226"));star(235,84,4,QColor("#ffb651"));
    p.end();px.setDevicePixelRatio(2);return px;
}
void showAbout(QWidget *parent){
    QMessageBox box(parent);
    box.setWindowTitle("关于 Orange Encoder");
    box.setIconPixmap(qApp->windowIcon().pixmap(56));
    box.setText("Orange Encoder  " OE_VERSION);
    box.setInformativeText("本地视频转码与压缩  ·  GPL-3.0-only\n\n使用 Qt " + QString(qVersion())
        + " 和 FFmpeg。视频仅在本机处理。\n\n第三方许可及对应源码信息见随附的 licenses 目录。");
    box.setDetailedText("FFmpeg    "+QDir::toNativeSeparators(tool("ffmpeg"))+"\nffprobe    "
        +QDir::toNativeSeparators(tool("ffprobe"))+"\nhttps://github.com/ChocoOrange27/Orange-Encoder");
    box.addButton("关闭",QMessageBox::AcceptRole);
    box.exec();
}

void installStyle(QApplication &app){
    app.setStyle("Fusion");
    QFont font;
#ifdef Q_OS_WIN
    font.setFamilies({"Segoe UI","Microsoft YaHei UI"});
#endif
    font.setPixelSize(13);
    app.setFont(font);
    QPalette pal;
    pal.setColor(QPalette::Window,QColor("#f6f7f9"));
    pal.setColor(QPalette::WindowText,QColor("#24272e"));
    pal.setColor(QPalette::ButtonText,QColor("#24272e"));
    pal.setColor(QPalette::Base,Qt::white);
    pal.setColor(QPalette::Text,QColor("#24272e"));
    pal.setColor(QPalette::Button,Qt::white);
    pal.setColor(QPalette::Highlight,QColor("#d95010"));
    pal.setColor(QPalette::HighlightedText,Qt::white);
    app.setPalette(pal);
    app.setWindowIcon(QIcon(":/assets/orange.ico"));
    app.setStyleSheet(R"(

QMainWindow,QStackedWidget,QScrollArea,QScrollArea > QWidget > QWidget {background:#f6f7f9;}
QFrame#header,QFrame#footer,QFrame#panel,QWidget#panelBody {background:white;}
QFrame#rule {background:#e8ebef;border:none;}
QFrame#stack {background:white;border:1px solid #e4e7ed;border-radius:12px;}
QFrame#version {border:0;background:transparent;border-radius:10px;}
QFrame#version[selected="true"] {background:#fff4e9;border-left:3px solid #f37932;}
QFrame#drop {background:#ffffff;border:1px dashed #cdd2db;border-radius:15px;}
QFrame#segments {background:#f0f2f5;border-radius:9px;}
QFrame#estimate {background:#f5f7fa;border:1px solid #ebedf1;border-radius:10px;}
QLabel {background:transparent;border:none;color:#20232d;}
QLabel#brand {font:700 19px 'Segoe UI';letter-spacing:-0.6px;}
QLabel#hero {font-size:22px;font-weight:650;color:#20232d;}
QLabel#heading {font-size:18px;font-weight:650;}
QLabel#name {font-weight:600;font-size:14px;}
QLabel#estimateAfter {font-weight:650;font-size:18px;color:#202632;}
QLabel#estimateChange {font-size:13px;font-weight:600;}
QLabel#estimateRatio {font-size:12px;color:#4d5868;}
QLabel#muted,QLabel#caption,QLabel#estimateTitle {font-size:12px;color:#697282;}
QLabel#tiny {font-size:12px;color:#858c98;}
QLabel#help {font-size:14px;color:#737b8b;}
QLabel#accent {color:#c4480f;font-size:12px;font-weight:600;}
QLabel#ok {color:#087456;font-size:12px;}
QLabel#err {color:#b23521;font-size:12px;}
QLabel#poster {background:#e9ebef;border-radius:7px;}
QLabel#count {background:#e8ebf1;color:#5c6573;font-size:12px;font-weight:600;padding:2px 7px;border-radius:9px;}
QLabel#badge {color:#b9460a;background:#fff0e3;border-radius:6px;padding:3px 9px;font-size:12px;font-weight:600;}
QPushButton {border:1px solid #dce0e6;background:white;border-radius:8px;color:#323946;padding:8px 13px;min-height:17px;}
QPushButton:hover {background:#fafafb;border-color:#b1b5bc;}
QPushButton:pressed {background:#eef0f5;}
QPushButton:focus {border-color:#ed8442;}
QPushButton#primary,QPushButton#secondary {font-size:14px;min-height:20px;padding:10px 18px;border-radius:9px;}
QPushButton#primary {background:#ed5b17;border:1px solid #e75912;color:white;font-weight:600;}
QPushButton#primary:hover {background:#d74c0b;border-color:#cf4709;}
QPushButton#primary:pressed {background:#be3d05;}
QPushButton#ghost,QPushButton#link,QPushButton#small,QPushButton#tool {border:1px solid transparent;background:transparent;padding:5px 7px;color:#5c6574;}
QPushButton#small {font-size:12px;padding:5px 4px;}
QPushButton#tool {padding:5px 4px;min-width:19px;max-width:19px;}
QPushButton#ghost:hover,QPushButton#small:hover,QPushButton#tool:hover {background:#eef1f5;}
QPushButton#link {color:#c74a0c;font-size:12px;}
QPushButton#link:hover,QPushButton#tool:checked {background:#ffead8;color:#b23a07;}
QPushButton:disabled,QPushButton#ghost:disabled,QPushButton#small:disabled,QPushButton#link:disabled {color:#a4a9b1;}
QPushButton#primary:disabled {color:white;background:#f6b898;border:1px solid #f6b898;}
QPushButton#ghost:focus,QPushButton#small:focus,QPushButton#link:focus,QPushButton#tool:focus {border:1px solid #ea8b57;}
QPushButton#segment {background:transparent;border:1px solid transparent;border-radius:7px;padding:6px 2px;color:#616b79;}
QPushButton#segment:hover {color:#252936;}
QPushButton#segment:checked {border:1px solid #e5e7eb;background:white;color:#c44609;font-weight:600;}
QPushButton#segment:focus,QPushButton#section:focus {border-color:#f7a780;}
QPushButton#section {border:1px solid transparent;background:transparent;border-radius:5px;padding:3px 0px;min-height:23px;text-align:left;font-weight:600;color:#252b36;}
QPushButton#section:hover {color:#d85618;background:#fafafa;}
QPushButton#step {padding:0;min-height:0;min-width:0;font:600 15px 'Segoe UI';color:#555e6e;background:#f1f3f6;border:0;border-radius:5px;}
QPushButton#step:hover,QPushButton#step:focus {background:#ffebdc;color:#b04100;}
QPushButton#step:pressed {background:#ffd6b6;}
QComboBox,QSpinBox,QDoubleSpinBox {border:1px solid #dce1e8;background:white;border-radius:7px;min-height:24px;padding:5px 8px;color:#2b3340;}
QComboBox#preset {min-height:28px;font-weight:550;padding-left:12px;}
QComboBox#inline {background:transparent;border:1px solid transparent;min-height:20px;padding:2px 4px;font-weight:600;color:#333945;}
QComboBox#inline:hover {border-color:#e3e6ea;background:#f4f6f8;}
QComboBox:hover,QSpinBox:hover,QDoubleSpinBox:hover {border-color:#abb0ba;}
QComboBox:focus,QSpinBox:focus,QDoubleSpinBox:focus {border-color:#e2753b;}
QComboBox::drop-down {border:none;width:21px;}
QComboBox::down-arrow {image:none;width:0;height:0;}
QComboBox:disabled,QSpinBox:disabled,QDoubleSpinBox:disabled {color:#959ba5;background:#f0f1f3;}
QComboBox QAbstractItemView {background:white;color:#24272d;border:1px solid #d9dce2;outline:0;selection-background-color:#ffecdf;selection-color:#a43b09;padding:4px;}
QComboBox QAbstractItemView::item {min-height:28px;}
QCheckBox {spacing:7px;color:#343942;}
QScrollArea {border:0;}
QScrollBar:vertical {background:transparent;width:9px;margin:0;}
QScrollBar::handle:vertical {background:#c9cdd3;min-height:24px;border-radius:4px;}
QScrollBar::handle:vertical:hover {background:#a8adb5;}
QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0;}
QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical {background:transparent;}
QProgressBar {background:#ebeef2;border:0;border-radius:2px;text-align:center;}
QProgressBar::chunk {background:#eb621e;border-radius:2px;}
QToolTip {padding:4px;color:#252831;background:#fff9ef;border:1px solid #e5e1dc;}
)");
}
} // namespace oe
