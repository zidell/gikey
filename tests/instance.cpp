// SPDX-License-Identifier: GPL-2.0-or-later
#include "instance.h"
#include "core.h"
#include <QCoreApplication>
#include <QProcess>
#include <QTimer>
#include <QUuid>
#include <QDir>
#include <QStandardPaths>
#include <cstdio>
int main(int argc,char **argv){QCoreApplication app(argc,argv);try{
    if(argc==3){app.setApplicationName(QString::fromLocal8Bit(argv[2]));SingleInstance instance;bool acquired=instance.acquire(QString::fromLocal8Bit(argv[1])=="--replace");if(!acquired)return 5;
        if(QString::fromLocal8Bit(argv[1])=="--serve"){puts("ready");fflush(stdout);QTimer::singleShot(10000,&app,&QCoreApplication::quit);return app.exec();}return 0;}
    auto name="gikey-instance-test-"+QUuid::createUuid().toString(QUuid::Id128);app.setApplicationName(name);auto cache=QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    QProcess original;original.setProgram(QCoreApplication::applicationFilePath());original.setArguments({"--serve",name});original.start();require(original.waitForStarted(3000)&&original.waitForReadyRead(3000)&&original.readAllStandardOutput().contains("ready"),"original server not ready");
    QProcess duplicate;duplicate.start(QCoreApplication::applicationFilePath(),{"--duplicate",name});require(duplicate.waitForFinished(3000)&&duplicate.exitCode()==5,"duplicate should be rejected");require(original.state()==QProcess::Running,"duplicate terminated original");
    QProcess replacement;replacement.start(QCoreApplication::applicationFilePath(),{"--replace",name});require(replacement.waitForFinished(15000)&&replacement.exitCode()==0,"graceful replacement failed");require(original.waitForFinished(3000)&&original.exitCode()==0,"original did not exit normally");QDir(cache).removeRecursively();puts("PASS: duplicate rejection and same-user graceful replacement");return 0;
}catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
