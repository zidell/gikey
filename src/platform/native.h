// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include "web_navigation.h"
#include <functional>
#include <memory>
class QWidget;
struct NativeKey {
    int controlSide=0; // Physical Control: 0=not Control, 1=left, 2=right.
    unsigned code=0; // Primary modifier is normalized to 29(left) / 97(right).
    bool down=false,up=false,repeat=false,otherHeld=false,escape=false,backspace=false,shift=false,capsLock=false,modified=false;
    QString letter;
    // Lazily copy a deferred physical event, including native flags and repeats.
    std::function<std::function<bool()>()> retain;
};
// Native callbacks pass only scalar metadata; format and write it after the
// callback returns. Never include ordinary keyboard text in activity reports.
struct NativeActivity {
    enum Cause {Pointer,TapTimeout,TapDisabled,KeyException,ScreenLocked,ScreenUnlocked,InjectedKey,InputDeviceRemoved};
    enum PointerEvent {Unknown,Move,LeftDown,RightDown,OtherDown,LeftDrag,RightDrag,OtherDrag,Scroll};
    Cause cause=Pointer;
    PointerEvent pointerEvent=Unknown;
    unsigned nativeType=0,previousCallbackType=0;
    int sourcePid=-1;
    qint64 sourceState=0,previousCallbackMicros=0;
    double deltaX=0,deltaY=0,scrollY=0;
    bool injected=false;
};
class NativePlatform {
public:
    std::function<bool(const NativeKey &)> onKey;
    std::function<void(const NativeActivity &)> onActivity;
    void activity(const NativeActivity &event={}){if(onActivity)onActivity(event);}
    virtual ~NativePlatform()=default;
    virtual void setCapsTriggerEnabled(bool){}
    virtual void start()=0;
    virtual QJsonObject snapshot()=0;
    // Input hooks must never wait for another application's accessibility IPC.
    virtual QJsonObject fastSnapshot(){return snapshot();}
    virtual bool actuate(const QPointF &point,int wheel,const QJsonObject &expected,bool newTab=false)=0;
    virtual bool coordinateClick(const QPointF &point,const QJsonObject &expected){return actuate(point,0,expected);}
    virtual bool shortcut(const WebShortcut &,const QJsonObject &){return false;}
    virtual bool replay(const QString &,const QJsonObject &){return false;}
    virtual bool scrollPixels(const QPointF &,int,const QJsonObject &){return false;}
    virtual bool scrollLines(const QPointF &,int,const QJsonObject &){return false;}
    virtual bool keyIsDown(unsigned){return false;}
};
std::unique_ptr<NativePlatform> makeNativePlatform();
void prepareNativeApplication();
void configureNativeOverlay(QWidget *widget);
QJsonObject nativeDiagnostics();
#ifdef Q_OS_MACOS
void requestNativePermission(const QString &kind);
#endif
void openNativePermissionSettings(const QString &kind);
// Window identity deliberately excludes title and display metadata.
inline bool sameWindow(const QJsonObject &a,const QJsonObject &b){
    if(a.isEmpty()||b.isEmpty()||b["locked"].toBool()||b["popup"].toBool())return false;
    for(auto key:{"id","pid","box","clientBox","nativeBox","nativeClientBox"})if(a[key]!=b[key])return false;
    return true;
}
