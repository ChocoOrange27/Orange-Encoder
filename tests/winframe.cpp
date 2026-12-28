// SPDX-License-Identifier: GPL-3.0-only
#include "mainwindow.h"
#include "ui.h"
#include <qt_windows.h>
#include <dwmapi.h>

namespace {
class FrameCounter final : public QObject {
public:
    int frames=0;
    bool eventFilter(QObject *,QEvent *event) override{
        if(event->type()==QEvent::Paint)++frames;
        return false;
    }
};
// Ask only our own HWND to paint, including its non-client area. QWidget::grab
// omits the frame and grabbing screen pixels can include unrelated windows.
bool saveFrame(HWND hwnd,const RECT &bounds,const QString &path){
    const int width=bounds.right-bounds.left,height=bounds.bottom-bounds.top;
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=width;
    info.bmiHeader.biHeight=-height;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    info.bmiHeader.biCompression=BI_RGB;
    HDC dc=CreateCompatibleDC(nullptr);
    if(!dc)return false;
    void *bits=nullptr;
    HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    bool saved=false;
    if(bitmap){
        auto old=SelectObject(dc,bitmap);
        if(old&&PrintWindow(hwnd,dc,PW_RENDERFULLCONTENT)){
            GdiFlush();
            QImage image(static_cast<uchar*>(bits),width,height,QImage::Format_RGB32);
            saved=image.save(path);
        }
        if(old)SelectObject(dc,old);
        DeleteObject(bitmap);
    }
    DeleteDC(dc);
    return saved;
}

QPushButton *control(QWidget *header,const QString &name){
    for(auto *button:header->findChildren<QPushButton*>())
        if(button->isVisible()&&(button->accessibleName()==name||button->text()==name))return button;
    return nullptr;
}
}

