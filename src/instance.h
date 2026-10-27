// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QLocalServer>
#include <QLockFile>
#include <QString>
#include <memory>
class SingleInstance {
    QString serverName;
    std::unique_ptr<QLockFile> lock;
    QLocalServer server;
public:
    SingleInstance();
    bool acquire(bool replace=false);
};
