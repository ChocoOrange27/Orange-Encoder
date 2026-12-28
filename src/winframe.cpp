// SPDX-License-Identifier: GPL-3.0-only
#include "glass.h"
#include "fluent.h"
#include "ui.h"
#include "mainwindow.h"
#include <qt_windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <roapi.h>
#include <winstring.h>
#include <windows.ui.viewmanagement.h>
#include <wrl/client.h>

namespace oe {
namespace {
struct Effects {
    bool solid=false,still=false,contrast=false;
};

bool transparencyEnabled(){
    // Query the user's effective transparency setting, including policy. On
    // older systems without UISettings4 the frame can still fall back to solid.
    boolean enabled=true;
    const HRESULT init=RoInitialize(RO_INIT_SINGLETHREADED);
    if(FAILED(init)&&init!=RPC_E_CHANGED_MODE)return true;
    {
        constexpr wchar_t name[]=L"Windows.UI.ViewManagement.UISettings";
        HSTRING_HEADER header{};
        HSTRING id=nullptr;
        Microsoft::WRL::ComPtr<IInspectable> object;
        Microsoft::WRL::ComPtr<ABI::Windows::UI::ViewManagement::IUISettings4> settings;
        if(SUCCEEDED(WindowsCreateStringReference(name,std::size(name)-1,&header,&id))&&
           SUCCEEDED(RoActivateInstance(id,&object))&&SUCCEEDED(object.As(&settings)))
            settings->get_AdvancedEffectsEnabled(&enabled);
    }
    if(SUCCEEDED(init))RoUninitialize();
    return enabled;
}

Effects systemEffects(){
    HIGHCONTRASTW hc{};
    hc.cbSize=sizeof(hc);
    BOOL animate=TRUE;
    const bool contrast=SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(hc),&hc,0)&&
                        (hc.dwFlags&HCF_HIGHCONTRASTON);
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animate,0);
    return {contrast||!transparencyEnabled(),contrast||!animate,contrast};
}

Effects &effects(){
    static Effects value=systemEffects();
    return value;
}

// Use the public DWM attributes, including when compiled against older SDKs.
constexpr DWORD immersiveDark=20,cornerPreference=33,backdropType=38;
constexpr int noBackdrop=1,mainBackdrop=2;
void styleCaption(HWND hwnd){
    const BOOL dark=darkMode()&&!fluent::highContrast();
    const DWORD round=fluent::highContrast()?0:2;
    DwmSetWindowAttribute(hwnd,immersiveDark,&dark,sizeof(dark));
    DwmSetWindowAttribute(hwnd,cornerPreference,&round,sizeof(round));
}
class DialogFrame final : public QObject {
public:
    explicit DialogFrame(QWidget *window):QObject(window){window->installEventFilter(this);}
    bool eventFilter(QObject *object,QEvent *event) override{
        auto *host=static_cast<QWidget*>(object);
        if((event->type()==QEvent::Show||event->type()==QEvent::PaletteChange||
            event->type()==QEvent::WinIdChange)&&host->internalWinId())
            styleCaption(reinterpret_cast<HWND>(host->internalWinId()));
        return false;
    }
};

