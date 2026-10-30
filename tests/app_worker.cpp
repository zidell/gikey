// SPDX-License-Identifier: GPL-2.0-or-later
#include "app.h"
#include <QApplication>
#include <QJsonDocument>
#include <QJsonArray>
#include <QThread>
#include <iostream>

static void check(bool value,const char *message){if(!value)throw std::runtime_error(message);}
template<class F> static void until(F done){
    QElapsedTimer elapsed;elapsed.start();
    while(!done()){
        check(elapsed.elapsed()<3000,"controller response timed out");
        QCoreApplication::processEvents();
        if(qEnvironmentVariableIntValue("GIKEY_WORKER_STRESS_ITERATIONS"))QThread::yieldCurrentThread();else QThread::msleep(1);
    }
}
struct AppWorkerTest {
    static void run(){
        Config config;config.timeoutMs=1000;
        App app(config,{});
        // Exercise the real controller without acquiring desktop permissions
        // or replacing the tray app. The child below is a protocol fixture.
        QCoreApplication::removePostedEvents(&app);
        app.worker.setProgram(QCoreApplication::applicationFilePath());
        app.worker.setArguments({"--worker"});app.worker.start();
        until([&]{return app.workerReady;});
        auto pid=app.worker.processId();
        app.request();app.cancel();
        check(app.workerDeadline.isActive(),"cancel removed the native query deadline");
        check(!app.workerReady,"cancel allowed another request before draining");
        until([&]{return app.workerReady;});
        check(!app.busy&&app.targets.isEmpty(),"cancelled reply restored hints");
        check(app.worker.processId()==pid,"normal cancel restarted native worker");
        app.request();until([&]{return app.workerReady;});
        check(app.worker.processId()==pid,"next query did not reuse native worker");

        app.sendBrowser({{"request_id","old"}});
        until([&]{return !app.browserInFlightId.isEmpty();});
        auto browserPid=app.browserWorker.processId();app.cancel();
        check(app.browserDeadline.isActive(),"cancel removed browser query deadline");
        app.sendBrowser({{"request_id","discarded-pending"}});
        app.busy=true;app.currentRequestId="latest";
        app.sendBrowser({{"request_id","latest"}});
        until([&]{return app.browserInFlightId=="latest";});
        check(app.busy&&app.currentRequestId=="latest","old browser reply cancelled the current request");
        until([&]{return app.browserRequestId.isEmpty();});
        check(app.browserWorker.processId()==browserPid,"normal cancel restarted browser worker");
        check(app.browserPending.isEmpty()&&app.browserInFlightId.isEmpty(),"browser queue did not drain");
        check(app.targets.isEmpty()&&!app.busy,"stale browser reply changed UI state");

        Target standard;standard.id="standard";standard.role="button";standard.box={10,10,30,30};
        Target custom=standard;custom.id="custom";custom.box={50,10,30,30};
        app.targets=assignWebTargets({standard},{},config.alphabet);
        auto firstCode=app.targets[0].code;
        app.stagedRequestId="supplement";
        app.receiveData({{"request_id","supplement"},{"stage","browser"},
                        {"targets",QJsonArray{standard.json(),custom.json()}}});
        check(app.targets.size()==2,"supplement duplicated an existing standard control");
        check(app.targets[0].id=="standard"&&app.targets[0].code==firstCode,"supplement reassigned a visible hint key");
        check(!app.browserTargetIds.contains("standard")&&app.browserTargetIds.contains("custom"),"supplement routed standard validation to the wrong worker");
        app.cancel();
        const int repetitions=qEnvironmentVariableIntValue("GIKEY_WORKER_STRESS_ITERATIONS");
        for(int i=0;i<repetitions;++i){
            app.request();app.cancel();until([&]{return app.workerReady;});
            app.sendBrowser({{"request_id",QString("stress-%1").arg(i)}});app.cancel();
            until([&]{return app.browserInFlightId.isEmpty()&&app.browserPending.isEmpty();});
            check(app.worker.processId()==pid&&app.browserWorker.processId()==browserPid,"repeated cancellation leaked/replaced a worker");
            check(!app.busy&&app.targets.isEmpty()&&app.buffer.isEmpty()&&app.browserBuffer.isEmpty(),"repeated cancellation retained pending state");
            if(i%1000==0){printf("stress iteration=%d controller=%lld worker=%lld browser=%lld\n",i,QCoreApplication::applicationPid(),pid,browserPid);fflush(stdout);}
        }

        app.sendBrowser({{"request_id","hung"},{"operation","hang"}});
        app.cancel();app.browserDeadline.start(40);
        until([&]{return app.browserWorker.state()==QProcess::NotRunning;});
        check(!app.browserReady,"hung browser worker remained ready");

        app.request();app.cancel();app.workerDeadline.start(20);
        until([&]{return app.worker.state()==QProcess::NotRunning;});
        check(!app.workerReady,"unresponsive native worker remained ready");
        puts("PASS: cancel drains replies, workers retain PIDs, latest browser request wins, stale replies stay inactive, cancelled deadlines still stop stalled workers");
    }
};
int main(int argc,char **argv){
    if(argc==2&&QByteArray(argv[1])=="--worker"){
        std::cout<<"{\"ready\":true}\n"<<std::flush;
        std::string line;
        while(std::getline(std::cin,line)){
            auto request=QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
            auto repetitions=qEnvironmentVariableIntValue("GIKEY_WORKER_STRESS_ITERATIONS");
            auto id=request["request_id"].toString();auto sequence=id.section('-',-1).toInt();
            bool fast=repetitions>0&&(id.startsWith("stress-")||(sequence>2&&sequence<=repetitions+2));
            if(request["operation"]=="hang")QThread::sleep(10);else if(!fast)QThread::msleep(120);
            auto reply=QJsonDocument(QJsonObject{{"request_id",request["request_id"]},{"error","fixture reply"}}).toJson(QJsonDocument::Compact);
            std::cout<<reply.constData()<<'\n'<<std::flush;
        }
        return 0;
    }
    QApplication q(argc,argv);
    try{AppWorkerTest::run();return 0;}
    catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
