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
#include <input.h>
#include <input_event.h>
#include <keyboard_input.h>
#include <pointer_input.h>
#include <workspace.h>
#include <window.h>
#include <wayland_server.h>
#include <linux/input-event-codes.h>
#include "tap_detector.h"
using namespace KWin;
class Hints : public QObject, public InputEventFilter {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.keyhits.Input")
    QElapsedTimer clock, lease;
    TapDetector taps;
    bool injecting=false, enabled=false;
    int mode=0;
    QString expected;
    QSet<uint> swallowed;
    QJsonArray events;
    static auto now(){return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch());}
    bool locked() const {return waylandServer() && waylandServer()->isScreenLocked();}
    bool live() const {return enabled && lease.isValid() && lease.elapsed()<2000 && !locked();}
    void event(QString type, QString key=""){if(events.size()<128){events.append(QJsonObject{{"type",type},{"key",key}});Q_EMIT Event(type,key);}else cancel();}
    QJsonObject window() const {
        auto w=workspace()->activeWindow();if(!w)return {};
        auto g=w->frameGeometry(),c=w->clientGeometry();
        bool popup=false;
        for(auto p:workspace()->stackingOrder())if(p!=w && p->isShown() && p->isOnCurrentDesktop() && p->isOnCurrentActivity() && p->transientFor()==w)popup=true;
        return {{"id",w->internalId().toString()},{"pid",int(w->pid())}, {"title",w->caption()},
            {"box",QJsonArray{g.x(),g.y(),g.width(),g.height()}},
            {"clientBox",QJsonArray{c.x(),c.y(),c.width(),c.height()}},{"popup",popup}};
    }
    QString identity() const {auto w=window();w.remove("title");return QString::fromUtf8(QJsonDocument(w).toJson(QJsonDocument::Compact));}
    void cancel(QString reason=""){if(mode){mode=0;events=QJsonArray{QJsonObject{{"type","cancel"}}};Q_EMIT Event("cancel",reason);}expected.clear();taps.reset();}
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
    Hints():InputEventFilter(InputFilterOrder::VirtualTerminal){
        clock.start();input()->installInputEventFilter(this);
        QDBusConnection::sessionBus().registerObject("/KeyHits",this,QDBusConnection::ExportAllSlots|QDBusConnection::ExportAllSignals);
        auto t=new QTimer(this);connect(t,&QTimer::timeout,this,[this]{if(mode&&(!live()||expected!=identity()))cancel(live()?"window-changed":"lease");});t->start(40);
    }
    ~Hints() override {QDBusConnection::sessionBus().unregisterObject("/KeyHits");}
    bool keyboardKey(KeyboardKeyEvent *e) override {
        if(injecting)return false;
        const uint scan=e->nativeScanCode;
        bool down=e->state==KeyboardKeyState::Pressed, up=e->state==KeyboardKeyState::Released;
        if(swallowed.contains(scan)){
            if(up)swallowed.remove(scan);
            return true;
        }
        if(!live()){cancel();return false;}
        if(mode==1){ // Escape belongs to hint mode even while recognition is pending.
            if(e->key==Qt::Key_Escape){
                if(down){swallowed.insert(scan);cancel("escape");}
                return true;
            }
            if(down){cancel("key-during-query");}return false;
        }
        if(mode>=2){
            if(down){
                swallowed.insert(scan);
                if(e->key==Qt::Key_Escape){cancel();}
                else if(e->key==Qt::Key_Backspace)event("key","backspace");
                else {auto s=letter(scan);if(!s.isEmpty())event("key",s);else cancel();}
            }
            return true;
        }
        bool otherHeld=false;
        for(auto k:input()->keyboard()->pressedKeys())if(k!=scan)otherHeld=true;
        if(taps.key(scan,down,up,otherHeld,clock.elapsed())){
            expected=identity();
            if(!window().isEmpty()&&!window()["popup"].toBool()){mode=1;event("trigger");}
        }
        return false; // Preserve every Ctrl press/release and every ordinary chord.
    }
    bool pointerMotion(PointerMotionEvent *) override {if(!injecting&&mode)cancel("pointer-motion");return false;}
    bool pointerButton(PointerButtonEvent *) override {if(!injecting){taps.reset();cancel();}return false;}
    bool pointerAxis(PointerAxisEvent *) override {if(!injecting){taps.reset();cancel();}return false;}
    bool touchDown(TouchDownEvent *) override {cancel();return false;}
Q_SIGNALS:
    void Event(QString type,QString key);
public Q_SLOTS:
    bool IsLive(){return live();}
    void Heartbeat(){lease.restart();events=QJsonArray{};}
    bool Configure(int tapMs,int holdMs,QString ctrlSide){
        if(tapMs<100||tapMs>1000||holdMs<50||holdMs>1000)return false;
        taps.interval=tapMs;taps.hold=holdMs;taps.side=ctrlSide=="left"?1:ctrlSide=="right"?2:0;
        taps.reset();enabled=true;lease.start();return true;
    }
    QString Poll(){lease.restart();auto result=events;events=QJsonArray{};return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));}
    QString Snapshot(){return QString::fromUtf8(QJsonDocument(window()).toJson(QJsonDocument::Compact));}
    bool Ready(){if(mode!=1||!live()||expected!=identity())return false;mode=2;return true;}
    void Cancel(){cancel();}
    void Disable(){enabled=false;cancel();}
    bool Act(double x,double y,int wheel){
        if(mode<2||!live()||expected!=identity())return false;
        auto w=workspace()->activeWindow();if(!w||!w->clientGeometry().contains(QPointF(x,y)))return false;
        // Never inject while a modifier is down.
        for(auto k:input()->keyboard()->pressedKeys())if(!swallowed.contains(k))return false;
        injecting=true;
        input()->pointer()->processMotionAbsolute({x,y},now());input()->pointer()->processFrame();
        if(input()->pointer()->focus()!=w){injecting=false;cancel();return false;}
        if(wheel){
            input()->pointer()->processAxis(PointerAxis::Vertical,wheel*15,wheel*120,PointerAxisSource::Wheel,false,now());
            input()->pointer()->processFrame();mode=3;
        }else{
            input()->pointer()->processButton(BTN_LEFT,PointerButtonState::Pressed,now());input()->pointer()->processFrame();
            input()->pointer()->processButton(BTN_LEFT,PointerButtonState::Released,now());input()->pointer()->processFrame();
            mode=0;expected.clear();
        }
        injecting=false;return true;
    }
};
class Extension : public QQmlExtensionPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QQmlExtensionInterface_iid)
public:void registerTypes(const char *uri) override {qmlRegisterType<Hints>(uri,1,0,"Hints");}
};
#include "hints.moc"
