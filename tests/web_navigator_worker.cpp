// SPDX-License-Identifier: GPL-2.0-or-later
#include "web_navigator.h"
#include <QApplication>
#include <QJsonDocument>
#include <QThread>
#include <QProcessEnvironment>
#include <iostream>

// No desktop permissions, real windows or input in this test.
struct Backend::Private {};
static int actions=0,fallbacks=0,snapshots=0;
static QString appIdentity="google-chrome",windowId="fixture";
Backend::Backend(const Config &,bool):d(std::make_unique<Private>()){}
Backend::~Backend()=default;
QJsonObject Backend::snapshot(){++snapshots;return {{"app",appIdentity},{"pid",1},{"id",windowId},{"box",QJsonArray{0,0,800,600}},{"clientBox",QJsonArray{0,0,800,600}}};}
void Backend::setWebContext(const QJsonObject &,const QJsonObject &){}
bool Backend::webAction(const QString &,int,bool replay,bool discard,const QJsonObject &){if(replay||discard)++fallbacks;else ++actions;return true;}
static void check(bool b,const char *s){if(!b)throw std::runtime_error(s);}
template<class F> static void until(F done,int timeout=3000){QElapsedTimer t;t.start();while(!done()){check(t.elapsed()<timeout,"test timed out");QCoreApplication::processEvents();QThread::msleep(1);}}
static void pause(int ms){QElapsedTimer t;t.start();until([&]{return t.elapsed()>=ms;},ms+1000);}
struct WebNavigatorWorkerTest {
    static void mode(WebNavigator &nav,QString value){auto env=QProcessEnvironment::systemEnvironment();env.insert("GIKEY_TEST_WEB_MODE",value);nav.worker.setProcessEnvironment(env);}
    static void run(){
        Config cfg;cfg.timeoutMs=1000;Backend backend(cfg);WebNavigator nav(backend,cfg,[]{return false;});
        auto before=snapshots;pause(650);
        check(!nav.timer.isActive()&&snapshots==before&&nav.worker.state()==QProcess::NotRunning,"Idle Chrome polled or started a worker");
        nav.key("g");check(nav.worker.state()==QProcess::NotRunning,"Unbound key started a worker");
        mode(nav,"normal");nav.key("f");until([&]{return !nav.waiting&&nav.pendingKey.isEmpty()&&nav.ready;});
        check(actions==1&&nav.sequence==1,"Cold first press was not validated exactly once");
        auto pid=nav.worker.processId();before=snapshots;pause(650);
        check(nav.sequence==1&&!nav.timer.isActive()&&snapshots==before,"Successful command restarted background polling");
        nav.key("f");until([&]{return nav.pendingKey.isEmpty();});check(actions==2&&nav.worker.processId()==pid,"Next command did not reuse idle worker");
        for(auto app:{"org.gikey.ghostty","org.kde.konsole","com.apple.Terminal","WindowsTerminal.exe"}){
            appIdentity=app;auto seq=nav.sequence;nav.key("f");check(nav.sequence==seq,"Terminal queried accessibility");
        }appIdentity="google-chrome";
        {
            WebNavigator late(backend,cfg,[]{return false;});mode(late,"late");auto oldFallbacks=fallbacks,oldActions=actions;
            late.key("d");until([&]{return late.expired;});
            check(fallbacks==oldFallbacks+1&&late.pendingKey.isEmpty(),"Soft timeout failed to return physical input");
            until([&]{return !late.waiting;});
            check(actions==oldActions&&!late.timer.isActive(),"Late result executed a command or restarted polling");
            pid=late.worker.processId();late.key("d");until([&]{return late.worker.state()==QProcess::NotRunning;});
            check(late.retryDelayMs>=1000,"Stalled worker has no recovery backoff");
            oldFallbacks=fallbacks;late.key("f");check(fallbacks==oldFallbacks+1&&late.worker.state()==QProcess::NotRunning,"Backoff lost input or restarted worker");
            check(pid!=0,"Delayed test never started worker");
        }
        {
            WebNavigator retry(backend,cfg,[]{return false;});mode(retry,"retry");auto old=actions;
            retry.key("f");until([&]{return retry.pendingKey.isEmpty()&&retry.ready;});
            check(actions==old+1&&retry.validationRetries==1&&retry.sequence==2,"Transient context did not retry the owned command");
        }
        for(auto kind:{"editor","unknown","error","slow-ready","crash"}){
            WebNavigator fallback(backend,cfg,[]{return false;});mode(fallback,kind);auto old=fallbacks;
            fallback.key("f");until([&]{return fallbacks>old;});pause(30);
            check(fallbacks==old+1,"Editor/error/startup fallback was duplicated");
        }
        {
            WebNavigator changed(backend,cfg,[]{return false;});mode(changed,"late");auto old=actions;
            changed.key("f");windowId="other";until([&]{return changed.pendingKey.isEmpty();});
            check(actions==old,"Changed window executed a command");windowId="fixture";
        }
        puts("PASS: idle Chrome makes zero queries; cold commands, worker reuse, deadlines, replay, retry and window boundaries");
    }
};
int main(int argc,char **argv){
    if(argc==2&&QByteArray(argv[1])=="--worker"){
        auto mode=qEnvironmentVariable("GIKEY_TEST_WEB_MODE");if(mode=="crash")return 1;if(mode=="slow-ready")QThread::msleep(700);
        std::cout<<"{\"ready\":true}\n"<<std::flush;std::string line;int n=0;
        while(std::getline(std::cin,line)){
            auto r=QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();++n;
            if(mode=="late")QThread::msleep(n==1?750:10000);
            QJsonObject value{{"request_id",r["request_id"]},{"safe",true},{"focus","body"},{"document","page"},{"viewport",QJsonArray{0,0,800,600}},{"scrollPoint",QJsonArray{400,300}}};
            if((mode=="retry"&&n==1)||mode=="error")value={{"request_id",r["request_id"]},{"error","temporary accessibility timeout"}};
            if(mode=="unknown")value={{"request_id",r["request_id"]},{"safe",false}};
            if(mode=="editor")value={{"request_id",r["request_id"]},{"textInput",true}};
            std::cout<<QJsonDocument(value).toJson(QJsonDocument::Compact).constData()<<'\n'<<std::flush;
        }return 0;
    }
    QApplication q(argc,argv);try{WebNavigatorWorkerTest::run();return 0;}catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
