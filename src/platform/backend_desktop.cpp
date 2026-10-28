// SPDX-License-Identifier: GPL-2.0-or-later
#include "backend.h"
#include "input_session.h"
#include <QElapsedTimer>
#include <QTimer>
#include <QMetaObject>
struct Backend::Private {
    std::unique_ptr<NativePlatform> platform;
    InputSession session;
    QElapsedTimer clock,lease;
    QTimer monitor;
    bool readOnly=false;
    Private(Backend *owner,const Config &cfg,bool ro):platform(makeNativePlatform()),session(cfg),readOnly(ro){
        clock.start();lease.start();session.window=[this]{return platform->snapshot();};
        // Do not perform accessibility IPC or drawing inside a native input hook.
        session.emitEvent=[owner](QString type,QString key){QMetaObject::invokeMethod(owner,[owner,type,key]{Q_EMIT owner->inputEvent(type,key);},Qt::QueuedConnection);};
        if(!ro){
            platform->onKey=[this](const NativeKey &key){
                return session.key(key,clock.elapsed(),lease.elapsed()<=2000);
            };
            platform->onActivity=[this]{session.cancel("pointer-activity");};
            platform->start();
            QObject::connect(&monitor,&QTimer::timeout,owner,[this]{if(lease.elapsed()>2000)session.cancel("lease");else {try{session.valid();session.repeatScroll(clock.elapsed());}catch(...){session.cancel("window-query-failed");}}});monitor.start(40);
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
void Backend::setWebContext(const QJsonObject &,const QJsonObject &){}
bool Backend::webAction(const QString &,int,bool,bool,const QJsonObject &){return false;}
void Backend::cancel(){d->session.cancel();}
void Backend::heartbeat(){d->lease.restart();}
