// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "native.h"
#include "../../native/kwin/tap_detector.h"
#include <QSet>
class InputSession {
    TapDetector taps;
    QSet<unsigned> swallowed;
    int mode=0;
    QJsonObject expected;
public:
    std::function<QJsonObject()> window;
    std::function<void(QString,QString)> emitEvent;
    InputSession(const Config &cfg);
    bool key(const NativeKey &event,qint64 now,bool enabled=true);
    void cancel(const QString &reason={});
    bool valid();
    bool ready();
    bool actAllowed();
    void scrolled(){mode=3;}
    void clicked(){mode=0;expected={};}
    int state() const{return mode;}
    QJsonObject observation() const{return expected;}
};
