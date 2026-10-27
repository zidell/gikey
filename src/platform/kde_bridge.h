// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <QDBusInterface>
#include <QDBusReply>
#include <memory>
class KdeBridge {
    QString scriptName;
    bool loaded=false,own=false;
    std::unique_ptr<QDBusInterface> guard,scripting;
public:
    KdeBridge(const Config &cfg,bool readOnly=false);
    ~KdeBridge();
    template<typename T,typename... Args> T call(const QString &method,Args...args){
        QDBusReply<T> reply=guard->call(method,QVariant::fromValue(args)...);
        require(reply.isValid(),"KWin "+method+": "+reply.error().message());return reply.value();
    }
    void command(const QString &method){auto reply=guard->call(method);require(reply.type()!=QDBusMessage::ErrorMessage,reply.errorMessage());}
    QJsonObject snapshot();
};
