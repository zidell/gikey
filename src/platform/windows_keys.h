// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// IME mode pseudo-keys report persistent state on Korean/Japanese layouts.
// A real keydown is tracked separately; this only filters asynchronous state.
inline bool windowsAsyncHeldKey(unsigned vk){return vk!=0x15&&vk!=0x16&&vk!=0x1a;}
// Gikey directions describe content motion, independent of the user's wheel
// preference. Windows 11 applies that preference even to SendInput events.
inline int windowsWheelDelta(int downwardUnits,bool reversed){return reversed?downwardUnits:-downwardUnits;}
