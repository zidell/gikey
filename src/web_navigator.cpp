// SPDX-License-Identifier: GPL-2.0-or-later
#include "web_navigator.h"
#include "platform/native.h"
#include "platform/web_navigation.h"
#include "logging.h"
#include <QApplication>
#include <algorithm>
WebNavigator::WebNavigator(Backend &b,const Config &c,std::function<bool()> active):backend(b),cfg(c),hintsActive(std::move(active)){
    if(!cfg.webAuto)return;
    connect(&worker,&QProcess::readyReadStandardOutput,this,&WebNavigator::receive);
    connect(&worker,&QProcess::readyReadStandardError,this,[this]{worker.readAllStandardError();});
    connect(&worker,&QProcess::finished,this,[this]{failed();});
    connect(&worker,&QProcess::errorOccurred,this,[this]{failed();});
    // This timer only guards an owned request. No idle snapshots or queries.
    connect(&timer,&QTimer::timeout,this,&WebNavigator::poll);
}
WebNavigator::~WebNavigator(){timer.stop();worker.blockSignals(true);worker.kill();worker.waitForFinished(1000);try{disarm();}catch(...){} }
void WebNavigator::disarm(bool stopHold,bool replayText){backend.setWebContext({},{{"stop_hold",stopHold},{"replay_text",replayText}});}
void WebNavigator::failed(){
    ready=false;waiting=false;buffer.clear();timer.stop();
    if(!retryClock.isValid()||retryClock.elapsed()>=retryDelayMs){restartFailures=std::min(restartFailures+1,7);retryDelayMs=std::min(60000,1000*(1<<(restartFailures-1)));retryClock.restart();}
    if(!pendingKey.isEmpty()){auto key=pendingKey;pendingKey.clear();backend.webAction(key,cfg.steps,true,true);}
    disarm();
}
void WebNavigator::poll(){
    if(pendingKey.isEmpty()&&!waiting&&(ready||worker.state()==QProcess::NotRunning)){timer.stop();return;}
    if(elapsed.elapsed()>500&&!expired){
        expired=true;auto key=pendingKey;pendingKey.clear();
        if(!key.isEmpty())backend.webAction(key,cfg.steps,true,true);
        disarm();logEvent("web.reply_expired",{},"debug");
    }
    if(elapsed.elapsed()>std::max(1000,cfg.timeoutMs)){failed();worker.kill();}
}
void WebNavigator::key(const QString &key){
    if(!cfg.webAuto||webKeyAction(key,cfg.webUp,cfg.webDown,cfg.webClose,cfg.webBack,cfg.webPrevTab,cfg.webNextTab,cfg.webReopen,cfg.webReload)==WebKeyAction::None)return;
    // Native adapters serialize physical presses and hold renewals.
    if(waiting||!pendingKey.isEmpty()){backend.webAction(key,cfg.steps,true,true);return;}
    pendingKey=key;pendingElapsed.restart();validationRetries=0;
    requestWindow=backend.snapshot();
    if(hintsActive()||QApplication::activeModalWidget()||!supportedWebBrowser(requestWindow)){
        pendingKey.clear();backend.webAction(key,cfg.steps,true,true);return;
    }
    if(ready){send();return;}
    if(retryClock.isValid()&&retryClock.elapsed()<retryDelayMs){pendingKey.clear();backend.webAction(key,cfg.steps,true,true);return;}
    elapsed.restart();expired=false;timer.start(25);
    if(worker.state()==QProcess::NotRunning){worker.setProgram(QCoreApplication::applicationFilePath());worker.setArguments({"--worker"});worker.start();}
}
void WebNavigator::send(){
    if(pendingKey.isEmpty())return;
    if(!sameWindow(requestWindow,backend.snapshot())){auto key=pendingKey;pendingKey.clear();backend.webAction(key,cfg.steps,true,true);timer.stop();return;}
    requestId="web-"+QString::number(++sequence);
    QJsonObject request{{"operation","web-context"},{"request_id",requestId},{"window",requestWindow},{"budget_ms",250}};
    waiting=true;expired=false;elapsed.restart();timer.start(25);worker.write(QJsonDocument(request).toJson(QJsonDocument::Compact)+'\n');
}
void WebNavigator::receive(){
    buffer+=worker.readAllStandardOutput();
    while(buffer.contains('\n')){
        auto index=buffer.indexOf('\n');const auto result=QJsonDocument::fromJson(buffer.left(index)).object();buffer.remove(0,index+1);
        if(result["ready"].toBool()){ready=true;if(!pendingKey.isEmpty()&&!expired)send();else timer.stop();continue;}
        if(!waiting||result["request_id"].toString()!=requestId)continue;
        waiting=false;timer.stop();
        if(expired||pendingKey.isEmpty())continue;
        restartFailures=0;retryDelayMs=0;retryClock.invalidate();
        try{
            bool fresh=pendingElapsed.elapsed()<=750&&!hintsActive()&&!QApplication::activeModalWidget()&&sameWindow(requestWindow,backend.snapshot());
            if(fresh&&transientWebContext(result)&&pendingElapsed.elapsed()<500&&validationRetries++<2){send();continue;}
            auto decision=webDisposition({},result,rectFromJson(requestWindow["clientBox"]),fresh);
            auto key=pendingKey;pendingKey.clear();
            bool text=decision==WebDisposition::ReplayText;
            bool delivered=backend.webAction(key,cfg.steps,text,decision==WebDisposition::Drop,result);
            logEvent("web.action",{{"key",key},{"replayed",text},{"discarded",decision==WebDisposition::Drop},{"delivered",delivered},
                {"safe",result["safe"]},{"textInput",result["textInput"]},{"reason",result["reason"]},
                {"focusRole",result["focusRole"]},{"focusPath",result["focusPath"]},{"diagnostic",result["diagnostic"]},{"error",result["error"]},{"validation_ms",pendingElapsed.elapsed()}});
        }catch(const std::exception &e){logEvent("web.reply_failed",{{"error",QString::fromUtf8(e.what())}},"debug");failed();}
    }
}
