// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include "backend.h"
#include "overlay.h"
#include <QElapsedTimer>
#include <QProcess>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QMenu>
#include <memory>
#include <vector>
class App:public QObject {
    Q_OBJECT
    Config cfg;
    QString configPath;
    void initializeBackend();
    void openSettings();
    void openPermissions();
    void resetEngine();
    std::unique_ptr<Backend> backend;
    std::vector<std::unique_ptr<Overlay>> overlays;
    QProcess worker;
    QTimer timeout,heartbeat;
    QSystemTrayIcon tray;
    QMenu menu;
    QAction *statusAction=nullptr;
    QByteArray buffer;
    QJsonObject window;
    QVector<Target> targets;
    QString prefix,currentRequestId;
    quint64 requestSequence=0,noticeGeneration=0;
    bool noticeVisible=false;
    void showNotice(const QString &message);
    std::optional<Target> selected,wanted;
    bool busy=false,workerReady=false,closing=false;
    int scrollDirection=0;
    QElapsedTimer started;
    void startWorker();
    void receive();
    void request(const std::optional<Target> &target={});
    void report(const QString &s);
    void cancel(const QString &reason={});
    void draw();
    void key(const QString &key);
    void perform(const Target &target);
public:
    App(const Config &config,const QString &configPath);
    ~App();
public Q_SLOTS:
    void inputEvent(QString type,QString key);
};
