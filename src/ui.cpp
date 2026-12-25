// SPDX-License-Identifier: GPL-3.0-only
#include "ui.h"
#include "media.h"

namespace oe {
namespace {
class Choice final : public QComboBox {
protected:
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
    auto *b=new QPushButton(label,parent);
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
    pal.setColor(QPalette::Window,QColor("#f5f6f8"));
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
QMainWindow, QStackedWidget, QScrollArea, QScrollArea > QWidget > QWidget {background:#f5f6f8;}
QFrame#header, QFrame#footer, QFrame#panel, QWidget#panelBody {background:white;}
QFrame#rule {background:#e5e7ec;border:none;}
QFrame#card {background:white;border:1px solid #e1e4e9;border-radius:10px;}
QFrame#drop {background:#ffffff;border:1.5px dashed #d1d4dd;border-radius:14px;}
QFrame#sample {background:#fff0e6;border-radius:18px;}
QLabel {background:transparent;border:none;color:#262930;}
QLabel#brand {font:700 19px 'Segoe UI';letter-spacing:-0.5px;}
QLabel#release {font:500 12px 'Segoe UI';color:#80848b;}
QLabel#hero {font-size:21px;font-weight:650;}
QLabel#heading {font-size:15px;font-weight:650;}
QLabel#name {font-weight:600;font-size:14px;}
QLabel#muted,QLabel#caption {font-size:12px;color:#676e79;}
QLabel#tiny {font-size:11px;color:#747b87;}
QLabel#help {color:#626977;line-height:1.5;}
QLabel#accent {color:#ae400d;font-size:12px;font-weight:600;}
QLabel#ok {color:#137453;font-size:12px;}
QLabel#err {color:#b23521;font-size:12px;}
QLabel#poster {background:#e9ebef;border-radius:5px;}
QLabel#badge {color:#a63e0e;background:#fff0e5;border-radius:5px;padding:3px 7px;font-size:12px;}
QPushButton {border:1px solid #dadde3;background:white;border-radius:7px;color:#32363e;padding:7px 12px;min-height:17px;}
QPushButton:hover {background:#fafafb;border-color:#b1b5bc;}
QPushButton:pressed {background:#edeff3;}
QPushButton:focus {border-color:#df611d;}
QPushButton#primary {background:#dc4e0b;border:1px solid #ce4608;color:white;font-weight:600;padding:10px 20px;}
QPushButton#primary:hover {background:#c94409;}
QPushButton#primary:pressed {background:#b23806;}
QPushButton#ghost,QPushButton#link,QPushButton#small {border:1px solid transparent;background:transparent;padding:5px 7px;color:#545a65;}
QPushButton#small {font-size:12px;}
QPushButton#ghost:hover,QPushButton#small:hover {background:#eef0f3;}
QPushButton#link {color:#c14508;}
QPushButton#link:hover,QPushButton:checked,QPushButton#small:checked,QPushButton#ghost:checked {background:#fff0e4;color:#ae420d;border:1px solid #ffd1af;}
QPushButton:disabled,QPushButton#ghost:disabled,QPushButton#small:disabled,QPushButton#link:disabled {color:#a4a9b1;}
QPushButton#primary:disabled {color:white;background:#e6a783;border:1px solid #e6a783;}
QPushButton#ghost:focus,QPushButton#small:focus,QPushButton#link:focus {border:1px solid #ea8b57;}
QComboBox, QSpinBox, QDoubleSpinBox {border:1px solid #d9dce2;background:white;border-radius:6px;min-height:23px;padding:4px 7px;}
QComboBox:hover,QSpinBox:hover,QDoubleSpinBox:hover {border-color:#abb0ba;}
QComboBox:focus,QSpinBox:focus,QDoubleSpinBox:focus {border-color:#e2753b;}
QComboBox::drop-down {border:none;width:21px;}
QComboBox::down-arrow {image:none;width:0;height:0;}
QComboBox:disabled,QSpinBox:disabled,QDoubleSpinBox:disabled {color:#959ba5;background:#f0f1f3;}
QComboBox QAbstractItemView {background:white;color:#24272d;border:1px solid #d9dce2;outline:0;selection-background-color:#ffecdf;selection-color:#a43b09;padding:4px;}
QComboBox QAbstractItemView::item {min-height:26px;}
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
