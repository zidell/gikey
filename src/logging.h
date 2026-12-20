// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QJsonObject>
#include <QString>
void initializeLogging(const QString &role,const QString &directory={});
void logEvent(const QString &event,QJsonObject fields={},const QString &level="info");
QString logDirectory();
void flushLogs();
QJsonObject logWindow(const QJsonObject &window);
