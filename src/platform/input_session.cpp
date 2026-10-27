// SPDX-License-Identifier: GPL-2.0-or-later
#include "input_session.h"
bool sameWindow(const QJsonObject &a,const QJsonObject &b){
    if(a.isEmpty()||b.isEmpty()||b["locked"].toBool()||b["popup"].toBool())return false;
    for(auto key:{"id","pid","box","clientBox","nativeBox","nativeClientBox"})if(a[key]!=b[key])return false;
    return true;
}
InputSession::InputSession(const Config &cfg){taps.interval=cfg.tapMs;taps.hold=cfg.holdMs;taps.side=cfg.side=="left"?1:cfg.side=="right"?2:0;}
void InputSession::cancel(const QString &reason){bool wasActive=mode!=0;mode=0;expected={};taps.reset();if(wasActive&&emitEvent)emitEvent("cancel",reason);}
bool InputSession::valid(){if(mode&&!sameWindow(expected,window()))cancel("window-changed");return mode!=0;}
bool InputSession::ready(){if(mode!=1||!valid())return false;mode=2;return true;}
bool InputSession::actAllowed(){return mode>=2&&valid();}
bool InputSession::key(const NativeKey &e,qint64 now,bool enabled){
    if(swallowed.contains(e.code)){if(e.up)swallowed.remove(e.code);return true;}
    if(!enabled){cancel("lease");return false;}
    if(mode==1){
        if(e.escape){if(e.down){swallowed.insert(e.code);cancel("escape");}return true;}
        if(e.down)cancel("key-during-query");return false;
    }
    if(mode>=2){
        if(e.down){swallowed.insert(e.code);
            if(e.escape)cancel("escape");
            else if(e.backspace)emitEvent("key","backspace");
            else if(!e.letter.isEmpty())emitEvent("key",e.letter);
            else cancel("unsupported-key");
        }
        return true;
    }
    if(taps.key(e.code,e.down&&!e.repeat,e.up,e.otherHeld,now)){
        auto current=window();if(current.isEmpty()||current["locked"].toBool()||current["popup"].toBool())return false;
        expected=current;mode=1;emitEvent("trigger","");
    }
    return false;
}
