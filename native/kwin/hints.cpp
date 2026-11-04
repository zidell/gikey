// SPDX-License-Identifier: GPL-2.0-or-later
// Session-only KWin input adapter; app data never leaves the local session bus.
#include <QQmlExtensionPlugin>
#include <qqml.h>
#include <QDBusConnection>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QTimer>
#include <QSet>
#include <QScopeGuard>
#include <QPointer>
#include <input.h>
#include <input_event.h>
#include <input_event_spy.h>
#include <keyboard_input.h>
#include <pointer_input.h>
#include <cursor.h>
#include <workspace.h>
#include <window.h>
#include <kdecoration3/decoration.h>
#include <kdecoration3/decorationbutton.h>
#include <wayland_server.h>
#include <wayland/seat.h>
#include <wayland/pointer.h>
#include <wayland/surface.h>
#include <wayland/clientconnection.h>
#include <wayland/display.h>
#include <linux/input-event-codes.h>
#include "tap_detector.h"
#include "chord_trigger.h"
#include "hint_shift.h"
#include "held_scroll.h"
#include "../../src/platform/scroll_policy.h"
#include "../../src/platform/web_navigation.h"
using namespace KWin;
class GikeyInputAdapter : public QObject, public InputEventFilter {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.gikey.Input")
    QElapsedTimer clock, lease;
    TapDetector taps;
    ChordTrigger chordTrigger;
    bool useChord=false,capsChord=false;
    HintShift hintShift;
    HeldScroll webRepeat,scrollRepeat;
    ScrollPolicy webMotion;
    QString webHoldExpected,scrollUp="d",scrollDown="f",webUp="d",webDown="f",webClose="x",webBack="q",webPrevTab="w",webNextTab="e",webReopen="t",webReload="r";
    bool webActionInFlight=false;
    qint64 smoothUntil=0,motionCheck=0;
    int smoothSteps=0;
    bool firstScrollFrame=true,pointerRestorePending=false;
    QPointer<SurfaceInterface> restoreSurface;
    QPointF restorePosition;
    quint64 restoreGeneration=0;
    void restorePointer(){
        if(!pointerRestorePending)return;
        pointerRestorePending=false;++restoreGeneration;
        auto server=waylandServer();auto seat=server?server->seat():nullptr;auto pointer=seat?seat->pointer():nullptr;if(!pointer)return;
        bool wasInjecting=injecting;injecting=true;seat->setTimestamp(now());
        if(restoreSurface){pointer->sendEnter(restoreSurface,restorePosition,seat->display()->nextSerial());pointer->sendMotion(restorePosition);}
        else pointer->sendLeave(seat->display()->nextSerial());
        pointer->sendFrame();injecting=wasInjecting;restoreSurface.clear();
    }
    void cancelPointerRestore(){pointerRestorePending=false;restoreSurface.clear();++restoreGeneration;}
    // Scrolling hides the pointer until the user moves it, as on macOS. The
    // compositor cursor never moves here; hiding only keeps it off the page.
    bool pointerHidden=false;
    void hidePointer(){if(pointerHidden||!Cursors::self())return;Cursors::self()->hideCursor();pointerHidden=true;}
    void revealPointer(){if(!pointerHidden)return;pointerHidden=false;if(Cursors::self())Cursors::self()->showCursor();}

