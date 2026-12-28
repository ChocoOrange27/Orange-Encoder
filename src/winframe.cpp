// SPDX-License-Identifier: GPL-3.0-only
#include "glass.h"
#include "fluent.h"
#include "ui.h"
#include <qt_windows.h>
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
            const bool contrast=effects().contrast;
            effects()=systemEffects();
            if(contrast!=effects().contrast||effects().contrast)setDarkMode(darkMode());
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
    bool nativeEventFilter(const QByteArray &type,void *message,qintptr *) override {
        if(type!="windows_generic_MSG")return false;
        switch(static_cast<MSG*>(message)->message){
        case WM_SETTINGCHANGE:case WM_THEMECHANGED:case WM_DWMCOMPOSITIONCHANGED:case WM_SYSCOLORCHANGE:
            change.start(75);break;
        }
        return false;
    }
    bool eventFilter(QObject *,QEvent *event) override {
        if(event->type()==QEvent::Show||event->type()==QEvent::PaletteChange||
           event->type()==QEvent::WinIdChange)sync();
        return false;
    }
    void sync(){
        if(!host->internalWinId())return;
        const auto hwnd=reinterpret_cast<HWND>(host->internalWinId());
        styleCaption(hwnd);
        BOOL composition=FALSE;
        const bool supported=!effects().solid&&host->windowHandle()&&host->windowHandle()->format().hasAlpha()
            &&!(GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_LAYERED)
            &&SUCCEEDED(DwmIsCompositionEnabled(&composition))&&composition;
        const int type=supported?mainBackdrop:noBackdrop;
        const bool accepted=SUCCEEDED(DwmSetWindowAttribute(hwnd,backdropType,&type,sizeof(type)))&&supported;
        const MARGINS margins=accepted?MARGINS{-1,-1,-1,-1}:MARGINS{};
        const bool applied=SUCCEEDED(DwmExtendFrameIntoClientArea(hwnd,&margins))&&accepted;
        surface->setBackdrop(applied);
    }
};
} // namespace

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
QColor base(){return highContrast()?systemColor(COLOR_WINDOW):QColor(darkMode()?"#202124":"#f3f4f6");}
QColor card(){return highContrast()?base():QColor(darkMode()?"#2b2c2f":"#fbfbfc");}
QColor control(){return highContrast()?systemColor(COLOR_BTNFACE):QColor(darkMode()?"#37383b":"#ffffff");}
QColor text(){return highContrast()?systemColor(COLOR_WINDOWTEXT):QColor(darkMode()?"#f7f8fa":"#1c1d20");}
QColor muted(){return highContrast()?text():QColor(darkMode()?"#c3c5cb":"#54565c");}
QColor accent(){return highContrast()?systemColor(COLOR_HIGHLIGHT):QColor(darkMode()?"#ffa34d":"#fa811e");}
QColor onAccent(){return highContrast()?systemColor(COLOR_HIGHLIGHTTEXT):QColor("#241504");}
QColor line(){return highContrast()?text():(darkMode()?QColor(255,255,255,25):QColor(0,0,0,23));}
QColor hover(){return highContrast()?control():darkMode()?QColor(255,255,255,15):QColor(0,0,0,10);}

void prepareFrame(Canvas *canvas){
    if(QGuiApplication::platformName()!="windows")return;
    auto *host=canvas->window();
#if QT_VERSION >= QT_VERSION_CHECK(6,9,0)
    BOOL compositing=FALSE;
    if(SUCCEEDED(DwmIsCompositionEnabled(&compositing))&&compositing){
        host->setWindowFlags(host->windowFlags()|Qt::ExpandedClientAreaHint|
                             Qt::NoTitleBarBackgroundHint|Qt::CustomizeWindowHint);
        host->setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea,false);
        // Request an alpha backing store before winId(). Keep a framed HWND:
        // layered windows use UpdateLayeredWindow and cannot display Mica.
        if(QOperatingSystemVersion::current().microVersion()>=22621)
            host->setAttribute(Qt::WA_TranslucentBackground);
        // QWidget normalizes caption buttons to include a title. Let Qt's
        // platform window retain its system buttons but omit the duplicate
        // caption over our own high-DPI brand and draggable header.
        host->winId();
        auto *handle=host->windowHandle();
        handle->setFlag(Qt::WindowTitleHint,false);
    }
#endif
    new Frame(canvas);
}
} // namespace fluent
} // namespace oe
