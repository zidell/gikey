// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <functional>
#include <utility>

// OS-independent pointer visibility while Gikey scrolls. Native adapters only
// supply hide/show. Gikey's first wheel (web D/F or hint scroll) hides the
// pointer; it stays hidden until the user moves it or clicks, Gikey clicks, or
// the adapter shuts down. Wheel input never reveals it: posted wheels produce
// follow-up wheel events, and a zero-delta move is not user movement.
class PointerVisibility {
    std::function<bool()> hide;
    std::function<void()> show;
    bool hidden=false;
public:
    PointerVisibility(std::function<bool()> hideFn,std::function<void()> showFn):hide(std::move(hideFn)),show(std::move(showFn)){}
    bool isHidden() const {return hidden;}
    void scrolled(){if(!hidden)hidden=hide();}
    void moved(double dx,double dy){if(dx!=0||dy!=0)reveal();}
    void clicked(){reveal();}
    void reveal(){if(!hidden)return;hidden=false;show();}
};
