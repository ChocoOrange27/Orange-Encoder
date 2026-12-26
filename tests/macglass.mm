// SPDX-License-Identifier: GPL-3.0-only
#import <AppKit/AppKit.h>
#include <QtWidgets>
#include <algorithm>

// QWidget::grab() cannot see the composited AppKit layer. Inspect the native
// panels as well, including after theme changes and a live window resize.
bool checkMacGlass(QWidget *window,bool dark) {
#if __has_include(<AppKit/NSGlassEffectView.h>)
    if(QGuiApplication::platformName()!="cocoa")return true;
    if(@available(macOS 26.0,*)){
        NSView *root=(__bridge NSView *)(void *)window->winId();
        if(!root||!root.window)return false;
        const bool enabled=!NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceTransparency
                           &&!qEnvironmentVariableIsSet("QT_MAC_NO_CONTAINER_LAYER");
        QStringList expected;
        if(enabled)expected={"panel","footer"};
        for(NSView *host in root.subviews){
            for(NSView *view in host.subviews){
                if(![view isKindOfClass:NSGlassEffectView.class])continue;
                auto *glass=(NSGlassEffectView *)view;
                const auto frame=[glass convertRect:glass.bounds toView:root];
                if(![host.effectiveAppearance.name isEqualToString:dark?NSAppearanceNameDarkAqua:NSAppearanceNameAqua]
                    ||glass.hidden||glass.cornerRadius<=0)return false;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 270000
                if(@available(macOS 27.0,*)){
                    if(bool(glass.effectIsInteractive)==bool(NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion))
                        return false;
                }
#endif
                const auto center=NSMakePoint(NSMidX(frame),NSMidY(frame));
                if([host hitTest:center])return false;
                const auto index=std::find_if(expected.cbegin(),expected.cend(),[&](const auto &name){
                    auto *pane=window->findChild<QWidget *>(name);
                    if(!pane)return false;
                    const auto pos=pane->mapTo(window,QPoint());
                    return NSEqualRects(frame,NSMakeRect(pos.x(),pos.y(),pane->width(),pane->height()));
                });
                if(index==expected.cend())return false;
                const auto style=*index=="footer"?NSGlassEffectViewStyleClear:NSGlassEffectViewStyleRegular;
                if(glass.style!=style)return false;
                expected.erase(index);
            }
        }
        return expected.isEmpty();
    }
#else
    Q_UNUSED(window)
    Q_UNUSED(dark)
#endif
    return true;
}
