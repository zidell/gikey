// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QJsonObject>
#include <QString>
void initializeLogging(const QString &role,const QString &directory={});
void logEvent(const QString &event,QJsonObject fields={},const QString &level="info");
QString logDirectory();
void flushLogs();
QJsonObject logWindow(const QJsonObject &window);
