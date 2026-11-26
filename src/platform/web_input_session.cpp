// SPDX-License-Identifier: GPL-2.0-or-later
#include "web_input_session.h"
#include <algorithm>
WebKeyAction WebInputSession::action(const QString &k) const{return webKeyAction(k,cfg.webUp,cfg.webDown,cfg.webClose,cfg.webBack,cfg.webPrevTab,cfg.webNextTab,cfg.webReopen,cfg.webReload);}
bool WebInputSession::sameInputWindow(const QJsonObject &a,const QJsonObject &b) const{
    return !a.isEmpty()&&!b.isEmpty()&&!b["locked"].toBool()&&!b["popup"].toBool()&&a["pid"]==b["pid"]&&
        (a["id"].toString().isEmpty()?a["app"]==b["app"]:a["id"]==b["id"]);
}
bool WebInputSession::bindWindow(const QJsonObject &current){
    if(!awaitingWindow())return false;
    const auto box=current["clientBox"].toArray();
    const auto client=box.size()==4?QRectF(box[0].toDouble(),box[1].toDouble(),box[2].toDouble(),box[3].toDouble()):QRectF();
    if(!sameInputWindow(expected,current)||current["id"].toString().isEmpty()||client.isEmpty()){
        // No exact window was established: never replay into an arbitrary window.
        expected={};cancel();return false;
    }
    expected=current;return true;
}
bool WebInputSession::buffered(quint64 id) const{return std::any_of(presses.begin(),presses.end(),[&](const Press &p){return p.id==id;});}
void WebInputSession::retain(const NativeKey &e,quint64 id){
    if(e.retain)records.append({id,e.retain()});
    else if(e.down&&!e.letter.isEmpty()&&replay){auto text=e.letter;auto target=expected;records.append({id,[this,text,target]{return replay(text,target);}});}
    if(records.size()>512)cancel();
}
void WebInputSession::resetMotion(){held.reset();motion.reset();lease=-1;motionUntil=0;motionCheck=0;pixelRemainder=0;motionContext={};motionPending=false;}
bool WebInputSession::replayPresses(const QSet<quint64> &ids){
    QVector<Record> deliver;
    for(auto it=records.begin();it!=records.end();)if(ids.contains(it->press)){deliver.append(std::move(*it));it=records.erase(it);}else ++it;
    const auto target=expected;
    bool ok=!target["id"].toString().isEmpty()&&window&&sameInputWindow(target,window());
    if(ok){
        forwardExpected=target;
        for(auto it=active.cbegin();it!=active.cend();++it)if(ids.contains(it.value())&&owned.contains(it.key())&&pressed.contains(it.key())){forwarded.insert(it.key());owned.remove(it.key());commands.remove(it.key());}
        for(auto &r:deliver){if(!sameInputWindow(target,window())||!r.replay||!r.replay()){ok=false;break;}}
    }
    return ok;
}
void WebInputSession::cancel(){
    QSet<quint64> ids;for(auto &p:presses)ids.insert(p.id);
    if(!ids.isEmpty())replayPresses(ids);
    presses.clear();records.clear();pendingKey.clear();pendingPress=0;expected={};resetMotion();
}
void WebInputSession::consume(quint64 id){
    presses.erase(std::remove_if(presses.begin(),presses.end(),[&](const Press &p){return p.id==id;}),presses.end());
    records.erase(std::remove_if(records.begin(),records.end(),[&](const Record &r){return r.press==id;}),records.end());
}
void WebInputSession::drain(qint64 now){
    if(!pendingKey.isEmpty())return;
    while(!presses.isEmpty()){
        auto p=presses.first();
        if(p.command){pendingKey=p.key;pendingPress=p.id;pendingAt=now;emitKey(p.key);return;}
        QSet<quint64> normal;
        for(auto &next:presses){if(next.command)break;normal.insert(next.id);}
        const auto delivered=replayPresses(normal);for(auto id:normal)consume(id);
        if(!delivered){cancel();return;}
    }
}
void WebInputSession::reconcile(unsigned current){
    if(!keyIsDown)return;
    for(auto code:QSet<unsigned>(pressed))if(code!=current&&!owned.contains(code)&&!forwarded.contains(code)&&!keyIsDown(code)){pressed.remove(code);letters.remove(code);}
}
bool WebInputSession::key(const NativeKey &e,qint64 now,bool enabled,bool hints){
    // macOS's physical Caps observer is not a suppressible Quartz event.
    // Flush pending input before letting the hint trigger observe that edge.
    if(e.capsLock&&!e.retain){cancel();return false;}
    reconcile(e.code);
    if(e.down){pressed.insert(e.code);if(!e.letter.isEmpty())letters[e.code]=e.letter;}
    if(e.up){pressed.remove(e.code);held.release(e.code,now);motion.release(e.code,now);}
    if(e.down&&!e.repeat&&forwarded.contains(e.code)){
        // A missing release after replay must not leave a client-side key down
        // while a new command consumes its eventual release.
        forwarded.remove(e.code);active.remove(e.code);cancel();return false;
    }
    if(e.down&&!e.repeat){
        if(owned.remove(e.code)){held.release(e.code,now);motion.release(e.code,now);}
        forwarded.remove(e.code);commands.remove(e.code);
    }
    if(forwarded.contains(e.code)){
        if(window&&sameInputWindow(forwardExpected,window())&&e.retain){auto deliver=e.retain();if(deliver)deliver();}
        if(e.up){forwarded.remove(e.code);active.remove(e.code);}return true;
    }
    if(owned.contains(e.code)){
        auto id=active.value(e.code);if(buffered(id))retain(e,id);
        if(e.up){owned.remove(e.code);commands.remove(e.code);active.remove(e.code);}return true;
    }
    if(!cfg.webAuto||!enabled||hints){cancel();return false;}
    auto current=window();
    if(!expected.isEmpty()&&!sameInputWindow(expected,current))cancel();
    bool command=e.down&&!e.repeat&&!e.modified&&webUnmodified(pressed,commands,e.code)&&action(e.letter)!=WebKeyAction::None&&supportedWebBrowser(current);
    if(pendingKey.isEmpty()&&presses.isEmpty()&&!command){if(e.down)cancel();return false;}
    // During a query, defer all native keys, including punctuation/modifiers.
    if(expected.isEmpty()||(pendingKey.isEmpty()&&presses.isEmpty()&&command)){
        expected=current;
        if(deferWindow){
            // A cached visible window may no longer own keyboard focus, even
            // within the same app. Resolve every new physical command outside
            // the hook before it can use the previous window's motion lease.
            expected={{"pid",current["pid"]},{"app",current["app"]}};
            motionUntil=0;pixelRemainder=0;
        }
    }
    quint64 id=active.value(e.code);
    if(e.down&&!e.repeat){
        id=++sequence;active[e.code]=id;owned.insert(e.code);presses.append({id,e.code,e.letter,command});
        if(command){commands.insert(e.code);if(webScrollKey(e.letter,cfg.webUp,cfg.webDown,cfg.webClose,cfg.webBack,cfg.webPrevTab,cfg.webNextTab,cfg.webReopen,cfg.webReload)){
            // A new physical press must be validated before it can scroll;
            // the previous press's lease would otherwise scroll on a focus
            // that has since moved into a text input. The lease itself and
            // both sub-pixel carries stay intact so a released press still
            // delivers exactly its configured unit once validated.
            motionPending=true;
            held.press(e.code,now);motion.press(e.code,action(e.letter)==WebKeyAction::Down?1:-1,now);
        }else resetMotion();}
    }
    retain(e,id);
    if(e.up){owned.remove(e.code);commands.remove(e.code);active.remove(e.code);}
    drain(now);return true;
}
void WebInputSession::tick(qint64 now,bool enabled,bool hints){
    if(expected.isEmpty()||(pendingKey.isEmpty()&&presses.isEmpty()&&!motion.code()))return;
    reconcile();
    if(!enabled||hints||!sameInputWindow(expected,window())||(!pendingKey.isEmpty()&&now-pendingAt>1000)){cancel();return;}
    bool plain=webUnmodified(pressed,commands);
    if(!plain){motionUntil=0;pixelRemainder=0;}
    if(!motionPending&&motionUntil>now&&lease>=0&&now-lease<ScrollValidation::leaseMs){
        pixelRemainder+=motion.frame(motionSteps,now)*48.0/120.0;
        int pixels=int(std::lround(pixelRemainder));pixelRemainder-=pixels;
        if(pixels){auto p=motionContext["scrollPoint"].toArray();if(!scroll({p[0].toDouble(),p[1].toDouble()},pixels,expected,true)){cancel();return;}}
    }
    if(motion.code()&&pendingKey.isEmpty()&&plain&&(held.code?held.due(now):now>=motionCheck&&now>=motionUntil-ScrollValidation::renewMs)){
        pendingKey=letters.value(motion.code());pendingPress=0;pendingAt=now;
        held.repeated(now,ScrollValidation::renewMs);motionCheck=now+ScrollValidation::renewMs;emitKey(pendingKey);
    }
}
bool WebInputSession::execute(const QString &k,int steps,bool text,bool discard,const QJsonObject &v,qint64 now){
    if(k!=pendingKey||pendingKey.isEmpty())return false;
    const auto box=expected["clientBox"].toArray();
    const auto client=box.size()==4?QRectF(box[0].toDouble(),box[1].toDouble(),box[2].toDouble(),box[3].toDouble()):QRectF();
    if(awaitingWindow()||now-pendingAt>1000||!sameWindow(expected,window())||!webUnmodified(pressed,commands)||text||discard||!webContextSafe(v,client)){cancel();return false;}
    const auto id=pendingPress;
    auto a=action(k);bool ok=true;
    if(a==WebKeyAction::Up||a==WebKeyAction::Down){
        if(steps<1||steps>20){cancel();return false;}
        if(motion.code()){
            motionPending=false;
            if(motionUntil<=now){motion.resume(now);pixelRemainder=0;}
            motionContext=v;motionSteps=steps;lease=now;motionUntil=now+ScrollValidation::leaseMs;
            held.repeated(now,ScrollValidation::renewMs);motionCheck=now+ScrollValidation::renewMs;
        }
    }else {resetMotion();ok=shortcut(macWebShortcut(a),expected);}
    if(!ok){cancel();return false;}
    if(id)consume(id);pendingKey.clear();pendingPress=0;
    drain(now);return true;
}
