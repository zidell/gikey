// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "backend.h"
#include <QProcess>
#include <QTimer>
#include <QElapsedTimer>
#include <functional>
class WebNavigator:public QObject {
    friend struct WebNavigatorWorkerTest;
    Backend &backend;
    Config cfg;
    std::function<bool()> hintsActive;
    QProcess worker;
    QTimer timer;
    QElapsedTimer elapsed;
    QElapsedTimer retryClock,pendingElapsed;
    int validationRetries=0;
    int retryDelayMs=0,restartFailures=0;
    QByteArray buffer;
    QJsonObject requestWindow;
    QString pendingKey,requestId;
    quint64 sequence=0;
    bool ready=false,waiting=false,expired=false;
    void poll();
    void send();
    void receive();
    void disarm(bool stopHold=true,bool replayText=false);
    void failed();
    void fallback(const QString &reason);
public:
    WebNavigator(Backend &backend,const Config &cfg,std::function<bool()> hintsActive);
    ~WebNavigator();
    void key(const QString &key);
};
