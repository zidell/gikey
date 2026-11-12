// SPDX-License-Identifier: GPL-2.0-or-later
#include "core.h"
#include "platform/web_navigation.h"
#include "platform/web_hints.h"
#include "platform/web_focus.h"
#include <QCoreApplication>
#include <cstdio>
#include "../native/kwin/held_scroll.h"
#include "../src/platform/scroll_policy.h"
#include "../src/platform/pointer_visibility.h"
#include "../native/kwin/smooth_scroll.h"
int main(int argc,char **argv){QCoreApplication app(argc,argv);try{
    require(webDocumentVisible(true,false,true)&&webDocumentVisible(true,true,false),"Scrolled document visibility rejected");
    require(!webDocumentVisible(false,true,true)&&!webDocumentVisible(true,false,false),"Hidden or unmeasured document admitted");
    auto scrollPoints=webScrollPoints({274,162,1274,752});
    require(scrollPoints.size()==3&&scrollPoints[0]==QPointF(911,538)&&scrollPoints[1]==QPointF(1524,538)&&scrollPoints[2]==QPointF(298,538),"Main document scroll point must precede sidebars");
    require(implicitWebBodyFocus(0,1,true),"Verified default document body rejected");
    require(!implicitWebBodyFocus(1,1,true)&&!implicitWebBodyFocus(0,2,true)&&!implicitWebBodyFocus(0,0,true)&&!implicitWebBodyFocus(0,1,false),"Unverified or competing body focus accepted");
    require(focusedWebLeaf({"scroll","document","entry"},{{"window"},{"scroll","window"},{"document","scroll","window"}})==2,"WebKit ancestor focus hid editor focus");
    require(focusedWebLeaf({"document","scroll"},{{"scroll","window"},{"window"}})==0,"Body focus root was not selected");
    require(focusedWebLeaf({"left","right"},{{"document","window"},{"document","window"}})==-1,"Unrelated focused controls accepted");
    require(focusedWebLeaf({"entry","entry"},{{"document"},{"document"}})==0,"Duplicate focus was treated as ambiguity");
    require(focusedWebLeaf({"entry"},{{"document","window"}})==0,"Single editor focus rejected");
    require(focusedWebLeaf({},{} )==-1&&focusedWebLeaf({""},{{}})==-1&&focusedWebLeaf({"entry"},{})==-1,"Missing focus evidence accepted");

    for(auto action:{"click","press","jump","check","select"})require(webClickAction(action),"Explicit default click action omitted");
    for(auto action:{"doDefault","showContextMenu","scrollDown","focus",""})require(!webClickAction(action),"Generic/scroll action treated as a click");
    require(webLayoutRole("section")&&webLayoutRole("grouping")&&!webLayoutRole("document web")&&!webLayoutRole("scroll pane"),"Layout wrappers confused with viewport boundaries");
    AccessibilityCapabilities control;control.enabled=control.visible=true;
    require(webHintCandidate("link",control)&&!webHintCandidate("grouping",control),"Native link/custom layout distinction lost");
    control.invokable=true;require(webHintCandidate("grouping",control),"Explicit custom click capability omitted");
    control.visible=false;require(!webHintCandidate("link",control),"Hidden native link became a hint");
    control.visible=true;control.enabled=false;require(!webHintCandidate("grouping",control),"Disabled custom action became a hint");
    for(int capability=0;capability<4;++capability){
        AccessibilityCapabilities custom;custom.enabled=custom.visible=true;
        custom.invokable=capability==0;custom.selectable=capability==1;custom.editable=capability==2;custom.adjustable=capability==3;
        require(webHintCandidate("container",custom),"Normalized native interaction capability was ignored");
    }
    AccessibilityCapabilities focusOnly;focusOnly.enabled=focusOnly.visible=focusOnly.focusable=true;
    require(!webHintCandidate("container",focusOnly),"Focusable layout without an interaction became a hint");
    require(webHintTraverse(true,true,false),"Offscreen layout pruned its visible descendants");
    require(!webHintTraverse(false,true,false),"Offscreen target or viewport passed visibility checks");
    require(!webHintTraverse(true,false,false)&&!webHintTraverse(true,false,true),"Explicitly hidden layout became traversable");
    auto scrolledBody=webHintGeometry({0,-2000,500,500},{0,0,500,500},true);
    require(scrolledBody.descend&&webHintGeometry({300,20,20,30},scrolledBody.children,false).target==QRectF(300,20,20,30),"Visible pagination link was clipped by offscreen body");
    auto parent=QRectF(0,0,500,500),wrapper=QRectF(10,10,20,20),outside=QRectF(100,100,60,30);
    auto layout=webHintGeometry(wrapper,parent,true);
    require(webHintGeometry(outside,layout.children,false).target==outside,"Positioned child was clipped by its layout parent");
    auto viewport=webHintGeometry(wrapper,parent,false,true);
    require(webHintGeometry(wrapper,parent,true,true).children==viewport.children,"Layout evidence overrode a confirmed viewport boundary");
    require(!webHintGeometry(outside,viewport.children,false).descend,"Positioned child escaped an actual scroll viewport");
    require(webHintGeometry({},parent,true).children==parent&&!webHintGeometry({},parent,false,true).descend,"Empty layout and empty document used the same clipping policy");
    // IDs: document=1, target=2, target text=3, sibling occluder=4,
    // containing group=5, unrelated external node=6.
    auto valid=[](int node){return node!=0;};auto equal=[](int a,int b){return a==b;};
    auto ancestor=[](int node){switch(node){case 2:return 5;case 3:return 2;case 4:case 5:return 1;default:return 0;}};
    auto budget=[]{};
    require(webHintHit(2,2,1,valid,equal,ancestor,budget)&&webHintHit(2,3,1,valid,equal,ancestor,budget),"Target/descendant hit rejected");
    {int pruned=0;
        // Google's AI overview nests past depth 40 from the window; that alone must not abort collection.
        require(accessibilityChildBudget(45,3,pruned)==3&&pruned==0,"Moderately deep web subtree pruned");
        require(accessibilityChildBudget(accessibilityMaxDepth,3,pruned)==0&&pruned==1,"Over-deep subtree not pruned");
        require(accessibilityChildBudget(accessibilityMaxDepth,0,pruned)==0&&pruned==1,"Leaf counted as pruned");
        require(accessibilityChildBudget(2,4000,pruned)==accessibilityMaxChildren&&pruned==2,"Oversized child list not clamped");}
    require(webHintHit(2,5,1,valid,equal,ancestor,budget)&&webHintHit(2,1,1,valid,equal,ancestor,budget),"Containing provider hit rejected");
    require(!webHintHit(2,4,1,valid,equal,ancestor,budget)&&!webHintHit(2,6,1,valid,equal,ancestor,budget)&&!webHintHit(2,0,1,valid,equal,ancestor,budget),"Sibling, unrelated or missing hit authorized a click");
    int checks=0;require(!webHintHit(2,4,1,valid,equal,[](int n){return n;},[&]{++checks;})&&checks<=2*accessibilityMaxDepth,"Cyclic provider ancestry did not terminate");
    for(auto id:{"google-chrome","chrome-videostew.com__-Default","com.google.Chrome","com.google.Chrome.app.abcdefghijklmnop","org.chromium.Chromium.app.abcdefghijklmnop","chrome.exe"})require(chromiumWebIdentity(id),"Cross-OS Chromium/PWA identity omitted");
    for(auto id:{"unknown-browser","com.google.chrome.app.","chrome--Default","chrome-app-"})require(!chromiumWebIdentity(id),"Malformed browser identity accepted");
    require(webKeyAction("f")==WebKeyAction::Down&&webKeyAction("d")==WebKeyAction::Up,"Default D/F web scroll bindings incorrect");
    require(webKeyAction("x")==WebKeyAction::Close&&webKeyAction("q")==WebKeyAction::Back,"Close/back bindings incorrect");
    require(webKeyAction("j")==WebKeyAction::None&&webKeyAction("k")==WebKeyAction::None,"Old J/K bindings still intercepted");
    require(webKeyAction("a","a","s")==WebKeyAction::Up&&webKeyAction("s","a","s")==WebKeyAction::Down,"Configured scroll bindings ignored");
    require(!webScrollKey("x")&&!webScrollKey("q")&&webScrollKey("f")&&webScrollKey("d"),"Close/back commands repeat as scrolling");
    WebInputQueue queued;queued.append("fdgaq");require(queued.takeText(false).isEmpty(),"Confirmed command leaked to application shortcut");
    require(queued.takeCommand()=="f"&&queued.takeCommand()=="d","Rapid navigation commands reordered or dropped");
    require(queued.takeText(false)=="ga"&&queued.takeCommand()=="q"&&queued.isEmpty(),"Unassigned keys or back command lost");
    queued.append("fdaqx");require(queued.takeText(true)=="fdaqx"&&queued.isEmpty(),"Editor fallback failed to preserve rapid typing");
    require(validWebBindings("k","j","c","b")&&!validWebBindings("d","d","x","q")&&!validWebBindings("d","f","xx","q"),"Web binding validation incorrect");
    require(webKeyAction("c","k","j","c","b")==WebKeyAction::Close&&webKeyAction("b","k","j","c","b")==WebKeyAction::Back,"Custom close/back bindings ignored");
    require(webKeyAction("x","k","j","c","b")==WebKeyAction::None&&webKeyAction("q","k","j","c","b")==WebKeyAction::None,"Old close/back keys remained active");
    queued.append("cbxyz");require(queued.takeText(false,"k","j","c","b").isEmpty()&&queued.takeCommand("k","j","c","b")=="c"&&queued.takeCommand("k","j","c","b")=="b"&&queued.takeText(false,"k","j","c","b")=="xyz","Queued keys ignored custom bindings");
    require(webKeyAction("w")==WebKeyAction::PrevTab&&webKeyAction("e")==WebKeyAction::NextTab&&webKeyAction("t")==WebKeyAction::Reopen,"Default tab navigation bindings incorrect");
    for(auto key:{"w","e","t"})require(!webScrollKey(key),"Tab commands repeat as scrolling");
    auto prev=linuxWebShortcut(WebKeyAction::PrevTab),next=linuxWebShortcut(WebKeyAction::NextTab),reopen=linuxWebShortcut(WebKeyAction::Reopen);
    require(prev.key=="tab"&&prev.control&&prev.shift&&!prev.alt,"Previous tab chord incorrect");
    require(next.key=="tab"&&next.control&&!next.shift&&!next.alt,"Next tab chord incorrect");
    require(reopen.key=="t"&&reopen.control&&reopen.shift&&!reopen.alt,"Reopen chord incorrect");
    require(webKeyAction("a","k","j","c","b","a","s","r","u")==WebKeyAction::PrevTab&&webKeyAction("s","k","j","c","b","a","s","r","u")==WebKeyAction::NextTab&&webKeyAction("r","k","j","c","b","a","s","r","u")==WebKeyAction::Reopen,"Custom tab keys ignored");
    require(!validWebBindings("d","f","x","q","w","w","t"),"Duplicate tab bindings accepted");
    queued.append("wet");require(queued.takeText(false).isEmpty()&&queued.takeCommand()=="w"&&queued.takeCommand()=="e"&&queued.takeCommand()=="t","Tab commands leaked or reordered");
    queued.append("asr");require(queued.takeText(false,"k","j","c","b","a","s","r","u").isEmpty()&&queued.takeCommand("k","j","c","b","a","s","r","u")=="a"&&queued.takeCommand("k","j","c","b","a","s","r","u")=="s"&&queued.takeCommand("k","j","c","b","a","s","r","u")=="r","Queued tab commands ignore settings");
    require(webKeyAction("r")==WebKeyAction::Reload&&!webScrollKey("r"),"Reload missing or repeating as scrolling");
    auto reloadChord=linuxWebShortcut(WebKeyAction::Reload);require(reloadChord.key=="r"&&reloadChord.control&&!reloadChord.shift&&!reloadChord.alt,"Reload chord incorrect");
    require(webKeyAction("u","k","j","c","b","a","s","r","u")==WebKeyAction::Reload,"Custom reload key ignored");
    queued.append("r");require(queued.takeText(false).isEmpty()&&queued.takeCommand()=="r","Reload key leaked to the page");
    {
        int hides=0,shows=0;PointerVisibility pointer{[&]{++hides;return true;},[&]{++shows;}};
        pointer.scrolled();pointer.scrolled();require(hides==1&&pointer.isHidden(),"Scrolling did not hide the pointer once");
        pointer.moved(0,0);require(pointer.isHidden()&&!shows,"Zero-delta motion revealed the pointer");
        pointer.moved(3,0);require(!pointer.isHidden()&&shows==1,"Pointer motion did not reveal the pointer");
        pointer.scrolled();pointer.clicked();pointer.reveal();require(hides==2&&shows==2,"Click did not reveal the pointer exactly once");
        PointerVisibility refused{[]{return false;},[&]{++shows;}};refused.scrolled();refused.reveal();require(shows==2,"A failed hide was shown again");
    }
    auto distance=[](int steps,int direction){ScrollPolicy motion;motion.press(33,direction,0);int total=0;for(int frame=1;frame<=125;++frame)total+=motion.frame(steps,frame*8);return total;};
    require(std::abs(distance(3,1)-2000)<=1,"Smooth hold speed lost configured distance");
    require(std::abs(distance(6,1)-2*distance(3,1))<=1,"Scroll amount does not scale held speed");
    require(distance(1,-1)==-distance(1,1),"Smooth scrolling differs by direction");
    ScrollPolicy delayed;delayed.press(33,1,0);require(delayed.frame(3,1000)<=64,"Delayed frame caused catch-up burst");
    require(delayed.frame(3,1000)==0,"Zero-time frame moved");
    for(int steps:{1,3,9,20}){
        ScrollPolicy motion;motion.press(33,1,0);int total=0;
        for(int t=8;t<=40;t+=8)total+=motion.frame(steps,t);
        require(total>0&&total<steps*120,"Initial movement jumped a whole configured unit");
        motion.release(33,40);
        for(int t=48;t<=400;t+=8)total+=motion.frame(steps,t);
        require(total==steps*120&&!motion.code(),"Tap did not complete exactly one configured unit");
        motion.press(32,-1,500);motion.release(32,520);motion.resume(550);total=0;
        for(int t=558;t<=850;t+=8)total+=motion.frame(steps,t);
        require(total==-steps*120,"Release before validation lost a tap");
        motion.press(33,1,1000);total=0;
        for(int t=1008;t<=1400;t+=8)total+=motion.frame(steps,t);
        require(total>steps*120,"Hold did not continue past one unit");
        motion.release(33,1400);require(motion.frame(steps,1408)==0&&!motion.code(),"Long hold moved after release");
        motion.press(33,1,1500);motion.reset();require(motion.frame(steps,1510)==0,"Cancelled tap continued");
        motion.press(33,1,1600);motion.release(33,1610);motion.press(33,1,1620);motion.release(33,1630);total=0;
        for(int t=1638;t<=2200;t+=8)total+=motion.frame(steps,t);
        require(total==2*steps*120,"Rapid taps lost configured distance");
    }
    // A delayed first validation and rapid opposite taps must still credit
    // each physical press exactly once, even after several presses are queued.
    for(int steps:{1,5,10,20}){
        ScrollPolicy burst;int positive=0,negative=0;
        for(int time=0;time<=12000;time+=8){
            if(time<24*80&&(time%80==0||time%80==32)){
                auto code=time/80%2?32u:33u;
                if(time%80==0)burst.press(code,code==33?1:-1,time);else burst.release(code,time);
            }
            if(time<240)continue;
            int delta=burst.frame(steps,time);if(delta>0)positive+=delta;else negative-=delta;
        }
        require(positive==12*steps*120&&negative==12*steps*120&&!burst.code(),"Delayed opposite tap burst lost or duplicated wheel units");
    }
    ScrollPolicy reversal;reversal.press(33,1,0);require(reversal.frame(3,8)>0,"Initial direction failed");
    reversal.press(32,-1,200);require(reversal.frame(3,208)<0,"Opposite direction failed");
    reversal.release(32,400);require(reversal.frame(3,408)>0,"Previous held direction did not resume");
    reversal.release(33,600);require(reversal.frame(3,608)==0,"Released hold resumed");
    HeldScroll held;held.press(36,100);require(!held.due(279)&&held.due(280),"Hold delay incorrect");held.repeated(280);require(!held.due(324)&&held.due(325),"Held scroll not repeating");held.release(36);require(!held.due(1000),"Scroll continued after release");held.press(37,1100);held.reset();require(!held.due(1500),"Cancelled hold continued");
    SmoothScroll motion;motion.confirm(1,600,0);require(motion.frame(1,16)==19&&motion.frame(1,32)==19,"Smooth frame deltas incorrect");
    require(motion.frame(1,48)==19&&motion.frame(1,64)==19,"Subpixel remainder changed frame speed");
    require(motion.frame(1,200)<=39,"Slow frame accumulated a page jump");require(motion.frame(1,201)==0,"Stale validation continued scrolling");
    motion.confirm(1,600,500);require(motion.frame(1,500)==0&&motion.frame(1,516)==19,"Fresh validation replayed stale frame backlog");
    require(motion.frame(-1,520)==0,"Old direction survived reversal");motion.confirm(-1,600,530);require(motion.frame(-1,546)==-19,"New direction did not start smoothly");require(motion.frame(0,550)==0&&motion.frame(-1,566)==0,"Released motion continued");
    HeldScroll directions;directions.press(33,0);directions.press(32,200);require(directions.code==32&&directions.next==245,"Opposite direction restarted the full hold delay");
    directions.release(32,250);require(directions.code==33&&directions.due(250),"Releasing newest key did not resume still-held opposite key");
    directions.press(32,260);directions.release(33,270);require(directions.code==32,"Releasing older key stopped the current direction");directions.release(32,280);require(!directions.code&&!directions.due(1000),"Scroll continued after both keys released");
    PendingWebCommand intent;intent.begin("f",true,false);require(intent.effective({}).isEmpty(),"Released repeat still emitted a wheel step");
    intent.redirectScroll("d");require(intent.key=="f"&&intent.effective("d")=="d"&&intent.originalText=="d","Release-then-opposite press did not reuse pending validation");
    intent.begin("f",true);intent.redirectScroll("d");require(intent.effective("d")=="d"&&intent.originalText=="fd","Latest held direction or editor typing order lost");
    require(intent.effective("f")=="f","Still-held previous key failed to resume");
    require(intent.effective({}).isEmpty()&&intent.originalText=="fd","Released physical scroll moved after validation or lost replay text");
    intent.begin("f",true);require(intent.effective("f")=="f","Initial press did not start continuous scrolling");
    require(intent.effective({}).isEmpty(),"Short press generated a separate scroll after release");
    intent.begin("q",false);require(intent.effective("f")=="q","Held scroll changed a non-scroll command");
    queued.append("fdfdq");require(queued.takeScrollRun()=="fdfd"&&queued.takeCommand()=="q","Queued scroll run was not collapsed without crossing another command");
    for(int i=0;i<200;++i){intent.begin("f",true);intent.redirectScroll("d");require(intent.effective("d")=="d","Down-to-up reversal failed");intent.begin("d",true);intent.redirectScroll("f");require(intent.effective("f")=="f","Up-to-down reversal failed");}
    QRectF client(0,20,1000,700);
    QJsonObject context{{"scrollPoint",QJsonArray{970,420}},{"safe",true},{"focus","focus-a"},{"document","document-a"},{"viewport",rectToJson({0,120,1000,600})}};
    require(webContextSafe(context,client),"Confirmed page rejected");
    require(webDisposition(context,context,client,true)==WebDisposition::Execute,"Confirmed body command rejected");
    auto freshViewport=context;freshViewport["viewport"]=rectToJson({0,130,1000,590});freshViewport["scrollPoint"]=QJsonArray{30,425};
    require(webDisposition(context,freshViewport,client,true)==WebDisposition::Execute,"Fresh validated scroll position was discarded");
    require(webDisposition({},context,client,true)==WebDisposition::Drop,"Unknown source ownership executed a command");
    QJsonObject editor{{"safe",false},{"textInput",true},{"focus","entry"}};
    require(webDisposition(context,editor,client,true)==WebDisposition::ReplayText,"Confirmed editor lost typing");
    require(webDisposition(context,{{"error","timeout"}},client,true)==WebDisposition::Drop,"Timeout replayed a navigation command to the page");
    require(webDisposition(context,{{"safe",false}},client,true)==WebDisposition::Drop,"Unknown focus replayed a command");
    require(webDisposition(context,editor,client,false)==WebDisposition::Drop,"Stale editor result replayed a key");
    QSet<unsigned> owned{33};QSet<unsigned> rolled{33,32};
    require(webUnmodified(rolled,owned,32),"Previous owned command blocked a rolling key");
    require(!webUnmodified(QSet<unsigned>{29,32},owned,32),"Physical Ctrl chord intercepted");
    require(webCapture(true,false,true,true,true)==WebCapture::Command,"Active command passed to page");
    require(webCapture(false,true,true,true,true)==WebCapture::Defer,"Re-arm gap leaked a command");
    require(webCapture(false,true,false,true,true)==WebCapture::Defer,"Fast typing lost during focus check");
    QSet<unsigned> pressedCommands,ownedCommands;unsigned previousCommand=0;
    for(int i=0;i<200;++i){unsigned current=i%2?32:33;pressedCommands.insert(current);bool transitioning=i%3!=0;
        auto route=webCapture(!transitioning,transitioning,true,webUnmodified(pressedCommands,ownedCommands,current),true);
        require(route!=WebCapture::Pass,"Alternating F/D leaked while the previous command was still held");ownedCommands.insert(current);
        if(previousCommand){pressedCommands.remove(previousCommand);ownedCommands.remove(previousCommand);}previousCommand=current;
    }
    require(webCapture(true,false,true,false,true)==WebCapture::Pass&&webCapture(false,false,true,true,true)==WebCapture::Pass,"Modifier or inactive input intercepted");
    require(webCapture(true,true,true,true,false)==WebCapture::Pass,"Commands captured in a different window");
    require(webBodyFocus("push button")&&webBodyFocus("check box")&&webBodyFocus("link"),"Non-editable page controls disabled navigation");
    require(webTextFocus("entry",false)&&webTextFocus("text",true)&&!webTextFocus("push button",false),"Input focus confused with page controls");
    for(auto role:{"panel","grouping","list","list item","table cell","article"})require(webBodyFocus(role),"AJAX structural focus disabled body navigation");
    require(transientWebContext({{"safe",false},{"reason","focus-changing"}})&&transientWebContext({{"error","stale node"}}),"AJAX focus replacement lost capture lease");
    require(!transientWebContext({{"textInput",true},{"reason","hidden-node"}})&&!transientWebContext({{"safe",false},{"reason","non-body-role"}}),"Input/chrome focus was treated as a transient body");
    require(!webBodyFocus("unknown control"),"Unknown custom control assumed safe");
    auto changed=context;changed["focus"]="editor";require(!sameWebContext(context,changed)&&webDisposition(context,changed,client,true)==WebDisposition::Execute,"Valid non-editable focus change was treated as text");
    changed=context;changed["document"]="another-tab";require(!sameWebContext(context,changed),"Tab change passed revalidation");
    changed=context;changed["safe"]=false;require(!webContextSafe(changed,client)&&!sameWebContext(context,changed),"Uncertain focus activated automatic mode");
    changed=context;changed.remove("focus");require(!webContextSafe(changed,client),"Missing focus accepted");
    changed=context;changed["viewport"]=rectToJson({0,0,1000,720});require(!webContextSafe(changed,client),"Browser chrome included in viewport");
    require(webPageUrl("https://example.org/")&&webPageUrl("file:///tmp/test.html"),"Web document scheme rejected");
    for(auto url:{"chrome://settings","about:preferences","devtools://devtools/","javascript:alert(1)",""})require(!webPageUrl(url),"Browser-internal or unknown page activated mode");
    for(auto app:{"google-chrome","chromium","firefox","whooing-desktop","com.apple.Safari","org.example.embedded-webview"})
        require(supportedWebBrowser({{"app",app}}),"Web document discovery restricted by application name");
    require(!supportedWebBrowser({}),"Missing application admitted for discovery");
    for(auto app:{"org.kde.konsole","Konsole","org.gnome.Terminal","org.gnome.Console","org.gnome.Ptyxis",
        "org.gikey.ghostty","com.mitchellh.ghostty","com.apple.Terminal","com.googlecode.iterm2",
        "com.github.wez.wezterm","org.wezfurlong.wezterm","wezterm-gui.exe","io.alacritty",
        "net.kovidgoyal.kitty","WindowsTerminal.exe","OpenConsole.exe","conhost.exe"})
        require(!supportedWebBrowser({{"app",app}}),"Terminal admitted for background web discovery");
    require(!supportedWebBrowser({{"app","whooing-desktop"},{"popup",true}}),"Popup admitted for discovery");
    require(!supportedWebBrowser({{"app","firefox"},{"menu",true}}),"Menu admitted for discovery");
    require(Config().webAuto,"Requested automatic web navigation default disabled");
    puts("PASS: web context, fresh focus/tab/viewport, scheme allowlist and enabled defaults");return 0;
}catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
