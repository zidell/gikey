// SPDX-License-Identifier: GPL-2.0-or-later
#include "app.h"
#include "settings.h"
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
    QPixmap pix(32,32);pix.fill(Qt::transparent);{QPainter p(&pix);p.setPen(Qt::NoPen);p.setBrush(cfg.clickColor);p.drawRoundedRect(QRect(2,4,28,24),5,5);p.setPen(Qt::black);p.setFont(QFont("monospace",14,QFont::Bold));p.drawText(pix.rect(),Qt::AlignCenter,"G");}
    tray.setIcon(QIcon(pix));statusAction=menu.addAction("준비 · "+cfg.triggerLabel+" × 2");statusAction->setEnabled(false);menu.addSeparator();
    connect(menu.addAction("설정…"),&QAction::triggered,this,&App::openSettings);
    connect(menu.addAction("권한 확인…"),&QAction::triggered,this,&App::openPermissions);
    menu.addSeparator();
    connect(menu.addAction("종료"),&QAction::triggered,qApp,&QApplication::quit);tray.setContextMenu(&menu);tray.show();
    connect(&worker,&QProcess::readyReadStandardOutput,this,&App::receive);
    connect(&worker,&QProcess::readyReadStandardError,this,[this]{auto data=worker.readAllStandardError();fwrite(data.constData(),1,data.size(),stderr);});
    connect(&worker,&QProcess::finished,this,[this](int,QProcess::ExitStatus){
        workerReady=false;buffer.clear();if(closing)return;
        if(busy)cancel("접근성 프로세스가 종료되었습니다");
        QTimer::singleShot(100,this,[this]{if(!closing)startWorker();});
    });
    connect(&worker,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){if(e==QProcess::FailedToStart){report("접근성 프로세스 시작 실패");qApp->quit();}});
    timeout.setSingleShot(true);connect(&timeout,&QTimer::timeout,this,[this]{cancel("접근성 조회 시간 초과");});
    connect(&heartbeat,&QTimer::timeout,this,[this]{
        if(stopRequested){qApp->quit();return;}
        try{if(backend)backend->heartbeat();}catch(const std::exception &e){report(QString::fromUtf8(e.what()));qApp->quit();}
    });heartbeat.start(250);
    std::signal(SIGINT,stopSignal);std::signal(SIGTERM,stopSignal);report("시작하는 중…");
    QTimer::singleShot(0,this,[this]{if(!permissionsReady()){report("권한 승인 필요 · 트레이의 권한 확인 메뉴");if(!showPermissionGuide())return;}initializeBackend();});
}
App::~App(){
    closing=true;heartbeat.stop();timeout.stop();disconnect(backend.get(),nullptr,this,nullptr);
    worker.blockSignals(true);worker.kill();worker.waitForFinished(1000);backend.reset();
}
void App::report(const QString &s){auto b=s.toUtf8();fprintf(stdout,"%s\n",b.constData());fflush(stdout);if(statusAction)statusAction->setText(s);tray.setToolTip("Gikey · "+s);}
void App::startWorker(){if(!backend)return;if(worker.state()!=QProcess::NotRunning)return;buffer.clear();workerReady=false;worker.setProgram(QCoreApplication::applicationFilePath());worker.setArguments({"--worker"});worker.start();}
void App::cancel(const QString &reason){
    for(auto &o:overlays)o->clear();targets.clear();prefix.clear();selected.reset();wanted.reset();timeout.stop();
    bool interrupted=busy;busy=false;
    if(interrupted){workerReady=false;worker.kill();}
    if(backend)backend->cancel();if(!reason.isEmpty())report(reason);
}
void App::inputEvent(QString type,QString k){
    try{
        if(type=="cancel"){if(!k.isEmpty())fprintf(stderr,"cancel: %s\n",qPrintable(k));cancel();return;}
        if(type=="trigger"){
            for(auto &o:overlays)o->clear();targets.clear();prefix.clear();selected.reset();wanted.reset();
            window=backend->snapshot();started.start();request();
        }else if(type=="key")key(k);
    }catch(const std::exception &e){try{cancel(QString::fromUtf8(e.what()));}catch(...){qApp->quit();}}
}
void App::request(const std::optional<Target> &target){
    if(!workerReady||busy){cancel("접근성 준비 중입니다. 다시 시도하세요");return;}
    QJsonObject data{{"window",window},{"budget_ms",std::max(50,cfg.timeoutMs-100)}};
    wanted=target;if(wanted)data["wanted"]=wanted->json();busy=true;
    worker.write(QJsonDocument(data).toJson(QJsonDocument::Compact)+'\n');timeout.start(cfg.timeoutMs);
}
void App::receive(){
    buffer+=worker.readAllStandardOutput();
    while(buffer.contains('\n')){
        auto n=buffer.indexOf('\n');auto line=buffer.left(n);buffer.remove(0,n+1);auto data=QJsonDocument::fromJson(line).object();
        if(data["ready"].toBool()){workerReady=true;report("준비 · "+cfg.triggerLabel+" 두 번 탭");continue;}
        if(!busy)continue;busy=false;timeout.stop();
        try{
            require(!data.isEmpty(),"접근성 응답 형식 오류");require(!data.contains("error"),data["error"].toString());
            if(wanted){auto t=*wanted;wanted.reset();perform(t);continue;}
            QVector<Target> candidates;for(auto v:data["targets"].toArray())candidates.append(Target::fromJson(v.toObject()));
            targets=cleanAndAssign(candidates,cfg.alphabet);require(!targets.isEmpty(),"표시할 접근성 대상이 없습니다");
            if(!backend->ready()){cancel();continue;}
            report(QString("%1개 · %2ms (접근성 %3ms)").arg(targets.size()).arg(started.elapsed()).arg(data["query_ms"].toInt()));draw();
        }catch(const std::exception &e){cancel(QString::fromUtf8(e.what()));}
    }
}
void App::draw(){
    QString status=selected?QString("SCROLL · %1 ↑ / %2 ↓ · Esc 취소").arg(cfg.up.toUpper(),cfg.down.toUpper()):prefix.toUpper()+" · 노랑 클릭 / 파랑 스크롤 · Esc 취소";
    for(auto &o:overlays)o->display(selected?QVector<Target>{}:targets,prefix,status,selected);
}
void App::key(const QString &k){
    if(busy){cancel("처리 중 추가 입력으로 취소");return;}
    if(selected){
        if(k==cfg.up||k==cfg.down){scrollDirection=k==cfg.up?-1:1;request(selected);}
        else if(k=="backspace")cancel(cfg.triggerLabel+" 두 번 탭으로 다시 선택하세요");return;
    }
    if(k=="backspace")prefix.chop(1);
    else if(cfg.alphabet.contains(k)&&k.size()==1){QString next=prefix+k;bool exists=std::any_of(targets.cbegin(),targets.cend(),[&](auto &t){return t.code.startsWith(next);});if(!exists)return;prefix=next;}
    else return;
    for(auto &t:targets)if(t.code==prefix){scrollDirection=0;request(t);return;}draw();
}
void App::perform(const Target &t){
    if(t.kind=="scroll"){
        selected=t;prefix.clear();
        if(scrollDirection){auto p=t.box.center();require(backend->act(p,scrollDirection*cfg.steps),"스크롤 대상 또는 창이 변경되었습니다");}
        draw();
    }else{
        for(auto &o:overlays)o->clear();auto p=t.box.center();require(backend->act(p,0),"클릭 대상 또는 창이 변경되었습니다");targets.clear();prefix.clear();report("클릭 완료 · "+cfg.triggerLabel+" 두 번 탭");
    }
}

