// SPDX-License-Identifier: GPL-2.0-or-later
// Real desktop Backend + queued input signals + WebNavigator + child process.
// Only native OS primitives and the child's accessibility provider are fakes.
#include "backend.h"
#include "web_navigator.h"
#include "platform/native.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QThread>
#include <QTimer>
#include <iostream>

namespace {
void check(bool ok,const char *message){if(!ok)throw std::runtime_error(message);}
template<class F> void until(F done,int timeout=3000){
    QElapsedTimer timer;timer.start();
    while(!done()){check(timer.elapsed()<timeout,"Pipeline timed out");QCoreApplication::processEvents();QThread::msleep(1);}
}
void pause(int ms){QElapsedTimer timer;timer.start();until([&]{return timer.elapsed()>=ms;},ms+1000);}
QJsonObject browser(){return {{"id","first"},{"pid",42},{"app","com.google.Chrome"},
    {"box",QJsonArray{0,0,900,700}},{"clientBox",QJsonArray{0,0,900,700}}};}
class Platform final:public NativePlatform {
public:
    QJsonObject actual=browser(),cached;
    int exactQueries=0,pixels=0,maxFrame=0,frames=0;
    bool inHook=false;
    QSet<unsigned> down;
    QStringList replayed;
    void start() override{}
    QJsonObject snapshot() override{
        check(!inHook,"Accessibility window lookup ran inside native hook");++exactQueries;
        return cached=actual;
    }
    QJsonObject fastSnapshot() override{
#ifdef Q_OS_MACOS
        // Like macOS, a different still-visible window of this app can remain
        // cached. Only the queued exact lookup can establish keyboard focus.
        if(actual["locked"].toBool())return {{"locked",true}};
        if(cached["pid"]==actual["pid"])return cached;
        return {{"pid",actual["pid"]},{"app",actual["app"]}};
#else
        // Windows/other adapters already obtain the full native foreground ID.
        return actual;
#endif
    }
    bool keyIsDown(unsigned code) override{return down.contains(code);}
    bool actuate(const QPointF &,int,const QJsonObject &,bool) override{return false;}
    bool scrollPixels(const QPointF &,int amount,const QJsonObject &target) override{
        check(!inHook&&sameWindow(target,actual),"Wheel went to stale window or ran in hook");
        pixels+=amount;maxFrame=std::max(maxFrame,std::abs(amount));++frames;return true;
    }
    bool send(unsigned code,QString letter,bool pressed,bool modified=false,bool repeat=false){
        NativeKey e;e.code=code;e.letter=letter;e.down=pressed;e.up=!pressed;e.modified=modified;e.repeat=repeat;
        if(pressed)down.insert(code);else down.remove(code);
        const auto token=QString("%1:%2:%3:%4").arg(code).arg(pressed).arg(modified).arg(repeat);
        e.retain=[this,token]{return [this,token]{replayed.append(token);return true;};};
        const auto before=exactQueries;inHook=true;bool owned=onKey(e);inHook=false;
        check(exactQueries==before,"Native key performed synchronous AX lookup");return owned;
    }
    void tap(unsigned code,const QString &letter){check(send(code,letter,true)&&send(code,letter,false),"Web tap leaked native edges");}
};
Platform *platform=nullptr;
}
std::unique_ptr<NativePlatform> makeNativePlatform(){auto value=std::make_unique<Platform>();platform=value.get();return value;}

