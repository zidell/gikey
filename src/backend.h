// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <QObject>
#include <memory>
class Backend:public QObject {
    Q_OBJECT
    struct Private;
    std::unique_ptr<Private> d;
public:
    Backend(const Config &cfg,bool readOnly=false);
    ~Backend();
    QJsonObject snapshot();
    bool ready();
    bool act(const QPointF &point,int wheel);
    void cancel();
    void heartbeat();
Q_SIGNALS:
    void inputEvent(QString type,QString key);
private Q_SLOTS:
    void relay(QString type,QString key){Q_EMIT inputEvent(type,key);}
};
