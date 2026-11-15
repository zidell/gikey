// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "mac_ax.h"

// Quartz leaves a shared VM mapping behind when a private source is destroyed
// (macOS 15.3). A source used for a wheel event also leaves its 16 KiB page
// charged to the process. Keep one source for all synthetic input, rather than
// creating a private state table for every scrolling frame/click/shortcut.
class MacEventSource {
    CFRef<CGEventSourceRef> source;
public:
    CGEventSourceRef get(){
        if(!source)source=CFRef<CGEventSourceRef>(CGEventSourceCreate(kCGEventSourceStatePrivate));
        return source.get();
    }
};
