// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include "web_navigation.h"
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

// Native adapters can expose a buffer rectangle that includes client-side
// shadows. Match measured dimensions; never infer padding or a scale from it.
inline QPointF accessibleWindowOffset(const QRectF &root,const QJsonObject &window){
    require(!root.isEmpty(),"활성 창의 접근성 좌표가 없습니다");
    const auto client=rectFromJson(window["clientBox"]);
    for(auto key:{"clientBox","box","bufferBox"}){
        const auto box=rectFromJson(window[key]);
        if(box.isEmpty())continue;
        if(QString::fromLatin1(key)=="bufferBox"&&(client.isEmpty()||!box.adjusted(-3,-3,3,3).contains(client)))continue;
        if(std::abs(box.width()-root.width())<=3&&std::abs(box.height()-root.height())<=3)
            return box.topLeft()-root.topLeft();
    }
    throw std::runtime_error("접근성 좌표와 활성 창 배율이 일치하지 않습니다");
}

inline bool chromiumAppAccessibleTitle(const QString &title,const QJsonObject &native){
    const auto app=native["app"].toString(),caption=native["title"].toString();
    if(caption.isEmpty())return false;
    // AT-SPI can append the profile to a regular Chrome window as well as a PWA.
    const bool appWindow=app.startsWith("chrome-")||app.startsWith("chromium-");
    if(!appWindow&&!(chromiumWebIdentity(app)&&(caption.endsWith(" - Chrome")||
        caption.endsWith(" - Google Chrome")||caption.endsWith(" - Chromium"))))return false;
    const auto prefix=caption+QStringLiteral(" - ");
    return title.startsWith(prefix)&&!title.mid(prefix.size()).trimmed().isEmpty();
}

// AT-SPI may omit ACTIVE or leave it on a different window in the same process.
// Chrome also decorates accessible names with localized tab state. A unique
// visible frame of the measured size in the target PID needs no title match.
// For equal sizes use the caption, never a stale ACTIVE flag alone.
struct AccessibleWindowEvidence {QString title;QRectF box;bool showing=false,active=false,frame=false;};
inline int accessibleWindowIndex(const QVector<AccessibleWindowEvidence> &windows,const QJsonObject &native){
    enum class Match { None, Active, FrameSize, ChromiumAppTitle, Caption, ActiveCaption };
    const auto caption=native["title"].toString();
    const bool chromium=chromiumWebIdentity(native["app"].toString());
    Match best=Match::None;
    int chosen=-1;
    for(int i=0;i<windows.size();++i){
        const auto &w=windows[i];
        if(!w.showing)continue;
        auto match=w.active&&!chromium?Match::Active:Match::None;
        const bool exact=!caption.isEmpty()&&w.title==caption;
        const bool labeled=chromiumAppAccessibleTitle(w.title,native);
        if(exact||labeled||(chromium&&w.frame)){
            try{
                accessibleWindowOffset(w.box,native);
                match=exact?(w.active?Match::ActiveCaption:Match::Caption):
                      labeled?Match::ChromiumAppTitle:Match::FrameSize;
            }catch(const std::exception &){}
        }
        if(match==Match::None)continue;
        if(match>best){best=match;chosen=i;}
        else if(match==best)chosen=-2;
    }
    return chosen;
}

// Embedded renderers may only expose window-local positions on Wayland.
// Anchor their viewport to the measured host slot after uniform-scale checks.
inline QTransform localDocumentToViewport(const QRectF &document,const QRectF &viewport){
    require(!document.isEmpty()&&!viewport.isEmpty(),"웹 문서 viewport가 없습니다");
    auto scale=viewport.width()/document.width(),other=viewport.height()/document.height();
    require(scale>=.125&&scale<=8&&std::abs(scale-other)*document.height()<=3,"웹 접근성 좌표 배율을 확인하지 못했습니다");
    return QTransform(scale,0,0,scale,viewport.x()-document.x()*scale,viewport.y()-document.y()*scale);
}

// A renderer's scroll-container origin can include its content scroll offset.
// Its window coordinate space still starts at the embedded host slot's origin.
inline QTransform embeddedViewportToHost(const QRectF &scrollContainer,const QRectF &host){
    return localDocumentToViewport(QRectF(QPointF(0,0),scrollContainer.size()),host);
}
