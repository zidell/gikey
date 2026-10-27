// SPDX-License-Identifier: GPL-2.0-or-later
#import <Cocoa/Cocoa.h>
#include "native.h"
#include <QWidget>
void configureNativeOverlay(QWidget *widget){
    NSView *view=(__bridge NSView*)reinterpret_cast<void*>(widget->winId());NSWindow *window=view.window;if(!window)return;
    view.accessibilityElement=NO;view.accessibilityHidden=YES;
    window.ignoresMouseEvents=YES;window.hidesOnDeactivate=NO;window.level=NSStatusWindowLevel+1;
    window.collectionBehavior=NSWindowCollectionBehaviorCanJoinAllSpaces|NSWindowCollectionBehaviorFullScreenAuxiliary|NSWindowCollectionBehaviorStationary|NSWindowCollectionBehaviorIgnoresCycle;
    window.animationBehavior=NSWindowAnimationBehaviorNone;window.opaque=NO;window.backgroundColor=NSColor.clearColor;window.hasShadow=NO;
}
