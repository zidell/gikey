// SPDX-License-Identifier: GPL-2.0-or-later
#include "app.h"
#include "logging.h"
#include <QDesktopServices>
#include <QUrl>
#include "settings.h"
#include "platform/native.h"
#include <QMessageBox>
#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainter>
#include <algorithm>
#include <cstdio>
#include <csignal>
static volatile std::sig_atomic_t stopRequested=0;
static void stopSignal(int){stopRequested=1;}
App::App(const Config &config,const QString &file):cfg(config),configPath(file){
#ifdef Q_OS_MACOS
    // Menu-bar icons use 18 logical points; keep a sharp 2x image and fill the
    // available height instead of shrinking the glyph with transparent padding.
    QPixmap pix(36,36);pix.setDevicePixelRatio(2);pix.fill(Qt::transparent);{QPainter p(&pix);p.setRenderHint(QPainter::Antialiasing);p.setPen(Qt::NoPen);p.setBrush(cfg.clickColor);p.drawRoundedRect(QRectF(0,0,18,18),4,4);p.setPen(Qt::black);QFont font("monospace");font.setPixelSize(13);font.setBold(true);p.setFont(font);p.drawText(QRectF(0,0,18,18),Qt::AlignCenter,"G");}
#else
    QPixmap pix(32,32);pix.fill(Qt::transparent);{QPainter p(&pix);p.setPen(Qt::NoPen);p.setBrush(cfg.clickColor);p.drawRoundedRect(QRect(2,4,28,24),5,5);p.setPen(Qt::black);p.setFont(QFont("monospace",14,QFont::Bold));p.drawText(pix.rect(),Qt::AlignCenter,"G");}
#endif
    tray.setIcon(QIcon(pix));statusAction=menu.addAction("준비 · "+cfg.triggerText());statusAction->setEnabled(false);menu.addSeparator();
    // Overlays are per screen. Rebuild after the screen list settles; the
    // removed QScreen is already deleted or about to be.
    auto screensChanged=[this]{QTimer::singleShot(0,this,&App::syncOverlays);};
    connect(qApp,&QGuiApplication::screenAdded,this,screensChanged);connect(qApp,&QGuiApplication::screenRemoved,this,screensChanged);
    connect(menu.addAction("설정…"),&QAction::triggered,this,&App::openSettings);
    connect(menu.addAction("권한 확인…"),&QAction::triggered,this,&App::openPermissions);
    connect(menu.addAction("로그 폴더 열기…"),&QAction::triggered,this,[]{QDesktopServices::openUrl(QUrl::fromLocalFile(logDirectory()));});
    menu.addSeparator();
    connect(menu.addAction("종료"),&QAction::triggered,qApp,&QApplication::quit);tray.setContextMenu(&menu);tray.show();
    connect(&worker,&QProcess::readyReadStandardOutput,this,&App::receive);
    connect(&browserWorker,&QProcess::readyReadStandardOutput,this,&App::receiveBrowser);
    connect(&browserWorker,&QProcess::readyReadStandardError,this,[this]{browserWorker.readAllStandardError();});
    connect(&browserWorker,&QProcess::finished,this,[this]{browserReady=false;browserBuffer.clear();browserInFlightId.clear();browserDeadline.stop();});
    connect(&worker,&QProcess::readyReadStandardError,this,[this]{auto data=worker.readAllStandardError();logEvent("worker.stderr",{{"message",QString::fromUtf8(data).left(4096)}},"warning");fwrite(data.constData(),1,data.size(),stderr);});
    connect(&worker,&QProcess::finished,this,[this](int exitCode,QProcess::ExitStatus status){
        logEvent("worker.stopped",{{"exit_code",exitCode},{"crashed",status==QProcess::CrashExit},{"request_id",currentRequestId},{"busy",busy}});
        workerDeadline.stop();workerReady=false;buffer.clear();if(closing)return;
        if(busy)cancel("접근성 프로세스가 종료되었습니다");
        workerCrashStreak=std::min(workerCrashStreak+1,7);
        auto retryMs=std::min(60000,1000*(1<<(workerCrashStreak-1)));
        logEvent("worker.recovery_delayed",{{"retry_ms",retryMs}},"warning");
        QTimer::singleShot(retryMs,this,[this]{if(!closing)startWorker();});
    });
    connect(&worker,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){if(e==QProcess::FailedToStart){report("접근성 프로세스 시작 실패");qApp->quit();}});
    timeout.setSingleShot(true);connect(&timeout,&QTimer::timeout,this,[this]{logEvent("query.timeout",{{"request_id",currentRequestId},{"timeout_ms",cfg.timeoutMs}},"error");cancel("접근성 조회 시간 초과");});
    // Cancelling the UI does not cancel a synchronous native query. Keep its
    // deadline alive while draining the reply, and restart only if it stalls.
    workerDeadline.setSingleShot(true);connect(&workerDeadline,&QTimer::timeout,this,[this]{logEvent("worker.unresponsive",{},"warning");workerReady=false;worker.kill();});
    browserDeadline.setSingleShot(true);connect(&browserDeadline,&QTimer::timeout,this,[this]{auto id=browserRequestId;browserReady=false;browserPending={};browserRequestId.clear();browserWorker.kill();if(!id.isEmpty())receiveData({{"request_id",id},{"stage",id==stagedRequestId?"browser":"validate"},{"error","브라우저 컨트롤 조회 시간 초과"}});});
    connect(&heartbeat,&QTimer::timeout,this,[this]{
        if(stopRequested){qApp->quit();return;}
        try{if(backend)backend->heartbeat();}catch(const std::exception &e){report(QString::fromUtf8(e.what()));qApp->quit();}
    });heartbeat.start(250);
    permissionRetry.setInterval(1500);
    connect(&permissionRetry,&QTimer::timeout,this,[this]{
        if(backend){permissionRetry.stop();return;}
        if(!QApplication::activeModalWidget()&&permissionsReady()){
            permissionRetry.stop();initializeBackend();
        }
    });
    std::signal(SIGINT,stopSignal);std::signal(SIGTERM,stopSignal);report("시작하는 중…");
    QTimer::singleShot(0,this,[this]{
#ifdef Q_OS_MACOS
        // Register Input Monitoring before Accessibility can satisfy the same
        // event-listening capability without creating a visible TCC row.
        requestNativePermission("input");
#endif
        if(!permissionsReady()){report("권한 승인 필요 · 트레이의 권한 확인 메뉴");if(!showPermissionGuide()){permissionRetry.start();return;}}initializeBackend();
    });
}
App::~App(){
    logEvent("app.stopping");closing=true;heartbeat.stop();timeout.stop();permissionRetry.stop();disconnect(backend.get(),nullptr,this,nullptr);
    browserWorker.blockSignals(true);browserWorker.kill();browserWorker.waitForFinished(1000);worker.blockSignals(true);worker.kill();worker.waitForFinished(1000);webNavigator.reset();backend.reset();
}
void App::report(const QString &s){logEvent("app.status",{{"message",s}});auto b=s.toUtf8();fprintf(stdout,"%s\n",b.constData());fflush(stdout);if(statusAction)statusAction->setText(s);tray.setToolTip("Gikey · "+s);}
void App::startWorker(){if(!backend)return;if(worker.state()!=QProcess::NotRunning)return;buffer.clear();workerReady=false;worker.setProgram(QCoreApplication::applicationFilePath());worker.setArguments({"--worker"});logEvent("worker.starting");workerDeadline.start(std::max(1000,cfg.timeoutMs));worker.start();}
void App::cancel(const QString &reason){
    coordinateGrid.clear();
    logEvent("mode.cancel",{{"reason",reason},{"request_id",currentRequestId},{"busy",busy},{"targets",targets.size()},{"scroll_mode",selected.has_value()}},reason.isEmpty()?"debug":"warning");
    browserPending={};browserRequestId.clear();browserTargetIds.clear();
    ++noticeGeneration;noticeVisible=false;newTab=false;currentRequestId.clear();stagedRequestId.clear();
    for(auto &o:overlays)o->clear();targets.clear();prefix.clear();selected.reset();wanted.reset();timeout.stop();
    busy=false;
    if(backend)backend->cancel();if(!reason.isEmpty()){report(reason);showNotice(reason);}
}
void App::inputEvent(QString type,QString k){
    try{
        if(type=="cancel"){logEvent("input.cancel_received",{{"reason",k}});if(noticeVisible&&!busy&&targets.isEmpty()&&!selected)return;if(!k.isEmpty())fprintf(stderr,"cancel: %s\n",qPrintable(k));cancel();return;}
        if(type=="trigger"){
            coordinateGrid.clear();
            ++noticeGeneration;noticeVisible=false;newTab=false;logEvent("trigger.received");
            for(auto &o:overlays)o->clear();targets.clear();prefix.clear();selected.reset();wanted.reset();
            browserPending={};browserRequestId.clear();browserTargetIds.clear();stagedRequestId.clear();window=backend->snapshot();logEvent("window.selected",logWindow(window));started.start();for(auto &o:overlays)o->display({},"","요소 확인 중…");request();
        }else if(type=="key")key(k);
        else if(type=="web-key"&&webNavigator)webNavigator->key(k);
    }catch(const std::exception &e){try{cancel(QString::fromUtf8(e.what()));}catch(...){qApp->quit();}}
}
void App::request(const std::optional<Target> &target){
    if(!workerReady||busy){cancel("접근성 준비 중입니다. 다시 시도하세요");return;}
    QJsonObject data{{"window",window},{"budget_ms",std::max(50,cfg.timeoutMs-100)}};
    currentRequestId=QString::number(QCoreApplication::applicationPid())+"-"+QString::number(++requestSequence);data["request_id"]=currentRequestId;
    auto available=cfg.alphabet;if(cfg.webAuto&&available.size()>=3)data["page_priority"]=true;
    wanted=target;if(wanted)data["wanted"]=wanted->json();busy=true;
    logEvent("query.sent",{{"request_id",currentRequestId},{"operation",wanted?"validate":"collect"},{"window",logWindow(window)},{"target_id",wanted?wanted->id:QString()}});
    if(wanted&&browserTargetIds.contains(wanted->id))sendBrowser(data);else {workerReady=false;workerDeadline.start(cfg.timeoutMs);worker.write(QJsonDocument(data).toJson(QJsonDocument::Compact)+'\n');}timeout.start(cfg.timeoutMs);
}
void App::receive(){
    buffer+=worker.readAllStandardOutput();
    while(buffer.contains('\n')){auto n=buffer.indexOf('\n');auto data=QJsonDocument::fromJson(buffer.left(n)).object();buffer.remove(0,n+1);workerDeadline.stop();workerReady=true;if(!data["ready"].toBool())workerCrashStreak=0;receiveData(data);}
}
void App::sendBrowser(const QJsonObject &data){
    browserRequestId=data["request_id"].toString();
    browserPending=data;dispatchBrowser();
    if(browserWorker.state()==QProcess::NotRunning){browserWorker.setProgram(QCoreApplication::applicationFilePath());browserWorker.setArguments({"--worker"});browserDeadline.start(cfg.timeoutMs);browserWorker.start();}
}
void App::dispatchBrowser(){
    if(!browserReady||!browserInFlightId.isEmpty()||browserPending.isEmpty())return;
    browserInFlightId=browserPending["request_id"].toString();browserDeadline.start(cfg.timeoutMs);
    browserWorker.write(QJsonDocument(browserPending).toJson(QJsonDocument::Compact)+'\n');browserPending={};
}
void App::receiveBrowser(){
    browserBuffer+=browserWorker.readAllStandardOutput();
    while(browserBuffer.contains('\n')){auto n=browserBuffer.indexOf('\n');auto data=QJsonDocument::fromJson(browserBuffer.left(n)).object();browserBuffer.remove(0,n+1);
        if(data["ready"].toBool()){browserReady=true;browserDeadline.stop();dispatchBrowser();continue;}
        if(data["request_id"].toString()==browserInFlightId){browserDeadline.stop();browserInFlightId.clear();}
        if(data["request_id"].toString()==browserRequestId)browserRequestId.clear();receiveData(data);dispatchBrowser();
    }
}
void App::receiveData(const QJsonObject &data){
        if(data["ready"].toBool()){workerReady=true;report("준비 · "+cfg.triggerText());return;}
        if(data["stage"]=="browser"&&data["request_id"].toString()==stagedRequestId){
            if(!busy&&!coordinateGrid.active()&&!targets.isEmpty()&&!selected&&!data.contains("error")){QVector<Target> controls;for(auto value:data["targets"].toArray()){auto target=Target::fromJson(value.toObject());if(std::any_of(targets.cbegin(),targets.cend(),[&](const auto &existing){return existing.id==target.id;}))continue;browserTargetIds.insert(target.id);controls.append(target);}targets=assignWebTargets(targets,controls,cfg.alphabet);draw();}
            stagedRequestId.clear();return;
        }
        if(!busy||data["request_id"].toString()!=currentRequestId){logEvent("worker.stale_reply",{{"request_id",data["request_id"]}},"warning");return;}
        logEvent("query.reply",{{"request_id",currentRequestId},{"error",data["error"]},{"error_code",data["error_code"]},{"query_ms",data["query_ms"]},{"visited",data["visited"]},{"raw_targets",data["targets"].toArray().size()}},data.contains("error")?"error":"debug");busy=false;timeout.stop();
        try{
            require(!data.isEmpty(),"접근성 응답 형식 오류");
            if(data.contains("error")&&!wanted&&QStringList{"a11y_app_not_registered","a11y_window_not_exposed"}.contains(data["error_code"].toString())){
                if(!backend||!backend->ready()){cancel();return;}
                coordinateGrid.start(rectFromJson(window["clientBox"]),cfg.alphabet);
                logEvent("hints.coordinate_fallback",{{"request_id",currentRequestId},{"reason",data["error_code"]}});
                report("앱이 접근성 요소를 제공하지 않음 · 좌표 선택 모드");draw();return;
            }
            require(!data.contains("error"),data["error"].toString());
            if(wanted){auto t=*wanted;wanted.reset();perform(t);return;}
            QVector<Target> candidates;for(auto v:data["targets"].toArray())candidates.append(Target::fromJson(v.toObject()));
            if(data["stage"]=="web"){stagedRequestId=currentRequestId;targets=assignWebTargets(candidates,{},cfg.alphabet);}
            else targets=cleanAndAssign(candidates,cfg.alphabet);
            QJsonArray metadata;int scrolls=0;for(auto &t:targets){if(t.kind=="scroll")++scrolls;if(metadata.size()<64)metadata.append(QJsonObject{{"id",t.id},{"role",t.role},{"kind",t.kind},{"code",t.code},{"box",rectToJson(t.box)}});}
            logEvent("targets.assigned",{{"request_id",currentRequestId},{"raw",candidates.size()},{"filtered",targets.size()},{"scroll_regions",scrolls},{"target_metadata",metadata}});
            if(!backend->ready()){logEvent("mode.ready_rejected",{{"request_id",currentRequestId}},"warning");cancel();return;}
            const bool titleOnly=!targets.isEmpty()&&std::all_of(targets.cbegin(),targets.cend(),[](const auto &t){return t.role=="title bar button";});
            const bool parsec=QStringList{"parsecd","parsecd.exe","parsec","parsec.exe","com.parsecgaming.parsec"}.contains(window["app"].toString(),Qt::CaseInsensitive);
            // Keep the decoration hints available via Backspace at the grid root.
            if(targets.isEmpty()||(parsec&&titleOnly))coordinateGrid.start(rectFromJson(window["clientBox"]),cfg.alphabet);
            if(data["stage"]=="web")sendBrowser({{"operation",data["supplement"].toBool()?"web-supplement":"browser-controls"},{"window",window},{"budget_ms",cfg.timeoutMs-100},{"request_id",stagedRequestId}});
            logEvent("hints.presented",{{"request_id",currentRequestId},{"targets",targets.size()},{"elapsed_ms",started.elapsed()}});
            if(coordinateGrid.active())report(titleOnly?"Parsec 좌표 선택 · Backspace로 창 버튼":"접근성 요소 없음 · 좌표 선택 모드");
            else if(titleOnly)report("창 버튼만 인식 · Backspace로 내부 좌표 선택");
            else report(QString("%1개 · %2ms (접근성 %3ms)").arg(targets.size()).arg(started.elapsed()).arg(data["query_ms"].toInt())+(data["source"]=="native-terminal-viewport"?" · 터미널 전체 스크롤":"")+(data.contains("notice")?" · "+data["notice"].toString():QString()));draw();
        }catch(const std::exception &e){cancel(QString::fromUtf8(e.what()));}
}
void App::draw(){
    if(coordinateGrid.active()){
        auto status=QString("좌표 선택 · 영역 문자로 좁히면 클릭 · Backspace 이전 · Esc 취소 · %1단계").arg(coordinateGrid.depth()+1);
        for(auto &o:overlays)o->displayCoordinates(coordinateGrid.region(),coordinateGrid.cells(),prefix,status);return;
    }
    QString status=selected?QString("SCROLL · %1 ↑ / %2 ↓ · Esc 취소").arg(cfg.up.toUpper(),cfg.down.toUpper()):prefix.toUpper()+(newTab?" · 주황 새 탭 열고 전환":" · 노랑 클릭")+" / 파랑 스크롤 · Shift 전환 · Esc 취소";
    if(!selected){bool chromeOnly=!targets.isEmpty()&&std::all_of(targets.cbegin(),targets.cend(),[](auto &t){return t.role=="title bar button";});status+=(chromeOnly?" · 내부 요소 미제공 · Backspace 좌표 선택":" · Backspace 좌표 선택");}
    for(auto &o:overlays)o->display(selected?QVector<Target>{}:targets,prefix,status,selected,newTab);
}
void App::key(const QString &k){
    logEvent("hint.key",{{"hint_key",k},{"prefix",prefix},{"scroll_mode",selected.has_value()}},"debug");
    if(busy){if(selected&&(k==cfg.up||k==cfg.down))return;cancel("처리 중 추가 입력으로 취소");return;}
    if(!coordinateGrid.active()&&!selected&&targets.isEmpty())return;
    if(coordinateGrid.active()){
        if(k=="backspace"){
            if(!prefix.isEmpty())prefix.chop(1);
            else if(!coordinateGrid.back()){coordinateGrid.clear();if(targets.isEmpty()){cancel();return;}}
            draw();return;
        }
        if(k.size()!=1||!cfg.alphabet.contains(k))return;
        auto next=prefix+k;auto cells=coordinateGrid.cells();
        if(!std::any_of(cells.cbegin(),cells.cend(),[&](auto &t){return t.code.startsWith(next);}))return;
        prefix=next;
        if(coordinateGrid.choose(prefix)){
            prefix.clear();
            if(coordinateGrid.precise()){
                auto point=coordinateGrid.region().center();for(auto &o:overlays)o->clear();
                if(!backend->coordinateClick(point)){cancel("좌표 선택 대상 또는 창이 변경되었습니다");return;}
                logEvent("action.coordinate_click_sent",{{"request_id",currentRequestId},{"point",QJsonArray{point.x(),point.y()}},{"depth",coordinateGrid.depth()}});
                coordinateGrid.clear();targets.clear();newTab=false;report("좌표 클릭 완료 · "+cfg.triggerText());return;
            }
        }
        draw();return;
    }
    if(k=="toggle-click"){if(!selected){newTab=!newTab;draw();}return;}
    if(selected){
        if(k==cfg.up||k==cfg.down){scrollDirection=k==cfg.up?-1:1;request(selected);}
        else if(k=="backspace")cancel(cfg.triggerText()+"로 다시 선택하세요");return;
    }
    if(k=="backspace"){
        if(prefix.isEmpty()){
            try{coordinateGrid.start(rectFromJson(window["clientBox"]),cfg.alphabet);newTab=false;stagedRequestId.clear();draw();}
            catch(const std::exception &e){cancel(QString::fromUtf8(e.what()));}
            return;
        }
        prefix.chop(1);
    }
    else if(cfg.alphabet.contains(k)&&k.size()==1){QString next=prefix+k;bool exists=std::any_of(targets.cbegin(),targets.cend(),[&](auto &t){return t.code.startsWith(next);});if(!exists)return;prefix=next;}
    else return;
    for(auto &t:targets)if(t.code==prefix){scrollDirection=0;request(t);return;}draw();
}
void App::perform(const Target &t){
    logEvent("action.request",{{"request_id",currentRequestId},{"target_id",t.id},{"kind",t.kind},{"role",t.role},{"box",rectToJson(t.box)},{"scroll_direction",scrollDirection}});
    if(t.kind=="scroll"){
        selected=t;prefix.clear();
        if(scrollDirection){auto p=t.box.center();require(backend->act(p,scrollDirection*cfg.steps),"스크롤 대상 또는 창이 변경되었습니다");}
        logEvent("scroll.mode",{{"request_id",currentRequestId},{"target_id",t.id},{"direction",scrollDirection}});draw();
    }else{
        for(auto &o:overlays)o->clear();auto p=t.box.center();
#ifdef Q_OS_MACOS
        bool delivered=t.role=="terminal pane frame"?backend->coordinateClick(p):backend->act(p,0,newTab);
#else
        bool delivered=backend->act(p,0,t.role=="terminal pane frame"?false:newTab);
#endif
        require(delivered,"클릭 대상 또는 창이 변경되었습니다");logEvent("action.click_sent",{{"request_id",currentRequestId},{"target_id",t.id}});targets.clear();prefix.clear();newTab=false;report("클릭 완료 · "+cfg.triggerText());
    }
}

