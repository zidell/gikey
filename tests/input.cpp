// SPDX-License-Identifier: GPL-3.0-only
#include "platform/input_session.h"
#include "platform/windows_keys.h"
#include "platform/coordinates.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <cstdio>
int main(int argc,char **argv){QCoreApplication app(argc,argv);try{
    require(!windowsAsyncHeldKey(0x15)&&!windowsAsyncHeldKey(0x16)&&!windowsAsyncHeldKey(0x1a),"IME mode state blocked modifier trigger");
    require(windowsAsyncHeldKey(0xa0)&&windowsAsyncHeldKey(0x41)&&windowsAsyncHeldKey(0x19),"Real held keys were excluded");
    require(windowsModifierKeyBlocks(0xa4,true)&&!windowsModifierKeyBlocks(0xa4,false)&&!windowsModifierKeyBlocks(0x15,true),"Modifier blocker ignored authoritative Windows key state");
    require(!windowsTrackedHeldKeyAfterEvent(0x15,false,true,false,false)&&!windowsTrackedHeldKeyAfterEvent(0x16,false,true,false,false)&&!windowsTrackedHeldKeyAfterEvent(0x1a,false,true,false,false),"IME mode keydown armed tracked state");
    require(windowsTrackedHeldKeyAfterEvent(0x41,false,true,false,false),"Physical keydown was excluded from tracked state");
    require(windowsKeyTrackedAfterEvent(false,true,false,false),"Physical keydown was not tracked");
    require(!windowsKeyTrackedAfterEvent(true,false,true,true),"Injected keyup left a remapped key stuck");
    require(!windowsKeyTrackedAfterEvent(false,true,false,true),"Injected keydown armed tracked state");
    require(windowsKeyTrackedAfterEvent(true,true,false,true),"Injected keydown cleared an existing physical hold");
    require(windowsTextPacket(0xe7)&&!windowsTextPacket(0x44)&&!windowsTextPacket(0x78),"Unicode text was handled as a physical key");
    require(windowsShouldHandleKey(false,0,0x47495649),"Physical Windows key was excluded");
    require(windowsShouldHandleKey(false,0x47495649,0x47495649),"Physical key metadata matched Gikey's marker");
    require(windowsShouldHandleKey(true,0,0x47495649),"Deskflow SendInput key was excluded");
    require(!windowsShouldHandleKey(true,0x47495649,0x47495649),"Gikey replay re-entered its own hook");
    require(windowsWheelDelta(120,false)==-120&&windowsWheelDelta(-120,false)==120,"Standard wheel direction changed");
    require(windowsWheelDelta(120,true)==120&&windowsWheelDelta(-120,true)==-120,"Natural scrolling inverted D/F intent");
    Config cfg;InputSession session(cfg);QVector<QPair<QString,QString>> events;
    QJsonObject w{{"id","window"},{"pid",42},{"box",rectToJson({0,0,500,500})},{"clientBox",rectToJson({0,20,500,480})}};
    session.window=[&]{return w;};session.emitEvent=[&](QString type,QString key){events.append({type,key});};
    auto key=[&](unsigned code,bool down,qint64 time,QString letter="",bool escape=false,bool backspace=false,bool shift=false){NativeKey e;e.code=code;e.down=down;e.up=!down;e.letter=letter;e.escape=escape;e.backspace=backspace;e.shift=shift;return session.key(e,time);};
    key(29,true,0);key(29,false,30);key(29,true,100);key(29,false,130);require(session.state()==1&&events.last().first=="trigger","Double modifier failed");
    require(key(53,true,150,"",true)&&session.state()==0,"Escape during loading not consumed");require(key(53,false,160,"",true),"Escape release leaked");
    key(29,true,200);key(29,false,230);key(29,true,300);key(29,false,330);require(session.ready(),"Ready failed");
    require(key(16,true,350,"q")&&events.last()==qMakePair(QString("key"),QString("q")),"Hint key not delivered");session.cancel();require(key(16,false,360,"q"),"Swallowed release leaked after cancellation");
    key(29,true,400);key(29,false,430);key(29,true,500);key(29,false,530);w["id"]="other";require(!session.ready()&&session.state()==0,"Window switch not rejected");
    key(29,true,600);key(29,false,630);key(29,true,700);key(29,false,730);NativeKey typed;typed.code=30;typed.down=true;typed.letter="a";require(!session.key(typed,740)&&session.state()==0,"Typing during recognition should pass through and cancel");
    session.cancel();NativeKey expired;expired.code=29;expired.down=true;require(!session.key(expired,800,false),"Expired lease consumed key");expired.down=false;expired.up=true;session.key(expired,830,false);expired.down=true;expired.up=false;session.key(expired,900,false);expired.down=false;expired.up=true;session.key(expired,930,false);require(session.state()==0,"Expired lease armed mode");
    QJsonArray displays{QJsonObject{{"native",rectToJson({-1920,0,1920,1080})},{"logical",rectToJson({-1920,0,1920,1080})}},QJsonObject{{"native",rectToJson({0,0,3840,2160})},{"logical",rectToJson({0,0,1920,1080})}}};
    auto scaled=nativeToLogical({400,200,200,100},displays);require(scaled==QRectF(200,100,100,50),"DPI rectangle mapping failed");require(logicalToNative({250,125},displays)==QPointF(500,250),"DPI point mapping failed");require(nativeToLogical({-1800,100,300,50},displays)==QRectF(-1800,100,300,50),"Negative screen mapping failed");
    QJsonObject csd{{"clientBox",rectToJson({274,114,1280,800})},{"box",rectToJson({274,114,1280,800})},{"bufferBox",rectToJson({229,69,1370,890})}};
    auto nativeWindow=csd;nativeWindow["title"]="Browser page";
    QVector<AccessibleWindowEvidence> candidates{{"Other page",{0,0,1280,800},true,false},{"Browser page",{0,0,1280,800},true,false}};
    require(accessibleWindowIndex(candidates,nativeWindow)==1,"Missing ACTIVE lost uniquely identified foreground window");
    candidates.append(candidates[1]);require(accessibleWindowIndex(candidates,nativeWindow)==-2,"Identical windows were selected arbitrarily");
    candidates[2].showing=false;require(accessibleWindowIndex(candidates,nativeWindow)==1,"Hidden window made foreground ambiguous");
    candidates[1].box={0,0,400,300};require(accessibleWindowIndex(candidates,nativeWindow)==-1,"Wrong-size window accepted");
    candidates[0].active=true;require(accessibleWindowIndex(candidates,nativeWindow)==0,"Explicit toolkit ACTIVE selection changed");
    candidates[1].active=true;require(accessibleWindowIndex(candidates,nativeWindow)==-2,"Multiple ACTIVE windows accepted");
    auto webApp=QJsonObject{{"app","chrome-mail.google.com__-Default"},{"title","Inbox - Gmail"},
                           {"clientBox",rectToJson({823,594,1405,1109})}};
    QVector<AccessibleWindowEvidence> chromeWindows{{"Browser page",{0,0,2069,1629},true,true},
                                                   {"Inbox - Gmail - Profile",{0,0,1405,1109},true,false}};
    require(accessibleWindowIndex(chromeWindows,webApp)==1,"Stale Chromium ACTIVE beat the Gmail window");
    chromeWindows[0].box=chromeWindows[1].box;
    require(accessibleWindowIndex(chromeWindows,webApp)==1,"Stale Chromium ACTIVE beat a same-size app window");
    chromeWindows.append(chromeWindows[1]);
    require(accessibleWindowIndex(chromeWindows,webApp)==-2,"Ambiguous Chromium app windows were accepted");
    chromeWindows[2].title="Inbox - Gmail";
    require(accessibleWindowIndex(chromeWindows,webApp)==2,"Exact caption lost to a suffixed title");
    chromeWindows[2].box={0,0,1000,800};
    require(accessibleWindowIndex(chromeWindows,webApp)==1,"Exact caption bypassed geometry validation");
    auto browser=csd;browser["app"]="google-chrome";browser["title"]="Page - Chrome";
    QVector<AccessibleWindowEvidence> profiles{{"Page - Chrome - 개인",{0,0,1370,890},true,false}};
    require(accessibleWindowIndex(profiles,browser)==0,"Chrome profile suffix lost the buffer-sized window");
    profiles.append({"Page - Chrome - Work",{0,0,1370,890},true,false});
    require(accessibleWindowIndex(profiles,browser)==-2,"Two matching Chrome profiles were confused");
    profiles[1].box={0,0,400,300};
    require(accessibleWindowIndex(profiles,browser)==0,"A different-sized profile made selection ambiguous");
    profiles[0].title="Page - Chrome -  ";
    require(accessibleWindowIndex(profiles,browser)==-1,"Blank profile accepted");
    profiles[0].title="Page - Chrome - Work";browser["app"]="other";
    require(accessibleWindowIndex(profiles,browser)==-1,"Profile matching leaked to another app");
    browser["app"]="google-chrome";browser["title"]="Page";
    require(accessibleWindowIndex(profiles,browser)==-1,"Partial page caption accepted");
    browser["title"]="YouTube Music - Chrome";
    QVector<AccessibleWindowEvidence> frames{
        {"YouTube Music - 오디오 재생 - Chrome - 개인",{0,0,1370,890},true,false,true},
        {"Other",{0,0,800,600},true,true,true}};
    require(accessibleWindowIndex(frames,browser)==0,"Localized tab state lost the unique Chrome frame");
    frames[0].title="Unrelated accessible name";
    require(accessibleWindowIndex(frames,browser)==0,"Unique frame depended on the caption");
    frames[1].box=frames[0].box;
    require(accessibleWindowIndex(frames,browser)==-2,"Stale ACTIVE broke a frame size tie");
    frames[0].title="YouTube Music - Chrome - Profile";
    require(accessibleWindowIndex(frames,browser)==0,"Caption did not disambiguate equal frames");
    frames[0].showing=false;frames[1].frame=false;
    require(accessibleWindowIndex(frames,browser)==-1,"Hidden frame or unrelated popup selected by size");
    frames[1].frame=true;frames[1].active=false;browser["app"]="other";
    require(accessibleWindowIndex(frames,browser)==-1,"Frame matching leaked to another app");
    require(accessibleWindowOffset({0,0,1370,890},csd)==QPointF(229,69),"CSD buffer origin mismatch");
    require(QRectF(45,45,1280,800).translated(accessibleWindowOffset({0,0,1370,890},csd))==rectFromJson(csd["clientBox"]),"CSD content offset incorrect");
    require(accessibleWindowOffset({0,0,1280,800},csd)==QPointF(274,114),"Client-sized root mapping changed");
    auto invalidCsd=csd;invalidCsd.remove("bufferBox");
    bool rejectedCsd=false;try{accessibleWindowOffset({0,0,1370,890},invalidCsd);}catch(...){rejectedCsd=true;}
    require(rejectedCsd,"CSD shadow inset guessed without measured buffer");
    invalidCsd["bufferBox"]=rectToJson({-2000,-2000,1370,890});
    rejectedCsd=false;try{accessibleWindowOffset({0,0,1370,890},invalidCsd);}catch(...){rejectedCsd=true;}
    require(rejectedCsd,"Unrelated buffer accepted");
    csd["clientBox"]=rectToJson({-1000,50,1280,800});csd["box"]=csd["clientBox"];csd["bufferBox"]=rectToJson({-1030,30,1370,890});
    require(accessibleWindowOffset({0,0,1370,890},csd)==QPointF(-1030,30),"Asymmetric CSD margins on negative monitor failed");
    require(localDocumentToViewport({0,0,1280,752},{274,162,1280,752}).mapRect(QRectF{100,100,40,20})==QRectF(374,262,40,20),"Local WebView document origin failed");
    bool rejectedLocal=false;try{localDocumentToViewport({0,0,1370,890},{274,162,1280,752});}catch(...){rejectedLocal=true;}
    require(rejectedLocal,"Unmatched embedded viewport accepted");
    auto embedded=embeddedViewportToHost({0,-783,1280,752},{274,162,1280,752});
    require(embedded.mapRect(QRectF(250,56,633,141))==QRectF(524,218,633,141),"WebKit content scroll offset shifted the host origin");
    auto doc=documentToViewport({334,65,2226,1375},{239,47,1590,982},{});
    auto button=doc.mapRect(QRectF{422,309,159,78});require(std::abs(button.x()-301.857)<.01&&std::abs(button.y()-221.286)<.01,"Chromium mixed coordinate mapping failed");
    require(documentToViewport({400,200,1800,2400},{300,150,900,500},doc,true)==doc,"Clipped nested document must retain renderer coordinates");
    require(documentToViewport({0,0,1000,2000},{0,0,1000,500},{},true).isIdentity(),"Nested logical document must not infer scale from overflow");
    auto negative=documentToViewport({-2240,140,1400,700},{-1600,100,1000,500},{});
    require(negative.mapRect(QRectF{-2100,280,140,70})==QRectF(-1500,200,100,50),"Document mapping on negative origins failed");
    require(documentToViewport({10,20,500,300},{10,20,500,300},{}).isIdentity(),"Logical document coordinates were scaled twice");
    bool rejected=false;try{documentToViewport({0,0,1400,900},{0,0,1000,500},{});}catch(...){rejected=true;}require(rejected,"Inconsistent document scale should be rejected");
    key(29,true,1000);key(29,false,1030);key(29,true,1100);key(29,false,1130);require(session.ready(),"Modifier regression setup failed");
    require(!key(125,true,1150)&&session.state()==0,"Meta press must cancel hints and reach window manager");
    require(!key(125,false,1160),"Meta release must reach window manager");
    require(!key(42,true,1200,"",false,false,true)&&!key(42,false,1220,"",false,false,true),"Shift outside hints intercepted");
    require(!key(45,true,1250,"x")&&!key(45,false,1260,"x"),"Ordinary x intercepted");
    key(29,true,1300);key(29,false,1330);key(29,true,1400);key(29,false,1430);require(session.ready(),"Shift setup failed");
    auto count=events.size();require(key(42,true,1450,"",false,false,true)&&events.size()==count+1&&events.last()==qMakePair(QString("key"),QString("toggle-click")),"Shift keydown did not toggle immediately");
    NativeKey shiftRepeat;shiftRepeat.code=42;shiftRepeat.down=true;shiftRepeat.repeat=true;shiftRepeat.shift=true;session.key(shiftRepeat,1460);require(events.size()==count+1,"Held Shift toggled again");
    require(key(42,false,1480,"",false,false,true)&&events.size()==count+1,"Shift release toggled again");
    count=events.size();key(54,true,1500,"",false,false,true);require(events.size()==count+1,"Right Shift keydown did not toggle");key(54,false,1800,"",false,false,true);require(events.size()==count+1,"Long Shift toggled twice");
    key(42,true,1850,"",false,false,true);count=events.size();require(key(16,true,1860,"q")&&session.state()==2&&events.size()==count,"Shift-held hint was not deferred");key(16,false,1865,"q");
    require(key(42,false,1870,"",false,false,true)&&events.size()==count+1&&events.last()==qMakePair(QString("key"),QString("q")),"Deferred hint did not resume on Shift release");session.cancel();
    key(29,true,2000);key(29,false,2030);key(29,true,2100);key(29,false,2130);require(session.ready(),"x hint setup failed");
    require(key(45,true,2150,"x")&&session.state()==2&&events.last()==qMakePair(QString("key"),QString("x")),"x was not delivered as a hint letter");key(45,false,2160,"x");session.cancel();
    Config chordCfg;chordCfg.trigger="ctrl_shift";InputSession chord(chordCfg);int triggered=0;
    chord.window=[&]{return w;};chord.emitEvent=[&](QString type,QString){if(type=="trigger")++triggered;};
    auto modifier=[&](unsigned code,int controlSide,bool shift,bool down,qint64 time,bool other=false){NativeKey e;e.code=code;e.controlSide=controlSide;e.shift=shift;e.down=down;e.up=!down;e.otherHeld=other;return chord.key(e,time);};
    require(!modifier(29,1,false,true,2000)&&!modifier(42,0,true,true,2010,true),"Chord consumed modifier press");
    modifier(29,1,false,false,2020,true);require(triggered==0,"Chord fired before both releases");modifier(42,0,true,false,2030);require(triggered==1&&chord.state()==1,"Chord release did not trigger");
    chord.cancel();modifier(54,0,true,true,2100);modifier(97,2,false,true,2110,true);modifier(54,0,true,false,2120,true);modifier(97,2,false,false,2130);require(triggered==2,"Shift-first/right Ctrl chord failed");
    chord.cancel();modifier(29,1,false,true,2200);modifier(42,0,true,true,2210,true);modifier(30,0,false,true,2220,true);modifier(30,0,false,false,2230,true);modifier(29,1,false,false,2240,true);modifier(42,0,true,false,2250);require(triggered==2,"Ctrl+Shift+letter shortcut triggered hints");
    modifier(29,1,false,true,2300);modifier(29,1,false,false,2310);modifier(29,1,false,true,2320);modifier(29,1,false,false,2330);require(triggered==2,"Double Ctrl remained active in chord mode");
    // macOS Command has normalized code 29 but is not physical Control.
    modifier(29,0,false,true,2400);modifier(4152,0,true,true,2410,true);modifier(29,0,false,false,2420,true);modifier(4152,0,true,false,2430);require(triggered==2,"Command+Shift was mistaken for Control+Shift");
    modifier(4155,1,false,true,2500);modifier(4152,0,true,true,2510,true);modifier(4152,0,true,false,2520,true);modifier(4155,1,false,false,2530);require(triggered==3,"Native Mac Control codes did not trigger chord");chord.cancel();
    modifier(29,1,false,true,2600);modifier(42,0,true,true,2610,true);chord.cancel();modifier(29,1,false,false,2620,true);modifier(42,0,true,false,2630);require(triggered==3,"Cancelled chord fired on release");
    ChordTrigger left;left.side=1;left.key(97,2,false,true,false,false);left.key(42,0,true,true,false,true);left.key(97,2,false,false,true,true);require(!left.key(42,0,true,false,true,false),"Wrong Control side triggered");
    Config capsCfg;capsCfg.trigger="ctrl_capslock";InputSession capsSession(capsCfg);int capsTriggers=0;
    capsSession.window=[&]{return w;};capsSession.emitEvent=[&](QString type,QString){if(type=="trigger")++capsTriggers;};
    auto capsKey=[&](unsigned code,int controlSide,bool caps,bool shift,bool down,qint64 time,bool other=false){NativeKey e;e.code=code;e.controlSide=controlSide;e.capsLock=caps;e.shift=shift;e.down=down;e.up=!down;e.otherHeld=other;require(!capsSession.key(e,time),"Caps trigger consumed native lock/modifier event");};
    capsKey(58,0,true,false,true,3000);capsKey(29,1,false,false,true,3010,true);capsKey(58,0,true,false,false,3020,true);
    require(capsTriggers==0,"Caps+Ctrl triggered before both keys were released");capsKey(29,1,false,false,false,3030);require(capsTriggers==1,"Caps-first chord failed");capsSession.cancel();
    capsKey(97,2,false,false,true,3100);capsKey(58,0,true,false,true,3110,true);capsKey(97,2,false,false,false,3120,true);capsKey(58,0,true,false,false,3130);require(capsTriggers==2,"Control-first/right-side Caps chord failed");capsSession.cancel();
    capsKey(58,0,true,false,true,3200);capsKey(58,0,true,false,false,3210);capsKey(29,1,false,false,true,3220);capsKey(29,1,false,false,false,3230);require(capsTriggers==2,"Lock state was mistaken for a physically held Caps key");
    capsKey(29,1,false,false,true,3300);capsKey(42,0,false,true,true,3310,true);capsKey(42,0,false,true,false,3320,true);capsKey(29,1,false,false,false,3330);require(capsTriggers==2,"Shift still triggered Caps-only mode");
    capsKey(29,1,false,false,true,3400);capsKey(58,0,true,false,true,3410,true);capsKey(30,0,false,false,true,3420,true);capsKey(30,0,false,false,false,3430,true);capsKey(29,1,false,false,false,3440,true);capsKey(58,0,true,false,false,3450);require(capsTriggers==2,"Extra key in Caps+Ctrl chord triggered hints");
    capsKey(4153,0,true,false,true,3500);capsKey(4155,1,false,false,true,3510,true);capsKey(4155,1,false,false,false,3520,true);capsKey(4153,0,true,false,false,3530);require(capsTriggers==3,"Physical macOS Caps code failed");capsSession.cancel();
    // macOS hooks queue the trigger with PID only; focus is resolved afterwards.
    session.deferWindow=true;w=QJsonObject{{"pid",42}};
    key(29,true,3000);key(29,false,3030);key(29,true,3100);key(29,false,3130);
    require(session.awaitingWindow()&&session.valid()&&!session.ready(),"Unresolved trigger became actionable");
    w=QJsonObject{{"id","focused-dialog"},{"pid",42},{"box",rectToJson({40,50,180,90})},{"clientBox",rectToJson({40,50,180,90})}};
    require(session.bindWindow(w)&&session.ready(),"Queued focus resolution failed");session.cancel();
    key(29,true,3200);key(29,false,3230);key(29,true,3300);key(29,false,3330);w["pid"]=43;
    require(!session.bindWindow(w)&&session.state()==0,"Deferred trigger crossed an application switch");
    puts("PASS: native session, Escape/loading, releases, modifier passthrough, window changes, mixed DPI and negative origins");return 0;
}catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
