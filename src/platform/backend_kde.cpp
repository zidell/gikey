// SPDX-License-Identifier: GPL-2.0-or-later
#include "backend.h"
#include "logging.h"
#include "native.h"
#include "kde_bridge.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QThread>
#include <QLockFile>
#include <unistd.h>
static QByteArray readFile(const QString &path){QFile f(path);require(f.open(QIODevice::ReadOnly),"읽기 실패: "+path);return f.readAll();}
static void writeFile(const QString &path,const QByteArray &data){QFile f(path);require(f.open(QIODevice::WriteOnly|QIODevice::Truncate),"쓰기 실패: "+path);require(f.write(data)==data.size(),"쓰기 실패: "+path);}
KdeBridge::KdeBridge(const Config &cfg,bool readOnly){
    require(qEnvironmentVariable("XDG_SESSION_TYPE")=="wayland"&&qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains("KDE",Qt::CaseInsensitive),"KDE Wayland 전용입니다");
    QString cache=QDir::homePath()+"/.cache/gikey";
    require(QDir().mkpath(cache),"캐시 디렉터리 생성 실패");
    QLockFile initialization(cache+"/adapter-init.lock");
    require(initialization.tryLock(5000),"다른 프로세스가 KWin 어댑터를 준비 중입니다");
    if(!readOnly){auto status=nativeDiagnostics();logEvent("accessibility.service_status",status);if(status["accessibilityBusAvailable"].toBool()&&!status["accessibilityEnabled"].toBool())openNativePermissionSettings("accessibility");}
    auto bus=QDBusConnection::sessionBus();
    auto existing=std::make_unique<QDBusInterface>("org.kde.KWin","/Gikey","org.gikey.Input",bus);
    QDBusReply<QString> snap=existing->call("Snapshot");
    if(snap.isValid()){
        if(readOnly){guard=std::move(existing);return;}
        QDBusReply<bool> active=existing->call("IsLive");
        require(active.isValid()&&!active.value(),"Gikey이 이미 실행 중입니다");
        // A surviving adapter may be from an older executable. Never silently
        // configure it as if it were the just-built implementation.
        QDBusInterface scripts("org.kde.KWin","/Scripting","org.kde.kwin.Scripting",bus);
        QStringList owners{"gikey-cpp-runtime"};
        auto pattern=QRegularExpression("^gikey-.*-(\\d+)-app\\.jsonl$");
        for(auto &file:QDir(cache+"/logs").entryList({"*-app.jsonl"},QDir::Files)){
            auto match=pattern.match(file);if(match.hasMatch())owners.append("gikey-cpp-"+match.captured(1));
        }
        owners.removeDuplicates();
        for(auto &owner:owners){QDBusReply<bool> present=scripts.call("isScriptLoaded",owner);if(present.isValid()&&present.value()){scripts.call("unloadScript",owner);logEvent("backend.stale_adapter_unloaded",{{"script",owner}});}}
        QDBusInterface fresh("org.kde.KWin","/Gikey","org.gikey.Input",bus);
        QDBusReply<QString> remaining=fresh.call("Snapshot");
        require(!remaining.isValid(),"구버전 Gikey 어댑터를 제거하지 못했습니다. KDE 세션 재시작이 필요합니다");
    }
    QDBusInterface kwin("org.kde.KWin","/KWin","org.kde.KWin",bus);QDBusReply<QString> info=kwin.call("supportInformation");require(info.isValid(),"KWin에 연결할 수 없습니다");
    auto sdk=readFile("/usr/include/kwin/config-kwin.h");
    auto version=QRegularExpression("KWin version:\\s*(\\S+)").match(info.value());
    auto header=QRegularExpression("KWIN_PLUGIN_VERSION_STRING \\\"([^\\\"]+)\\\"").match(QString::fromUtf8(sdk));
    require(version.hasMatch()&&header.hasMatch()&&version.captured(1)==header.captured(1),"KWin 실행 버전과 개발 SDK가 다릅니다");
    auto binary=readFile(QStringLiteral(GIKEY_MODULE_FILE));auto hash=QCryptographicHash::hash(binary,QCryptographicHash::Sha256).toHex().left(20);
    QString directory=QDir::homePath()+"/.cache/gikey/cpp-kwin/"+QString::fromLatin1(hash);require(QDir().mkpath(directory),"캐시 디렉터리 생성 실패");
    QLockFile lock(directory+"/module.lock");require(lock.tryLock(3000),"KWin 모듈 캐시 잠금 실패");
    QString library=directory+"/libgikey.so";if(!QFile::exists(library))writeFile(library,binary);
    writeFile(directory+"/qmldir","module Gikey.Native"+hash+"\nplugin gikey\n");
    writeFile(directory+"/main.qml","import QtQuick\nimport \".\" as Tap\nTap.Hints {}\n");lock.unlock();
    scripting=std::make_unique<QDBusInterface>("org.kde.KWin","/Scripting","org.kde.kwin.Scripting",bus);
    scriptName="gikey-cpp-runtime";QDBusReply<int> sid=scripting->call("loadDeclarativeScript",directory+"/main.qml",scriptName);require(sid.isValid()&&sid.value()>=0,"KWin 스크립트 로드 실패");loaded=true;
    try{
        QDBusInterface script("org.kde.KWin","/Scripting/Script"+QString::number(sid.value()),"org.kde.kwin.Script",bus);
        auto reply=script.call("run");require(reply.type()!=QDBusMessage::ErrorMessage,"KWin 스크립트 실행 실패: "+reply.errorMessage());
        for(int i=0;i<80;++i){
            // KWin versions allocating IDs from scripts.size() can reuse a
            // still-registered /ScriptN after an earlier script was removed.
            // The per-ID run call then reaches another script. The public
            // start method runs pending enabled scripts, including ours.
            if(i==10){logEvent("backend.script_start_fallback",{{"script_id",sid.value()},{"reason","adapter_not_registered"}},"warning");scripting->call("start");}
            guard=std::make_unique<QDBusInterface>("org.kde.KWin","/Gikey","org.gikey.Input",bus);
            QDBusReply<QString> r=guard->call("Snapshot");if(r.isValid())break;guard.reset();QThread::msleep(20);
        }
        require(bool(guard),"KWin 어댑터 시작 실패");
        if(!readOnly){require(call<bool>("Configure",cfg.tapMs,cfg.holdMs,cfg.side,cfg.up,cfg.down,QString::fromUtf8(QJsonDocument(QJsonObject{{"trigger",cfg.trigger},{"enabled",cfg.webAuto},{"up",cfg.webUp},{"down",cfg.webDown},{"close",cfg.webClose},{"back",cfg.webBack},{"prev_tab",cfg.webPrevTab},{"next_tab",cfg.webNextTab},{"reopen_tab",cfg.webReopen},{"reload",cfg.webReload}}).toJson(QJsonDocument::Compact))),"Ctrl 트리거 설정 실패");own=true;logEvent("web.trace_ready",{{"version",1},{"module_hash",QString::fromLatin1(hash)}});}
    }catch(...){scripting->call("unloadScript",scriptName);loaded=false;throw;}
}
KdeBridge::~KdeBridge(){
    if(loaded||own){
        QLockFile lock(QDir::homePath()+"/.cache/gikey/adapter-init.lock");
        if(lock.tryLock(5000)){if(own&&guard)guard->call("Disable");if(loaded&&scripting)scripting->call("unloadScript",scriptName);}
    }
}
QJsonObject KdeBridge::snapshot(){return QJsonDocument::fromJson(call<QString>("Snapshot").toUtf8()).object();}

