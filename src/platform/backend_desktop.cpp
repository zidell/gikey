// SPDX-License-Identifier: GPL-2.0-or-later
#include "backend.h"
#include "logging.h"
#include "input_session.h"
#include "web_input_session.h"
#include <QElapsedTimer>
#include <QTimer>
#include <QMetaObject>
namespace {
const char *activityCause(NativeActivity::Cause cause){
    switch(cause){case NativeActivity::Pointer:return "pointer";case NativeActivity::TapTimeout:return "tap-disabled-timeout";case NativeActivity::TapDisabled:return "tap-disabled-user-input";case NativeActivity::KeyException:return "key-handler-exception";case NativeActivity::ScreenLocked:return "screen-locked";case NativeActivity::ScreenUnlocked:return "screen-unlocked";case NativeActivity::InjectedKey:return "injected-key";case NativeActivity::InputDeviceRemoved:return "input-device-removed";}return "unknown";
}
const char *pointerEvent(NativeActivity::PointerEvent event){
    switch(event){case NativeActivity::Move:return "mouse-moved";case NativeActivity::LeftDown:return "left-down";case NativeActivity::RightDown:return "right-down";case NativeActivity::OtherDown:return "other-down";case NativeActivity::LeftDrag:return "left-drag";case NativeActivity::RightDrag:return "right-drag";case NativeActivity::OtherDrag:return "other-drag";case NativeActivity::Scroll:return "scroll";case NativeActivity::Unknown:return "unknown";}return "unknown";
}
}
struct Backend::Private {
    std::unique_ptr<NativePlatform> platform;
    InputSession session;
    WebInputSession web;
    QElapsedTimer clock,lease,focusRefresh;
    QTimer monitor;
    struct ExactTrace {int depth=0,source=0,lastSource=0;qint64 begin=-1,lastEnd=-1,lastMs=0;} exactTrace;
    QJsonObject exactSnapshot(int source){
        struct Timing {
            Private &self;int source,previousSource; qint64 start,previousBegin;
            Timing(Private &s,int origin):self(s),source(origin),previousSource(s.exactTrace.source),start(s.clock.elapsed()),previousBegin(s.exactTrace.begin){++s.exactTrace.depth;s.exactTrace.source=source;s.exactTrace.begin=start;}
            ~Timing(){auto &trace=self.exactTrace;trace.lastEnd=self.clock.elapsed();trace.lastMs=trace.lastEnd-start;trace.lastSource=source;--trace.depth;trace.source=previousSource;trace.begin=previousBegin;}
        } timing{*this,source};
        return platform->snapshot();
    }
    bool readOnly=false;
    ~Private(){web.cancel();}
    Private(Backend *owner,const Config &cfg,bool ro):platform(makeNativePlatform()),session(cfg),web(cfg),readOnly(ro){
        clock.start();lease.start();focusRefresh.start();session.window=[this]{return platform->fastSnapshot();};
        // Do not perform accessibility IPC or drawing inside a native input hook.
        session.emitEvent=[owner](QString type,QString key){QMetaObject::invokeMethod(owner,[owner,type,key]{Q_EMIT owner->inputEvent(type,key);},Qt::QueuedConnection);};
        web.window=session.window;
#ifdef Q_OS_MACOS
        session.deferWindow=true;
        web.deferWindow=true;
        web.keyIsDown=[this](unsigned code){return platform->keyIsDown(code);};
#endif
        web.emitKey=[this](QString key){session.emitEvent("web-key",key);};
        web.diagnostic=[owner](QString name,QJsonObject fields){
            QMetaObject::invokeMethod(owner,[name,fields]{logEvent(name,fields,"debug");},Qt::QueuedConnection);
        };
        web.shortcut=[this](const WebShortcut &key,const QJsonObject &w){return platform->shortcut(key,w);};
        web.replay=[this](const QString &text,const QJsonObject &w){return platform->replay(text,w);};
        web.scroll=[this](const QPointF &point,int amount,const QJsonObject &w,bool pixels){return pixels?platform->scrollPixels(point,amount,w):platform->scrollLines(point,amount,w);};
        if(!ro){
            platform->onKey=[this](const NativeKey &key){
                if(web.key(key,clock.elapsed(),lease.elapsed()<=2000,session.state()!=0))return true;
                return session.key(key,clock.elapsed(),lease.elapsed()<=2000);
            };
            platform->onActivity=[this,owner](const NativeActivity &activity){
                auto mode=session.state();
                if(mode||activity.cause!=NativeActivity::Pointer){
                    // This lambda also runs inside the native hook. Copy scalar
                    // data now; allocate/serialize/write only after returning.
                    auto trace=exactTrace;auto now=clock.elapsed();
                    QMetaObject::invokeMethod(owner,[activity,trace,now,mode]{
                        logEvent("native.activity",{{"cause",activityCause(activity.cause)},{"pointer_event",pointerEvent(activity.pointerEvent)},
                            {"native_type",int(activity.nativeType)},{"source_pid",activity.sourcePid},{"source_state",activity.sourceState},{"injected",activity.injected},
                            {"delta_x",activity.deltaX},{"delta_y",activity.deltaY},{"scroll_y",activity.scrollY},{"session_state",mode},
                            {"previous_callback_type",int(activity.previousCallbackType)},{"previous_callback_us",activity.previousCallbackMicros},
                            {"exact_in_progress",trace.depth>0},{"exact_source",trace.depth?trace.source==1?"hint-monitor":"foreground-query":trace.lastSource==1?"hint-monitor":"foreground-query"},
                            {"exact_elapsed_ms",trace.depth?now-trace.begin:0},{"last_exact_ms",trace.lastMs},{"since_last_exact_ms",trace.lastEnd<0?-1:now-trace.lastEnd}});
                    },Qt::QueuedConnection);
                }
                web.suspend(activity.cause==NativeActivity::Pointer?pointerEvent(activity.pointerEvent):activityCause(activity.cause),{{"native_type",int(activity.nativeType)},{"source_pid",activity.sourcePid},{"injected",activity.injected},{"delta_x",activity.deltaX},{"delta_y",activity.deltaY},{"scroll_y",activity.scrollY}});session.cancel("pointer-activity");
            };
            platform->setCapsTriggerEnabled(cfg.trigger=="ctrl_capslock");
            platform->start();
            QObject::connect(&monitor,&QTimer::timeout,owner,[this]{if(lease.elapsed()>2000){web.cancel("heartbeat-expired");session.cancel("lease");}else {try{
#ifdef Q_OS_MACOS
                // Refresh hint focus outside the event tap. Web focus is refreshed
                // by WebNavigator; avoid AX calls at scrolling frame cadence.
                if(session.state()&&focusRefresh.elapsed()>=100){exactSnapshot(1);focusRefresh.restart();}
#endif
                session.valid();session.repeatScroll(clock.elapsed());web.tick(clock.elapsed(),true,session.state()!=0);}catch(...){web.cancel("window-query-failed");session.cancel("window-query-failed");}}});monitor.setTimerType(Qt::PreciseTimer);monitor.start(16);
        }
    }
};
Backend::Backend(const Config &cfg,bool readOnly):d(std::make_unique<Private>(this,cfg,readOnly)){}
Backend::~Backend()=default;
QJsonObject Backend::snapshot(){
    auto current=d->exactSnapshot(2);
    if(d->session.awaitingWindow())require(d->session.bindWindow(current),"활성 창이 변경되었습니다");
    if(d->web.awaitingWindow()&&!d->web.bindWindow(current))return {};
    return current;
}
bool Backend::ready(){return d->session.ready();}
bool Backend::act(const QPointF &point,int wheel,bool newTab){
    if(!d->session.actAllowed()||!d->platform->actuate(point,wheel,d->session.observation(),newTab))return false;
    if(wheel)d->session.scrolled();else d->session.clicked();return true;
}
bool Backend::coordinateClick(const QPointF &point){
    if(!d->session.actAllowed()||!d->platform->coordinateClick(point,d->session.observation()))return false;
    d->session.clicked();return true;
}
void Backend::setWebContext(const QJsonObject &w,const QJsonObject &context){d->web.setContext(w,context,d->clock.elapsed(),d->session.state()!=0);}
bool Backend::webAction(const QString &key,int steps,bool replay,bool discard,const QJsonObject &validation){return d->web.execute(key,steps,replay,discard,validation,d->clock.elapsed());}
void Backend::cancel(){d->web.cancel();d->session.cancel();}
void Backend::heartbeat(){d->lease.restart();}
