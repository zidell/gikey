// SPDX-License-Identifier: GPL-2.0-or-later
#include "platform/web_input_session.h"
#include <QCoreApplication>
#include <cstdio>
int main(int argc,char **argv){QCoreApplication app(argc,argv);try{
    Config cfg;WebInputSession s(cfg);
    QJsonObject w{{"id","1"},{"pid",42},{"app","com.google.Chrome"},{"box",rectToJson({0,0,900,700})},{"clientBox",rectToJson({0,0,900,700})}};
#ifdef Q_OS_LINUX
    w["app"]="google-chrome";
#endif
    QJsonObject body{{"safe",true},{"focus","body"},{"document","page"},{"viewport",rectToJson({0,100,900,600})},{"scrollPoint",QJsonArray{875,400}}};
    QJsonObject editor{{"safe",false},{"textInput",true},{"focus","editor"}};
    QStringList emitted,replayed;QVector<WebShortcut> chords;QVector<QPair<int,bool>> wheels;
    s.window=[&]{return w;};s.emitKey=[&](QString k){emitted.append(k);};
    s.replay=[&](const QString &text,const QJsonObject &expected){require(sameWindow(w,expected),"Replay crossed windows");replayed.append(text);return true;};
    s.shortcut=[&](const WebShortcut &key,const QJsonObject &expected){require(sameWindow(w,expected),"Shortcut crossed windows");chords.append(key);return true;};
    s.scroll=[&](const QPointF &p,int amount,const QJsonObject &expected,bool pixels){require(p==QPointF(875,400)&&sameWindow(w,expected),"Scroll lost validated target");wheels.append({amount,pixels});return true;};
    auto key=[&](unsigned code,QString letter,bool down,qint64 now,bool modified=false){NativeKey e;e.code=code;e.letter=letter;e.down=down;e.up=!down;e.modified=modified;return s.key(e,now,true,false);};
    require(!key(3,"f",true,0)&&!key(3,"f",false,1),"Inactive mode captured typing");
    auto arm=[&](qint64 now){s.setContext(w,body,now);};
    arm(10);require(key(3,"f",true,20)&&emitted.last()=="f","Body F not captured");require(key(3,"f",false,21),"Owned keyup leaked");
    require(s.execute("f",5,false,false,body,30)&&wheels.isEmpty(),"Tap emitted an initial wheel jump");
    arm(40);for(int t=48;t<=240;t+=8)s.tick(t,true,false);
    int tapPixels=0;for(auto wheel:wheels){require(wheel.second,"Tap used discrete wheel jumps");tapPixels+=wheel.first;}
    require(tapPixels==5*48,"Released tap did not complete configured distance");
    s.tick(500,true,false);require(emitted.size()==1,"Completed tap repeated");
    arm(510);key(3,"f",true,520);require(s.execute("f",5,false,false,body,530),"Held initial F failed");arm(540);
    auto beforeFrames=wheels.size();s.tick(546,true,false);
    require(wheels.size()>beforeFrames&&wheels.last().second&&wheels.last().first>0&&wheels.last().first<100,"Initial held movement was not frame-sized");
    s.tick(710,true,false);beforeFrames=wheels.size();require(emitted.last()=="f"&&s.execute("f",5,false,false,body,720)&&wheels.size()==beforeFrames,"Hold validation emitted a page jump");arm(730);s.tick(738,true,false);
    key(2,"d",true,740);require(s.execute("d",5,false,false,body,750),"Overlapping D validation failed");arm(760);s.tick(768,true,false);
    require(wheels.last().first<0&&wheels.last().second,"Overlapping D did not reverse smoothly");
    key(2,"d",false,950);s.tick(951,true,false);
    require(s.execute("f",5,false,false,body,960),"Releasing D did not revalidate held F");arm(970);s.tick(978,true,false);require(wheels.last().first>0&&wheels.last().second,"Resumed F failed");
    key(3,"f",false,1000);auto stopped=wheels.size();s.tick(1008,true,false);require(wheels.size()==stopped,"Motion continued after long release");s.cancel();
    // A stale body poll must not eat the start of typing in a newly focused editor.
    arm(800);key(3,"f",true,810);key(3,"f",false,811);key(2,"d",true,812);key(2,"d",false,813);key(4,"g",true,814);key(4,"g",false,815);
    require(s.execute("f",5,true,false,editor,820)&&replayed.join("")=="fdg","Editor fallback lost or reordered typing");s.setContext({},{{"stop_hold",true}},830);
    arm(900);key(7,"x",true,910);key(7,"x",false,911);key(14,"e",true,912);key(14,"e",false,913);
    require(s.execute("x",5,false,false,body,920)&&chords.last().key=="w"&&chords.last().command,"X did not send Command-W");arm(930);
    require(emitted.last()=="e"&&s.execute("e",5,false,false,body,940)&&chords.last().key=="tab"&&chords.last().control&&!chords.last().shift,"Queued E was lost after close");arm(950);
    require(!key(13,"w",true,960,true)&&!key(13,"w",false,961,true),"Modified browser shortcut captured");
    arm(1000);key(3,"f",true,1010);key(3,"f",false,1011);w["id"]="other";require(!s.execute("f",5,false,false,body,1020),"Action crossed windows");w["id"]="1";
    arm(1100);require(!key(3,"f",true,1701)&&!key(3,"f",false,1702),"Expired lease captured key");
    arm(1800);key(3,"f",true,1810);s.cancel();require(key(3,"f",false,1820),"Cancel leaked owned release");
    arm(1900);NativeKey hint;hint.code=7;hint.letter="x";hint.down=true;require(!s.key(hint,1910,true,true),"Web mode stole hint letter");hint.down=false;hint.up=true;s.key(hint,1911,true,true);
    arm(2000);key(3,"f",true,2010);key(3,"f",false,2011);require(!s.execute("f",5,false,true,{},2020),"Failed query executed command");
    auto back=macWebShortcut(WebKeyAction::Back),prev=macWebShortcut(WebKeyAction::PrevTab),reopen=macWebShortcut(WebKeyAction::Reopen),reload=macWebShortcut(WebKeyAction::Reload);
    require(back.key=="["&&back.command&&!back.alt,"Back mapped to tab navigation");require(prev.control&&prev.shift&&prev.key=="tab","Previous tab chord incorrect");require(reopen.command&&reopen.shift&&reopen.key=="t","Reopen chord incorrect");require(reload.command&&reload.key=="r","Reload chord incorrect");
    require(supportedWebBrowser(w)&&supportedWebBrowser({{"app","whooing-desktop"}})&&!supportedWebBrowser({{"app","whooing-desktop"},{"menu",true}}),"Embedded document discovery missing or menu admitted");
    // Native hooks can miss releases while disabled or during cancellation.
    QSet<unsigned> physical;s.keyIsDown=[&](unsigned code){return physical.contains(code);};
    physical.insert(4);key(4,"g",true,2100);physical.clear();arm(2110);physical.insert(3);
    require(key(3,"f",true,2120),"Missed unowned keyup blocked a new command");
    require(s.execute("f",5,false,false,body,2130),"Reconciled command was rejected");arm(2140);
    physical.clear();s.tick(2310,true,false);require(s.execute("f",5,false,false,body,2320),"Suppressed held key was mistaken for a released key");
    s.cancel();auto afterRelease=wheels.size();s.tick(2500,true,false);require(wheels.size()==afterRelease,"Hook/window cancellation kept motion alive");
    arm(2510);physical.insert(3);require(key(3,"f",true,2520)&&s.execute("f",5,false,false,body,2530),"New keydown was swallowed by stale ownership");key(3,"f",false,2540);physical.clear();
    s.cancel();emitted.clear();wheels.clear();arm(3000);s.suspend();
    require(key(3,"f",true,3010)&&emitted.last()=="f","Click-to-recheck gap leaked F to a site shortcut");
    require(wheels.isEmpty(),"Suspended context executed without fresh validation");
    require(s.execute("f",5,false,false,body,3020),"Fresh body after AJAX did not resume web mode");arm(3030);s.tick(3046,true,false);require(!wheels.isEmpty(),"Revalidated AJAX body did not scroll");key(3,"f",false,3050);s.cancel();
    arm(3100);s.suspend();key(3,"f",true,3110);key(3,"f",false,3111);auto texts=replayed.size();
    require(s.execute("f",5,true,false,editor,3120)&&replayed.size()==texts+1&&replayed.last()=="f","Clicking an editor failed to replay typing after recheck");s.cancel();
    arm(3200);s.suspend();s.setContext({},{{"suspend",true}},3700);require(!key(3,"f",true,3801),"Repeated suspension extended stale capture authority");key(3,"f",false,3802);
    // Exercise a whole burst, not just a single direction change: callbacks
    // arrive late while many short presses are already owned and queued.
    for(int delay:{16,80,240}){
        Config stressCfg=cfg;stressCfg.steps=5;WebInputSession stress(stressCfg);
        struct Reply {QString key;qint64 due;};QVector<Reply> replies;
        qint64 time=10000;int positive=0,negative=0;
        stress.window=[&]{return w;};
        stress.emitKey=[&](QString k){replies.append({k,time+delay});};
        stress.replay=[](const QString &,const QJsonObject &){return false;};
        stress.scroll=[&](const QPointF &,int amount,const QJsonObject &,bool){if(amount>0)positive+=amount;else negative-=amount;return true;};
        stress.setContext(w,body,time);
        for(;time<=22000;time+=8){
            auto elapsed=time-10000;
            if(elapsed<24*80&&(elapsed%80==0||elapsed%80==32)){
                int tap=elapsed/80;NativeKey e;e.code=tap%2?2:3;e.letter=tap%2?"d":"f";e.down=elapsed%80==0;e.up=!e.down;
                require(stress.key(e,time,true,false),"Alternating burst leaked an owned key");
            }
            if(!replies.isEmpty()&&replies.first().due<=time){
                auto reply=replies.takeFirst();require(stress.execute(reply.key,5,false,false,body,time),"Delayed burst validation rejected");stress.setContext(w,body,time);
            }else if(replies.isEmpty()&&elapsed%200==0)stress.setContext(w,body,time);
            stress.tick(time,true,false);
        }
        require(std::abs(positive-12*5*48)<=1&&std::abs(negative-12*5*48)<=1,"Alternating rapid taps lost or duplicated configured distance");
    }
    // Accessibility latency is longer than the old 250ms motion lease. Every
    // validated frame must remain continuous while replies arrive at 240/400ms.
    for(int delay:{240,400}){
        WebInputSession heldSession(cfg);qint64 time=10000,lastFrame=-1;int maxGap=0,frames=0;
        struct Reply{QString key;qint64 due;};QVector<Reply> replies;
        heldSession.window=[&]{return w;};heldSession.emitKey=[&](QString k){replies.append({k,time+delay});};
        heldSession.scroll=[&](const QPointF &,int amount,const QJsonObject &,bool){
            require(amount>0,"Held scroll changed direction");if(lastFrame>=0)maxGap=std::max(maxGap,int(time-lastFrame));lastFrame=time;++frames;return true;
        };
        heldSession.setContext(w,body,time);NativeKey f;f.code=3;f.letter="f";f.down=true;
        require(heldSession.key(f,time,true,false),"Latency test did not capture physical hold");
        for(;time<=13000;time+=8){
            if(!replies.isEmpty()&&replies.first().due<=time){auto r=replies.takeFirst();
                require(heldSession.execute(r.key,5,false,false,body,time),"Delayed held refresh failed");heldSession.setContext(w,body,time);
            }
            heldSession.tick(time,true,false);
        }
        require(frames>250&&maxGap<=8,"Accessibility round trip introduced gaps in held scrolling");
        f.down=false;f.up=true;heldSession.key(f,time,true,false);auto stopped=frames;
        heldSession.tick(time+8,true,false);require(frames==stopped,"Delayed refresh kept motion after release");
    }
    // Refresh failure does not extend authority or erase the physical hold.
    {
        WebInputSession heldSession(cfg);int frames=0;QString command;
        heldSession.window=[&]{return w;};heldSession.emitKey=[&](QString k){command=k;};
        heldSession.scroll=[&](const QPointF &,int,const QJsonObject &,bool){++frames;return true;};
        heldSession.setContext(w,body,20000);NativeKey f;f.code=3;f.letter="f";f.down=true;heldSession.key(f,20000,true,false);
        require(heldSession.execute("f",5,false,false,body,20008),"Lease test initial approval failed");heldSession.setContext(w,body,20008);
        for(int t=20016;t<=20704;t+=8){if(t%80==0)heldSession.setContext({},{{"refresh_failed",true}},t);heldSession.tick(t,true,false);}
        auto stopped=frames;heldSession.tick(20712,true,false);require(frames==stopped,"Refresh failure renewed expired motion");
        heldSession.setContext(w,body,20720);
        require(heldSession.execute(command,5,false,false,body,20728),"Fresh validation lost held intent after expiry");heldSession.setContext(w,body,20728);heldSession.tick(20736,true,false);
        require(frames>stopped,"Held scroll failed to resume after renewed evidence");
        heldSession.cancel();stopped=frames;heldSession.tick(20744,true,false);require(frames==stopped,"Cancellation retained held motion");
    }
    puts("PASS: Mac web ownership, tap/hold/reversal/release, editor replay, queues, modifiers, leases, hints and window boundaries");return 0;
}catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
