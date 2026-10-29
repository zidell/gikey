// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
// Match the focused AX window, including small dialogs. A tooltip's position in
// the CG stacking order and a window's area do not establish keyboard focus.
inline bool matchesMacWindowFrame(const QRectF &focused,const QRectF &candidate){
    return !focused.isEmpty()&&!candidate.isEmpty()&&
        std::abs(focused.x()-candidate.x())<=2&&std::abs(focused.y()-candidate.y())<=2&&
        std::abs(focused.width()-candidate.width())<=2&&std::abs(focused.height()-candidate.height())<=2;
}
