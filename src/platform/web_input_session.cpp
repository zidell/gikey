// SPDX-License-Identifier: GPL-2.0-or-later
#include "web_input_session.h"
#include "logging.h"
WebKeyAction WebInputSession::action(const QString &k) const{return webKeyAction(k,cfg.webUp,cfg.webDown,cfg.webClose,cfg.webBack,cfg.webPrevTab,cfg.webNextTab,cfg.webReopen,cfg.webReload);}
QString WebInputSession::takeText(bool all){return queued.takeText(all,cfg.webUp,cfg.webDown,cfg.webClose,cfg.webBack,cfg.webPrevTab,cfg.webNextTab,cfg.webReopen,cfg.webReload);}
QString WebInputSession::takeCommand(){return queued.takeCommand(cfg.webUp,cfg.webDown,cfg.webClose,cfg.webBack,cfg.webPrevTab,cfg.webNextTab,cfg.webReopen,cfg.webReload);}
QString WebInputSession::takeScrollRun(){return queued.takeScrollRun(cfg.webUp,cfg.webDown,cfg.webClose,cfg.webBack,cfg.webPrevTab,cfg.webNextTab,cfg.webReopen,cfg.webReload);}
bool WebInputSession::plain() const{return webUnmodified(pressed,owned);}
bool WebInputSession::fresh(qint64 now) const{return lease>=0&&now-lease<600&&sameWindow(expected,window());}
void WebInputSession::cancel(){expected={};context={};lease=-1;pending.clear();queued.clear();held.reset();motion.reset();motionUntil=0;pixelRemainder=0;motionContext={};letters.clear();transitioning=false;}
void WebInputSession::suspend(){pending.clear();queued.clear();held.reset();motion.reset();motionUntil=0;pixelRemainder=0;transitioning=false;}
void WebInputSession::begin(const QString &k,qint64 now,bool physical){pending.begin(k,action(k)==WebKeyAction::Up||action(k)==WebKeyAction::Down,physical);pendingAt=now;emitKey(k);}
void WebInputSession::flush(bool all){if(!plain()||!sameWindow(expected,window()))return;auto text=takeText(all);if(!text.isEmpty())replay(text,expected);}
void WebInputSession::reconcile(qint64 now,unsigned current){
    if(!keyIsDown)return;
    // Suppressed keydowns need not enter Quartz's delivered-key state table.
    // Keep owned keys until their matching keyup (or hook/window cancellation).
    // Only reconcile unowned keys that could otherwise block a future command.
    for(auto code:QSet<unsigned>(pressed))if(code!=current&&!owned.contains(code)&&!keyIsDown(code)){pressed.remove(code);letters.remove(code);}
}
void WebInputSession::setContext(const QJsonObject &w,const QJsonObject &value,qint64 now,bool hints){
    if(value["refresh_failed"].toBool())return; // Do not renew stale input authority.
    if(value["suspend"].toBool()){suspend();return;}
    if(value.contains("stop_hold")){
        if(value["replay_text"].toBool()&&plain())flush(true);
        cancel();return;
    }
    if(!pending.key.isEmpty())return;
    if(!cfg.webAuto||hints||!sameWindow(w,window())||!supportedWebBrowser(w)||!webContextSafe(value,rectFromJson(w["clientBox"]))){cancel();return;}
    if(motion.code()&&(motionContext["focus"]!=value["focus"]||motionContext["document"]!=value["document"]||motionContext["viewport"]!=value["viewport"]||motionContext["scrollPoint"]!=value["scrollPoint"])){held.reset();motion.reset();motionUntil=0;pixelRemainder=0;}
    if(motion.code()&&motionUntil>0)motionUntil=now+ScrollValidation::leaseMs;
    expected=w;context=value;lease=now;transitioning=false;
    flush(false);
    if(!queued.isEmpty()){
        auto run=takeScrollRun();
        if(!run.isEmpty()){begin(run.left(1),now);for(int i=1;i<run.size();++i)pending.redirectScroll(run.mid(i,1));}
        else begin(takeCommand(),now);
    }
}
bool WebInputSession::key(const NativeKey &e,qint64 now,bool enabled,bool hints){
    reconcile(now,e.code);
    if(e.down&&!e.repeat&&owned.contains(e.code)){owned.remove(e.code);held.release(e.code,now);motion.release(e.code,now);}
    if(e.down){pressed.insert(e.code);if(!e.letter.isEmpty())letters[e.code]=e.letter;}
    if(e.up){pressed.remove(e.code);held.release(e.code,now);motion.release(e.code,now);}
    if(owned.contains(e.code)){if(e.up)owned.remove(e.code);return true;}
    if(!cfg.webAuto||!enabled||hints){cancel();return false;}
    if(!e.down)return false;
    auto route=webCapture(fresh(now),!pending.key.isEmpty()||transitioning,action(e.letter)!=WebKeyAction::None,
                          !e.modified&&webUnmodified(pressed,owned,e.code),sameWindow(expected,window()));
    if(route==WebCapture::Pass||e.letter.isEmpty()){
        if(action(e.letter)!=WebKeyAction::None&&lease>=0)logEvent("web.capture_rejected",{{"armed",fresh(now)},{"modified",e.modified},{"plain",webUnmodified(pressed,owned,e.code)},{"pressed_count",pressed.size()},{"owned_count",owned.size()},{"same_window",sameWindow(expected,window())}},"debug");
        cancel();return false;
    }
    owned.insert(e.code);
    bool scrolling=action(e.letter)==WebKeyAction::Up||action(e.letter)==WebKeyAction::Down;
    if(scrolling){held.press(e.code,now);auto direction=action(e.letter)==WebKeyAction::Down?1:-1;motion.press(e.code,direction,now);}else {held.reset();motion.reset();}
    if(route==WebCapture::Command)begin(e.letter,now);
    else if(scrolling&&pending.isScroll()&&queued.isEmpty()&&!transitioning)pending.redirectScroll(e.letter);
    else queued.append(e.letter);
    return true;
}
void WebInputSession::tick(qint64 now,bool enabled,bool hints){
    reconcile(now);
    if(!enabled||hints||(!expected.isEmpty()&&!sameWindow(expected,window()))||(!pending.key.isEmpty()&&now-pendingAt>1000)){cancel();return;}
    if(!plain()){motion.reset();motionUntil=0;pixelRemainder=0;}
    else if(!fresh(now)){motionUntil=0;pixelRemainder=0;}
    if(motionUntil>now){
        // The shared policy emits wheel units; macOS delivers pixel events.
        // Retain fractional pixels so a tap totals exactly steps * 48 pixels.
        pixelRemainder+=motion.frame(motionSteps,now)*48.0/120.0;
        int pixels=int(std::lround(pixelRemainder));pixelRemainder-=pixels;
        if(pixels){auto p=motionContext["scrollPoint"].toArray();
            if(!scroll({p[0].toDouble(),p[1].toDouble()},pixels,expected,true)){cancel();return;}}
    }
    if(motion.code()&&(held.code?held.due(now):now>=motionCheck&&now>=motionUntil-ScrollValidation::renewMs)&&pending.key.isEmpty()&&!transitioning&&fresh(now)&&plain()){
        held.repeated(now,ScrollValidation::renewMs);motionCheck=now+ScrollValidation::renewMs;begin(letters.value(motion.code()),now,false);
    }
}
bool WebInputSession::execute(const QString &k,int steps,bool text,bool discard,const QJsonObject &v,qint64 now){
    if(k!=pending.key||pending.key.isEmpty()||now-pendingAt>1000||!plain()||!sameWindow(expected,window())||discard
       ||(text?!v["textInput"].toBool():!webContextSafe(v,rectFromJson(expected["clientBox"])))){logEvent("web.command_rejected",{{"key",k},{"pending",pending.key},{"age_ms",now-pendingAt},{"plain",plain()},{"same_window",sameWindow(expected,window())},{"discard",discard},{"text",text}},"debug");cancel();return false;}
    auto chosen=pending.effective(motion.code()?letters.value(motion.code()):QString());auto originals=pending.originalText;pending.clear();transitioning=true;
    if(text){held.reset();motion.reset();bool ok=originals.isEmpty()||replay(originals,expected);flush(true);return ok;}
    if(chosen.isEmpty())return true;
    auto a=action(chosen);
    bool ok=false;
    if(a==WebKeyAction::Up||a==WebKeyAction::Down){
        if(steps>0&&steps<=20){
            if(motionUntil<=now){motion.resume(now);pixelRemainder=0;}
            motionContext=v;motionSteps=steps;motionUntil=now+ScrollValidation::leaseMs;
            held.repeated(now,ScrollValidation::renewMs);motionCheck=now+ScrollValidation::renewMs;ok=true;
        }
    }else ok=shortcut(macWebShortcut(a),expected);
    if(ok)flush(false);else cancel();
    return ok;
}
