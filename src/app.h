// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include "backend.h"
#include "overlay.h"
#include "web_navigator.h"
#include "coordinate_grid.h"
#include <QElapsedTimer>
#include <QProcess>
#include <QSystemTrayIcon>
#include <QTimer>
#include <QMenu>
#include <QSet>
#include <memory>
#include <vector>
class App:public QObject {
    Q_OBJECT
    friend struct AppWorkerTest;
    Config cfg;
    QString configPath;
    void initializeBackend();
    void syncOverlays();
    void openSettings();
    void openPermissions();
    void resetEngine();
    std::unique_ptr<Backend> backend;
    std::unique_ptr<WebNavigator> webNavigator;
    std::vector<std::unique_ptr<Overlay>> overlays;
    QProcess worker,browserWorker;
    QByteArray browserBuffer;
    QJsonObject browserPending;
    QString browserRequestId;
    QString browserInFlightId;
    QSet<QString> browserTargetIds;
    bool browserReady=false;
    void sendBrowser(const QJsonObject &request);
    void dispatchBrowser();
    void receiveBrowser();
    void receiveData(const QJsonObject &data);
    QTimer timeout,workerDeadline,browserDeadline,heartbeat,permissionRetry;
    QSystemTrayIcon tray;
    QMenu menu;
    QAction *statusAction=nullptr;
    QByteArray buffer;
    QJsonObject window;
    QVector<Target> targets;
    CoordinateGrid coordinateGrid;
    QString prefix,currentRequestId,stagedRequestId;
    quint64 requestSequence=0,noticeGeneration=0;
    bool noticeVisible=false,newTab=false;
    void showNotice(const QString &message);
    std::optional<Target> selected,wanted;
    bool busy=false,workerReady=false,closing=false;
    int workerCrashStreak=0;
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
