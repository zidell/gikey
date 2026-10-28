// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "terminal_panes.h"
#include "logging.h"
#include <QElapsedTimer>
#include <QDBusInterface>
#include <QDBusReply>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

// Spectacle uses the normal KDE screenshot permission path. No compositor
// permission allowlist, desktop setting or terminal configuration is changed.
inline QImage captureTerminalImage(const QJsonObject &window,int budgetMs){
    QElapsedTimer timer;timer.start();
    if(!terminalViewport(window)||budgetMs<200)return {};
    auto executable=QStandardPaths::findExecutable("spectacle");if(executable.isEmpty())return {};
    auto current=[&]{QDBusInterface bridge("org.kde.KWin","/Gikey","org.gikey.Input",QDBusConnection::sessionBus());
        bridge.setTimeout(200);QDBusReply<QString> reply=bridge.call("Snapshot");if(!reply.isValid())return false;
        auto now=QJsonDocument::fromJson(reply.value().toUtf8()).object();
        auto viewport=terminalViewport(window);return viewport&&matchesTerminalViewport(now,*viewport);
    };
    if(!current())return {};
    QTemporaryDir directory;if(!directory.isValid())return {};
    auto path=directory.filePath("panes.bmp");QProcess capture;
    capture.start(executable,{"--new-instance","--background","--nonotify","--activewindow","--no-decoration","--no-shadow","--output",path});
    if(!capture.waitForFinished(std::min(1200,budgetMs))){capture.kill();capture.waitForFinished(200);return {};}
    if(capture.exitStatus()!=QProcess::NormalExit||capture.exitCode()!=0||!current())return {};
    auto captureMs=timer.elapsed();QImage image(path);
    logEvent("terminal.capture",{{"capture_ms",captureMs},{"decode_ms",timer.elapsed()-captureMs},{"width",image.width()},{"height",image.height()}},"debug");
    return image;
}

inline QVector<Target> captureTerminalPanes(const QJsonObject &window,int budgetMs,TerminalPaneSnapshot &snapshot){
    auto image=captureTerminalImage(window,budgetMs);
    QElapsedTimer timer;timer.start();auto targets=snapshot.collect(window,image);
    logEvent("terminal.detect",{{"detect_ms",timer.elapsed()},{"targets",targets.size()}},"debug");return targets;
}
inline bool validateTerminalPane(const QJsonObject &window,const Target &wanted,int budgetMs,const TerminalPaneSnapshot &snapshot){
    if(!snapshot.contains(window,wanted))return false;
    auto image=captureTerminalImage(window,budgetMs);
    QElapsedTimer timer;timer.start();bool valid=snapshot.validate(window,wanted,image);
    logEvent("terminal.validate",{{"validate_ms",timer.elapsed()},{"valid",valid}},"debug");return valid;
}
