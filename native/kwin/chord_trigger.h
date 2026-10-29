// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <map>

// Control plus the configured companion fires after both are released. Preserve
// native modifier events and reject shortcuts involving any additional key.
struct ChordTrigger {
    int side=0;
    std::map<unsigned,int> held; // 1=Control, 2=companion, 0=other
    bool paired=false,invalid=false;
    void reset(){held.clear();paired=invalid=false;}
    bool key(unsigned code,int controlSide,bool companion,bool down,bool up,bool otherHeld){
        if(down){
            if(held.contains(code))return false;
            if(held.empty()){paired=false;invalid=otherHeld;}
            int kind=controlSide?1:companion?2:0;
            if(!kind||(controlSide&&side&&controlSide!=side))invalid=true;
            for(auto [existing,existingKind]:held)if(kind&&existingKind==kind)invalid=true;
            held[code]=kind;
            bool control=false,companionHeld=false;
            for(auto [existing,existingKind]:held){control|=existingKind==1;companionHeld|=existingKind==2;}
            paired|=control&&companionHeld;
        }
        if(up){
            if(!held.erase(code))return false;
            if(held.empty()){bool fire=paired&&!invalid;reset();return fire;}
        }
        return false;
    }
};