int main(int argc,char **argv){
    if(argc==2&&QByteArray(argv[1])=="--worker"){
        if(qEnvironmentVariable("GIKEY_PIPELINE_STARTUP")=="slow")QThread::msleep(700);
        std::cout<<"{\"ready\":true}\n"<<std::flush;std::string line;
        while(std::getline(std::cin,line)){
            const auto request=QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
            const auto window=request["window"].toObject();const auto mode=window["fixture"].toString();
            if(mode=="crash")return 1;
            QThread::msleep(window["delay"].toInt());
            QJsonObject result{{"request_id",request["request_id"]},{"safe",true},{"focus","body"},
                {"document","page"},{"viewport",QJsonArray{0,0,900,700}},{"scrollPoint",QJsonArray{450,400}}};
            if(mode=="editor")result={{"request_id",request["request_id"]},{"textInput",true}};
            if(mode=="unknown")result={{"request_id",request["request_id"]},{"safe",false}};
            if(mode=="error")result={{"request_id",request["request_id"]},{"error","fixture lookup failed"}};
            std::cout<<QJsonDocument(result).toJson(QJsonDocument::Compact).constData()<<'\n'<<std::flush;
        }return 0;
    }
    QApplication app(argc,argv);
    try{
        Config cfg;cfg.steps=7;cfg.timeoutMs=1000;
        {
            Backend backend(cfg);auto &p=*platform;
            bool hintMode=false;QStringList hintKeys;
            WebNavigator navigator(backend,cfg,[&]{return hintMode;});
            QObject::connect(&backend,&Backend::inputEvent,[&](QString type,QString key){
                if(type=="web-key")navigator.key(key);
                if(type=="trigger"){check(!backend.snapshot().isEmpty(),"Hint window binding failed");hintMode=backend.ready();}
                if(type=="key")hintKeys.append(key);
                if(type=="cancel")hintMode=false;
            });
            QTimer heartbeat;QObject::connect(&heartbeat,&QTimer::timeout,[&]{backend.heartbeat();});heartbeat.start(100);
            pause(150);check(p.exactQueries==0,"Idle startup queried accessibility");
            p.tap(3,"f");until([&]{return p.pixels==336;});pause(100);
            check(p.replayed.isEmpty()&&p.maxFrame<100,"Cold tap leaked or jumped by a page");
            auto queries=p.exactQueries;pause(250);check(p.exactQueries==queries,"Completed tap kept background queries alive");
            p.tap(2,"d");until([&]{return p.pixels==0;});
            // A second visible window in the same process must work on its first key.
            p.actual["id"]="second";p.tap(3,"f");until([&]{return p.pixels==336;});
            p.actual={{"pid",99},{"app","com.apple.Terminal"}};queries=p.exactQueries;
            check(!p.send(3,"f",true)&&!p.send(3,"f",false),"Terminal typing captured");
            pause(80);check(p.exactQueries==queries,"Terminal typing queried AX");
            p.actual=browser();p.tap(2,"d");until([&]{return p.pixels==0;});
            // Hold must keep frame-sized movement and stop on physical release.
            check(p.send(3,"f",true),"Hold not captured");until([&]{return p.pixels>700;});
            check(p.send(3,"f",false),"Hold release leaked");pause(40);auto stopped=p.pixels;pause(200);
            check(p.pixels==stopped&&p.frames>20,"Long release kept moving");
            // Delayed editor classification must replay every raw event in order.
            p.actual["fixture"]="editor";p.actual["delay"]=80;p.replayed.clear();
            p.tap(3,"f");check(p.send(49,{},true)&&p.send(49,{},false),"Pending Space escaped gate");
            check(p.send(51,{},true)&&p.send(51,{},false),"Pending Backspace escaped gate");
            check(p.send(56,{},true,true)&&p.send(0,"a",true,true)&&p.send(0,"a",false,true)&&p.send(56,{},false),"Pending Shift sequence escaped gate");
            until([&]{return p.replayed.size()==10;});
            const QStringList expected{"3:1:0:0","3:0:0:0","49:1:0:0","49:0:0:0","51:1:0:0","51:0:0:0","56:1:1:0","0:1:1:0","0:0:1:0","56:0:0:0"};
            check(p.replayed==expected&&p.pixels==stopped,"Editor reordered events or scrolled");
            for(auto mode:{"unknown","error"}){
                p.actual["fixture"]=mode;p.actual["delay"]=0;p.replayed.clear();p.tap(3,"f");
                until([&]{return p.replayed.size()==2;});pause(100);
                check(p.replayed==expected.mid(0,2)&&p.pixels==stopped,"Failed context lost/duplicated input");
            }
            // A late reply for another window must neither scroll nor replay there.
            p.actual["fixture"]="body";p.actual["delay"]=120;p.replayed.clear();p.tap(3,"f");pause(30);
            p.actual["id"]="third";pause(200);
            check(p.replayed.isEmpty()&&p.pixels==stopped,"Late reply crossed windows");
            p.actual["delay"]=0;p.tap(3,"f");until([&]{return p.pixels==stopped+336;});
            // Child crash, backoff, and subsequent fresh key must recover.
            p.actual["fixture"]="crash";p.replayed.clear();p.tap(2,"d");until([&]{return p.replayed.size()==2;});
            p.actual["fixture"]="body";pause(1100);auto before=p.pixels;p.tap(3,"f");until([&]{return p.pixels==before+336;});
            // Interruptions must stop motion and permit the next fresh press.
            for(auto cause:{NativeActivity::Pointer,NativeActivity::TapTimeout,NativeActivity::ScreenLocked}){
                before=p.pixels;check(p.send(3,"f",true),"Interrupted hold not captured");until([&]{return p.pixels>before+100;});
                if(cause==NativeActivity::ScreenLocked)p.actual["locked"]=true;
                NativeActivity event;event.cause=cause;p.activity(event);pause(40);stopped=p.pixels;pause(100);
                check(p.pixels==stopped,"Native interruption kept scrolling");
                p.actual.remove("locked");event.cause=NativeActivity::ScreenUnlocked;p.activity(event);p.send(3,"f",false);
                before=p.pixels;p.tap(2,"d");until([&]{return p.pixels==before-336;});
            }
            // Hints own F while displayed, then web navigation resumes.
            for(int tap=0;tap<2;++tap){p.send(29,{},true);p.send(29,{},false);}
            until([&]{return hintMode;});before=p.pixels;p.tap(3,"f");until([&]{return hintKeys==QStringList{"f"};});pause(100);
            check(p.pixels==before,"Web scroll stole a hint letter");backend.cancel();pause(30);
            p.tap(3,"f");until([&]{return p.pixels==before+336;});
            // A stalled controller lease must fail open for ordinary typing,
            // then recover after heartbeats return (as after a long suspension).
            heartbeat.stop();pause(2100);queries=p.exactQueries;
            check(!p.send(3,"f",true)&&!p.send(3,"f",false),"Expired controller lease captured typing");
            check(p.exactQueries==queries,"Expired lease performed AX lookup");
            backend.heartbeat();heartbeat.start(100);before=p.pixels;p.tap(3,"f");until([&]{return p.pixels==before+336;});
        }
        {
            qputenv("GIKEY_PIPELINE_STARTUP","slow");
            Backend backend(cfg);auto &p=*platform;WebNavigator navigator(backend,cfg,[]{return false;});
            QObject::connect(&backend,&Backend::inputEvent,[&](QString type,QString key){if(type=="web-key")navigator.key(key);});
            QTimer heartbeat;QObject::connect(&heartbeat,&QTimer::timeout,[&]{backend.heartbeat();});heartbeat.start(100);
            p.tap(3,"f");until([&]{return p.replayed.size()==2;});pause(300);
            check(p.pixels==0&&p.replayed.size()==2,"Slow startup executed expired input");
            auto queries=p.exactQueries;p.tap(3,"f");until([&]{return p.pixels==336;});
            check(p.exactQueries>queries,"Next key after slow startup did not revalidate");
            qunsetenv("GIKEY_PIPELINE_STARTUP");
        }
        puts("PASS: real desktop input pipeline: cold/idle/window/app transitions, tap/hold/release, raw editor replay, errors, late replies, worker crash and startup recovery");return 0;
    }catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