    QPointF smoothPoint;
    QString webExpected,queuedExpected;
    PendingWebCommand pendingCommand;
    WebInputQueue queuedWebKeys;
    QJsonObject webContext;
    QElapsedTimer webLease;
    bool injecting=false, enabled=false;
    int mode=0;
    QString expected;
    QSet<uint> swallowed;
    QJsonArray events;
    static std::chrono::microseconds now(){return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch());}
    bool locked() const {return waylandServer() && waylandServer()->isScreenLocked();}
    bool live() const {return enabled && lease.isValid() && lease.elapsed()<2000 && !locked();}
    void diagnostic(QString name,QJsonObject fields={}){Q_EMIT Diagnostic(name,QString::fromUtf8(QJsonDocument(fields).toJson(QJsonDocument::Compact)));}
    void event(QString type, QString key=""){if(events.size()<128){events.append(QJsonObject{{"type",type},{"key",key}});Q_EMIT Event(type,key);}else cancel();}
    Window *currentWindow() const {
        auto active=workspace()->activeWindow();if(!active)return nullptr;
        auto stack=workspace()->stackingOrder();
        for(auto it=stack.crbegin();it!=stack.crend();++it){auto p=*it;
            if(!p->isShown()||!p->isOnCurrentDesktop()||!p->isOnCurrentActivity()||!p->isPopupWindow()||p->isTooltip()||p->pid()!=active->pid())continue;
            auto parent=p->transientFor();for(int depth=0;parent&&depth<16;++depth,parent=parent->transientFor())if(parent==active)return p;
        }
        return active;
    }
    QJsonArray decorationTargets(Window *w) const {
        QJsonArray result;
        auto decoration=w->decoration();if(!decoration)return result;
        const auto frame=w->frameGeometry();
        for(auto button:decoration->findChildren<KDecoration3::DecorationButton *>()){
            if(!button->isVisible()||!button->isEnabled()||!button->acceptedButtons().testFlag(Qt::LeftButton)||button->type()==KDecoration3::DecorationButtonType::Spacer)continue;
            auto box=button->geometry().translated(frame.topLeft()).intersected(QRectF(frame));
            if(box.isEmpty()||w->clientGeometry().contains(box.center()))continue;
            result.append(QJsonObject{{"id","native-decoration:"+w->internalId().toString()+":"+QString::number(quintptr(button),16)},
                {"role","title bar button"},{"kind","click"},{"box",QJsonArray{box.x(),box.y(),box.width(),box.height()}}});
        }
        return result;
    }
    QJsonObject window() const {
        auto w=currentWindow();if(!w)return {};
        auto g=w->frameGeometry(),c=w->clientGeometry(),b=w->bufferGeometry();
        bool popup=false;
        for(auto p:workspace()->stackingOrder())if(p!=w && p->isShown() && p->isOnCurrentDesktop() && p->isOnCurrentActivity() && p->transientFor()==w&&!p->isTooltip())popup=true;
        return {{"id",w->internalId().toString()},{"pid",int(w->pid())},{"app",w->resourceClass()}, {"title",w->caption()},
            {"box",QJsonArray{g.x(),g.y(),g.width(),g.height()}},
            {"clientBox",QJsonArray{c.x(),c.y(),c.width(),c.height()}},{"bufferBox",QJsonArray{b.x(),b.y(),b.width(),b.height()}},{"decorationTargets",decorationTargets(w)},{"popup",popup},{"menu",w!=workspace()->activeWindow()}};
    }
    QString identity() const {auto w=window();w.remove("title");return QString::fromUtf8(QJsonDocument(w).toJson(QJsonDocument::Compact));}
    void clearWeb(bool stopHold=true){smoothUntil=0;webMotion.reset();webLease.invalidate();webContext={};webExpected.clear();pendingCommand.clear();webActionInFlight=false;if(stopHold){webRepeat.reset();webHoldExpected.clear();queuedWebKeys.clear();queuedExpected.clear();}}
    void pauseWeb(){smoothUntil=0;webMotion.reset();webRepeat.reset();webHoldExpected.clear();pendingCommand.clear();webActionInFlight=false;queuedWebKeys.clear();queuedExpected.clear();}
    void cancel(QString reason=""){clearWeb();scrollRepeat.reset();hintShift.reset();if(mode){diagnostic("input.cancel",{{"reason",reason},{"previous_mode",mode}});mode=0;events=QJsonArray{QJsonObject{{"type","cancel"}}};Q_EMIT Event("cancel",reason);}expected.clear();taps.reset();chordTrigger.reset();}
    // Deliver to the verified client surface, never through the global pointer
    // motion path. Warping and restoring the real cursor triggers KWin's shake
    // effect even when its final coordinates are unchanged.
    bool sendScroll(Window *target,const QPointF &point,qreal delta,int discrete){
        auto server=waylandServer();auto seat=server?server->seat():nullptr;
        auto pointer=seat?seat->pointer():nullptr;
        auto surface=target?target->surface():nullptr;
        auto reject=[&](const QString &reason){diagnostic("scroll.delivery_rejected",{{"reason",reason}});return false;};
        if(!live()||target!=currentWindow()||!surface||!pointer)return reject("window-or-surface");
        if(seat->isDrag()||input()->pointer()->areButtonsPressed()||input()->pointer()->isConstrained())return reject("pointer-busy");
        auto [destination,position]=surface->mapToInputSurface(target->inputTransformation().map(point));
        if(!destination||destination->lockedPointer()||destination->confinedPointer())return reject("target-constrained");
        auto previous=pointerRestorePending?restoreSurface.data():pointer->focusedSurface();QPointF previousPosition;
        if(pointerRestorePending)previousPosition=restorePosition;
        else if(previous){
            auto root=seat->focusedPointerSurface();if(!root)return reject("pointer-root-missing");
            auto mapped=root->mapToInputSurface(seat->focusedPointerSurfaceTransformation().map(seat->pointerPos()));
            if(mapped.first!=previous)return reject("pointer-focus-changing");
            previousPosition=mapped.second;
        }
        if(firstScrollFrame){firstScrollFrame=false;diagnostic("web.scroll_target",{{"point",QJsonArray{point.x(),point.y()}},{"input",QJsonArray{position.x(),position.y()}},{"root_pid",int(surface->client()->processId())},{"target_pid",int(destination->client()->processId())}});}
        seat->setTimestamp(now());
        if(!pointerRestorePending){restoreSurface=previous;restorePosition=previousPosition;pointerRestorePending=true;}
        const bool previousInjection=injecting;injecting=true;
        const auto finishInjection=qScopeGuard([&]{injecting=previousInjection;});
        hidePointer();
        pointer->sendEnter(destination,position,seat->display()->nextSerial());
        pointer->sendMotion(position);pointer->sendFrame();
        // processAxis() first updates focus from the real cursor position,
        // which can undo the virtual target above. Keep the normal wheel
        // spies/filters and units, but use the validated position and surface.
        // No global pointer motion or direct, unfiltered sendAxis is used.
        input()->setLastInputHandler(input()->pointer());
        Q_EMIT input()->pointerAxisChanged(PointerAxis::Vertical,delta);
        PointerAxisEvent event{
            .device=nullptr,.position=point,.delta=delta,.deltaV120=discrete,
            .orientation=Qt::Vertical,.source=PointerAxisSource::Wheel,
            .buttons=input()->pointer()->buttons(),.modifiers=input()->keyboardModifiers(),
            .modifiersRelevantForGlobalShortcuts=input()->modifiersRelevantForGlobalShortcuts(),
            .inverted=false,.timestamp=now()
        };
        input()->processSpies(&InputEventSpy::pointerAxis,&event);
        input()->processFilters(&InputEventFilter::pointerAxis,&event);
        input()->pointer()->processFrame();
        // GTK dispatches wheel events asynchronously. Restoring motion in the
        // same batch can replace the event's target before it is handled.
        // Keep only client-side hover until the scroll frame has been read;
        // the compositor cursor never moves. Real pointer input restores first.
        const auto generation=++restoreGeneration;
        QTimer::singleShot(24,this,[this,generation]{if(generation==restoreGeneration)restorePointer();});
        return true;
    }
    void smoothScroll(){
        auto time=clock.elapsed();
        if(!smoothUntil)return;
        if(time>=smoothUntil||!webMotion.code()||mode||!live()||webExpected!=identity()||(webMotion.held()&&(webHoldExpected!=webExpected||!input()->keyboard()->pressedKeys().contains(webMotion.code())))){
            smoothUntil=0;return;
        }
        for(auto key:input()->keyboard()->pressedKeys())if(!swallowed.contains(key)){smoothUntil=0;return;}
        auto target=currentWindow();
        if(!target||!target->clientGeometry().contains(smoothPoint)){smoothUntil=0;return;}
        int discrete=webMotion.frame(smoothSteps,time);
        if(!discrete)return;
        if(!sendScroll(target,smoothPoint,discrete/8.0,discrete)){smoothUntil=0;webMotion.reset();}
    }
    void shortcutKeys(WebKeyAction action){
        auto shortcut=linuxWebShortcut(action);if(shortcut.key.isEmpty())return;
        auto key=shortcut.key=="tab"?KEY_TAB:shortcut.key=="left"?KEY_LEFT:shortcut.key=="t"?KEY_T:shortcut.key=="r"?KEY_R:KEY_W;
        if(shortcut.control)input()->keyboard()->processKey(KEY_LEFTCTRL,KeyboardKeyState::Pressed,now());
        if(shortcut.alt)input()->keyboard()->processKey(KEY_LEFTALT,KeyboardKeyState::Pressed,now());
        if(shortcut.shift)input()->keyboard()->processKey(KEY_LEFTSHIFT,KeyboardKeyState::Pressed,now());
        input()->keyboard()->processKey(key,KeyboardKeyState::Pressed,now());input()->keyboard()->processKey(key,KeyboardKeyState::Released,now());
        if(shortcut.shift)input()->keyboard()->processKey(KEY_LEFTSHIFT,KeyboardKeyState::Released,now());
        if(shortcut.alt)input()->keyboard()->processKey(KEY_LEFTALT,KeyboardKeyState::Released,now());
        if(shortcut.control)input()->keyboard()->processKey(KEY_LEFTCTRL,KeyboardKeyState::Released,now());
    }
    uint letterScan(const QString &key) const {for(uint scan=KEY_Q;scan<=KEY_M;++scan)if(letter(scan)==key)return scan;return 0;}
    void replayLetter(const QString &key){auto code=letterScan(key);if(!code)return;input()->keyboard()->processKey(code,KeyboardKeyState::Pressed,now());input()->keyboard()->processKey(code,KeyboardKeyState::Released,now());}
    void flushQueuedText(bool all){
        if(!queuedExpected.isEmpty()&&queuedExpected!=identity()){queuedWebKeys.clear();queuedExpected.clear();return;}
        auto text=queuedWebKeys.takeText(all,webUp,webDown,webClose,webBack,webPrevTab,webNextTab,webReopen,webReload);for(auto letter:text)replayLetter(QString(letter));
        if(queuedWebKeys.isEmpty())queuedExpected.clear();
    }
    QString letter(uint scan) const {
        switch(scan){
#define K(code, text) case KEY_##code:return text;
        K(Q,"q") K(W,"w") K(E,"e") K(R,"r") K(T,"t") K(Y,"y") K(U,"u") K(I,"i") K(O,"o") K(P,"p")
        K(A,"a") K(S,"s") K(D,"d") K(F,"f") K(G,"g") K(H,"h") K(J,"j") K(K,"k") K(L,"l")
        K(Z,"z") K(X,"x") K(C,"c") K(V,"v") K(B,"b") K(N,"n") K(M,"m")
#undef K
        default:return "";
        }
    }
