// SPDX-License-Identifier: GPL-3.0-only
#include "glass.h"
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
Effects effects;

bool transparencyEnabled(){
    // Query the user's effective transparency setting, including policy. On
    // older systems without UISettings4 leave the portable renderer enabled.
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

// Merge broadcasts from the main window and menus. Do not query the registry
// or enter WinRT in an animation or a paint callback.
class Frame final : public QObject,public QAbstractNativeEventFilter {
public:
    explicit Frame(QWidget *window,const std::function<void()> &refresh):QObject(window),host(window) {
        change.setSingleShot(true);
        connect(&change,&QTimer::timeout,this,[this,refresh]{refresh();sync();});
        host->installEventFilter(this);
        qApp->installNativeEventFilter(this);
    }
    ~Frame() override {qApp->removeNativeEventFilter(this);}
private:
    QWidget *host;
    QTimer change;
    bool nativeEventFilter(const QByteArray &type,void *message,qintptr *) override {
        if(type!="windows_generic_MSG")return false;
        switch(static_cast<MSG*>(message)->message){
        case WM_SETTINGCHANGE:case WM_THEMECHANGED:case WM_DWMCOMPOSITIONCHANGED:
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
        // The numeric DWM attributes also build against older Windows SDKs.
        // Unsupported attributes are simply ignored by DWM on Windows 10.
        constexpr DWORD immersiveDark=20,cornerPreference=33,borderColor=34,captionColor=35;
        const BOOL dark=darkMode()&&!effects.contrast;
        const DWORD round=effects.contrast?0:2;
        const COLORREF border=effects.contrast?0xffffffff:(dark?RGB(61,84,105):RGB(158,184,202));
        const COLORREF caption=effects.contrast?0xffffffff:(dark?RGB(11,34,54):RGB(177,212,232));
        DwmSetWindowAttribute(hwnd,immersiveDark,&dark,sizeof(dark));
        DwmSetWindowAttribute(hwnd,cornerPreference,&round,sizeof(round));
        DwmSetWindowAttribute(hwnd,borderColor,&border,sizeof(border));
        DwmSetWindowAttribute(hwnd,captionColor,&caption,sizeof(caption));
    }
};
} // namespace

bool reduceGlassMotion(){return effects.still;}
bool reduceTransparency(){return effects.solid;}

void GlassCanvas::prepareWindowsGlass(){
    appearance.setDuration(185);
    appearance.setEasingCurve(QEasingCurve::OutCubic);
    appearance.setStartValue(1.);
    appearance.setEndValue(0.);
    connect(&appearance,&QVariantAnimation::valueChanged,this,[this]{update();});
    connect(&appearance,&QVariantAnimation::finished,this,[this]{previous={};});
    if(QGuiApplication::platformName()!="windows")return;
    effects=systemEffects();
    opaque=effects.solid;
    auto *host=window();
#if QT_VERSION >= QT_VERSION_CHECK(6,9,0)
    BOOL compositing=FALSE;
    if(!effects.contrast&&SUCCEEDED(DwmIsCompositionEnabled(&compositing))&&compositing){
        host->setWindowFlags(host->windowFlags()|Qt::ExpandedClientAreaHint|
                             Qt::NoTitleBarBackgroundHint|Qt::CustomizeWindowHint);
        host->setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea,false);
        // QWidget normalizes caption buttons to include a title. Let Qt's
        // platform window retain its system buttons but omit the duplicate
        // caption over our own high-DPI brand and draggable header.
        host->winId();
        auto *handle=host->windowHandle();
        handle->setFlag(Qt::WindowTitleHint,false);
    }
#endif
    QPointer<GlassCanvas> canvas(this);
    new Frame(host,[canvas]{if(canvas)canvas->refreshWindowsGlass();});
}
void GlassCanvas::refreshWindowsGlass(){
    effects=systemEffects();
    opaque=effects.solid;
    hovered.clear();
    glint.stop();appearance.stop();
    previous={};cache={};barLens={};spill={};
    update();
}
} // namespace oe
