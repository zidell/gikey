// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "../core.h"
#include <cmath>

struct NativeWindowHit {QString id;int pid=0;QRectF box;double alpha=1;};
// For explicit coordinate clicks, AX may not exist at all. Fail closed against
// the first visible native window at the point, including non-normal overlays.
inline bool coordinateHitMatches(const QJsonObject &expected,const QPointF &point,const QVector<NativeWindowHit> &frontToBack,int ownPid){
    auto id=expected["id"].toString();int pid=expected["pid"].toInt();
    if(id.isEmpty()||pid<=0||expected["locked"].toBool()||expected["popup"].toBool()||!rectFromJson(expected["clientBox"]).contains(point))return false;
    for(auto &hit:frontToBack){
        if(hit.pid==ownPid||!hit.box.contains(point))continue;
        if(!std::isfinite(hit.alpha))return false;
        // Transparency is not evidence of input transparency. Even an alpha-0
        // foreign window may intercept the mouse, so it must remain a blocker.
        return hit.pid==pid&&hit.id==id;
    }
    return false;
}