void App::initializeBackend(){
    if(backend)return;
    try{
        backend=std::make_unique<Backend>(cfg);connect(backend.get(),&Backend::inputEvent,this,&App::inputEvent);
        for(auto screen:QApplication::screens())overlays.push_back(std::make_unique<Overlay>(screen,cfg));
        startWorker();report("접근성 초기화 중…");
    }catch(const std::exception &e){backend.reset();overlays.clear();report(QString::fromUtf8(e.what()));QMessageBox::warning(nullptr,"Gikey 시작 안내",QString::fromUtf8(e.what()));}
}
void App::resetEngine(){
    cancel();closing=true;worker.kill();worker.waitForFinished(1000);worker.readAllStandardOutput();worker.readAllStandardError();buffer.clear();workerReady=false;backend.reset();overlays.clear();closing=false;initializeBackend();
}
void App::openSettings(){
    try{cancel();SettingsDialog settings(configPath,cfg);if(settings.exec()==QDialog::Accepted){cfg=Config::load(configPath);resetEngine();}}
    catch(const std::exception &e){QMessageBox::warning(nullptr,"Gikey 설정",QString::fromUtf8(e.what()));}
}
void App::openPermissions(){
    try{cancel();if(showPermissionGuide()&&!backend)initializeBackend();}
    catch(const std::exception &e){QMessageBox::warning(nullptr,"Gikey 권한",QString::fromUtf8(e.what()));}
}
