// SPDX-License-Identifier: GPL-2.0-or-later
#include "web_input_session.h"
#include "logging.h"
WebKeyAction WebInputSession::action(const QString &k) const{return webKeyAction(k,cfg.webUp,cfg.webDown,cfg.webClose,cfg.webBack,cfg.webPrevTab,cfg.webNextTab,cfg.webReopen,cfg.webReload);}
QString WebInputSession::takeText(bool all){return queued.takeText(all,cfg.webUp,cfg.webDown,cfg.webClose,cfg.webBack,cfg.webPrevTab,cfg.webNextTab,cfg.webReopen,cfg.webReload);}
QString WebInputSession::takeCommand(){return queued.takeCommand(cfg.webUp,cfg.webDown,cfg.webClose,cfg.webBack,cfg.webPrevTab,cfg.webNextTab,cfg.webReopen,cfg.webReload);}
QString WebInputSession::takeScrollRun(){return queued.takeScrollRun(cfg.webUp,cfg.webDown,cfg.webClose,cfg.webBack,cfg.webPrevTab,cfg.webNextTab,cfg.webReopen,cfg.webReload);}
bool WebInputSession::plain() const{return webUnmodified(pressed,owned);}
bool WebInputSession::fresh(qint64 now) const{return lease>=0&&now-lease<600&&sameWindow(expected,window());}
void WebInputSession::cancel(){expected={};context={};lease=-1;pending.clear();queued.clear();held.reset();transitioning=false;}
void WebInputSession::begin(const QString &k,qint64 now,bool physical){pending.begin(k,action(k)==WebKeyAction::Up||action(k)==WebKeyAction::Down,physical);pendingAt=now;emitKey(k);}
void WebInputSession::flush(bool all){if(!plain()||!sameWindow(expected,window()))return;auto text=takeText(all);if(!text.isEmpty())replay(text,expected);}
void WebInputSession::setContext(const QJsonObject &w,const QJsonObject &value,qint64 now,bool hints){
    if(value.contains("stop_hold")){
        if(value["replay_text"].toBool()&&plain())flush(true);
        cancel();return;
    }
    if(!pending.key.isEmpty())return;
    if(!cfg.webAuto||hints||!sameWindow(w,window())||!supportedWebBrowser(w)||!webContextSafe(value,rectFromJson(w["clientBox"]))){cancel();return;}
    expected=w;context=value;lease=now;transitioning=false;
    flush(false);
    if(!queued.isEmpty()){
        auto run=takeScrollRun();
        if(!run.isEmpty()){begin(run.left(1),now);for(int i=1;i<run.size();++i)pending.redirectScroll(run.mid(i,1));}
        else begin(takeCommand(),now);
    }
}
bool WebInputSession::key(const NativeKey &e,qint64 now,bool enabled,bool hints){
    if(e.down){pressed.insert(e.code);if(!e.letter.isEmpty())letters[e.code]=e.letter;}
    if(e.up){pressed.remove(e.code);letters.remove(e.code);held.release(e.code,now);}
    if(owned.contains(e.code)){if(e.up)owned.remove(e.code);return true;}
    if(!cfg.webAuto||!enabled||hints){cancel();return false;}
    if(!e.down)return false;
    auto route=webCapture(fresh(now),!pending.key.isEmpty()||transitioning,action(e.letter)!=WebKeyAction::None,
                          !e.modified&&webUnmodified(pressed,owned,e.code),sameWindow(expected,window()));
    if(route==WebCapture::Pass||e.letter.isEmpty()){cancel();return false;}
    owned.insert(e.code);
    bool scrolling=action(e.letter)==WebKeyAction::Up||action(e.letter)==WebKeyAction::Down;
    if(scrolling)held.press(e.code,now);else held.reset();
    if(route==WebCapture::Command)begin(e.letter,now);
    else if(scrolling&&pending.isScroll()&&queued.isEmpty()&&!transitioning)pending.redirectScroll(e.letter);
    else queued.append(e.letter);
    return true;
}
void WebInputSession::tick(qint64 now,bool enabled,bool hints){
    if(!enabled||hints||(!expected.isEmpty()&&!sameWindow(expected,window()))||(!pending.key.isEmpty()&&now-pendingAt>1000)){cancel();return;}
    if(held.due(now)&&pending.key.isEmpty()&&!transitioning&&fresh(now)&&plain()){
        held.repeated(now,180);begin(letters.value(held.code),now,false);
    }
}
bool WebInputSession::execute(const QString &k,int steps,bool text,bool discard,const QJsonObject &v,qint64 now){
    if(k!=pending.key||pending.key.isEmpty()||now-pendingAt>1000||!plain()||!sameWindow(expected,window())||discard
       ||(text?!v["textInput"].toBool():!webContextSafe(v,rectFromJson(expected["clientBox"])))){logEvent("web.command_rejected",{{"key",k},{"pending",pending.key},{"age_ms",now-pendingAt},{"plain",plain()},{"same_window",sameWindow(expected,window())},{"discard",discard},{"text",text}},"debug");cancel();return false;}
    auto chosen=pending.effective(held.code?letters.value(held.code):QString());auto originals=pending.originalText;pending.clear();transitioning=true;
    if(text){held.reset();bool ok=originals.isEmpty()||replay(originals,expected);flush(true);return ok;}
    if(chosen.isEmpty())return true;
    auto a=action(chosen);
    bool ok=false;
    if(a==WebKeyAction::Up||a==WebKeyAction::Down){
        auto p=v["scrollPoint"].toArray();auto direction=a==WebKeyAction::Down?1:-1;
        int amount=originals.isEmpty()?qRound(rectFromJson(v["viewport"]).height()*.5):steps;
        ok=amount>0&&scroll({p[0].toDouble(),p[1].toDouble()},direction*amount,expected,originals.isEmpty());
    }else ok=shortcut(macWebShortcut(a),expected);
    if(ok)flush(false);else cancel();
    return ok;
}
