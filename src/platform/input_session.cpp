// SPDX-License-Identifier: GPL-2.0-or-later
#include "input_session.h"
#include "logging.h"
bool sameWindow(const QJsonObject &a,const QJsonObject &b){
    if(a.isEmpty()||b.isEmpty()||b["locked"].toBool()||b["popup"].toBool())return false;
    for(auto key:{"id","pid","box","clientBox","nativeBox","nativeClientBox"})if(a[key]!=b[key])return false;
    return true;
}
InputSession::InputSession(const Config &cfg):scrollUp(cfg.up),scrollDown(cfg.down){taps.interval=cfg.tapMs;taps.hold=cfg.holdMs;taps.side=cfg.side=="left"?1:cfg.side=="right"?2:0;chordTrigger.side=taps.side;capsChord=cfg.trigger=="ctrl_capslock";useChord=capsChord||cfg.trigger=="ctrl_shift";}
void InputSession::cancel(const QString &reason){bool wasActive=mode!=0;if(wasActive)logEvent("input.cancel",{{"reason",reason},{"previous_mode",mode}});mode=0;expected={};pendingWindow=false;taps.reset();chordTrigger.reset();hintShift.reset();scrollRepeat.reset();if(wasActive&&emitEvent)emitEvent("cancel",reason);}
bool InputSession::valid(){if(mode){auto current=window();if(pendingWindow?(current["pid"]!=expected["pid"]||current["locked"].toBool()):!sameWindow(expected,current))cancel("window-changed");}return mode!=0;}
bool InputSession::bindWindow(const QJsonObject &current){
    if(mode!=1||!pendingWindow)return false;
    if(current["pid"]!=expected["pid"]||current["id"].toString().isEmpty()||current["locked"].toBool()||current["popup"].toBool()){cancel("window-changed");return false;}
    expected=current;pendingWindow=false;return valid();
}
bool InputSession::ready(){if(mode!=1||pendingWindow||!valid())return false;mode=2;return true;}
bool InputSession::actAllowed(){return mode>=2&&valid();}
void InputSession::scrolled(){mode=3;for(auto it=heldLetters.cbegin();it!=heldLetters.cend();++it)if(swallowed.contains(it.key())&&(it.value()==scrollUp||it.value()==scrollDown))scrollRepeat.press(it.key(),keyTime);}
void InputSession::repeatScroll(qint64 now){if(mode==3&&scrollRepeat.due(now)&&valid()){scrollRepeat.repeated(now);emitEvent("key",heldLetters.value(scrollRepeat.code));}}
bool InputSession::key(const NativeKey &e,qint64 now,bool enabled){
    keyTime=now;if(e.down&&!e.letter.isEmpty())heldLetters[e.code]=e.letter;if(e.up){heldLetters.remove(e.code);scrollRepeat.release(e.code,now);}
    if(e.shift&&(mode>=2||swallowed.contains(e.code))){
        bool first=e.down&&hintShift.press(e.code,e.repeat);
        if(e.down)swallowed.insert(e.code);if(e.up){swallowed.remove(e.code);hintShift.release(e.code);}
        if(first&&mode==2&&!e.otherHeld&&enabled&&valid())emitEvent("key","toggle-click");
        if(!hintShift.held()){auto keys=hintShift.take();if(enabled&&mode>=2&&valid())for(auto &key:keys)emitEvent("key",key);}
        return true;
    }
    if(swallowed.contains(e.code)){if(e.up)swallowed.remove(e.code);return true;}
    if(!enabled){cancel("lease");return false;}
    if(mode==1){
        if(e.escape){if(e.down){swallowed.insert(e.code);cancel("escape");}return true;}
        if(e.down)cancel("key-during-query");return false;
    }
    if(mode>=2){
        if(!e.escape&&!e.backspace&&e.letter.isEmpty()){
            if(e.down)cancel("unsupported-key");
            return false;
        }
        if(e.down){swallowed.insert(e.code);if(mode==3&&(e.letter==scrollUp||e.letter==scrollDown))scrollRepeat.press(e.code,now);
            if(e.escape)cancel("escape");
            else if(e.backspace){if(hintShift.held())hintShift.deferred.append("backspace");else emitEvent("key","backspace");}
            else if(!e.letter.isEmpty()){if(hintShift.held())hintShift.deferred.append(e.letter);else emitEvent("key",e.letter);}
            else cancel("unsupported-key");
        }
        return true;
    }
    bool triggered=useChord?chordTrigger.key(e.code,e.controlSide,capsChord?e.capsLock:e.shift,e.down&&!e.repeat,e.up,e.otherHeld):taps.key(e.code,e.down&&!e.repeat,e.up,e.otherHeld,now);
    if((e.code==29||e.code==97)&&(e.down||e.up))logEvent("trigger.modifier",{{"scan",int(e.code)},{"down",e.down},{"up",e.up},{"repeat",e.repeat},{"other_held",e.otherHeld},{"accepted",triggered},{"tap_limit_ms",taps.interval},{"hold_limit_ms",taps.hold}},"debug");
    if(triggered){
        auto current=window();if(current.isEmpty()||current["locked"].toBool()||current["popup"].toBool())return false;
        expected=current;pendingWindow=deferWindow;mode=1;logEvent("trigger.accepted",{{"window",logWindow(current)}});emitEvent("trigger","");
    }
    return false;
}
