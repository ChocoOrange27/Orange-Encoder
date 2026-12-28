// SPDX-License-Identifier: GPL-3.0-only
#include "queuecard.h"
#include "fluent.h"
#include "ui.h"

namespace oe::fluent {
VersionRow::VersionRow(bool subrow,bool encoding,bool hasResults)
    :subrow(subrow),encoding(encoding),hasResults(hasResults){
    setObjectName("version");
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    setMinimumHeight(subrow?62:78);
    line=new QHBoxLayout(this);
    line->setContentsMargins(subrow?32:14,subrow?9:11,12,subrow?9:11);
    output=new QWidget(this);
    output->setObjectName("outputPlan");
    plan=new QVBoxLayout(output);
    plan->setContentsMargins(0,0,0,0);
    plan->setSpacing(1);
    plan->setAlignment(Qt::AlignVCenter);
    output->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Preferred);
    commands=new QWidget(this);
    commands->setObjectName("rowActions");
    tools=new QHBoxLayout(commands);
    tools->setContentsMargins(0,0,0,0);
    tools->setSpacing(4);
    tools->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    line->addWidget(output);
    line->addWidget(commands);
}

void VersionRow::setAction(const QString &label){
    actionLabel=label;
    const bool reveal=label=="打开目录";
    const auto role=label=="取消"?"cancelItem":"link";
    if(action->objectName()!=role){
        action->setObjectName(role);
        action->style()->unpolish(action);
        action->style()->polish(action);
    }
    if(reveal&&action->icon().isNull()){
        setGlyph(action,"folder");
        action->setIconSize({18,14});
    }
    action->setAccessibleName(label);
    action->setText(reveal&&width()<600?QString():label);
    action->setVisible(!label.isEmpty());
}

// Reflow without rebuilding a live combo box or moving keyboard focus.
void VersionRow::resizeEvent(QResizeEvent *event){
    QFrame::resizeEvent(event);
    const bool narrow=width()<600;
    line->setSpacing(narrow?8:12);
    if(poster)poster->setFixedSize(narrow?QSize(72,44):QSize(92,56));
    output->setFixedWidth(encoding?230:narrow?144:178);
    commands->setFixedWidth(encoding?96:(narrow?104:138)+(hasResults?(narrow?52:96):0));
    if(extra){
        extra->setText(narrow?"":subrow?"移除":"版本");
        extra->setFixedWidth(narrow?32:64);
        extra->setIconSize(narrow?QSize(14,14):QSize(18,14));
    }
    if(actionLabel=="打开目录")action->setText(narrow?QString():actionLabel);
}

namespace {
// Clip the fill to the card's bottom corners without resizing the card or
// changing the scroll position every time the next output starts.
class ClipProgress final : public QProgressBar {
public:
    explicit ClipProgress(QWidget *parent):QProgressBar(parent){
        setObjectName("clipProgress");
        setAccessibleName("当前任务进度");
        setTextVisible(false);
        setFixedHeight(3);
        hide();
    }
    void paintEvent(QPaintEvent *) override{
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath clip;
        clip.addRoundedRect(QRectF(0,-16,width(),height()+16),8,8);
        p.setClipPath(clip);
        p.fillRect(rect(),line());
        p.setPen(Qt::NoPen);
        p.setBrush(accent());
        p.drawRoundedRect(QRectF(0,0,width()*value()/100.,height()),1.5,1.5);
    }
};

class NoticeIcon final : public QWidget {
public:
    explicit NoticeIcon(QWidget *parent):QWidget(parent){setFixedSize(16,16);}
    void paintEvent(QPaintEvent *) override{
        QPainter p(this);
        paintStatusIcon(p,rect(),parentWidget()->property("warning").toBool());
    }
};
}

ClipCard::ClipCard(bool encoding){
    setObjectName("card");
    setAttribute(Qt::WA_Hover);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    stack=new QVBoxLayout(this);
    stack->setContentsMargins(1,1,1,1);
    stack->setSpacing(0);
    if(encoding)progress=new ClipProgress(this);
}
void ClipCard::add(VersionRow *row){
    row->owner=this;
    if(!rows.isEmpty())stack->addWidget(rule());
    stack->addWidget(row);
    rows<<row;
    if(row->property("selected").toBool())selected=row;
}
void ClipCard::setRunning(VersionRow *row,bool active){
    if(!progress||(!active&&row!=selected))return;
    selected=active?row:nullptr;
    row->setProperty("selected",active);
    progress->setValue(0);
    progress->setVisible(active);
    if(active)progress->raise();
    update();
}
void ClipCard::setProgress(int percent){
    if(progress)progress->setValue(percent);
}
void ClipCard::resizeEvent(QResizeEvent *event){
    QFrame::resizeEvent(event);
    if(progress)progress->setGeometry(0,height()-3,width(),3);
}
void ClipCard::paintEvent(QPaintEvent *){
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const auto bounds=QRectF(rect()).adjusted(.5,.5,-.5,-.5);
    QPainterPath path;
    path.addRoundedRect(bounds,8,8);
    p.fillPath(path,cardFill(underMouse()));
    p.save();
    p.setClipPath(path);
    for(auto *row:rows){
        const bool sub=row!=rows.first();
        if(row==selected){
            p.fillRect(row->geometry(),selection());
            const int h=sub?20:24;
            p.setPen(Qt::NoPen);
            p.setBrush(highContrast()?text():accent());
            p.drawRoundedRect(QRectF(-2,row->y()+(row->height()-h)*.5,6,h),2,2);
        }else if(sub){
            p.fillRect(row->geometry(),row->underMouse()?hover():secondaryFill());
        }
    }
    p.restore();
    QLinearGradient rim(bounds.topLeft(),bounds.bottomLeft());
    const auto edge=highContrast()?text():darkMode()?QColor(255,255,255,19):QColor(0,0,0,17);
    rim.setColorAt(0,!highContrast()&&darkMode()?QColor(255,255,255,24):edge);
    rim.setColorAt(.12,edge);
    p.strokePath(path,QPen(selected?QBrush(selection(true)):QBrush(rim),1));
}

void paintStatusIcon(QPainter &p,const QRectF &box,bool error){
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(box.topLeft());
    p.scale(box.width()/16,box.height()/16);
    p.setPen(Qt::NoPen);
    p.setBrush(error?danger():success());
    p.drawEllipse(QPointF(8,8),7,7);
    p.setPen(QPen(base(),1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    if(error){
        p.drawLine(8,5,8,8);p.drawPoint(8,11);
    }else p.drawPolyline(QPolygonF{{4.8,8},{7,10.2},{11.2,5.9}});
    p.restore();
}

QWidget *infoBar(QLabel *label){
    auto *wrapper=new QWidget;
    auto *outer=new QVBoxLayout(wrapper);
    outer->setContentsMargins(0,0,4,10);
    auto *bar=new QFrame;
    bar->setObjectName("infoBar");
    outer->addWidget(bar);
    auto *layout=new QHBoxLayout(bar);
    layout->setContentsMargins(12,9,12,9);
    layout->setSpacing(10);
    layout->addWidget(new NoticeIcon(bar));
    layout->addWidget(label,1);
    auto *close=button({},"ghost","close");
    close->setFixedSize(24,24);
    close->setAccessibleName("关闭提示");
    close->setToolTip(close->accessibleName());
    layout->addWidget(close);
    QObject::connect(close,&QPushButton::clicked,wrapper,&QWidget::hide);
    wrapper->hide();
    return wrapper;
}
} // namespace oe::fluent
