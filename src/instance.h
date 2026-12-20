// SPDX-License-Identifier: GPL-3.0-only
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
