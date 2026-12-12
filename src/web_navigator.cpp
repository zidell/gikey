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
void WebNavigator::fallback(const QString &reason){
    if(pendingKey.isEmpty())return;
    auto key=pendingKey;pendingKey.clear();
    bool delivered=backend.webAction(key,cfg.steps,true,true);
    logEvent("web.validation_fallback",{{"key",key},{"reason",reason},{"request_id",requestId},{"validation_ms",pendingElapsed.isValid()?pendingElapsed.elapsed():-1},{"action_accepted",delivered}});
}
void WebNavigator::failed(){
    logEvent("web.worker_failed",{{"process_error",int(worker.error())},{"exit_code",worker.exitCode()},{"exit_status",int(worker.exitStatus())},{"pending_key",pendingKey},{"request_id",requestId}},"debug");
    ready=false;waiting=false;buffer.clear();timer.stop();
    if(!retryClock.isValid()||retryClock.elapsed()>=retryDelayMs){restartFailures=std::min(restartFailures+1,7);retryDelayMs=std::min(60000,1000*(1<<(restartFailures-1)));retryClock.restart();}
    fallback("worker-failed");
    disarm();
}
void WebNavigator::poll(){
    if(pendingKey.isEmpty()&&!waiting&&(ready||worker.state()==QProcess::NotRunning)){timer.stop();return;}
    if(elapsed.elapsed()>500&&!expired){
        expired=true;fallback("reply-expired");
        disarm();logEvent("web.reply_expired",{},"debug");
    }
    if(elapsed.elapsed()>std::max(1000,cfg.timeoutMs)){failed();worker.kill();}
}
void WebNavigator::key(const QString &key){
    if(!cfg.webAuto||webKeyAction(key,cfg.webUp,cfg.webDown,cfg.webClose,cfg.webBack,cfg.webPrevTab,cfg.webNextTab,cfg.webReopen,cfg.webReload)==WebKeyAction::None)return;
    // Native adapters serialize physical presses and hold renewals.
    if(waiting||!pendingKey.isEmpty()){logEvent("web.validation_overlap",{{"key",key},{"pending_key",pendingKey},{"request_id",requestId}},"debug");backend.webAction(key,cfg.steps,true,true);return;}
    pendingKey=key;requestId.clear();pendingElapsed.restart();validationRetries=0;
    requestWindow=backend.snapshot();
    if(hintsActive()||QApplication::activeModalWidget()||!supportedWebBrowser(requestWindow)){
        fallback("hints-modal-or-unsupported-window");return;
    }
    if(ready){send();return;}
    if(retryClock.isValid()&&retryClock.elapsed()<retryDelayMs){fallback("worker-restart-backoff");return;}
    elapsed.restart();expired=false;timer.start(25);
    if(worker.state()==QProcess::NotRunning){worker.setProgram(QCoreApplication::applicationFilePath());worker.setArguments({"--worker"});worker.start();}
}
void WebNavigator::send(){
    if(pendingKey.isEmpty())return;
    if(!sameWindow(requestWindow,backend.snapshot())){fallback("window-changed-before-query");timer.stop();return;}
    requestId="web-"+QString::number(++sequence);
    QJsonObject request{{"operation","web-context"},{"request_id",requestId},{"window",requestWindow},{"budget_ms",250}};
    logEvent("web.validation_requested",{{"request_id",requestId},{"key",pendingKey},{"attempt",validationRetries+1},{"target_pid",requestWindow["pid"]},{"window_id",requestWindow["id"]}},"debug");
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
            if(fresh&&transientWebContext(result)&&pendingElapsed.elapsed()<500&&validationRetries<2){++validationRetries;logEvent("web.validation_retry",{{"request_id",requestId},{"reason",result["reason"]},{"error",result["error"]},{"diagnostic",result["diagnostic"]}},"debug");send();continue;}
            auto decision=webDisposition({},result,rectFromJson(requestWindow["clientBox"]),fresh);
            auto key=pendingKey;pendingKey.clear();
            bool text=decision==WebDisposition::ReplayText;
            bool delivered=backend.webAction(key,cfg.steps,text,decision==WebDisposition::Drop,result);
            logEvent("web.action",{{"request_id",requestId},{"fresh",fresh},{"attempts",validationRetries+1},{"key",key},{"replayed",text},{"discarded",decision==WebDisposition::Drop},{"delivered",delivered},
                {"safe",result["safe"]},{"textInput",result["textInput"]},{"reason",result["reason"]},
                {"focusRole",result["focusRole"]},{"focusPath",result["focusPath"]},{"diagnostic",result["diagnostic"]},{"error",result["error"]},{"validation_ms",pendingElapsed.elapsed()}});
        }catch(const std::exception &e){logEvent("web.reply_failed",{{"error",QString::fromUtf8(e.what())}},"debug");failed();}
    }
}
