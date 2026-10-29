// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
// Frame-sized wheel deltas, independent of accessibility round-trip latency.
// Never accumulate a backlog across a slow/stale validation or direction change.
struct SmoothScroll {
    static constexpr int validationInterval=100,validationLifetime=200;
    int direction=0;
    double height=0,remainder=0;
    std::int64_t last=-1,validated=-1;
    void reset(){direction=0;height=remainder=0;last=validated=-1;}
    void confirm(int sign,double viewportHeight,std::int64_t now){
        if(direction!=sign||last<0||now-validated>validationLifetime){last=now;remainder=0;}
        direction=sign;height=viewportHeight;validated=now;
    }
    int frame(int heldDirection,std::int64_t now){
        if(!heldDirection||heldDirection!=direction){reset();return 0;}
        auto elapsed=std::clamp<std::int64_t>(now-last,0,32);last=now;
        if(validated<0||now-validated>validationLifetime){remainder=0;return 0;}
        remainder+=height*2*double(elapsed)/1000.;
        int pixels=int(std::floor(remainder));remainder-=pixels;return direction*pixels;
    }
};
