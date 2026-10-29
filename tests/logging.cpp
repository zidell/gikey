// SPDX-License-Identifier: GPL-2.0-or-later
#include "logging.h"
#include "core.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdio>
int main(int argc,char **argv){QCoreApplication app(argc,argv);try{
    if(argc==3&&QString::fromLocal8Bit(argv[1])=="--short-lived"){
        initializeLogging("short",QString::fromLocal8Bit(argv[2]));
        logEvent("test.short_lived");return 0;
    }
    QTemporaryDir dir;require(dir.isValid(),"Temporary log directory failed");
    auto name=[](int hours){return "gikey-"+QDateTime::currentDateTimeUtc().addSecs(hours*3600).toString("yyyyMMdd'T'HH")+"-999-app.jsonl";};
    QString old=name(-25),recent=name(-1),unrelated="keep.txt";
    for(auto &n:{old,recent,unrelated}){QFile f(dir.filePath(n));require(f.open(QIODevice::WriteOnly),"Fixture creation failed");f.write("fixture\n");}
    initializeLogging("test",dir.path());
    logEvent("test.event",{{"request_id","test-1"}});qWarning("test warning");flushLogs();
    require(!QFile::exists(dir.filePath(old)),"Expired logs were retained");
    require(QFile::exists(dir.filePath(recent))&&QFile::exists(dir.filePath(unrelated)),"Cleanup removed recent or unrelated files");
    bool event=false,warning=false,start=false;int count=0;
    for(auto &n:QDir(dir.path()).entryList({"*-test.jsonl"},QDir::Files)){
        QFile f(dir.filePath(n));require(f.open(QIODevice::ReadOnly),"Cannot read log");
        while(!f.atEnd()){auto o=QJsonDocument::fromJson(f.readLine()).object();require(!o.isEmpty(),"Malformed JSON log");
            require(o.contains("timestamp")&&o.contains("session")&&o.contains("pid"),"Missing correlation metadata");
            event|=o["event"]=="test.event"&&o["request_id"]=="test-1";warning|=o["event"]=="qt.message";start|=o["event"]=="process.start";++count;}
    }
    require(event&&warning&&start&&count>=3,"Missing structured events or Qt warnings");
    auto safe=logWindow({{"pid",1},{"title","private"},{"name","secret"},{"box",QJsonArray{0,0,10,10}}});
    require(safe.contains("pid")&&!safe.contains("title")&&!safe.contains("name"),"Window log includes private text");
    for(int i=0;i<30;++i){
        QProcess child;child.start(QCoreApplication::applicationFilePath(),{"--short-lived",dir.filePath("short")});
        require(child.waitForFinished(5000)&&child.exitStatus()==QProcess::NormalExit&&child.exitCode()==0,"Short-lived logging process crashed during shutdown");
    }
    puts("PASS: structured logging, correlation, Qt warnings, retention and metadata privacy");return 0;
}catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
