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
    bool webAuto=true;
    QString webUp="d",webDown="f",webClose="x",webBack="q",webPrevTab="w",webNextTab="e",webReopen="t",webReload="r";
    QString trigger="double_ctrl",triggerLabel="Ctrl";
    QString triggerText() const {return trigger=="ctrl_shift"?QString("Ctrl+Shift 눌렀다 떼기"):trigger=="ctrl_capslock"?QString("Caps Lock+Ctrl 눌렀다 떼기"):triggerLabel+" 두 번 탭";}
    QString alphabet="asdfgqwertzxcvb", side="either", up="d", down="f";
    int tapMs=400,holdMs=220,timeoutMs=4500,steps=10,fontSize=10,paddingX=4,paddingY=4,borderWidth=2;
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
// Tab titles (loading indicators, terminal commands) may change while the
// same accessible node remains in the same window and position.
inline bool matchesTargetLabel(const Target &target,const QString &label){return target.role=="page tab"||target.name==label;}
// Native adapters report interaction capabilities, not application-specific roles.
struct AccessibilityCapabilities {
    bool enabled=false,visible=false,invokable=false,selectable=false,editable=false,adjustable=false,focusable=false;
    bool hasChildren=false,root=false;
    unsigned interactionClass() const;
};
bool isClickCandidate(const AccessibilityCapabilities &capabilities);
QRectF rectFromJson(const QJsonValue &v);
QJsonArray rectToJson(const QRectF &r);
inline bool isItemRole(const QString &role){return role=="table cell"||role=="table row"||role=="list item"||role=="tree item";}
QVector<Target> cleanAndAssign(QVector<Target> targets,const QString &alphabet);
QVector<Target> assignWebTargets(QVector<Target> page,QVector<Target> browser,const QString &alphabet);
QRectF clipToViewport(const QRectF &element,const QRectF &parentClip);
inline void require(bool ok,const QString &message){if(!ok)throw std::runtime_error(message.toStdString());}
void saveConfig(const QString &path,const Config &config);
