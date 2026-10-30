// SPDX-License-Identifier: GPL-2.0-or-later
#include "accessibility.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QProcess>
#include <QThread>
#include <cstdio>

// Link the production worker protocol against a deliberately stalled native
// reader. No OS permissions, desktop input or real tray app are involved.
struct Accessibility::Private {};
Accessibility::Accessibility():d(std::make_unique<Private>()){
    if(qEnvironmentVariableIsSet("GIKEY_LIFETIME_STALL_INIT"))QThread::sleep(60);
    if(qEnvironmentVariableIsSet("GIKEY_LIFETIME_FAIL_INIT"))throw std::runtime_error("fixture initialization failure");
}
Accessibility::~Accessibility()=default;
QJsonObject Accessibility::request(const QJsonObject &r){
    if(r["hang"].toBool())QThread::sleep(60);
    return {{"ok",true}};
}
static void check(bool b,const char *s){if(!b)throw std::runtime_error(s);}
static void run(bool hang,bool initialize=false,bool fail=false){
    QProcess child;
    if(initialize){auto env=QProcessEnvironment::systemEnvironment();env.insert(fail?"GIKEY_LIFETIME_FAIL_INIT":"GIKEY_LIFETIME_STALL_INIT","1");child.setProcessEnvironment(env);}
    child.start(QCoreApplication::applicationFilePath(),{"--worker"});
    try{
        check(child.waitForStarted(5000),"worker failed to start");QByteArray output;QElapsedTimer startup;startup.start();
        if(!initialize){
            while(!output.contains('\n')&&startup.elapsed()<5000){child.waitForReadyRead(10);output+=child.readAllStandardOutput();}
            check(QJsonDocument::fromJson(output.trimmed()).object()["ready"].toBool(),"missing ready reply");
            child.write(hang?"{\"hang\":true}\n":"{}\n");
        }
        if(!fail)child.closeWriteChannel();QElapsedTimer deadline;deadline.start();
        check(child.waitForFinished(8000),"worker survived parent pipe closure while native reader stalled");
        check(hang||initialize?child.exitCode()!=0:child.exitCode()==0,"unexpected shutdown exit code");
        if(hang)check(deadline.elapsed()>=4000,"hang fixture did not exercise independent EOF deadline");
        else if(!initialize)check(child.readAllStandardOutput().contains("\"ok\":true"),"normal EOF dropped queued request");
    }catch(...){child.kill();child.waitForFinished(5000);throw;}
}
int main(int argc,char **argv){
    if(argc==2&&QByteArray(argv[1])=="--worker")return workerMain(argc,argv);
    QCoreApplication app(argc,argv);
    try{run(false);run(true);run(true,true);run(false,true,true);puts("PASS: normal EOF drains requests; stalled query/initialization exits within EOF deadline; failed initialization exits with live stdin");return 0;}
    catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