public:
    GikeyInputAdapter():InputEventFilter(InputFilterOrder::VirtualTerminal){
        clock.start();input()->installInputEventFilter(this);
        if(!QDBusConnection::sessionBus().registerObject("/Gikey",this,QDBusConnection::ExportAllSlots|QDBusConnection::ExportAllSignals))qWarning("Gikey: failed to register input adapter");
        else qInfo("Gikey: input adapter registered");
        auto t=new QTimer(this);connect(t,&QTimer::timeout,this,[this]{
            if(mode&&(!live()||expected!=identity()))cancel(live()?"window-changed":"lease");
            if(webMotion.code()&&(!live()||mode||webExpected!=identity()||(webRepeat.code&&(webHoldExpected!=webExpected||!input()->keyboard()->pressedKeys().contains(webRepeat.code)))))clearWeb();
            if(webMotion.code()&&(webRepeat.code?webRepeat.due(clock.elapsed()):clock.elapsed()>=motionCheck&&clock.elapsed()>=smoothUntil-ScrollValidation::renewMs)&&!webActionInFlight&&pendingCommand.key.isEmpty()&&webLease.isValid()&&webLease.elapsed()<600&&webExpected==identity()){
                pendingCommand.begin(letter(webMotion.code()),true,false);webLease.restart();webRepeat.repeated(clock.elapsed(),ScrollValidation::renewMs);motionCheck=clock.elapsed()+ScrollValidation::renewMs;event("web-key",pendingCommand.key);
            }
            smoothScroll();
            if(mode==3&&scrollRepeat.due(clock.elapsed())){scrollRepeat.repeated(clock.elapsed());event("key",letter(scrollRepeat.code));}
        });t->setTimerType(Qt::PreciseTimer);t->start(8);
    }
    ~GikeyInputAdapter() override {restorePointer();revealPointer();QDBusConnection::sessionBus().unregisterObject("/Gikey");}
    bool keyboardKey(KeyboardKeyEvent *e) override {
        if(injecting)return false;
        const uint scan=e->nativeScanCode;
        bool down=e->state==KeyboardKeyState::Pressed, up=e->state==KeyboardKeyState::Released;
        // Pressed is a new physical press; KWin reports auto-repeat separately.
        // A missed release must not swallow the next complete press or retain
        // the previous direction. Match the desktop input session's recovery.
        if(down&&swallowed.remove(scan)){
            scrollRepeat.release(scan,clock.elapsed());webRepeat.release(scan,clock.elapsed());webMotion.release(scan,clock.elapsed());
            diagnostic("input.stale_key_recovered",{{"scan",int(scan)}});
        }
        if((scan==KEY_LEFTSHIFT||scan==KEY_RIGHTSHIFT)&&(mode>=2||swallowed.contains(scan))){
            bool first=down&&hintShift.press(scan);
            bool plain=webUnmodified(input()->keyboard()->pressedKeys(),swallowed,scan);
            if(down)swallowed.insert(scan);if(up){swallowed.remove(scan);hintShift.release(scan);}
            if(first&&mode==2&&plain&&live()&&expected==identity())event("key","toggle-click");
            if(!hintShift.held()){auto keys=hintShift.take();if(mode>=2&&live()&&expected==identity())for(auto &key:keys)event("key",key);}
            return true;
        }
        if(up){
            scrollRepeat.release(scan,clock.elapsed());webRepeat.release(scan,clock.elapsed());webMotion.release(scan,clock.elapsed());
            if(!webRepeat.code)webHoldExpected.clear();
            // Releasing a scroll key stops repetition, not ownership of the web
            // context. A new opposite press can reuse an in-progress focus check.
        }
        if(swallowed.contains(scan)){
            if(up)swallowed.remove(scan);
            return true;
        }
        if(!live()){if(scan==KEY_LEFTCTRL||scan==KEY_RIGHTCTRL)diagnostic("trigger.rejected",{{"reason","adapter_not_live"},{"enabled",enabled},{"locked",locked()},{"lease_ms",lease.isValid()?lease.elapsed():-1}});cancel();return false;}
        if(mode==1){ // Escape belongs to hint mode even while recognition is pending.
            if(e->key==Qt::Key_Escape){
                if(down){swallowed.insert(scan);cancel("escape");}
                return true;
            }
            if(down){cancel("key-during-query");}return false;
        }
        if(mode>=2){
            if(e->key!=Qt::Key_Escape&&e->key!=Qt::Key_Backspace&&letter(scan).isEmpty()){
                if(down)cancel("unsupported-key");
                return false; // Preserve modifiers for compositor shortcuts.
            }
            if(down){
                swallowed.insert(scan);
                if(e->key==Qt::Key_Escape){cancel("escape");}
                else if(e->key==Qt::Key_Backspace){if(hintShift.held())hintShift.deferred.append("backspace");else event("key","backspace");}
                else {auto s=letter(scan);if(!s.isEmpty()){if(hintShift.held())hintShift.deferred.append(s);else event("key",s);}else cancel();}
            }
            return true;
        }
        if(down&&mode==0){
            auto key=letter(scan);
            auto route=webCapture(webLease.isValid()&&webLease.elapsed()<600,!pendingCommand.key.isEmpty()||webActionInFlight,
                webKeyAction(key,webUp,webDown,webClose,webBack,webPrevTab,webNextTab,webReopen,webReload)!=WebKeyAction::None,
                webUnmodified(input()->keyboard()->pressedKeys(),swallowed,scan),webExpected==identity());
            if(route==WebCapture::Defer&&!key.isEmpty()){
                bool scrolling=webScrollKey(key,webUp,webDown,webClose,webBack,webPrevTab,webNextTab,webReopen,webReload);
                if(scrolling&&pendingCommand.isScroll()&&queuedWebKeys.isEmpty()&&!webActionInFlight)pendingCommand.redirectScroll(key);
                else {queuedWebKeys.append(key);queuedExpected=webExpected;}
                swallowed.insert(scan);
                if(scrolling){webRepeat.press(scan,clock.elapsed());webMotion.press(scan,key==webDown?1:-1,clock.elapsed());webHoldExpected=identity();}else {webRepeat.reset();webMotion.reset();webHoldExpected.clear();}
                return true;
            }
            if(route==WebCapture::Command){
                pendingCommand.begin(key,webScrollKey(key,webUp,webDown,webClose,webBack,webPrevTab,webNextTab,webReopen,webReload));if(webScrollKey(key,webUp,webDown,webClose,webBack,webPrevTab,webNextTab,webReopen,webReload)){webRepeat.press(scan,clock.elapsed());webMotion.press(scan,key==webDown?1:-1,clock.elapsed());webHoldExpected=identity();}webLease.restart();swallowed.insert(scan);event("web-key",key);return true;
            }
            clearWeb();
        }
        bool otherHeld=false;
        for(auto k:input()->keyboard()->pressedKeys())if(k!=scan)otherHeld=true;
        auto held=taps.pressedAt>=0?clock.elapsed()-taps.pressedAt:-1;auto gap=clock.elapsed()-taps.last;bool chord=taps.chord;
        bool triggered=useChord?chordTrigger.key(scan,scan==KEY_LEFTCTRL?1:scan==KEY_RIGHTCTRL?2:0,capsChord?scan==KEY_CAPSLOCK:(scan==KEY_LEFTSHIFT||scan==KEY_RIGHTSHIFT),down,up,otherHeld):taps.key(scan,down,up,otherHeld,clock.elapsed());
        if((scan==KEY_LEFTCTRL||scan==KEY_RIGHTCTRL)&&(down||up))diagnostic("trigger.modifier",{{"scan",int(scan)},{"down",down},{"up",up},{"other_held",otherHeld},{"chord",chord},{"held_ms",held},{"gap_ms",gap},{"tap_limit_ms",taps.interval},{"hold_limit_ms",taps.hold},{"accepted",triggered}});
        if(triggered){
            expected=identity();
            if(!window().isEmpty()&&!window()["popup"].toBool()){mode=1;diagnostic("trigger.accepted",{{"target_pid",window()["pid"]},{"window_id",window()["id"]}});event("trigger");}
            else diagnostic("trigger.rejected",{{"reason","no_window_or_popup"}});
        }
        return false; // Preserve every Ctrl press/release and every ordinary chord.
    }
    bool pointerMotion(PointerMotionEvent *e) override {if(!injecting){cancelPointerRestore();revealPointer();if(webMotion.code())diagnostic("web.motion_cancelled",{{"reason","pointer-motion"},{"point",QJsonArray{e->position.x(),e->position.y()}},{"generated",e->device==nullptr}});if(mode)cancel("pointer-motion");else pauseWeb();}return false;}
    bool pointerButton(PointerButtonEvent *) override {if(!injecting){restorePointer();revealPointer();taps.reset();chordTrigger.reset();if(mode)cancel("pointer-button");else pauseWeb();}return false;}
    bool pointerAxis(PointerAxisEvent *e) override {if(!injecting){restorePointer();revealPointer();if(webMotion.code())diagnostic("web.motion_cancelled",{{"reason","pointer-scroll"},{"generated",e->device==nullptr}});taps.reset();chordTrigger.reset();if(mode)cancel("pointer-scroll");else pauseWeb();}return false;}
    bool touchDown(TouchDownEvent *) override {cancel("touch");return false;}
