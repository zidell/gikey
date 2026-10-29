// SPDX-License-Identifier: GPL-2.0-or-later
#include "backend.h"
#include "input_session.h"
#include "web_input_session.h"
#include <QElapsedTimer>
#include <QTimer>
#include <QMetaObject>
struct Backend::Private {
    std::unique_ptr<NativePlatform> platform;
    InputSession session;
    WebInputSession web;
    QElapsedTimer clock,lease;
    QTimer monitor;
    bool readOnly=false;
    Private(Backend *owner,const Config &cfg,bool ro):platform(makeNativePlatform()),session(cfg),web(cfg),readOnly(ro){
        clock.start();lease.start();session.window=[this]{return platform->snapshot();};
        // Do not perform accessibility IPC or drawing inside a native input hook.
        session.emitEvent=[owner](QString type,QString key){QMetaObject::invokeMethod(owner,[owner,type,key]{Q_EMIT owner->inputEvent(type,key);},Qt::QueuedConnection);};
        web.window=session.window;
#ifdef Q_OS_MACOS
        web.keyIsDown=[this](unsigned code){return platform->keyIsDown(code);};
#endif
        web.emitKey=[this](QString key){session.emitEvent("web-key",key);};
        web.shortcut=[this](const WebShortcut &key,const QJsonObject &w){return platform->shortcut(key,w);};
        web.replay=[this](const QString &text,const QJsonObject &w){return platform->replay(text,w);};
        web.scroll=[this](const QPointF &point,int amount,const QJsonObject &w,bool pixels){return pixels?platform->scrollPixels(point,amount,w):platform->scrollLines(point,amount,w);};
        if(!ro){
            platform->onKey=[this](const NativeKey &key){
                if(web.key(key,clock.elapsed(),lease.elapsed()<=2000,session.state()!=0))return true;
                return session.key(key,clock.elapsed(),lease.elapsed()<=2000);
            };
            platform->onActivity=[this]{web.suspend();session.cancel("pointer-activity");};
            platform->setCapsTriggerEnabled(cfg.trigger=="ctrl_capslock");
            platform->start();
            QObject::connect(&monitor,&QTimer::timeout,owner,[this]{if(lease.elapsed()>2000){web.cancel();session.cancel("lease");}else {try{session.valid();session.repeatScroll(clock.elapsed());web.tick(clock.elapsed(),true,session.state()!=0);}catch(...){web.cancel();session.cancel("window-query-failed");}}});monitor.setTimerType(Qt::PreciseTimer);monitor.start(16);
        }
    }
};
Backend::Backend(const Config &cfg,bool readOnly):d(std::make_unique<Private>(this,cfg,readOnly)){}
Backend::~Backend()=default;
QJsonObject Backend::snapshot(){return d->platform->snapshot();}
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