struct Backend::Private : KdeBridge {using KdeBridge::KdeBridge;};
Backend::Backend(const Config &cfg,bool readOnly):d(std::make_unique<Private>(cfg,readOnly)){
    if(!readOnly){
        QDBusConnection::sessionBus().connect("org.kde.KWin","/Gikey","org.gikey.Input","Diagnostic",this,SLOT(relayDiagnostic(QString,QString)));
        require(QDBusConnection::sessionBus().connect("org.kde.KWin","/Gikey","org.gikey.Input","Event",this,SLOT(relay(QString,QString))),"KWin 이벤트 연결 실패");
    }
}
Backend::~Backend(){QDBusConnection::sessionBus().disconnect("org.kde.KWin","/Gikey","org.gikey.Input","Diagnostic",this,SLOT(relayDiagnostic(QString,QString)));QDBusConnection::sessionBus().disconnect("org.kde.KWin","/Gikey","org.gikey.Input","Event",this,SLOT(relay(QString,QString)));}
QJsonObject Backend::snapshot(){return d->snapshot();}
bool Backend::ready(){return d->call<bool>("Ready");}
bool Backend::act(const QPointF &p,int wheel,bool newTab){return d->call<bool>("Act",p.x(),p.y(),wheel,newTab);}
bool Backend::coordinateClick(const QPointF &p){return d->call<bool>("Act",p.x(),p.y(),0,false);}
void Backend::setWebContext(const QJsonObject &window,const QJsonObject &context){d->call<bool>("SetWebContext",QString::fromUtf8(QJsonDocument(window).toJson(QJsonDocument::Compact)),QString::fromUtf8(QJsonDocument(context).toJson(QJsonDocument::Compact)));}
bool Backend::webAction(const QString &key,int steps,bool replay,bool discard,const QJsonObject &validation){return d->call<bool>("WebAction",key,steps,replay,discard,QString::fromUtf8(QJsonDocument(validation).toJson(QJsonDocument::Compact)));}
void Backend::cancel(){d->command("Cancel");}
void Backend::heartbeat(){d->command("Heartbeat");}
