// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QColor>
#include <QJsonObject>
#include <QJsonArray>
#include <QRectF>
#include <QStringList>
#include <QVector>
#include <stdexcept>
struct Config {
    QString triggerLabel="Ctrl";
    QString alphabet="qwertasdfgzxcvb", side="either", up="d", down="f";
    int tapMs=320,holdMs=220,timeoutMs=4500,steps=3,fontSize=11,paddingX=2,paddingY=2,borderWidth=2;
    double matchedOpacity=.3;
    QColor clickColor="#ffdf64",scrollColor="#69c9ff";
    static Config load(const QString &path);
};
struct Target {
    QString id,role,name,kind="click",code;
    QRectF box;
    QStringList ancestors;
    QJsonObject json() const;
    static Target fromJson(const QJsonObject &o);
};
QRectF rectFromJson(const QJsonValue &v);
QJsonArray rectToJson(const QRectF &r);
inline bool isItemRole(const QString &role){return role=="table cell"||role=="table row"||role=="list item"||role=="tree item";}
QVector<Target> cleanAndAssign(QVector<Target> targets,const QString &alphabet);
QRectF clipToViewport(const QRectF &element,const QRectF &parentClip);
inline void require(bool ok,const QString &message){if(!ok)throw std::runtime_error(message.toStdString());}
void saveConfig(const QString &path,const Config &config);
