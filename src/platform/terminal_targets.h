// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <optional>
#include <cmath>
// A known terminal accepts wheel input over its native client viewport even
// when its toolkit cannot export accessibility. Never infer buttons from text.
inline std::optional<Target> terminalViewport(const QJsonObject &window){
    auto app=window["app"].toString().toLower();
    if(app!="com.mitchellh.ghostty"&&app!="ghostty"&&app!="org.gikey.ghostty"&&app!="com.apple.terminal"&&app!="com.github.wez.wezterm")return {};
    auto frame=rectFromJson(window["box"]),client=rectFromJson(window["clientBox"]);
    if(window["pid"].toInt()<=0||window["id"].toString().isEmpty()||window["popup"].toBool()||frame.isEmpty()||client.isEmpty())return {};
    for(double value:{frame.x(),frame.y(),frame.width(),frame.height(),client.x(),client.y(),client.width(),client.height()})if(!std::isfinite(value))return {};
    if(!frame.adjusted(-1,-1,1,1).contains(client))return {};
    Target target;target.id="native-terminal:"+QString::number(window["pid"].toInt())+":"+window["id"].toString();
    target.role="terminal viewport";target.kind="scroll";target.name="터미널 전체";target.box=client;return target;
}
inline bool matchesTerminalViewport(const QJsonObject &window,const Target &wanted){
    auto current=terminalViewport(window);return current&&wanted.id==current->id&&wanted.role==current->role&&wanted.kind==current->kind&&wanted.box==current->box;
}