// Merge broadcasts from the main window and menus. Never query system
// accessibility settings or enter WinRT in an animation or a paint callback.
class Frame final : public QObject,public QAbstractNativeEventFilter {
public:
    explicit Frame(fluent::Canvas *canvas):QObject(canvas),host(canvas->window()),surface(canvas) {
        change.setSingleShot(true);
        connect(&change,&QTimer::timeout,this,[this]{
            const auto previous=effects();
            effects()=systemEffects();
            if(previous.solid!=effects().solid||previous.contrast!=effects().contrast||
               effects().contrast)setDarkMode(darkMode());
            sync();
        });
        host->installEventFilter(this);
        qApp->installNativeEventFilter(this);
        sync();
    }
    ~Frame() override {qApp->removeNativeEventFilter(this);}
private:
    QWidget *host;
    fluent::Canvas *surface;
    QTimer change;
    bool captionDark=false;
    bool nativeEventFilter(const QByteArray &type,void *message,qintptr *) override {
        if(type!="windows_generic_MSG")return false;
        switch(static_cast<MSG*>(message)->message){
        case WM_SETTINGCHANGE:case WM_THEMECHANGED:case WM_DWMCOMPOSITIONCHANGED:case WM_SYSCOLORCHANGE:
            change.start(75);break;
        }
        return false;
    }
    bool eventFilter(QObject *,QEvent *event) override {
        if(event->type()==QEvent::Show||event->type()==QEvent::WinIdChange)sync();
        if(event->type()==QEvent::PaletteChange&&host->internalWinId()){
            // A palette change doesn't require recomputing composition or
            // extending the frame again. Qt sends several of these per click.
            const BOOL dark=darkMode()&&!effects().contrast;
            if(captionDark!=bool(dark)){
                captionDark=dark;
                // Do not start the native Mica fade while Qt is still
                // restyling the widget tree. Queue behind the new frame.
                QTimer::singleShot(0,this,[this]{
                    if(!host->internalWinId())return;
                    const BOOL latest=captionDark;
                    DwmSetWindowAttribute(reinterpret_cast<HWND>(host->internalWinId()),
                                          immersiveDark,&latest,sizeof(latest));
                });
            }
        }
        return false;
    }
    void sync(){
        if(!host->internalWinId())return;
        const auto hwnd=reinterpret_cast<HWND>(host->internalWinId());
        captionDark=darkMode()&&!effects().contrast;
        styleCaption(hwnd);
        BOOL composition=FALSE;
        const bool supported=!effects().solid&&host->windowHandle()&&host->windowHandle()->format().hasAlpha()
            &&!(GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_LAYERED)
            &&SUCCEEDED(DwmIsCompositionEnabled(&composition))&&composition;
        const int type=supported?mainBackdrop:noBackdrop;
        const bool accepted=SUCCEEDED(DwmSetWindowAttribute(hwnd,backdropType,&type,sizeof(type)))&&supported;
        const bool integrated=host->property("integratedCaption").toBool();
        const MARGINS margins=accepted?MARGINS{-1,-1,-1,-1}:
            integrated?MARGINS{0,0,GetSystemMetricsForDpi(SM_CYCAPTION,GetDpiForWindow(hwnd)),0}:MARGINS{};
        const bool applied=SUCCEEDED(DwmExtendFrameIntoClientArea(hwnd,&margins))&&accepted;
        surface->setBackdrop(applied);
    }
};
} // namespace

// Keep one native caption button strip. Qt's ExpandedClientAreaHint adds a
// layered title-bar HWND that can overlap a repainted Win32 non-client frame.
bool MainWindow::nativeEvent(const QByteArray &type,void *message,qintptr *result){
    auto *msg=static_cast<MSG*>(message);
    if(type!="windows_generic_MSG"||!property("integratedCaption").toBool())
        return QMainWindow::nativeEvent(type,message,result);
    const HWND hwnd=msg->hwnd;
    const auto id=msg->message;
    if(id==WM_NCCALCSIZE&&msg->wParam){
        auto &client=reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam)->rgrc[0];
        const LONG top=client.top;
        DefWindowProcW(hwnd,id,msg->wParam,msg->lParam);
        // Keep Windows' resize borders, including the offscreen part of a
        // maximized window, and extend only the top edge into the caption.
        const auto dpi=GetDpiForWindow(hwnd);
        client.top=top+(IsZoomed(hwnd)?GetSystemMetricsForDpi(SM_CYSIZEFRAME,dpi)
                                       +GetSystemMetricsForDpi(SM_CXPADDEDBORDER,dpi):0);
        *result=0;
        return true;
    }
    LRESULT value=0;
    if(DwmDefWindowProc(hwnd,id,msg->wParam,msg->lParam,&value)){
        *result=value;
        return true;
    }
    if(id==WM_NCACTIVATE){
        // DefWindowProc otherwise paints a classic caption on activation.
        *result=DefWindowProcW(hwnd,id,msg->wParam,-1);
        return true;
    }
    if(id==WM_NCHITTEST){
        POINT pt{GET_X_LPARAM(msg->lParam),GET_Y_LPARAM(msg->lParam)};
        ScreenToClient(hwnd,&pt);
        RECT box{};
        GetClientRect(hwnd,&box);
        if(PtInRect(&box,pt)){
            const auto dpi=GetDpiForWindow(hwnd);
            const int edge=GetSystemMetricsForDpi(SM_CYSIZEFRAME,dpi)+GetSystemMetricsForDpi(SM_CXPADDEDBORDER,dpi);
            *result=HTCLIENT;
            // A maximized, inactive window can receive no hit from DWM even
            // when the caption glyphs are visible. Use the compositor's own
            // button bounds before treating the vacant header as a drag area.
            if(pt.x>=box.right-MulDiv(160,dpi,96)&&pt.y<MulDiv(48,dpi,96)){
                RECT buttons{},windowRect{};
                if(SUCCEEDED(DwmGetWindowAttribute(hwnd,DWMWA_CAPTION_BUTTON_BOUNDS,&buttons,sizeof(buttons)))&&
                   GetWindowRect(hwnd,&windowRect)&&!IsRectEmpty(&buttons)){
                    const POINT pos{GET_X_LPARAM(msg->lParam)-windowRect.left,GET_Y_LPARAM(msg->lParam)-windowRect.top};
                    if(PtInRect(&buttons,pos)){
                        const auto index=(pos.x-buttons.left)*3/(buttons.right-buttons.left);
                        *result=index==0?HTMINBUTTON:index==1?HTMAXBUTTON:HTCLOSE;
                        return true;
                    }
                }
            }
            if(!IsZoomed(hwnd)&&pt.y<edge){
                *result=pt.x<edge?HTTOPLEFT:pt.x>=box.right-edge?HTTOPRIGHT:HTTOP;
            }else if(auto *item=childAt(QPoint(pt.x,pt.y)/devicePixelRatioF())){
                for(;item&&item!=this;item=item->parentWidget()){
                    if(qobject_cast<QAbstractButton*>(item))break;
                    if(item->objectName()=="header"){*result=HTCAPTION;break;}
                }
            }
            return true;
        }
    }
    return QMainWindow::nativeEvent(type,message,result);
}

