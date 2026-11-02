// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "mac_ax.h"

// One wheel event only; no mouse-motion event is synthesized. Posting it to the
// session tap still makes WindowServer move the pointer to its location (Chrome
// ignores the cursor-neutral CGEventPostToPid), so the platform hides the
// pointer and puts it back after the wheel burst.
inline CFRef<CGEventRef> macWebWheelEvent(CGEventSourceRef source,const QPointF &point,int amount,CGScrollEventUnit unit){
    CFRef<CGEventRef> event(CGEventCreateScrollWheelEvent(source,unit,1,-amount));
    if(event){CGEventSetLocation(event.get(),{point.x(),point.y()});CGEventSetFlags(event.get(),0);CGEventSetIntegerValueField(event.get(),kCGEventSourceUserData,0x47495649);}
    return event;
}
