// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "web_navigation.h"

// Chromium uses AXList for both HTML reading lists and interactive listboxes.
// A listbox option itself is AXStaticText, so inspect its ancestors too.
inline QString macWebListRole(const QString &subrole){
    return subrole=="AXContentList"||subrole=="AXDefinitionList"?"list":"list box";
}
