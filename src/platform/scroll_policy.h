// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

// Renew before a normal accessibility round trip can consume the remaining
// lease. The 600ms bound matches web key capture; failures never extend it.
struct ScrollValidation {
    static constexpr int renewMs=64,leaseMs=600;
};

// OS-independent tap/hold policy. Native adapters only deliver wheel units.
// Start moving on press; a short release completes exactly one configured unit,
// subtracting motion already delivered. A long release stops immediately.
class ScrollPolicy {
    struct Press {unsigned code;int direction;std::int64_t start;int sent=0;bool released=false;};
    std::vector<Press> presses;
    std::int64_t last=0;
    double remainder=0;
    int index() const {
        for(int i=int(presses.size())-1;i>=0;--i)if(!presses[i].released)return i;
        return presses.empty()?-1:0;
    }
public:
    static constexpr int tapMs=180;
    void reset(){presses.clear();last=0;remainder=0;}
    unsigned code() const {auto i=index();return i<0?0:presses[i].code;}
    bool held() const {auto i=index();return i>=0&&!presses[i].released;}
    void press(unsigned code,int direction,std::int64_t now){
        for(auto &p:presses)if(p.code==code&&!p.released)return;
        presses.push_back({code,direction,now});last=now;remainder=0;
    }
    void release(unsigned code,std::int64_t now){
        for(auto it=presses.begin();it!=presses.end();){
            if(it->code!=code||it->released){++it;continue;}
            if(now-it->start>=tapMs)it=presses.erase(it);
            else {it->released=true;++it;}
        }
        last=now;remainder=0;
    }
    void resume(std::int64_t now){last=now;remainder=0;}
    int frame(int steps,std::int64_t now){
        auto elapsed=std::clamp<std::int64_t>(now-last,0,32);last=now;
        auto i=index();if(i<0)return 0;
        auto &p=presses[i];
        double units=steps*120.0*elapsed/tapMs+remainder;
        int amount=int(std::lround(units));remainder=units-amount;
        if(p.released)amount=std::min(amount,std::max(0,steps*120-p.sent));
        p.sent+=amount;int result=p.direction*amount;
        if(p.released&&p.sent>=steps*120){presses.erase(presses.begin()+i);remainder=0;}
        return result;
    }
};