bool reduceGlassMotion(){return effects().still;}
bool reduceTransparency(){return effects().solid;}

namespace fluent {
bool highContrast(){return effects().contrast;}
void styleWindow(QWidget *window){
    if(QGuiApplication::platformName()=="windows")new DialogFrame(window);
}
QColor systemColor(int index){
    const auto c=GetSysColor(index);
    return QColor(GetRValue(c),GetGValue(c),GetBValue(c));
}
QColor base(){return highContrast()?systemColor(COLOR_WINDOW):QColor(darkMode()?"#202020":"#f3f3f3");}
QColor card(){return highContrast()?base():QColor(darkMode()?"#2d2d2d":"#fbfbfb");}
QColor control(){return highContrast()?systemColor(COLOR_BTNFACE):QColor(darkMode()?"#383838":"#ffffff");}
QColor text(){return highContrast()?systemColor(COLOR_WINDOWTEXT):QColor(darkMode()?"#ffffff":"#191919");}
QColor muted(){return highContrast()?text():QColor(darkMode()?"#d0d0d0":"#5e5e5e");}
QColor accent(){return highContrast()?systemColor(COLOR_HIGHLIGHT):QColor(darkMode()?"#ff9a44":"#c85103");}
QColor onAccent(){return highContrast()?systemColor(COLOR_HIGHLIGHTTEXT):QColor(darkMode()?"#1a0d02":"#ffffff");}
QColor line(){return highContrast()?text():(darkMode()?QColor(255,255,255,21):QColor(0,0,0,18));}
QColor hover(){return highContrast()?control():darkMode()?QColor(255,255,255,15):QColor(0,0,0,11);}
QColor success(){return highContrast()?text():QColor(darkMode()?"#6ccb5f":"#0f7b0f");}
QColor danger(){return highContrast()?text():QColor(darkMode()?"#ff99a4":"#c42b1c");}
QColor cardFill(bool hovered){
    if(reduceTransparency())return hovered?control():card();
    return QColor(255,255,255,darkMode()?(hovered?18:13):(hovered?240:199));
}
QColor secondaryFill(){
    if(reduceTransparency())return control();
    return darkMode()?QColor(255,255,255,8):QColor(246,246,246,163);
}
QColor selection(bool stroke){
    if(highContrast())return stroke?text():QColor(Qt::transparent);
    auto color=accent();
    color.setAlpha(darkMode()?(stroke?66:26):(stroke?61:19));
    return color;
}

void prepareFrame(Canvas *canvas){
    if(QGuiApplication::platformName()!="windows")return;
    auto *host=canvas->window();
    BOOL compositing=FALSE;
    if(QOperatingSystemVersion::current().microVersion()>=22621&&
       SUCCEEDED(DwmIsCompositionEnabled(&compositing))&&compositing){
        // Request an alpha backing store before winId(). Keep a framed HWND:
        // layered windows use UpdateLayeredWindow and cannot display Mica.
        host->setAttribute(Qt::WA_TranslucentBackground);
        const auto hwnd=reinterpret_cast<HWND>(host->winId());
        host->setProperty("integratedCaption",true);
        SetWindowPos(hwnd,nullptr,0,0,0,0,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_FRAMECHANGED);
    }
    new Frame(canvas);
}
} // namespace fluent
} // namespace oe