Q_SIGNALS:
    void Event(QString type,QString key);
    void Diagnostic(QString event,QString fields);
public Q_SLOTS:
    bool IsLive(){return live();}
    void Heartbeat(){lease.restart();events=QJsonArray{};}
    bool Configure(int tapMs,int holdMs,QString ctrlSide,QString upKey,QString downKey,QString webBindings){
        if(tapMs<100||tapMs>1000||holdMs<50||holdMs>1000)return false;
        auto bindings=QJsonDocument::fromJson(webBindings.toUtf8()).object();
        auto trigger=bindings["trigger"].toString("double_ctrl");if(trigger!="double_ctrl"&&trigger!="ctrl_shift"&&trigger!="ctrl_capslock")return false;
        capsChord=trigger=="ctrl_capslock";useChord=capsChord||trigger=="ctrl_shift";
        auto up=bindings["up"].toString(),down=bindings["down"].toString(),close=bindings["close"].toString(),back=bindings["back"].toString();
        auto prev=bindings["prev_tab"].toString(),next=bindings["next_tab"].toString(),reopen=bindings["reopen_tab"].toString(),reload=bindings["reload"].toString();
        if(!validWebBindings(up,down,close,back,prev,next,reopen,reload))return false;
        webUp=up;webDown=down;webClose=close;webBack=back;webPrevTab=prev;webNextTab=next;webReopen=reopen;webReload=reload;
        scrollUp=upKey;scrollDown=downKey;taps.interval=tapMs;taps.hold=holdMs;taps.side=ctrlSide=="left"?1:ctrlSide=="right"?2:0;
        chordTrigger.side=taps.side;chordTrigger.reset();taps.reset();enabled=true;lease.start();diagnostic("input.configured",{{"tap_ms",tapMs},{"hold_ms",holdMs},{"side",ctrlSide}});return true;
    }
    QString Poll(){lease.restart();auto result=events;events=QJsonArray{};return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));}
    QString Snapshot(){return QString::fromUtf8(QJsonDocument(window()).toJson(QJsonDocument::Compact));}
    bool Ready(){if(mode!=1||!live()||expected!=identity()){diagnostic("input.ready_rejected",{{"mode",mode},{"live",live()},{"same_window",expected==identity()}});return false;}mode=2;diagnostic("input.mode_ready");return true;}
    void Cancel(){cancel();}
    void Disable(){enabled=false;cancel();}
    bool SetWebContext(QString observation,QString context){
        auto w=QJsonDocument::fromJson(observation.toUtf8()).object();w.remove("title");
        auto value=QJsonDocument::fromJson(context.toUtf8()).object();
        if(mode||!pendingCommand.key.isEmpty())return false;
        if(value["refresh_failed"].toBool())return true; // Original lease still expires.
        if(value["suspend"].toBool()){pauseWeb();return true;}
        if(value.contains("stop_hold")){
            bool stop=value["stop_hold"].toBool();bool plain=true;for(auto key:input()->keyboard()->pressedKeys())if(!swallowed.contains(key))plain=false;
            if(stop&&value["replay_text"].toBool()&&plain&&live()){injecting=true;flushQueuedText(true);injecting=false;}
            clearWeb(stop);return true;
        }
        if(!live()||QString::fromUtf8(QJsonDocument(w).toJson(QJsonDocument::Compact))!=identity()||!supportedWebBrowser(w)||!webContextSafe(value,QRectF(currentWindow()->clientGeometry()))){clearWeb();return false;}
        if(webMotion.code()&&(webContext["focus"]!=value["focus"]||webContext["document"]!=value["document"]||webContext["viewport"]!=value["viewport"]||webContext["scrollPoint"]!=value["scrollPoint"])){webRepeat.reset();webMotion.reset();smoothUntil=0;}
        if(webMotion.code()&&smoothUntil>0)smoothUntil=clock.elapsed()+ScrollValidation::leaseMs;
        webExpected=identity();webContext=value;webActionInFlight=false;webLease.restart();
        if(!queuedWebKeys.isEmpty()){
            injecting=true;flushQueuedText(false);injecting=false;
            if(!queuedWebKeys.isEmpty()){
                auto run=queuedWebKeys.takeScrollRun(webUp,webDown,webClose,webBack,webPrevTab,webNextTab,webReopen,webReload);
                if(!run.isEmpty()){pendingCommand.begin(run.left(1),true);for(int i=1;i<run.size();++i)pendingCommand.redirectScroll(run.mid(i,1));}
                else pendingCommand.begin(queuedWebKeys.takeCommand(webUp,webDown,webClose,webBack,webPrevTab,webNextTab,webReopen,webReload),false);
                event("web-key",pendingCommand.key);
            }
        }
        return true;
    }
    bool WebAction(QString key,int steps,bool replay,bool discard,QString validation){
        if(mode||key!=pendingCommand.key||!webLease.isValid()||webLease.elapsed()>1000||!live()||webExpected!=identity()){clearWeb();return false;}
        for(auto pressed:input()->keyboard()->pressedKeys())if(!swallowed.contains(pressed)){clearWeb();return false;}
        auto fresh=QJsonDocument::fromJson(validation.toUtf8()).object();auto current=currentWindow();
        if(discard||!current||(replay?!fresh["textInput"].toBool():!webContextSafe(fresh,QRectF(current->clientGeometry())))){clearWeb();return false;}
        auto selectedKey=pendingCommand.effective(webMotion.code()?letter(webMotion.code()):QString());auto originals=pendingCommand.originalText;
        pendingCommand.clear();webActionInFlight=true;
        injecting=true;
        if(replay){webMotion.reset();webRepeat.reset();webHoldExpected.clear();for(auto text:originals)replayLetter(QString(text));flushQueuedText(true);injecting=false;return true;}
        if(selectedKey.isEmpty()){injecting=false;diagnostic("web.scroll_stopped");return true;}
        if(selectedKey!=key)diagnostic("web.scroll_redirect",{{"requested",key},{"effective",selectedKey}});
        auto action=webKeyAction(selectedKey,webUp,webDown,webClose,webBack,webPrevTab,webNextTab,webReopen,webReload);
        if(action!=WebKeyAction::Up&&action!=WebKeyAction::Down){webMotion.reset();smoothUntil=0;shortcutKeys(action);flushQueuedText(false);injecting=false;return true;}
        auto coordinates=fresh["scrollPoint"].toArray();QPointF scrollPoint(coordinates[0].toDouble(),coordinates[1].toDouble());
        if(steps<1||steps>20||!currentWindow()||!currentWindow()->clientGeometry().contains(scrollPoint)){injecting=false;return false;}
        // Every physical press starts the same continuous motion after focus
        // validation. Short releases finish the configured distance smoothly.
        // Fresh checks renew a short lease, so a stalled worker cannot keep
        // scrolling indefinitely. Preserve elapsed frame time across renewals.
        auto time=clock.elapsed();
        if(!originals.isEmpty())firstScrollFrame=true;
        if(!smoothUntil||time>=smoothUntil){webMotion.resume(time);}
        smoothPoint=scrollPoint;smoothSteps=steps;smoothUntil=time+ScrollValidation::leaseMs;
        webRepeat.repeated(time,ScrollValidation::renewMs);motionCheck=time+ScrollValidation::renewMs;
        flushQueuedText(false);injecting=false;return true;
    }
    bool Act(double x,double y,int wheel,bool newTab){
        if(wheel&&newTab)return false;
        if(mode<2||!live()||expected!=identity())return false;
        auto w=currentWindow();if(!w)return false;
        bool decorationClick=false;
        if(!wheel)for(auto value:decorationTargets(w)){
            auto box=value.toObject()["box"].toArray();
            if(QRectF(box[0].toDouble(),box[1].toDouble(),box[2].toDouble(),box[3].toDouble()).center()==QPointF(x,y)){decorationClick=true;break;}
        }
        if(!decorationClick&&!w->clientGeometry().contains(QPointF(x,y)))return false;
        // Never inject while a modifier is down.
        for(auto k:input()->keyboard()->pressedKeys())if(!swallowed.contains(k))return false;
        injecting=true;
        const auto finish=qScopeGuard([&]{injecting=false;});
        if(wheel){
            if(!sendScroll(w,{x,y},wheel*15,wheel*120))return false;
            mode=3;
            for(auto code:input()->keyboard()->pressedKeys())if(swallowed.contains(code)&&(letter(code)==scrollUp||letter(code)==scrollDown))scrollRepeat.press(code,clock.elapsed());
        }else{
            revealPointer();
            input()->pointer()->processMotionAbsolute({x,y},now());input()->pointer()->processFrame();
            if(decorationClick?input()->pointer()->decoration()!=w->decoratedWindow():input()->pointer()->focus()!=w){cancel();return false;}
            if(newTab){input()->keyboard()->processKey(KEY_LEFTCTRL,KeyboardKeyState::Pressed,now());input()->keyboard()->processKey(KEY_LEFTSHIFT,KeyboardKeyState::Pressed,now());}
            input()->pointer()->processButton(BTN_LEFT,PointerButtonState::Pressed,now());input()->pointer()->processFrame();
            input()->pointer()->processButton(BTN_LEFT,PointerButtonState::Released,now());input()->pointer()->processFrame();
            if(newTab){input()->keyboard()->processKey(KEY_LEFTSHIFT,KeyboardKeyState::Released,now());input()->keyboard()->processKey(KEY_LEFTCTRL,KeyboardKeyState::Released,now());}
            mode=0;expected.clear();
        }
        return true;
    }
};
class GikeyQmlPlugin : public QQmlExtensionPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QQmlExtensionInterface_iid)
public:void registerTypes(const char *uri) override {qInfo("Gikey: registering QML types for %s",uri);qmlRegisterType<GikeyInputAdapter>(uri,1,0,"Hints");}
};
#include "hints.moc"
