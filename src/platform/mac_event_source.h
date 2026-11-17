// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "mac_ax.h"

inline constexpr int64_t macSyntheticEventMarker=0x47495649;

// A deferred copy still belongs to its original source. Bind it to our source
// as well as marking the event so reposting cannot restore the original tag.
inline void markMacReplayEvent(CGEventRef event,CGEventSourceRef source){
    CGEventSetSource(event,source);
    CGEventSetIntegerValueField(event,kCGEventSourceUserData,macSyntheticEventMarker);
}

// Quartz leaves a shared VM mapping behind when a private source is destroyed
// (macOS 15.3). A source used for a wheel event also leaves its 16 KiB page
// charged to the process. Keep one source for all synthetic input, rather than
// creating a private state table for every scrolling frame/click/shortcut.
class MacEventSource {
    CFRef<CGEventSourceRef> source;
public:
    CGEventSourceRef get(){
        if(!source){
            source=CFRef<CGEventSourceRef>(CGEventSourceCreate(kCGEventSourceStatePrivate));
            if(source)CGEventSourceSetUserData(source.get(),macSyntheticEventMarker);
        }
        return source.get();
    }
};
