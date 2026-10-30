// SPDX-License-Identifier: GPL-2.0-or-later
// Opt-in visible fixture: never sends input or attaches to another application's tree.
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include "core.h"
#include "overlay.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QThread>
#include <cstdio>

static void check(bool b,const char *s){if(!b)throw std::runtime_error(s);}
struct Handle {HANDLE h=nullptr;~Handle(){if(h&&h!=INVALID_HANDLE_VALUE)CloseHandle(h);}};
struct Fixture {
    HWND h=nullptr;
    QProcess process;
    explicit Fixture(bool local=false){
        if(!local){
            process.start(QCoreApplication::applicationFilePath(),{"--fixture"});
            check(process.waitForStarted(5000),"fixture process failed to start");
            QByteArray line;QElapsedTimer timer;timer.start();
            while(!line.contains('\n')&&timer.elapsed()<5000){process.waitForReadyRead(10);line+=process.readAllStandardOutput();}
            h=reinterpret_cast<HWND>(quintptr(line.trimmed().toULongLong()));check(IsWindow(h),"fixture did not publish its window");return;
        }
        h=CreateWindowExW(0,L"STATIC",L"Gikey resource audit fixture",WS_OVERLAPPEDWINDOW|WS_VISIBLE,80,80,600,520,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        check(h!=nullptr,"fixture creation failed");
        for(int i=0;i<12;++i)check(CreateWindowExW(0,L"BUTTON",L"Audit button",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,30+(i%3)*170,40+(i/3)*80,140,40,h,nullptr,GetModuleHandleW(nullptr),nullptr)!=nullptr,"button creation failed");
    }
    ~Fixture(){if(process.state()!=QProcess::NotRunning){process.kill();process.waitForFinished(5000);}else if(h)DestroyWindow(h);}
    QJsonObject window(){
        check(GetForegroundWindow()==h,"fixture lost foreground; refusing to inspect another application");
        RECT r{},c{};POINT p{};GetWindowRect(h,&r);GetClientRect(h,&c);ClientToScreen(h,&p);
        auto frame=QJsonArray{int(r.left),int(r.top),int(r.right-r.left),int(r.bottom-r.top)};
        auto client=QJsonArray{int(p.x),int(p.y),int(c.right),int(c.bottom)};
        DWORD pid=0;GetWindowThreadProcessId(h,&pid);
        return {{"id",QString::number(quintptr(h))},{"pid",int(pid)},{"app","gikey-resource-fixture"},
            {"box",frame},{"clientBox",client},{"nativeBox",frame},{"nativeClientBox",client},
            {"displays",QJsonArray{QJsonObject{{"native",QJsonArray{0,0,32768,32768}},{"logical",QJsonArray{0,0,32768,32768}}}}}};
    }
};
static QJsonObject metrics(HANDLE process){
    PROCESS_MEMORY_COUNTERS_EX memory{};memory.cb=sizeof(memory);
    check(GetProcessMemoryInfo(process,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory)),"memory sampling failed");
    DWORD handles=0;check(GetProcessHandleCount(process,&handles),"handle sampling failed");
    Handle snapshot{CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0)};
    check(snapshot.h!=INVALID_HANDLE_VALUE,"thread sampling failed");
    int threads=0;THREADENTRY32 entry{};entry.dwSize=sizeof(entry);
    if(Thread32First(snapshot.h,&entry))do{if(entry.th32OwnerProcessID==GetProcessId(process))++threads;}while(Thread32Next(snapshot.h,&entry));
    return {{"private_bytes",qint64(memory.PrivateUsage)},{"working_set",qint64(memory.WorkingSetSize)},
        {"handles",int(handles)},{"threads",threads},{"gdi",int(GetGuiResources(process,GR_GDIOBJECTS))},{"user",int(GetGuiResources(process,GR_USEROBJECTS))}};
}
static void print(const QJsonObject &o){auto data=QJsonDocument(o).toJson(QJsonDocument::Compact);printf("%s\n",data.constData());fflush(stdout);}
struct Worker {
    QProcess process;QByteArray buffer;QString exe;
    explicit Worker(QString executable):exe(std::move(executable)){}
    ~Worker(){process.kill();process.waitForFinished(5000);}
    QJsonObject read(){
        QElapsedTimer clock;clock.start();
        while(!buffer.contains('\n')){
            check(clock.elapsed()<10000,"worker response timed out");
            QCoreApplication::processEvents();process.waitForReadyRead(1);buffer+=process.readAllStandardOutput();process.readAllStandardError();
            check(process.state()!=QProcess::NotRunning||buffer.contains('\n'),"worker exited unexpectedly");
        }
        auto n=buffer.indexOf('\n');auto result=QJsonDocument::fromJson(buffer.left(n)).object();buffer.remove(0,n+1);return result;
    }
    void start(){buffer.clear();process.start(exe,{"--worker"});check(process.waitForStarted(5000),"worker failed to start");check(read()["ready"].toBool(),"missing ready reply");}
    QJsonObject request(QJsonObject data){process.write(QJsonDocument(data).toJson(QJsonDocument::Compact)+'\n');return read();}
    void stop(bool kill){if(kill)process.kill();else process.closeWriteChannel();check(process.waitForFinished(5000),"worker remained alive after stop");check(kill||process.exitCode()==0,"EOF shutdown failed");process.readAllStandardOutput();process.readAllStandardError();}
};
int main(int argc,char **argv){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    QApplication app(argc,argv);
    try{
        if(argc==2&&QByteArray(argv[1])=="--fixture"){Fixture fixture(true);printf("%llu\n",qulonglong(quintptr(fixture.h)));fflush(stdout);return app.exec();}
        check(argc>=2,"usage: gikey-resource-audit path-to-gikey.exe [iterations]");
        int count=argc>2?QByteArray(argv[2]).toInt():10000;check(count>=1000,"use at least 1000 iterations");
        Config cfg;Overlay overlay(app.primaryScreen(),cfg,true);overlay.resize(320,240);overlay.hide();
        Fixture fixture;QCoreApplication::processEvents();
        puts("Activate Gikey resource audit fixture within 60 seconds.");fflush(stdout);
        QElapsedTimer activation;activation.start();
        while(GetForegroundWindow()!=fixture.h&&activation.elapsed()<60000){QCoreApplication::processEvents();QThread::msleep(10);}
        fixture.window();
        Worker worker(QString::fromLocal8Bit(argv[1]));worker.start();
        Handle child{OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ|SYNCHRONIZE,FALSE,DWORD(worker.process.processId()))};check(child.h,"cannot sample worker");
        auto sample=[&](int n){print({{"iteration",n},{"controller",metrics(GetCurrentProcess())},{"worker",metrics(child.h)}});};
        for(int i=0;i<=count;++i){
            auto w=fixture.window();auto result=worker.request({{"window",w},{"budget_ms",4500},{"request_id",QString::number(i)}});
            if(result.contains("error"))throw std::runtime_error(result.value("error").toString().toStdString());
            auto targets=result["targets"].toArray();check(targets.size()>=12,"fixture buttons were not collected");
            auto validated=worker.request({{"window",w},{"wanted",targets[0]},{"budget_ms",4500}});check(validated["valid"].toBool(),"target validation failed");
            auto context=worker.request({{"window",w},{"operation","web-context"},{"budget_ms",4500}});check(!context["safe"].toBool(),"native fixture treated as web body");
            QVector<Target> hints;for(auto item:targets)hints.append(Target::fromJson(item.toObject()));
            hints=cleanAndAssign(hints,cfg.alphabet);overlay.display(hints,"","");auto image=overlay.grab();check(!image.isNull(),"overlay render failed");overlay.clear();
            // Exercise the real reader's error path and reuse the same worker.
            // Controller cancellation is covered separately by app_worker.cpp.
            auto stale=worker.request({{"window",QJsonObject{}},{"budget_ms",100}});check(stale.contains("error"),"invalid window accepted");
            if(i%1000==0)sample(i);
        }
        worker.stop(false);check(WaitForSingleObject(child.h,0)==WAIT_OBJECT_0,"worker process survived EOF");
        for(int i=0;i<100;++i){worker.start();Handle old{OpenProcess(SYNCHRONIZE,FALSE,DWORD(worker.process.processId()))};check(old.h,"cannot observe restarted worker");worker.stop(i%2);check(WaitForSingleObject(old.h,0)==WAIT_OBJECT_0,"worker process survived restart cycle");}
        print({{"restart_cycles",100},{"controller",metrics(GetCurrentProcess())},{"result","completed"}});return 0;
    }catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
