// SPDX-License-Identifier: GPL-2.0-or-later
#include "web_navigator.h"
#include "platform/native.h"
#include "platform/web_navigation.h"
#include "platform/terminal_targets.h"
#include "logging.h"
#include <QApplication>
#include <algorithm>
WebNavigator::WebNavigator(Backend &b,const Config &c,std::function<bool()> active):backend(b),cfg(c),hintsActive(std::move(active)){
    if(!cfg.webAuto)return;
    connect(&worker,&QProcess::readyReadStandardOutput,this,&WebNavigator::receive);
    connect(&worker,&QProcess::readyReadStandardError,this,[this]{worker.readAllStandardError();});
    connect(&worker,&QProcess::finished,this,[this]{failed();});
    connect(&worker,&QProcess::errorOccurred,this,[this]{failed();});
    connect(&timer,&QTimer::timeout,this,&WebNavigator::poll);timer.start(200);
}
WebNavigator::~WebNavigator(){timer.stop();worker.blockSignals(true);worker.kill();worker.waitForFinished(1000);try{disarm();}catch(...){} }
void WebNavigator::disarm(bool stopHold,bool replayText){backend.setWebContext({},{{"stop_hold",stopHold},{"replay_text",replayText}});armedContext={};armedWindow={};}
void WebNavigator::failed(){
    ready=false;waiting=false;buffer.clear();
    if(!retryClock.isValid()||retryClock.elapsed()>=retryDelayMs){restartFailures=std::min(restartFailures+1,7);retryDelayMs=std::min(60000,1000*(1<<(restartFailures-1)));retryClock.restart();}
    if(!pendingKey.isEmpty()){backend.webAction(pendingKey,cfg.steps,false,true);pendingKey.clear();}
    disarm();
}
void WebNavigator::poll(){
    try{
        if(waiting){
            if(elapsed.elapsed()>500&&!expired){expired=true;if(!pendingKey.isEmpty())backend.webAction(pendingKey,cfg.steps,false,true);pendingKey.clear();disarm();logEvent("web.reply_expired",{},"debug");}
            if(elapsed.elapsed()>std::max(1000,cfg.timeoutMs)){failed();worker.kill();}
            return;
        }
        if(hintsActive()||QApplication::activeModalWidget()){disarm();return;}
        auto w=backend.snapshot();
        // A native terminal viewport has its own validated hint/scroll path.
        // Do not walk its accessibility tree five times a second looking for
        // a browser document while the app is otherwise idle.
        if(!supportedWebBrowser(w)||terminalViewport(w)){disarm();return;}
        if(!ready){
            if(worker.state()==QProcess::NotRunning){
                if(retryClock.isValid()&&retryClock.elapsed()<retryDelayMs)return;
                worker.setProgram(QCoreApplication::applicationFilePath());worker.setArguments({"--worker"});elapsed.restart();worker.start();
            }else if(elapsed.isValid()&&elapsed.elapsed()>std::max(1000,cfg.timeoutMs)){failed();worker.kill();}
            return;
        }
        send(false);
    }catch(const std::exception &e){logEvent("web.poll_failed",{{"error",QString::fromUtf8(e.what())}},"debug");failed();}
}
void WebNavigator::key(const QString &key){
    if(!cfg.webAuto||webKeyAction(key,cfg.webUp,cfg.webDown,cfg.webClose,cfg.webBack,cfg.webPrevTab,cfg.webNextTab,cfg.webReopen,cfg.webReload)==WebKeyAction::None)return;
    pendingKey=key;pendingElapsed.restart();validationRetries=0;
    if(!ready||hintsActive()||QApplication::activeModalWidget()){backend.webAction(key,cfg.steps,false,true);pendingKey.clear();disarm();return;}
    if(!waiting)send(true);
}
void WebNavigator::send(bool action){
    requestWindow=backend.snapshot();verifying=action;
    if(action&&!sameWindow(armedWindow,requestWindow)){backend.webAction(pendingKey,cfg.steps,false,true);pendingKey.clear();disarm();return;}
    requestId="web-"+QString::number(++sequence);
    QJsonObject request{{"operation","web-context"},{"request_id",requestId},{"window",requestWindow},{"budget_ms",250}};
    waiting=true;expired=false;elapsed.restart();worker.write(QJsonDocument(request).toJson(QJsonDocument::Compact)+'\n');
}
void WebNavigator::receive(){
    buffer+=worker.readAllStandardOutput();
    while(buffer.contains('\n')){
        auto index=buffer.indexOf('\n');const auto result=QJsonDocument::fromJson(buffer.left(index)).object();buffer.remove(0,index+1);
        if(result["ready"].toBool()){ready=true;continue;}
        if(!waiting||result["request_id"].toString()!=requestId)continue;
        waiting=false;
        // The input lease has expired; drain the reply without rearming input
        // or reconnecting to every accessible application in the session.
        if(expired||elapsed.elapsed()>500){if(!pendingKey.isEmpty())backend.webAction(pendingKey,cfg.steps,false,true);pendingKey.clear();disarm();continue;}
        restartFailures=0;retryDelayMs=0;retryClock.invalidate();
        auto state=result["error"].toString(result["textInput"].toBool()?"text-input":result["safe"].toBool()?"body":result["reason"].toString("unavailable"));
        if(state!=lastContextState){lastContextState=state;logEvent("web.context",{{"state",state},{"window",logWindow(requestWindow)},{"focus_role",result["focusRole"]},{"focus_path",result["focusPath"]}},"debug");}
        try{
            if(verifying){
                bool fresh=elapsed.elapsed()<=500&&!hintsActive()&&!QApplication::activeModalWidget()&&sameWindow(requestWindow,backend.snapshot());
                // A short accessibility timeout must not discard the physical
                // hold. Retry the owned command within its original deadline.
                if(fresh&&transientWebContext(result)&&pendingElapsed.isValid()&&pendingElapsed.elapsed()<750&&validationRetries++<2){send(true);continue;}
                auto decision=webDisposition(armedContext,result,rectFromJson(requestWindow["clientBox"]),fresh);
                bool safe=decision==WebDisposition::Execute,text=decision==WebDisposition::ReplayText;
                auto actionKey=pendingKey;bool delivered=backend.webAction(pendingKey,cfg.steps,text,decision==WebDisposition::Drop,result);
                logEvent("web.action",{{"key",pendingKey},{"replayed",text},{"discarded",decision==WebDisposition::Drop},{"delivered",delivered}});
                pendingKey.clear();
                if(safe&&delivered&&sameWindow(requestWindow,backend.snapshot())){
                    if(webScrollKey(actionKey,cfg.webUp,cfg.webDown,cfg.webClose,cfg.webBack,cfg.webPrevTab,cfg.webNextTab,cfg.webReopen,cfg.webReload)){
                        armedWindow=requestWindow;armedContext=result;backend.setWebContext(armedWindow,armedContext);timer.start(200);
                    }else send(false); // Keep ownership while the new tab/page is checked.
                }else disarm(true,text);
            }else if(!pendingKey.isEmpty())send(true);
            else if(elapsed.elapsed()<=500&&!hintsActive()&&!QApplication::activeModalWidget()&&sameWindow(requestWindow,backend.snapshot())&&webContextSafe(result,rectFromJson(requestWindow["clientBox"]))){armedWindow=requestWindow;armedContext=result;backend.setWebContext(armedWindow,armedContext);}
            else if(elapsed.elapsed()<=500&&!hintsActive()&&!QApplication::activeModalWidget()&&sameWindow(armedWindow,requestWindow)&&sameWindow(requestWindow,backend.snapshot())&&armedContext["safe"].toBool()&&transientWebContext(result)){
                // Missing evidence does not erase a held key. Keep only the
                // existing bounded motion/capture lease; no failure renews it.
                backend.setWebContext({},{{"refresh_failed",true}});
            }
            else disarm(true,elapsed.elapsed()<=500&&sameWindow(requestWindow,backend.snapshot())&&result["textInput"].toBool());
        }catch(const std::exception &e){logEvent("web.reply_failed",{{"error",QString::fromUtf8(e.what())}},"debug");failed();}
    }
}
