// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
// IME mode pseudo-keys report persistent state on Korean/Japanese layouts.
// A real keydown is tracked separately; this only filters asynchronous state.
inline bool windowsAsyncHeldKey(unsigned vk){return vk!=0x15&&vk!=0x16&&vk!=0x1a;}
// Ignored synthetic presses never arm Gikey, but their release can be the only
// release emitted by a remapper after a physical press. Always let releases
// clear the hook's tracked state; GetAsyncKeyState still protects a key that
// is physically held.
inline bool windowsKeyTrackedAfterEvent(bool tracked,bool down,bool up,bool ignored){
    if(up)return false;
    if(down&&!ignored)return true;
    return tracked;
}
// Deskflow and other remote-input tools use SendInput without a distinct
// marker. Treat those keys as user input; only Gikey's own replay is bypassed.
inline bool windowsShouldHandleKey(bool injected,std::uintptr_t extra,std::uintptr_t ownMarker){return !injected||extra!=ownMarker;}
// Gikey directions describe content motion, independent of the user's wheel
// preference. Windows 11 applies that preference even to SendInput events.
inline int windowsWheelDelta(int downwardUnits,bool reversed){return reversed?downwardUnits:-downwardUnits;}
