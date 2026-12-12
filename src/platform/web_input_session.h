// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "native.h"
#include "../../native/kwin/held_scroll.h"
#include "scroll_policy.h"
#include <QHash>
#include <QSet>

// Shared native event gate. Idle input needs no accessibility context.
class WebInputSession {
    struct Press {quint64 id;unsigned code;QString key;bool command;};
    struct Record {quint64 press;std::function<bool()> replay;};
    Config cfg;
    QJsonObject expected,forwardExpected,motionContext;
    QVector<Press> presses;
    QVector<Record> records;
    QHash<unsigned,quint64> active;
    QHash<unsigned,QString> letters;
    QSet<unsigned> pressed,owned,commands,forwarded;
    quint64 sequence=0,pendingPress=0;
    QString pendingKey;
    HeldScroll held;
    ScrollPolicy motion;
    qint64 pendingAt=0,lease=-1,motionUntil=0,motionCheck=0;
    // A new physical press may not scroll on the previous press's lease.
    bool motionPending=false;
    int motionSteps=0;
    double pixelRemainder=0;
    WebKeyAction action(const QString &key) const;
    bool sameInputWindow(const QJsonObject &a,const QJsonObject &b) const;
    bool buffered(quint64 id) const;
    void retain(const NativeKey &event,quint64 id);
    bool replayPresses(const QSet<quint64> &ids);
    void consume(quint64 id);
    void drain(qint64 now);
    void resetMotion();
    void reconcile(unsigned current=0);
    void trace(const QString &event,QJsonObject fields={}) const;
public:
    explicit WebInputSession(const Config &config):cfg(config){}
    bool deferWindow=false;
    bool awaitingWindow() const{return !expected.isEmpty()&&expected["id"].toString().isEmpty();}
    bool bindWindow(const QJsonObject &current);
    std::function<QJsonObject()> window;
    std::function<bool(unsigned)> keyIsDown;
    std::function<void(QString)> emitKey;
    std::function<void(QString,QJsonObject)> diagnostic;
    std::function<bool(const WebShortcut &,const QJsonObject &)> shortcut;
    // Fallback for desktop-free test adapters without native event payloads.
    std::function<bool(const QString &,const QJsonObject &)> replay;
    std::function<bool(const QPointF &,int,const QJsonObject &,bool)> scroll;
    void configure(const Config &config){cancel("configure");cfg=config;}
    void cancel(const QString &reason="external-cancel",QJsonObject fields={});
    void suspend(const QString &reason="pointer-activity",QJsonObject fields={}){cancel(reason,fields);}
    void setContext(const QJsonObject &,const QJsonObject &value,qint64,bool=false){
        if(value.contains("stop_hold")||value["suspend"].toBool())cancel("context-disarmed");
    }
    bool key(const NativeKey &event,qint64 now,bool enabled,bool hints);
    void tick(qint64 now,bool enabled,bool hints);
    bool execute(const QString &key,int steps,bool text,bool discard,const QJsonObject &validation,qint64 now);
};
