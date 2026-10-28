// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>
struct HeldScroll {
    unsigned code=0;
    std::int64_t next=0;
    std::vector<unsigned> held;
    void reset(){code=0;next=0;held.clear();}
    void press(unsigned key,std::int64_t now){
        if(std::find(held.begin(),held.end(),key)!=held.end())return;
        bool switching=code!=0;held.push_back(key);code=key;next=now+(switching?45:180);
    }
    void release(unsigned key,std::int64_t now=0){
        held.erase(std::remove(held.begin(),held.end(),key),held.end());
        if(code==key){if(held.empty())reset();else {code=held.back();next=now;}}
    }
    bool due(std::int64_t now) const{return code&&now>=next;}
    void repeated(std::int64_t now,std::int64_t interval=45){next=now+interval;}
};
