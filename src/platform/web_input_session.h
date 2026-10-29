// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "native.h"
#include "../../native/kwin/held_scroll.h"
#include "scroll_policy.h"
#include <QHash>
#include <QSet>

// Desktop adapter's input ownership. AX queries stay in WebNavigator's worker;
// this state machine only uses cached context and window metadata in the hook.
class WebInputSession {
    Config cfg;
    QJsonObject expected,context;
    PendingWebCommand pending;
    WebInputQueue queued;
    HeldScroll held;
    ScrollPolicy motion;
    qint64 motionUntil=0,motionCheck=0;
    int motionSteps=0;
    double pixelRemainder=0;
    QJsonObject motionContext;
    QHash<unsigned,QString> letters;
    QSet<unsigned> pressed,owned;
    qint64 lease=-1,pendingAt=0;
    bool transitioning=false;
    WebKeyAction action(const QString &key) const;
    QString takeText(bool all);
    QString takeCommand();
    QString takeScrollRun();
    bool plain() const;
    bool fresh(qint64 now) const;
    void begin(const QString &key,qint64 now,bool physical=true);
    void flush(bool all);
    void reconcile(qint64 now,unsigned current=0);
public:
    explicit WebInputSession(const Config &config):cfg(config){}
    std::function<QJsonObject()> window;
    std::function<bool(unsigned)> keyIsDown;
    std::function<void(QString)> emitKey;
    std::function<bool(const WebShortcut &,const QJsonObject &)> shortcut;
    std::function<bool(const QString &,const QJsonObject &)> replay;
    std::function<bool(const QPointF &,int,const QJsonObject &,bool)> scroll;
    void cancel();
    void suspend();
    void setContext(const QJsonObject &w,const QJsonObject &value,qint64 now,bool hints=false);
    bool key(const NativeKey &event,qint64 now,bool enabled,bool hints);
    void tick(qint64 now,bool enabled,bool hints);
    bool execute(const QString &key,int steps,bool text,bool discard,const QJsonObject &validation,qint64 now);
};
