// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <CoreGraphics/CoreGraphics.h>
#include <IOKit/hidsystem/IOLLEvent.h>
#include <QSet>

// Quartz's global key bitmap can retain released ordinary keys indefinitely.
// Use observed key edges for those keys and the current event's device flags
// for modifiers (including modifiers already held when the tap started).
inline bool macOtherKeyHeld(unsigned current,CGEventFlags flags,const QSet<unsigned> &pressed){
    struct Modifier {unsigned code;CGEventFlags mask;};
    constexpr Modifier modifiers[]={{54,NX_DEVICERCMDKEYMASK},{55,NX_DEVICELCMDKEYMASK},
        {56,NX_DEVICELSHIFTKEYMASK},{60,NX_DEVICERSHIFTKEYMASK},
        {58,NX_DEVICELALTKEYMASK},{61,NX_DEVICERALTKEYMASK},
        {59,NX_DEVICELCTLKEYMASK},{62,NX_DEVICERCTLKEYMASK},{63,kCGEventFlagMaskSecondaryFn}};
    for(auto modifier:modifiers)if(modifier.code!=current&&(flags&modifier.mask))return true;
    for(auto code:pressed){
        if(code==current)continue;
        bool modifier=false;for(auto entry:modifiers)if(entry.code==code){modifier=true;break;}
        if(!modifier)return true;
    }
    return false;
}
