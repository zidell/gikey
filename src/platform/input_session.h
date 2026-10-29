// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "native.h"
#include "../../native/kwin/tap_detector.h"
#include "../../native/kwin/chord_trigger.h"
#include <QSet>
#include "../../native/kwin/hint_shift.h"
#include "../../native/kwin/held_scroll.h"
#include <QHash>
class InputSession {
    TapDetector taps;
    ChordTrigger chordTrigger;
    bool useChord=false,capsChord=false;
    HintShift hintShift;
    HeldScroll scrollRepeat;
    QHash<unsigned,QString> heldLetters;
    QString scrollUp,scrollDown;
    qint64 keyTime=0;
    QSet<unsigned> swallowed;
    int mode=0;
    QJsonObject expected;
    bool pendingWindow=false;
public:
    bool deferWindow=false;
    std::function<QJsonObject()> window;
    std::function<void(QString,QString)> emitEvent;
    InputSession(const Config &cfg);
    bool key(const NativeKey &event,qint64 now,bool enabled=true);
    void cancel(const QString &reason={});
    bool valid();
    bool awaitingWindow() const{return pendingWindow;}
    bool bindWindow(const QJsonObject &current);
    bool ready();
    bool actAllowed();
    void scrolled();
    void repeatScroll(qint64 now);
    void clicked(){mode=0;expected={};pendingWindow=false;}
    int state() const{return mode;}
    QJsonObject observation() const{return expected;}
};
