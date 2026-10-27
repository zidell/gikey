// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>

// Pure state machine used by the real KWin input filter and timing tests.
struct TapDetector {
    int interval=320, hold=220, side=0; // 0=either, 1=left, 2=right
    unsigned pressed=0, previous=0;
    std::int64_t pressedAt=-1, last=-10000;
    bool chord=false;
    void reset(){pressed=0;previous=0;pressedAt=-1;last=-10000;chord=false;}
    bool key(unsigned code,bool down,bool up,bool otherHeld,std::int64_t t){
        const bool accepted=(code==29 || code==97) && (side==0 || (side==1&&code==29) || (side==2&&code==97));
        if(!accepted){if(down){chord=true;last=-10000;}return false;}
        if(down){
            if(pressed){chord=true;last=-10000;return false;}
            pressed=code;pressedAt=t;chord=otherHeld;
        }else if(up&&pressed==code){
            pressed=0;
            if(!chord&&pressedAt>=0&&t-pressedAt<=hold){
                if(previous==code&&t-last<=interval){reset();return true;}
                last=t;previous=code;
            }else last=-10000;
            pressedAt=-1;
        }
        return false;
    }
};