void App::initializeBackend(){
    permissionRetry.stop();
    if(backend)return;
    try{
        logEvent("backend.starting");backend=std::make_unique<Backend>(cfg);connect(backend.get(),&Backend::inputEvent,this,&App::inputEvent);
        connect(backend.get(),&Backend::diagnostic,this,[](QString event,QJsonObject fields){logEvent(event,fields,"debug");});logEvent("backend.ready");
        for(auto screen:QApplication::screens())overlays.push_back(std::make_unique<Overlay>(screen,cfg));
        webNavigator=std::make_unique<WebNavigator>(*backend,cfg,[this]{return busy||coordinateGrid.active()||!targets.isEmpty()||selected.has_value();});
        startWorker();report("접근성 초기화 중…");
    }catch(const std::exception &e){webNavigator.reset();backend.reset();overlays.clear();report(QString::fromUtf8(e.what()));QMessageBox::warning(nullptr,"Gikey 시작 안내",QString::fromUtf8(e.what()));}
}
void App::syncOverlays(){
    if(!backend)return;
    logEvent("screens.changed",{{"screens",int(QApplication::screens().size())}});
    if(busy||coordinateGrid.active()||!targets.isEmpty()||selected.has_value())cancel();
    overlays.clear();for(auto screen:QApplication::screens())overlays.push_back(std::make_unique<Overlay>(screen,cfg));
}
void App::resetEngine(){
    logEvent("backend.reset");
    cancel();closing=true;worker.kill();worker.waitForFinished(1000);worker.readAllStandardOutput();worker.readAllStandardError();buffer.clear();workerReady=false;webNavigator.reset();backend.reset();overlays.clear();closing=false;initializeBackend();
}
void App::openSettings(){
    try{cancel();SettingsDialog settings(configPath,cfg);if(settings.exec()==QDialog::Accepted){cfg=Config::load(configPath);resetEngine();}}
    catch(const std::exception &e){QMessageBox::warning(nullptr,"Gikey 설정",QString::fromUtf8(e.what()));}
}
void App::openPermissions(){
    try{cancel();permissionRetry.stop();if(showPermissionGuide()){if(!backend)initializeBackend();}else if(!backend)permissionRetry.start();}
    catch(const std::exception &e){QMessageBox::warning(nullptr,"Gikey 권한",QString::fromUtf8(e.what()));}
}

void App::showNotice(const QString &message){
    noticeVisible=true;auto generation=++noticeGeneration;
    for(auto &o:overlays)o->display({},"","Gikey · "+message);
    QTimer::singleShot(3500,this,[this,generation]{if(generation!=noticeGeneration)return;noticeVisible=false;for(auto &o:overlays)o->clear();});
}