#define REQUIRE(expr) do {if(!(expr)){qCritical()<<"Failed at line"<<__LINE__<<#expr;return 1;}}while(false)
int main(int argc,char **argv){
    oe::EncoderApplication app(argc,argv);
    if(app.platformName()!="windows"||app.arguments().size()<2){
        qCritical()<<"usage: orange_winframe_tests -platform windows empty_output_dir [test clips...]";
        return 2;
    }
    QDir out(app.arguments().at(1));
    REQUIRE(out.mkpath(".")&&out.isEmpty());
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,out.absolutePath());
    QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,out.absolutePath());
    app.setOrganizationName("Orange Encoder");
    app.setApplicationName("Orange Encoder");
    app.setApplicationVersion(OE_VERSION);
    oe::installStyle(app);
    oe::MainWindow window;
    window.setAttribute(Qt::WA_ShowWithoutActivating);
    const auto hwnd=reinterpret_cast<HWND>(window.winId());
    SetWindowLongPtrW(hwnd,GWL_EXSTYLE,GetWindowLongPtrW(hwnd,GWL_EXSTYLE)|WS_EX_NOACTIVATE);
    auto *header=window.findChild<QWidget*>("header");
    REQUIRE(header);
    window.show();
    app.attach(window);
    FrameCounter counter;
    QStringList states{"normal","reactivated","light","maximized","restored","compact"};
    const auto clips=app.arguments().mid(2);
    if(!clips.isEmpty())states.insert(2,"queue");
    QScreen *other=nullptr;
    for(auto *screen:app.screens()){
        if(screen!=window.screen()&&!qFuzzyCompare(screen->devicePixelRatio(),window.devicePixelRatioF())){
            other=screen;
            states.append("other-display");
            break;
        }
    }
    for(const auto &state:states){
        const bool maximized=state=="maximized";
        if(state=="reactivated"){
            SendMessageW(hwnd,WM_NCACTIVATE,FALSE,0);
            SendMessageW(hwnd,WM_NCACTIVATE,TRUE,0);
        }
        if(state=="queue"){
            // Read-only fixture import. Include the native non-client area
            // when checking tool spacing on the populated window, too.
            window.addPaths(clips);
            QElapsedTimer load;load.start();
            auto *start=control(&window,"开始转码");
            REQUIRE(start);
            while(!start->isEnabled()){
                app.processEvents(QEventLoop::AllEvents,25);
                QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
                QThread::msleep(10);
                REQUIRE(load.elapsed()<30000);
            }
            REQUIRE(window.findChildren<QFrame*>("card").size()==clips.size());
        }
        if(state=="light"||state=="restored"){
            auto *toggle=control(header,state=="light"?"浅色模式":"深色模式");
            REQUIRE(toggle);
            counter.frames=0;
            QElapsedTimer change;
            change.start();
            toggle->click();
            qInfo()<<"Theme click ms"<<change.elapsed();
            if(auto *layer=window.findChild<QWidget*>("themeFade"))layer->installEventFilter(&counter);
        }
        if(maximized)window.showMaximized();
        if(state=="restored")window.showNormal();
        if(state=="compact")window.resize(910,480);
        if(state=="other-display"){
            window.resize(1120,720);
            window.move(other->availableGeometry().center()-window.rect().center());
        }
        window.lower();
        QElapsedTimer timer;
        timer.start();
        QEventLoop animation;
        QTimer::singleShot(250,Qt::PreciseTimer,&animation,&QEventLoop::quit);
        animation.exec();
        while(!IsWindowVisible(hwnd)||!window.windowHandle()->isExposed()
              ||(state=="other-display"&&window.screen()!=other)
              ||bool(IsZoomed(hwnd))!=maximized){
            app.processEvents(QEventLoop::AllEvents,25);
            QThread::msleep(5);
            REQUIRE(timer.elapsed()<5000);
        }
        DwmFlush();
        if(state=="light")qInfo()<<"Theme repaints in first 250ms"<<counter.frames;
        RECT bounds{};
        POINT origin{};
        REQUIRE(GetWindowRect(hwnd,&bounds)&&ClientToScreen(hwnd,&origin));
        qInfo()<<state<<"size"<<window.size()<<"DPR"<<window.devicePixelRatioF()
               <<"client offset"<<origin.x-bounds.left<<origin.y-bounds.top;
        REQUIRE(saveFrame(hwnd,bounds,out.filePath(state+".png")));
        REQUIRE(oe::darkMode()==(state!="light"&&!maximized));
        constexpr LONG_PTR required=WS_CAPTION|WS_THICKFRAME|WS_SYSMENU|WS_MINIMIZEBOX|WS_MAXIMIZEBOX;
        REQUIRE((GetWindowLongPtrW(hwnd,GWL_STYLE)&required)==required);
        REQUIRE(!(GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_LAYERED));
        if(window.property("integratedCaption").toBool()){
            const auto dpi=GetDpiForWindow(hwnd);
            const int x=origin.x+qRound(header->width()*.35*window.devicePixelRatioF());
            const int y=origin.y+MulDiv(18,dpi,96);
            REQUIRE(SendMessageW(hwnd,WM_NCHITTEST,0,MAKELPARAM(x,y))==HTCAPTION);
            int i=0;
            for(auto expected:{HTCLOSE,HTMAXBUTTON,HTMINBUTTON}){
                const int cx=bounds.right-MulDiv(23+46*i++,dpi,96);
                const auto hit=SendMessageW(hwnd,WM_NCHITTEST,0,MAKELPARAM(cx,y));
                if(hit!=expected){
                    RECT strip{};
                    const auto hr=DwmGetWindowAttribute(hwnd,DWMWA_CAPTION_BUTTON_BOUNDS,&strip,sizeof(strip));
                    qCritical()<<"Caption hit"<<hit<<"expected"<<expected<<"point"<<cx-bounds.left<<y-bounds.top
                               <<"button strip"<<hr<<strip.left<<strip.top<<strip.right<<strip.bottom;
                }
                REQUIRE(hit==expected);
            }
        }
#if QT_VERSION >= QT_VERSION_CHECK(6,9,0)
        REQUIRE(!(window.windowHandle()->flags()&Qt::ExpandedClientAreaHint));
#endif
        // Qt's expanded caption uses a separate layered HWND. Even a native
        // print of its parent can miss that second set of caption buttons.
        for(HWND child=GetWindow(hwnd,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)){
            if(!IsWindowVisible(child)||!(GetWindowLongPtrW(child,GWL_EXSTYLE)&WS_EX_LAYERED))continue;
            RECT rect{};
            REQUIRE(GetWindowRect(child,&rect));
            REQUIRE(rect.top>=origin.y+qRound(header->height()*window.devicePixelRatioF())
                    ||rect.right-rect.left<(bounds.right-bounds.left)/2);
        }
        REQUIRE(header->findChildren<QPushButton*>("theme").size()==1);
        for(const QString &label:QStringList{oe::darkMode()?"浅色模式":"深色模式","检查更新","关于"}){
            auto *button=control(header,label);
            REQUIRE(button&&button->isEnabled());
            const auto pos=button->mapTo(&window,button->rect().center());
            REQUIRE(window.childAt(pos)==button);
            const auto pt=pos*window.devicePixelRatioF();
            const auto hit=SendMessageW(hwnd,WM_NCHITTEST,0,MAKELPARAM(origin.x+pt.x(),origin.y+pt.y()));
            if(hit!=HTCLIENT)qCritical()<<label<<"unexpected hit"<<hit;
            REQUIRE(hit==HTCLIENT);
        }
    }
    // Interrupt a fade in both directions. The temporary overlay must not
    // intercept pointer input, desynchronise state or remain after settling.
    for(int i=0;i<4;++i){
        auto *button=control(header,(i%2)?"深色模式":"浅色模式");
        REQUIRE(button);
        const auto point=button->mapTo(&window,button->rect().center());
        REQUIRE(window.childAt(point)==button);
        counter.frames=0;
        button->click();
        REQUIRE(oe::darkMode()==bool(i%2));
        REQUIRE(control(header,oe::darkMode()?"浅色模式":"深色模式")==button);
        QEventLoop step;
        QTimer::singleShot(i==3?250:70,Qt::PreciseTimer,&step,&QEventLoop::quit);
        step.exec();
        if(i==3){
            qInfo()<<"After rapid reversal at DPR"<<window.devicePixelRatioF()
                   <<"theme repaints in first 250ms"<<counter.frames;
            QTimer::singleShot(150,&step,&QEventLoop::quit);
            step.exec();
        }
    }
    REQUIRE(oe::darkMode()&&control(header,"浅色模式")&&!control(header,"深色模式"));
    if(auto *layer=window.findChild<QWidget*>("themeFade"))REQUIRE(!layer->isVisible());
    window.close();
    qInfo()<<"PASS: native Windows frame, header hit tests, theme and window state changes";
    return 0;
}
