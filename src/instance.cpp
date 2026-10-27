// SPDX-License-Identifier: GPL-2.0-or-later
#include "instance.h"
#include "core.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
SingleInstance::SingleInstance(){
    auto cache=QStandardPaths::writableLocation(QStandardPaths::CacheLocation);require(QDir().mkpath(cache),"실행 상태 폴더 생성 실패");
    lock=std::make_unique<QLockFile>(cache+"/application.lock");
    serverName="gikey-"+QString::fromLatin1(QCryptographicHash::hash(cache.toUtf8(),QCryptographicHash::Sha256).toHex().left(24));
}
bool SingleInstance::acquire(bool replace){
    if(!lock->tryLock(0)){
        if(!replace)return false;
#ifdef Q_OS_WIN
        qint64 previousPid=0;QString host,application;lock->getLockInfo(&previousPid,&host,&application);
        struct ProcessHandle {HANDLE value=nullptr;~ProcessHandle(){if(value)CloseHandle(value);}} previous;
        if(previousPid>0)previous.value=OpenProcess(SYNCHRONIZE,FALSE,DWORD(previousPid));
#endif
        QLocalSocket old;old.connectToServer(serverName);
        require(old.waitForConnected(2000),"기존 Gikey와 통신하지 못했습니다. 이전 버전을 한 번 종료한 뒤 다시 빌드하세요.");
        old.write("quit\n");old.flush();QByteArray reply;QElapsedTimer timer;timer.start();
        while(!reply.contains('\n')&&timer.elapsed()<3000){old.waitForReadyRead(100);reply+=old.readAll();}
        require(reply=="ok\n","기존 Gikey의 종료 응답을 받지 못했습니다");
        bool acquired=false;timer.restart();while(timer.elapsed()<10000){if(lock->tryLock(0)){acquired=true;break;}QThread::msleep(50);}
        require(acquired,"기존 Gikey가 아직 종료 중입니다. 잠시 후 다시 실행하세요.");
#ifdef Q_OS_WIN
        if(previous.value)require(WaitForSingleObject(previous.value,10000)==WAIT_OBJECT_0,"기존 Gikey 프로세스가 아직 종료 중입니다");
#endif
    }
    server.setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(serverName); // Only after acquiring the instance lock.
    require(server.listen(serverName),"로컬 앱 제어 채널을 열지 못했습니다");
    QObject::connect(&server,&QLocalServer::newConnection,&server,[this]{
        while(auto socket=server.nextPendingConnection()){
            QObject::connect(socket,&QLocalSocket::disconnected,socket,&QObject::deleteLater);
            auto timeout=new QTimer(socket);timeout->setSingleShot(true);QObject::connect(timeout,&QTimer::timeout,socket,&QLocalSocket::disconnectFromServer);timeout->start(3000);
            QObject::connect(socket,&QLocalSocket::readyRead,socket,[socket]{
                auto data=socket->property("request").toByteArray()+socket->readAll();socket->setProperty("request",data);
                if(data.size()>32){socket->disconnectFromServer();return;}
                if(!data.contains('\n'))return;
                if(data=="quit\n"){socket->write("ok\n");socket->flush();QTimer::singleShot(50,qApp,&QCoreApplication::quit);}else socket->disconnectFromServer();
            });
        }
    });return true;
}
