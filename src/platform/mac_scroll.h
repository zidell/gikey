// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "mac_ax.h"

// One wheel event only. Setting its dispatch location does not synthesize a
// mouse-motion event or warp the user's pointer to the scrolling hit point.
inline CFRef<CGEventRef> macWebWheelEvent(CGEventSourceRef source,const QPointF &point,int amount,CGScrollEventUnit unit){
    CFRef<CGEventRef> event(CGEventCreateScrollWheelEvent(source,unit,1,-amount));
    if(event){CGEventSetLocation(event.get(),{point.x(),point.y()});CGEventSetFlags(event.get(),0);CGEventSetIntegerValueField(event.get(),kCGEventSourceUserData,0x47495649);}
    return event;
}
