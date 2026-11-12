// SPDX-License-Identifier: GPL-2.0-or-later
#include "web_navigator.h"
#include <QApplication>
#include <QJsonDocument>
#include <QThread>
#include <iostream>

// A desktop-free backend: tests never acquire permissions or send real input.
struct Backend::Private {};
static QJsonObject context;
static int actions=0;
static QString appIdentity="fixture";
Backend::Backend(const Config &,bool):d(std::make_unique<Private>()){}
Backend::~Backend()=default;
QJsonObject Backend::snapshot(){return {{"app",appIdentity},{"pid",1},{"id","fixture"},{"box",QJsonArray{0,0,800,600}},{"clientBox",QJsonArray{0,0,800,600}}};}
void Backend::setWebContext(const QJsonObject &window,const QJsonObject &c){context=window.isEmpty()?QJsonObject{}:c;}
bool Backend::webAction(const QString &,int,bool,bool discard,const QJsonObject &){if(!discard)++actions;return true;}
static void check(bool b,const char *s){if(!b)throw std::runtime_error(s);}
template<class F> static void until(F done,int timeout=3000){QElapsedTimer t;t.start();while(!done()){check(t.elapsed()<timeout,"test timed out");QCoreApplication::processEvents();QThread::msleep(1);}}
struct WebNavigatorWorkerTest {
    static void run(){
        Config cfg;cfg.timeoutMs=1000;Backend backend(cfg);WebNavigator nav(backend,cfg,[]{return false;});nav.timer.stop();
        for(auto app:{"org.gikey.ghostty","org.kde.konsole","com.apple.Terminal","WindowsTerminal.exe"}){
            appIdentity=app;nav.poll();check(nav.worker.state()==QProcess::NotRunning,"terminal started a browser query worker");
        }appIdentity="fixture";
        nav.worker.setProgram(QCoreApplication::applicationFilePath());nav.worker.setArguments({"--worker"});nav.elapsed.start();nav.worker.start();
        until([&]{return nav.ready;});auto pid=nav.worker.processId();
        appIdentity="org.kde.konsole";context={{"safe",true}};
        const auto sequence=nav.sequence;
        for(int i=0;i<5;++i)nav.poll();
        check(nav.sequence==sequence&&!nav.waiting&&context.isEmpty(),"Konsole kept querying or retained web input with a ready worker");
        appIdentity="fixture";
        nav.send(false);nav.pendingKey="d";
        until([&]{return nav.elapsed.elapsed()>520;});nav.poll();
        check(nav.expired&&nav.waiting&&nav.ready,"soft expiry did not retain the in-flight worker");
        check(nav.pendingKey.isEmpty(),"expired input was retained");
        until([&]{return !nav.waiting;});
        check(nav.worker.processId()==pid&&nav.ready,"late response restarted worker");
        check(context.isEmpty()&&actions==0,"late response rearmed input or performed an action");
        nav.send(false);
        until([&]{nav.poll();return nav.worker.state()==QProcess::NotRunning;});
        check(!nav.ready&&nav.retryDelayMs>=1000,"stalled worker has no recovery backoff");
        nav.poll();check(nav.worker.state()==QProcess::NotRunning,"worker restarted during backoff");
        auto delay=nav.retryDelayMs;nav.failed();check(nav.retryDelayMs==delay,"duplicate failure doubled backoff");
        WebNavigator retryNav(backend,cfg,[]{return false;});retryNav.timer.stop();
        retryNav.worker.setProgram(QCoreApplication::applicationFilePath());retryNav.worker.setArguments({"--retry-worker"});retryNav.elapsed.start();retryNav.worker.start();
        until([&]{return retryNav.ready;});auto retryPid=retryNav.worker.processId();
        retryNav.send(false);until([&]{return !retryNav.waiting;});check(!context.isEmpty(),"Retry test failed to arm body");
        retryNav.key("f");until([&]{return !retryNav.waiting&&retryNav.pendingKey.isEmpty();});
        check(actions==1&&retryNav.validationRetries==1,"Transient validation discarded an owned scroll command instead of retrying");
        check(retryNav.worker.processId()==retryPid,"Transient validation restarted worker");
        puts("PASS: late replies drain without reconnecting/rearming input; stalled worker stops; recovery backs off");
    }
};
int main(int argc,char **argv){
    if(argc==2&&(QByteArray(argv[1])=="--worker"||QByteArray(argv[1])=="--retry-worker")){
        bool retry=QByteArray(argv[1])=="--retry-worker";
        std::cout<<"{\"ready\":true}\n"<<std::flush;std::string line;int n=0;
        while(std::getline(std::cin,line)){
            auto r=QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();++n;
            if(retry){
                QJsonObject value{{"request_id",r["request_id"]},{"safe",true},{"focus","body"},{"document","page"},{"viewport",QJsonArray{0,0,800,600}},{"scrollPoint",QJsonArray{400,300}}};
                if(n==2)value={{"request_id",r["request_id"]},{"error","temporary accessibility timeout"}};
                std::cout<<QJsonDocument(value).toJson(QJsonDocument::Compact).constData()<<'\n'<<std::flush;continue;
            }
            QThread::msleep(n==1?750:10000);
            auto reply=QJsonDocument(QJsonObject{{"request_id",r["request_id"]},{"safe",true}}).toJson(QJsonDocument::Compact);
            std::cout<<reply.constData()<<'\n'<<std::flush;
        }return 0;
    }
    QApplication q(argc,argv);try{WebNavigatorWorkerTest::run();return 0;}catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
