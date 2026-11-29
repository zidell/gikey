// SPDX-License-Identifier: GPL-2.0-or-later
#import <Cocoa/Cocoa.h>
#import <ApplicationServices/ApplicationServices.h>
#include <IOKit/hidsystem/IOLLEvent.h>
#include <IOKit/hidsystem/IOHIDLib.h>
#include <IOKit/hid/IOHIDManager.h>
#include <IOKit/hid/IOHIDKeys.h>
#include <IOKit/hid/IOHIDUsageTables.h>
#include "native.h"
#include "mac_ax.h"
#include "point_guard.h"
#include "mac_scroll.h"
#include "mac_window.h"
#include "mac_keys.h"
#include "mac_event_source.h"
#include "pointer_visibility.h"
#include "../logging.h"
#include <QSet>
#include <QTimer>
#include <chrono>
#include <type_traits>
#include <dlfcn.h>
namespace {
constexpr int64_t marker=macSyntheticEventMarker;
bool inputMonitoringGranted(){
    return IOHIDCheckAccess(kIOHIDRequestTypeListenEvent)==kIOHIDAccessTypeGranted;
}
void requestInputMonitoring(){
    auto before=IOHIDCheckAccess(kIOHIDRequestTypeListenEvent);
    bool hidGranted=before==kIOHIDAccessTypeGranted||IOHIDRequestAccess(kIOHIDRequestTypeListenEvent);
    bool cgGranted=CGPreflightListenEventAccess()||CGRequestListenEventAccess();
    auto after=IOHIDCheckAccess(kIOHIDRequestTypeListenEvent);
    logEvent("permissions.input.request",{{"hid_before",int(before)},{"hid_after",int(after)},{"hid_granted",hidGranted},{"cg_granted",cgGranted}});
}
QString physicalLetter(CGKeyCode code){
    switch(code){
#define K(key,text) case key:return QStringLiteral(text);
    K(12,"q") K(13,"w") K(14,"e") K(15,"r") K(17,"t") K(16,"y") K(32,"u") K(34,"i") K(31,"o") K(35,"p")
    K(0,"a") K(1,"s") K(2,"d") K(3,"f") K(5,"g") K(4,"h") K(38,"j") K(40,"k") K(37,"l")
    K(6,"z") K(7,"x") K(8,"c") K(9,"v") K(11,"b") K(45,"n") K(46,"m")
#undef K
    default:return {};
    }
}
class MacPlatform:public NativePlatform {
    CFMachPortRef tap=nullptr;CFRunLoopSourceRef source=nullptr;
    QSet<unsigned> pressed;
    MacEventSource syntheticSource;
    bool capsEnabled=false;
    IOHIDManagerRef capsManager=nullptr;
    QSet<IOHIDDeviceRef> capsDevices;
    void resetPressed(){pressed.clear();if(!capsDevices.isEmpty())pressed.insert(57);}
    static void capsInput(void *context,IOReturn result,void *,IOHIDValueRef value){
        auto self=static_cast<MacPlatform *>(context);if(result!=kIOReturnSuccess||!value)return;
        auto element=IOHIDValueGetElement(value);
        if(IOHIDElementGetUsagePage(element)!=kHIDPage_KeyboardOrKeypad||IOHIDElementGetUsage(element)!=kHIDUsage_KeyboardCapsLock)return;
        bool before=!self->capsDevices.isEmpty();auto device=IOHIDElementGetDevice(element);
        if(IOHIDValueGetIntegerValue(value))self->capsDevices.insert(device);else self->capsDevices.remove(device);
        bool down=!self->capsDevices.isEmpty();if(down==before)return;
        NativeKey key;key.code=4096+57;key.capsLock=true;key.down=down;key.up=!down;
        for(auto raw:self->pressed)if(raw!=57){key.otherHeld=true;break;}
        if(down)self->pressed.insert(57);else self->pressed.remove(57);
        // Observe physical presses only. The OS retains its normal Caps Lock
        // behavior; the Quartz alpha-shift toggle is not a physical keyup.
        try{if(self->onKey)self->onKey(key);}catch(...){self->nativeActivity(NativeActivity::KeyException);}
    }
    static void capsRemoved(void *context,IOReturn,void *,IOHIDDeviceRef device){
        auto self=static_cast<MacPlatform *>(context);if(!self->capsDevices.remove(device))return;
        if(self->capsDevices.isEmpty())self->pressed.remove(57);
        self->nativeActivity(NativeActivity::InputDeviceRemoved);
    }
    void startCapsObserver(){
        require(inputMonitoringGranted(),"Caps Lock+Ctrl을 사용하려면 입력 모니터링 권한을 허용한 뒤 다시 실행하세요");
        capsManager=IOHIDManagerCreate(kCFAllocatorDefault,kIOHIDOptionsTypeNone);require(capsManager,"Caps Lock 입력 관찰자를 만들지 못했습니다");
        IOHIDManagerSetDeviceMatching(capsManager,(__bridge CFDictionaryRef)@{@kIOHIDDeviceUsagePageKey:@(kHIDPage_GenericDesktop),@kIOHIDDeviceUsageKey:@(kHIDUsage_GD_Keyboard)});
        IOHIDManagerSetInputValueMatching(capsManager,(__bridge CFDictionaryRef)@{@kIOHIDElementUsagePageKey:@(kHIDPage_KeyboardOrKeypad),@kIOHIDElementUsageKey:@(kHIDUsage_KeyboardCapsLock)});
        IOHIDManagerRegisterInputValueCallback(capsManager,capsInput,this);
        IOHIDManagerRegisterDeviceRemovalCallback(capsManager,capsRemoved,this);
        IOHIDManagerScheduleWithRunLoop(capsManager,CFRunLoopGetMain(),kCFRunLoopCommonModes);
        require(IOHIDManagerOpen(capsManager,kIOHIDOptionsTypeNone)==kIOReturnSuccess,"Caps Lock 입력을 읽지 못했습니다. 입력 모니터링 권한을 확인하세요");
    }
    QJsonObject focusedSnapshot;
    // PointerVisibility decides when the pointer is hidden. Quartz moves the
    // pointer to a posted wheel's location, so put it back while hidden once
    // the wheel burst ends; it reappears where the user left it.
    bool pointerRestorePending=false;CGPoint pointerHome{};QTimer pointerRestore;
    PointerVisibility pointerVisibility{[]{return hideCursor();},[]{CGDisplayShowCursor(kCGNullDirectDisplay);}};
    static CGPoint pointerLocation(){CFRef<CGEventRef> e(CGEventCreate(nullptr));return e?CGEventGetLocation(e.get()):CGPoint{};}
    static bool hideCursor(){
        // A background app may hide the pointer only with this connection
        // property. Resolve it at runtime; without it scrolling still works.
        static bool allowed=[]{
            using Conn=int (*)();using Prop=CGError (*)(int,int,CFStringRef,CFTypeRef);
            auto conn=reinterpret_cast<Conn>(dlsym(RTLD_DEFAULT,"_CGSDefaultConnection"));auto prop=reinterpret_cast<Prop>(dlsym(RTLD_DEFAULT,"CGSSetConnectionProperty"));
            if(!conn||!prop)return false;int id=conn();return prop(id,id,CFSTR("SetsCursorInBackground"),kCFBooleanTrue)==kCGErrorSuccess;
        }();
        CGError hidden=allowed?CGDisplayHideCursor(kCGNullDirectDisplay):kCGErrorFailure;
        logEvent("pointer.hide",{{"allowed",allowed},{"error",int(hidden)},{"visible",bool(CGCursorIsVisible())}},"debug");
        return hidden==kCGErrorSuccess;
    }
    void restorePointer(){
        if(!pointerRestorePending)return;pointerRestorePending=false;pointerRestore.stop();
        CGWarpMouseCursorPosition(pointerHome);CGAssociateMouseAndMouseCursorPosition(true); // no post-warp input freeze
    }
    void revealPointer(CGEventType cause=kCGEventNull,CGEventRef event=nullptr){
        restorePointer();if(!pointerVisibility.isHidden())return;pointerVisibility.reveal();
        QJsonObject f{{"cause",int(cause)}};if(event){f["source_pid"]=int(CGEventGetIntegerValueField(event,kCGEventSourceUnixProcessID));f["dx"]=CGEventGetDoubleValueField(event,kCGMouseEventDeltaX);f["dy"]=CGEventGetDoubleValueField(event,kCGMouseEventDeltaY);}
        logEvent("pointer.reveal",f,"debug");
    }
    void postWheel(CGEventRef wheel){
        if(!pointerRestorePending){pointerHome=pointerLocation();pointerRestorePending=true;}
        pointerVisibility.scrolled();CGEventPost(kCGSessionEventTap,wheel);
        // WindowServer applies the wheel (and its pointer move) asynchronously;
        // restoring before that would retarget it. Held scrolling re-arms this.
        pointerRestore.start(60);
    }
    unsigned previousCallbackType=0;
    qint64 previousCallbackMicros=0;
    bool locked=false;
    id lockObserver=nil,unlockObserver=nil;
    void nativeActivity(NativeActivity::Cause cause,CGEventType type=kCGEventNull,CGEventRef event=nullptr){
        NativeActivity a;a.cause=cause;a.nativeType=unsigned(type);a.previousCallbackType=previousCallbackType;a.previousCallbackMicros=previousCallbackMicros;
        if(cause==NativeActivity::Pointer&&event){
            switch(type){
            case kCGEventMouseMoved:a.pointerEvent=NativeActivity::Move;break;
            case kCGEventLeftMouseDown:a.pointerEvent=NativeActivity::LeftDown;break;
            case kCGEventRightMouseDown:a.pointerEvent=NativeActivity::RightDown;break;
            case kCGEventOtherMouseDown:a.pointerEvent=NativeActivity::OtherDown;break;
            case kCGEventLeftMouseDragged:a.pointerEvent=NativeActivity::LeftDrag;break;
            case kCGEventRightMouseDragged:a.pointerEvent=NativeActivity::RightDrag;break;
            case kCGEventOtherMouseDragged:a.pointerEvent=NativeActivity::OtherDrag;break;
            case kCGEventScrollWheel:a.pointerEvent=NativeActivity::Scroll;break;
            default:break;
            }
            a.sourcePid=int(CGEventGetIntegerValueField(event,kCGEventSourceUnixProcessID));a.sourceState=CGEventGetIntegerValueField(event,kCGEventSourceStateID);
            if(type==kCGEventScrollWheel)a.scrollY=CGEventGetDoubleValueField(event,kCGScrollWheelEventPointDeltaAxis1);
            else {a.deltaX=CGEventGetDoubleValueField(event,kCGMouseEventDeltaX);a.deltaY=CGEventGetDoubleValueField(event,kCGMouseEventDeltaY);}
        }
        activity(a);
    }
    static CGEventRef callback(CGEventTapProxy,CGEventType type,CGEventRef event,void *context){
        auto self=static_cast<MacPlatform*>(context);
        struct CallbackTiming {
            MacPlatform *self;CGEventType type;std::chrono::steady_clock::time_point start=std::chrono::steady_clock::now();
            ~CallbackTiming(){if(type!=kCGEventTapDisabledByTimeout&&type!=kCGEventTapDisabledByUserInput){self->previousCallbackType=unsigned(type);self->previousCallbackMicros=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();}}
        } timing{self,type};
        if(type==kCGEventTapDisabledByTimeout||type==kCGEventTapDisabledByUserInput){self->resetPressed();self->nativeActivity(type==kCGEventTapDisabledByTimeout?NativeActivity::TapTimeout:NativeActivity::TapDisabled,type);if(self->tap&&AXIsProcessTrusted())CGEventTapEnable(self->tap,true);return event;}
        if(CGEventGetIntegerValueField(event,kCGEventSourceUserData)==marker)return event;
        // A finger resting on or lifting off the trackpad sends wheel events
        // that only carry a phase and no motion. They are not user scrolling and
        // must not cancel hint/web modes or show the hidden pointer.
        if(type==kCGEventScrollWheel){
            bool moved=false;for(auto f:{kCGScrollWheelEventPointDeltaAxis1,kCGScrollWheelEventPointDeltaAxis2,kCGScrollWheelEventFixedPtDeltaAxis1,kCGScrollWheelEventFixedPtDeltaAxis2})if(CGEventGetDoubleValueField(event,f)!=0){moved=true;break;}
            if(!moved)return event;
        }
        if(type!=kCGEventKeyDown&&type!=kCGEventKeyUp&&type!=kCGEventFlagsChanged){
            // Only real pointer motion or a click shows the pointer again. Wheel
            // events (including the WindowServer follow-up to a posted wheel) and
            // zero-delta moves do not.
            bool motion=type==kCGEventMouseMoved||type==kCGEventLeftMouseDragged||type==kCGEventRightMouseDragged||type==kCGEventOtherMouseDragged;
            if(type==kCGEventLeftMouseDown||type==kCGEventRightMouseDown||type==kCGEventOtherMouseDown||(motion&&(CGEventGetIntegerValueField(event,kCGMouseEventDeltaX)!=0||CGEventGetIntegerValueField(event,kCGMouseEventDeltaY)!=0)))self->revealPointer(type,event);
            self->nativeActivity(NativeActivity::Pointer,type,event);return event;}
        NativeKey k;auto raw=CGKeyCode(CGEventGetIntegerValueField(event,kCGKeyboardEventKeycode));k.code=raw==55?29:raw==54?97:4096+raw;
        if(raw==57)return event; // Lock toggles are not physical edges; Caps chords use HID.
        if(type==kCGEventFlagsChanged){
            auto flags=CGEventGetFlags(event);
            bool down=raw==55?(flags&NX_DEVICELCMDKEYMASK)!=0:raw==54?(flags&NX_DEVICERCMDKEYMASK)!=0:raw==56?(flags&NX_DEVICELSHIFTKEYMASK)!=0:raw==60?(flags&NX_DEVICERSHIFTKEYMASK)!=0:raw==59?(flags&NX_DEVICELCTLKEYMASK)!=0:raw==62?(flags&NX_DEVICERCTLKEYMASK)!=0:CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState,raw);
            k.down=down;k.up=!down;
        }else{k.down=type==kCGEventKeyDown;k.up=type==kCGEventKeyUp;}
        k.repeat=k.down&&(type==kCGEventFlagsChanged?self->pressed.contains(raw):CGEventGetIntegerValueField(event,kCGKeyboardEventAutorepeat)!=0);
        if(k.down)self->pressed.insert(raw);if(k.up)self->pressed.remove(raw);
        k.controlSide=raw==59?1:raw==62?2:0;
        k.shift=raw==56||raw==60;
        if(raw==54||raw==55||k.controlSide||k.shift)k.otherHeld=macOtherKeyHeld(raw,CGEventGetFlags(event),self->pressed);
        k.escape=raw==53;k.backspace=raw==51;k.letter=physicalLetter(raw);
        k.modified=CGEventGetFlags(event)&(kCGEventFlagMaskCommand|kCGEventFlagMaskControl|kCGEventFlagMaskAlternate|kCGEventFlagMaskShift);
        k.retain=[event,self]{
            auto copy=std::shared_ptr<std::remove_pointer_t<CGEventRef>>(CGEventCreateCopy(event),[](CGEventRef e){if(e)CFRelease(e);});
            auto source=self->syntheticSource.get();
            if(copy&&source)markMacReplayEvent(copy.get(),source);
            return [copy,source]{if(!copy||!source)return false;CGEventPost(kCGSessionEventTap,copy.get());return true;};
        };
        try{if(self->onKey&&self->onKey(k))return nullptr;}catch(...){self->nativeActivity(NativeActivity::KeyException,type);}
        return event;
    }
public:
    MacPlatform(){pointerRestore.setSingleShot(true);QObject::connect(&pointerRestore,&QTimer::timeout,[this]{restorePointer();});}
    void setCapsTriggerEnabled(bool enabled) override {capsEnabled=enabled;}
    ~MacPlatform() override {
        revealPointer();
        if(capsManager){IOHIDManagerUnscheduleFromRunLoop(capsManager,CFRunLoopGetMain(),kCFRunLoopCommonModes);IOHIDManagerClose(capsManager,kIOHIDOptionsTypeNone);CFRelease(capsManager);}
        if(lockObserver)[NSDistributedNotificationCenter.defaultCenter removeObserver:lockObserver];if(unlockObserver)[NSDistributedNotificationCenter.defaultCenter removeObserver:unlockObserver];
        if(tap)CGEventTapEnable(tap,false);if(source){CFRunLoopRemoveSource(CFRunLoopGetMain(),source,kCFRunLoopCommonModes);CFRelease(source);}if(tap)CFRelease(tap);
    }
    void start() override {
        const void *keys[]={kAXTrustedCheckOptionPrompt};const void *values[]={kCFBooleanTrue};CFRef<CFDictionaryRef> options(CFDictionaryCreate(nullptr,keys,values,1,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks));
        require(AXIsProcessTrustedWithOptions(options.get()),"시스템 설정 → 개인정보 보호 및 보안 → 손쉬운 사용에서 Gikey을 허용한 뒤 다시 실행하세요");
        if(!inputMonitoringGranted())requestInputMonitoring();
        CGEventMask mask=CGEventMaskBit(kCGEventKeyDown)|CGEventMaskBit(kCGEventKeyUp)|CGEventMaskBit(kCGEventFlagsChanged)|CGEventMaskBit(kCGEventMouseMoved)|CGEventMaskBit(kCGEventLeftMouseDown)|CGEventMaskBit(kCGEventRightMouseDown)|CGEventMaskBit(kCGEventOtherMouseDown)|CGEventMaskBit(kCGEventLeftMouseDragged)|CGEventMaskBit(kCGEventRightMouseDragged)|CGEventMaskBit(kCGEventScrollWheel);
        tap=CGEventTapCreate(kCGSessionEventTap,kCGHeadInsertEventTap,kCGEventTapOptionDefault,mask,callback,this);
        require(tap,"macOS 이벤트 탭을 만들지 못했습니다. 손쉬운 사용·입력 모니터링 권한을 확인하세요");
        source=CFMachPortCreateRunLoopSource(nullptr,tap,0);require(source,"macOS 이벤트 소스 생성 실패");CFRunLoopAddSource(CFRunLoopGetMain(),source,kCFRunLoopCommonModes);CGEventTapEnable(tap,true);
        if(capsEnabled)startCapsObserver();
        lockObserver=[NSDistributedNotificationCenter.defaultCenter addObserverForName:@"com.apple.screenIsLocked" object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *){locked=true;resetPressed();nativeActivity(NativeActivity::ScreenLocked);}];
        unlockObserver=[NSDistributedNotificationCenter.defaultCenter addObserverForName:@"com.apple.screenIsUnlocked" object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *){locked=false;resetPressed();nativeActivity(NativeActivity::ScreenUnlocked);}];
    }
    QJsonObject snapshot() override {
        @autoreleasepool {
            auto front=NSWorkspace.sharedWorkspace.frontmostApplication;if(!front)return {};
            if(locked||[front.bundleIdentifier isEqualToString:@"com.apple.loginwindow"])return {{"locked",true}};
            pid_t pid=front.processIdentifier;
            // Called only outside the event tap. Match keyboard focus rather
            // than taking the first layer-zero window (Chrome status bubbles
            // also have layer zero).
            QRectF focused;
            try{focused=axBounds(axFocusedWindow(pid).get());}catch(...){focusedSnapshot={};return {};}
            CFRef<CFArrayRef> list(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly|kCGWindowListExcludeDesktopElements,kCGNullWindowID));CGWindowID id=0;QRectF frame;QString title;
            if(list)for(CFIndex i=0;i<CFArrayGetCount(list.get());++i){auto info=(CFDictionaryRef)CFArrayGetValueAtIndex(list.get(),i);int owner=0,layer=0;CFNumberGetValue((CFNumberRef)CFDictionaryGetValue(info,kCGWindowOwnerPID),kCFNumberIntType,&owner);CFNumberGetValue((CFNumberRef)CFDictionaryGetValue(info,kCGWindowLayer),kCFNumberIntType,&layer);if(owner!=pid||layer!=0)continue;CGRect bounds{};if(!CGRectMakeWithDictionaryRepresentation((CFDictionaryRef)CFDictionaryGetValue(info,kCGWindowBounds),&bounds)||bounds.size.width<=0||bounds.size.height<=0)continue;
                frame={bounds.origin.x,bounds.origin.y,bounds.size.width,bounds.size.height};if(!matchesMacWindowFrame(focused,frame))continue;
                CFNumberGetValue((CFNumberRef)CFDictionaryGetValue(info,kCGWindowNumber),kCFNumberIntType,&id);break;}
            auto now=NSWorkspace.sharedWorkspace.frontmostApplication;
            if(!id||!now||now.processIdentifier!=pid){focusedSnapshot={};return {};}
            focusedSnapshot={{"id",QString::number(id)},{"pid",int(pid)},{"app",QString::fromNSString(front.bundleIdentifier?:@"")},{"title",title},{"box",rectToJson(frame)},{"clientBox",rectToJson(frame)},{"popup",false},{"locked",false}};
            return focusedSnapshot;
        }
    }
    QJsonObject fastSnapshot() override {
        @autoreleasepool {
            auto front=NSWorkspace.sharedWorkspace.frontmostApplication;if(!front)return {};
            if(locked||[front.bundleIdentifier isEqualToString:@"com.apple.loginwindow"])return {{"locked",true}};
            // Keep foreground identity even before an exact AX window exists.
            // Web keys can then request their first validation on the main queue.
            QJsonObject pending{{"pid",int(front.processIdentifier)},{"app",QString::fromNSString(front.bundleIdentifier?:@"")}};
            if(focusedSnapshot["pid"]!=pending["pid"])return pending;
            CFRef<CFArrayRef> list(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly|kCGWindowListExcludeDesktopElements,kCGNullWindowID));
            if(list)for(CFIndex i=0;i<CFArrayGetCount(list.get());++i){
                auto info=(CFDictionaryRef)CFArrayGetValueAtIndex(list.get(),i);int owner=0,id=0;CGRect bounds{};
                CFNumberGetValue((CFNumberRef)CFDictionaryGetValue(info,kCGWindowOwnerPID),kCFNumberIntType,&owner);
                CFNumberGetValue((CFNumberRef)CFDictionaryGetValue(info,kCGWindowNumber),kCFNumberIntType,&id);
                if(owner!=front.processIdentifier||QString::number(id)!=focusedSnapshot["id"].toString())continue;
                if(CGRectMakeWithDictionaryRepresentation((CFDictionaryRef)CFDictionaryGetValue(info,kCGWindowBounds),&bounds)&&
                   rectFromJson(focusedSnapshot["box"])==QRectF(bounds.origin.x,bounds.origin.y,bounds.size.width,bounds.size.height))return focusedSnapshot;
            }
            return pending;
        }
    }
    bool actuate(const QPointF &point,int wheel,const QJsonObject &expected,bool newTab) override {
        if(wheel&&newTab)return false;
        if(!sameWindow(expected,snapshot())||!rectFromJson(expected["clientBox"]).contains(point))return false;
        for(CGKeyCode key:{54,55,56,60,58,61,59,62})if(CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState,key))return false;
        CFRef<AXUIElementRef> system(AXUIElementCreateSystemWide());AXUIElementSetMessagingTimeout(system.get(),.08f);AXUIElementRef hit=nullptr;
        if(AXUIElementCopyElementAtPosition(system.get(),point.x(),point.y(),&hit)!=kAXErrorSuccess||!hit)return false;CFRef<AXUIElementRef> ownedHit(hit);pid_t pid=0;if(AXUIElementGetPid(hit,&pid)!=kAXErrorSuccess||pid!=expected["pid"].toInt())return false;
        auto source=syntheticSource.get();if(!source)return false;CGPoint p{point.x(),point.y()};
        auto post=[&](CGEventRef event){if(!event)return false;CGEventSetIntegerValueField(event,kCGEventSourceUserData,marker);CGEventPost(kCGSessionEventTap,event);return true;};
        if(wheel){CFRef<CGEventRef> scroll(CGEventCreateScrollWheelEvent(source,kCGScrollEventUnitLine,1,-wheel));if(!scroll)return false;CGEventSetLocation(scroll.get(),p);CGEventSetIntegerValueField(scroll.get(),kCGEventSourceUserData,marker);postWheel(scroll.get());return true;}
        CFRef<CGEventRef> move(CGEventCreateMouseEvent(source,kCGEventMouseMoved,p,kCGMouseButtonLeft));
        CFRef<CGEventRef> down(CGEventCreateMouseEvent(source,kCGEventLeftMouseDown,p,kCGMouseButtonLeft));CFRef<CGEventRef> up(CGEventCreateMouseEvent(source,kCGEventLeftMouseUp,p,kCGMouseButtonLeft));if(!down||!up)return false;
        CGEventSetFlags(down.get(),newTab?(kCGEventFlagMaskCommand|kCGEventFlagMaskShift):0);CGEventSetFlags(up.get(),newTab?(kCGEventFlagMaskCommand|kCGEventFlagMaskShift):0);
        revealPointer();
        return post(move.get())&&post(down.get())&&post(up.get());
    }
    bool plainWindow(const QJsonObject &expected){
        if(!sameWindow(expected,fastSnapshot()))return false;
        for(CGKeyCode key:{54,55,56,60,58,61,59,62})if(CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState,key))return false;
        return true;
    }
    bool coordinateClick(const QPointF &point,const QJsonObject &expected) override {
        if(!plainWindow(expected))return false;
        CFRef<CFArrayRef> list(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly|kCGWindowListExcludeDesktopElements,kCGNullWindowID));
        if(!list)return false;QVector<NativeWindowHit> hits;
        for(CFIndex i=0;i<CFArrayGetCount(list.get());++i){
            auto info=(CFDictionaryRef)CFArrayGetValueAtIndex(list.get(),i);int pid=0,id=0;double alpha=1;CGRect box{};
            auto owner=(CFNumberRef)CFDictionaryGetValue(info,kCGWindowOwnerPID),number=(CFNumberRef)CFDictionaryGetValue(info,kCGWindowNumber);
            if(!owner||!number||!CFNumberGetValue(owner,kCFNumberIntType,&pid)||!CFNumberGetValue(number,kCFNumberIntType,&id)||!CGRectMakeWithDictionaryRepresentation((CFDictionaryRef)CFDictionaryGetValue(info,kCGWindowBounds),&box))continue;
            if(auto a=(CFNumberRef)CFDictionaryGetValue(info,kCGWindowAlpha))CFNumberGetValue(a,kCFNumberDoubleType,&alpha);
            hits.append({QString::number(id),pid,{box.origin.x,box.origin.y,box.size.width,box.size.height},alpha});
        }
        if(!coordinateHitMatches(expected,point,hits,int(getpid())))return false;
        auto source=syntheticSource.get();if(!source)return false;
        CGPoint p{point.x(),point.y()};
        CFRef<CGEventRef> move(CGEventCreateMouseEvent(source,kCGEventMouseMoved,p,kCGMouseButtonLeft));
        CFRef<CGEventRef> down(CGEventCreateMouseEvent(source,kCGEventLeftMouseDown,p,kCGMouseButtonLeft));
        CFRef<CGEventRef> up(CGEventCreateMouseEvent(source,kCGEventLeftMouseUp,p,kCGMouseButtonLeft));
        if(!move||!down||!up||!plainWindow(expected))return false;
        revealPointer();
        for(auto e:{move.get(),down.get(),up.get()}){CGEventSetFlags(e,0);CGEventSetIntegerValueField(e,kCGEventSourceUserData,marker);CGEventPost(kCGSessionEventTap,e);}
        return true;
    }
    bool keyIsDown(unsigned code) override {
        if(code==4096+57&&capsEnabled)return !capsDevices.isEmpty();
        auto raw=CGKeyCode(code==29?55:code==97?54:code>=4096?code-4096:128);
        // Caps Lock's toggle state must not look like a permanently held chord.
        // Use session state so remapped and deliberately posted keys are included.
        return raw<128&&raw!=57&&CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState,raw);
    }
    bool shortcut(const WebShortcut &chord,const QJsonObject &expected) override {
        if(chord.key.isEmpty()||!plainWindow(expected))return false;
        CGKeyCode code=chord.key=="tab"?48:chord.key=="["?33:chord.key=="t"?17:chord.key=="r"?15:13;
        CGEventFlags flags=(chord.control?kCGEventFlagMaskControl:0)|(chord.shift?kCGEventFlagMaskShift:0)|(chord.alt?kCGEventFlagMaskAlternate:0)|(chord.command?kCGEventFlagMaskCommand:0);
        auto source=syntheticSource.get();if(!source)return false;
        for(bool down:{true,false}){CFRef<CGEventRef> event(CGEventCreateKeyboardEvent(source,code,down));if(!event)return false;CGEventSetFlags(event.get(),flags);CGEventSetIntegerValueField(event.get(),kCGEventSourceUserData,marker);CGEventPost(kCGSessionEventTap,event.get());}
        // A modifier-bearing key-up still leaves Quartz's synthetic flags set.
        // Release them explicitly so the next plain web key stays unmodified.
        CFRef<CGEventRef> clear(CGEventCreate(source));if(!clear)return false;
        CGEventSetType(clear.get(),kCGEventFlagsChanged);CGEventSetFlags(clear.get(),0);CGEventSetIntegerValueField(clear.get(),kCGEventSourceUserData,marker);CGEventPost(kCGSessionEventTap,clear.get());
        return true;
    }
    bool replay(const QString &text,const QJsonObject &expected) override {
        if(!plainWindow(expected))return false;
        auto source=syntheticSource.get();if(!source)return false;
        for(auto ch:text){CGKeyCode code=128;for(CGKeyCode k=0;k<50;++k)if(physicalLetter(k)==QString(ch)){code=k;break;}if(code==128)return false;
            for(bool down:{true,false}){CFRef<CGEventRef> event(CGEventCreateKeyboardEvent(source,code,down));if(!event)return false;CGEventSetFlags(event.get(),0);CGEventSetIntegerValueField(event.get(),kCGEventSourceUserData,marker);CGEventPost(kCGSessionEventTap,event.get());}
        }
        return true;
    }
    bool scrollPixels(const QPointF &point,int pixels,const QJsonObject &expected) override {return webWheel(point,pixels,expected,kCGScrollEventUnitPixel);}
    bool scrollLines(const QPointF &point,int lines,const QJsonObject &expected) override {return webWheel(point,lines,expected,kCGScrollEventUnitLine);}
    bool webWheel(const QPointF &point,int amount,const QJsonObject &expected,CGScrollEventUnit unit){
        if(!plainWindow(expected)||!rectFromJson(expected["clientBox"]).contains(point))return false;
        // The worker revalidates the document/hit point independently. At frame
        // cadence only inspect CG metadata: synchronous AX IPC would stall it.
        CFRef<CFArrayRef> windows(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly|kCGWindowListExcludeDesktopElements,kCGNullWindowID));bool covered=true;
        if(windows)for(CFIndex i=0;i<CFArrayGetCount(windows.get());++i){
            auto info=(CFDictionaryRef)CFArrayGetValueAtIndex(windows.get(),i);int owner=0,id=0,layer=0;double alpha=1;CGRect bounds{};
            CFNumberGetValue((CFNumberRef)CFDictionaryGetValue(info,kCGWindowOwnerPID),kCFNumberIntType,&owner);
            CFNumberGetValue((CFNumberRef)CFDictionaryGetValue(info,kCGWindowLayer),kCFNumberIntType,&layer);
            // Non-normal layers include input-transparent HUDs. Their bounds
            // cannot prove pointer occlusion; the worker's AX hit test checks
            // interactive overlays, while this fast guard checks normal windows.
            if(layer!=0)continue;
            if(owner==getpid())continue;
            if(auto value=(CFNumberRef)CFDictionaryGetValue(info,kCGWindowAlpha))CFNumberGetValue(value,kCFNumberDoubleType,&alpha);
            if(alpha<=.01||!CGRectMakeWithDictionaryRepresentation((CFDictionaryRef)CFDictionaryGetValue(info,kCGWindowBounds),&bounds)||!CGRectContainsPoint(bounds,{point.x(),point.y()}))continue;
            CFNumberGetValue((CFNumberRef)CFDictionaryGetValue(info,kCGWindowNumber),kCFNumberIntType,&id);
            covered=owner!=expected["pid"].toInt()||QString::number(id)!=expected["id"].toString();break;
        }
        if(covered)return false;
        auto source=syntheticSource.get();if(!source)return false;
        auto wheel=macWebWheelEvent(source,point,amount,unit);if(!wheel)return false;
        postWheel(wheel.get());
        return true;
    }
};
}
void prepareNativeApplication(){}
std::unique_ptr<NativePlatform> makeNativePlatform(){return std::make_unique<MacPlatform>();}
QJsonObject nativeDiagnostics(){auto hid=IOHIDCheckAccess(kIOHIDRequestTypeListenEvent);bool input=hid==kIOHIDAccessTypeGranted;return {{"accessibility","macOS AXUIElement"},{"trigger","double_cmd"},{"accessibilityTrusted",bool(AXIsProcessTrusted())},{"inputMonitoringGranted",input},{"inputMonitoringStatus",int(hid)},{"terminalScreenCaptureGranted",bool(CGPreflightScreenCaptureAccess())},{"permissionRequired",!AXIsProcessTrusted()||!input}};}

void requestNativePermission(const QString &kind){
    if(kind=="accessibility"){
        const void *keys[]={kAXTrustedCheckOptionPrompt};const void *values[]={kCFBooleanTrue};CFRef<CFDictionaryRef> options(CFDictionaryCreate(nullptr,keys,values,1,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks));AXIsProcessTrustedWithOptions(options.get());
    }else if(kind=="screen")CGRequestScreenCaptureAccess();
    else requestInputMonitoring();
}

void openNativePermissionSettings(const QString &kind){
    @autoreleasepool {
        NSString *url;
        if(kind=="accessibility"){
            url=@"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility";
        }else if(kind=="screen"){
            url=@"x-apple.systempreferences:com.apple.preference.security?Privacy_ScreenCapture";
        }else url=@"x-apple.systempreferences:com.apple.preference.security?Privacy_ListenEvent";
        requestNativePermission(kind);
        if(![NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:url]])[NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security"]];
    }
}
