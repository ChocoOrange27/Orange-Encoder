// SPDX-License-Identifier: GPL-3.0-only
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#include "glass.h"

#if __has_include(<AppKit/NSGlassEffectView.h>)
// Keep the window's own QNSView in place so focus, drag and drop, menus and
// full screen still belong to Qt. Only the material lives in this underlay.
@interface OEGlassBackdrop : NSView
@property(nonatomic,strong) NSImageView *artwork;
@property(nonatomic,strong) NSImageView *spill;
@property(nonatomic,strong) NSMutableArray<NSView *> *panels;
@end
@implementation OEGlassBackdrop
- (BOOL)isFlipped { return YES; }
- (NSView *)hitTest:(NSPoint)point { return nil; }
@end

static OEGlassBackdrop *backdropFor(NSView *root){
    for(NSView *view in root.subviews)
        if([view isKindOfClass:OEGlassBackdrop.class])return (OEGlassBackdrop *)view;
    return nil;
}
static NSImage *imageFor(const QImage &image){
    if(image.isNull())return nil;
    CGImageRef cg=image.toCGImage();
    NSImage *result=[[NSImage alloc] initWithCGImage:cg size:NSZeroSize];
    CGImageRelease(cg);
    return result;
}
#endif

namespace oe {
bool reduceTransparency() {
    return QGuiApplication::platformName()=="cocoa" &&
           NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceTransparency;
}

bool reduceGlassMotion() {
    return QGuiApplication::platformName()=="cocoa" &&
           NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
}

void GlassCanvas::prepareGlass() {
    if(QGuiApplication::platformName()!="cocoa")return;
    auto *workspace=NSWorkspace.sharedWorkspace;
    opaque=workspace.accessibilityDisplayShouldReduceTransparency;
    auto *center=workspace.notificationCenter;
    QPointer<GlassCanvas> canvas(this);
    id token=[center addObserverForName:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
                                  object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *) {
        if(!canvas)return;
        canvas->opaque=NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceTransparency;
        canvas->hovered.clear();
        canvas->cache={};
        canvas->update();
    }];
    connect(this,&QObject::destroyed,[center,token]{ [center removeObserver:token]; });
#if __has_include(<AppKit/NSGlassEffectView.h>)
    if(@available(macOS 26.0,*)){
        if(!qEnvironmentVariableIsSet("QT_MAC_NO_CONTAINER_LAYER")){
            window()->setAttribute(Qt::WA_TranslucentBackground);
#if QT_VERSION >= QT_VERSION_CHECK(6,9,0)
            window()->setWindowFlags(window()->windowFlags()|Qt::ExpandedClientAreaHint|Qt::NoTitleBarBackgroundHint);
            window()->setAttribute(Qt::WA_ContentsMarginsRespectsSafeArea,false);
#endif
        }
    }
#endif
}

void GlassCanvas::syncSpill(){
#if __has_include(<AppKit/NSGlassEffectView.h>)
    if(!bar||!window()->windowHandle())return;
    auto *host=backdropFor((__bridge NSView *)(void *)window()->winId());
    host.spill.image=imageFor(spill);
#endif
}

bool GlassCanvas::syncGlass() {
#if __has_include(<AppKit/NSGlassEffectView.h>)
    if(!window()->testAttribute(Qt::WA_TranslucentBackground)||!window()->windowHandle())return false;
    if(@available(macOS 26.0,*)){
        auto *root=(__bridge NSView *)(void *)window()->winId();
        if(!root.window||!root.layer)return false;
#if QT_VERSION >= QT_VERSION_CHECK(6,9,0)
        root.window.titleVisibility=NSWindowTitleHidden;
#endif
        auto *host=backdropFor(root);
        if(opaque){
            [host removeFromSuperview];
            return false;
        }
        const auto origin=mapTo(window(),QPoint());
        NSRect bounds=NSMakeRect(origin.x(),origin.y(),width(),height());
        if(!host){
            host=[[OEGlassBackdrop alloc] initWithFrame:bounds];
            host.wantsLayer=YES;
            host.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;
            host.artwork=[[NSImageView alloc] initWithFrame:host.bounds];
            host.artwork.imageScaling=NSImageScaleAxesIndependently;
            host.artwork.autoresizingMask=NSViewWidthSizable|NSViewHeightSizable;
            [host addSubview:host.artwork];
            host.spill=[[NSImageView alloc] initWithFrame:NSZeroRect];
            host.spill.imageScaling=NSImageScaleAxesIndependently;
            host.spill.wantsLayer=YES;
            host.spill.layer.masksToBounds=YES;
            [host addSubview:host.spill];
            host.panels=[NSMutableArray array];
            [root addSubview:host positioned:NSWindowBelow relativeTo:nil];
            // Qt's raster backing store is a sibling inside the container layer.
            host.layer.zPosition=-1;
        }
        host.frame=bounds;
        NSAppearance *appearance=[NSAppearance appearanceNamed:wasDark?NSAppearanceNameDarkAqua:NSAppearanceNameAqua];
        if(!host.artwork.image||host.appearance!=appearance){
            host.appearance=appearance;
            host.artwork.image=imageFor(art);
        }
        int index=0;
        for(const auto &s:surfaces){
            auto *pane=s.pane.data();
            if(!pane||pane->isHidden())continue;
            const auto g=pane->geometry();
            NSRect frame=NSMakeRect(g.x(),g.y(),g.width(),g.height());
            NSGlassEffectView *glass=nil;
            if(index<static_cast<int>(host.panels.count)){
                glass=(NSGlassEffectView *)host.panels[index];
                glass.frame=frame;
            }else{
                glass=[[NSGlassEffectView alloc] initWithFrame:frame];
                [host.panels addObject:glass];
                [host addSubview:glass];
            }
            glass.cornerRadius=s.radius();
            glass.style=s.role==GlassRole::Bar?NSGlassEffectViewStyleClear:NSGlassEffectViewStyleRegular;
            if(s.role==GlassRole::Bar){
                host.spill.frame=frame;
                host.spill.layer.cornerRadius=s.radius();
            }
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 270000
            if(@available(macOS 27.0,*))glass.effectIsInteractive=!reduceGlassMotion();
#endif
            ++index;
        }
        while(static_cast<int>(host.panels.count)>index){
            [host.panels.lastObject removeFromSuperview];
            [host.panels removeLastObject];
        }
        return true;
    }
#endif
    return false;
}
} // namespace oe
