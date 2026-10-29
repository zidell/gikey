// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <QJsonArray>
#include <QTransform>
#include <cmath>
// Windows accessibility and SendInput use physical pixels; Qt uses per-screen
// logical coordinates. Never apply one global scale across mixed-DPI monitors.
inline QRectF nativeToLogical(const QRectF &native,const QJsonArray &displays){
    QRectF chosen;QJsonObject display;
    for(auto v:displays){auto d=v.toObject();auto clip=native.intersected(rectFromJson(d["native"]));if(clip.width()*clip.height()>chosen.width()*chosen.height()){chosen=clip;display=d;}}
    require(!chosen.isEmpty(),"대상이 알려진 모니터 밖에 있습니다");
    auto n=rectFromJson(display["native"]),l=rectFromJson(display["logical"]);
    require(n.width()>0&&n.height()>0&&!l.isEmpty(),"디스플레이 좌표 정보 오류");
    return {l.x()+(chosen.x()-n.x())*l.width()/n.width(),l.y()+(chosen.y()-n.y())*l.height()/n.height(),chosen.width()*l.width()/n.width(),chosen.height()*l.height()/n.height()};
}
inline QPointF logicalToNative(const QPointF &point,const QJsonArray &displays){
    for(auto v:displays){auto d=v.toObject();auto n=rectFromJson(d["native"]),l=rectFromJson(d["logical"]);if(l.contains(point)&&!n.isEmpty())return {n.x()+(point.x()-l.x())*n.width()/l.width(),n.y()+(point.y()-l.y())*n.height()/l.height()};}
    throw std::runtime_error("입력 좌표의 모니터를 찾지 못했습니다");
}

// A browser renderer can use device pixels inside a logical native viewport.
// Only infer that boundary when both dimensions agree on one scale.
inline QTransform documentToViewport(const QRectF &native,const QRectF &viewport,const QTransform &current,bool insideDocument=false){
    // Nested documents inherit renderer coordinates, even when clipped.
    if(insideDocument||native.isEmpty()||viewport.isEmpty())return current;
    auto mapped=current.mapRect(native);
    if(mapped.width()<=viewport.width()+3&&mapped.height()<=viewport.height()+3)return current;
    auto scale=viewport.width()/native.width(),other=viewport.height()/native.height();
    require(scale>=.125&&scale<=8&&std::abs(scale-other)*native.height()<=3,"웹 접근성 좌표 배율을 확인하지 못했습니다");
    return QTransform(scale,0,0,scale,viewport.x()-native.x()*scale,viewport.y()-native.y()*scale);
}

// A client-side decorated accessibility root can include shadow margins.
// Accept only a measured inner layout with the native client's dimensions.
inline bool accessibleClientAnchor(const QRectF &root,const QRectF &inner,const QRectF &client){
    return !root.isEmpty()&&!inner.isEmpty()&&!client.isEmpty()&&root.contains(inner)
        &&std::abs(inner.width()-client.width())<=3&&std::abs(inner.height()-client.height())<=3;
}
