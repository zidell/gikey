// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
// IME mode pseudo-keys are toggles, not held physical inputs. Windows can
// report both a persistent asynchronous state and an unmatched keydown for
// them, so exclude them from every source of held-key evidence.
inline bool windowsHeldKeyEligible(unsigned vk){return vk!=0x15&&vk!=0x16&&vk!=0x1a;}
inline bool windowsAsyncHeldKey(unsigned vk){return windowsHeldKeyEligible(vk);}
inline bool windowsModifierKeyBlocks(unsigned vk,bool asyncDown){return windowsAsyncHeldKey(vk)&&asyncDown;}
// Ignored synthetic presses never arm Gikey, but their release can be the only
// release emitted by a remapper after a physical press. Always let releases
// clear the hook's tracked state; GetAsyncKeyState still protects a key that
// is physically held.
inline bool windowsKeyTrackedAfterEvent(bool tracked,bool down,bool up,bool ignored){
    if(up)return false;
    if(down&&!ignored)return true;
    return tracked;
}
inline bool windowsTrackedHeldKeyAfterEvent(unsigned vk,bool tracked,bool down,bool up,bool ignored){
    return windowsHeldKeyEligible(vk)&&windowsKeyTrackedAfterEvent(tracked,down,up,ignored);
}
// KEYEVENTF_UNICODE text arrives as VK_PACKET with a UTF-16 unit in the scan-code
// field. It is text, not a physical key: a space (0x20) would read as the D key
// and its replay as a scan code would turn "C" (0x43) into F9.
inline bool windowsTextPacket(unsigned vk){return vk==0xe7;}
// Deskflow and other remote-input tools use SendInput without a distinct
// marker. Treat those keys as user input; only Gikey's own replay is bypassed.
inline bool windowsShouldHandleKey(bool injected,std::uintptr_t extra,std::uintptr_t ownMarker){return !injected||extra!=ownMarker;}
// Gikey directions describe content motion, independent of the user's wheel
// preference. Windows 11 applies that preference even to SendInput events.
inline int windowsWheelDelta(int downwardUnits,bool reversed){return reversed?downwardUnits:-downwardUnits;}
