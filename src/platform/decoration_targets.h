// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <cmath>
// Only consume explicit native button geometry; never guess a theme's layout.
inline QVector<Target> decorationTargets(const QJsonObject &window){
    QVector<Target> result;
    if(window["id"].toString().isEmpty()||window["pid"].toInt()<=0||window["popup"].toBool()||window["menu"].toBool())return result;
    const auto frame=rectFromJson(window["box"]),client=rectFromJson(window["clientBox"]);
    if(frame.isEmpty()||client.isEmpty())return result;
    for(auto value:window["decorationTargets"].toArray()){
        auto target=Target::fromJson(value.toObject());
        if(!target.id.startsWith("native-decoration:"+window["id"].toString()+":")||target.kind!="click"||target.role!="title bar button")continue;
        auto b=target.box;
        if(b.isEmpty()||!std::isfinite(b.x())||!std::isfinite(b.y())||!std::isfinite(b.width())||!std::isfinite(b.height())||!frame.contains(b)||client.intersects(b))continue;
        result.append(target);
    }
    return result;
}
inline bool matchesDecorationTarget(const QJsonObject &window,const Target &wanted){
    for(auto &target:decorationTargets(window))if(target.id==wanted.id&&target.box==wanted.box&&target.kind==wanted.kind&&target.role==wanted.role)return true;
    return false;
}
inline QJsonObject withDecorationTargets(QJsonObject result,const QJsonObject &window){
    auto targets=result["targets"].toArray();for(auto &target:decorationTargets(window))targets.append(target.json());result["targets"]=targets;return result;
}
