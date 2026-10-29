// SPDX-License-Identifier: GPL-2.0-or-later
#include "logging.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimeZone>
#include <QUuid>
#include <condition_variable>
#include <cstdlib>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <ctime>
namespace {
struct State {
    std::mutex mutex;
    std::condition_variable changed,drained;
    std::deque<QJsonObject> queue;
    std::thread writer;
    QString directory,role,session;
    bool active=false,stop=false,writing=false;
    quint64 dropped=0;
    QtMessageHandler previous=nullptr;
};
State &state(){static auto *s=new State;return *s;}
QString timestamp(){
    auto now=std::chrono::system_clock::now();auto seconds=std::chrono::system_clock::to_time_t(now);std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc,&seconds);
#else
    gmtime_r(&seconds,&utc);
#endif
    char date[32];std::strftime(date,sizeof(date),"%Y-%m-%dT%H:%M:%S",&utc);
    auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count()%1000;
    return QString::fromLatin1(date)+QString(".%1Z").arg(ms,3,10,QChar('0'));
}
void purge(const QString &path){
    // Hour buckets are deleted from their start time: never retain a full
    // bucket beyond 24h. This keeps approximately the most recent 23–24h.
    auto cutoff=QDateTime::currentDateTimeUtc().addSecs(-24*60*60);
    const QRegularExpression pattern("^gikey-(\\d{8}T\\d{2})-\\d+-[a-z0-9_-]+\\.jsonl$");
    QDir dir(path);for(auto &file:dir.entryList(QDir::Files)){
        auto m=pattern.match(file);if(!m.hasMatch())continue;
        auto parsed=QDateTime::fromString(m.captured(1),"yyyyMMdd'T'HH");
        auto hour=QDateTime(parsed.date(),parsed.time(),QTimeZone(QByteArray("UTC")));
        if(hour.isValid()&&hour<cutoff)dir.remove(file);
    }
}
void write(const QJsonObject &event){
    auto &s=state();QString hour=event["timestamp"].toString().left(13);hour.remove('-');hour.remove(':');
    QString filename=s.directory+"/gikey-"+hour+"-"+QString::number(QCoreApplication::applicationPid())+"-"+s.role+".jsonl";
    QFile file(filename);if(file.open(QIODevice::WriteOnly|QIODevice::Append)){
        file.setPermissions(QFile::ReadOwner|QFile::WriteOwner);
        auto data=QJsonDocument(event).toJson(QJsonDocument::Compact)+'\n';file.write(data);file.flush();
    }else{static bool warned=false;if(!warned){warned=true;fprintf(stderr,"Gikey: cannot write diagnostic log in %s\n",qPrintable(s.directory));}}
}
void writer(){
    auto &s=state();auto lastCleanup=std::chrono::steady_clock::now()-std::chrono::minutes(2);
    for(;;){
        QJsonObject item;quint64 dropped=0;
        {
            std::unique_lock lock(s.mutex);s.changed.wait_for(lock,std::chrono::seconds(30),[&]{return s.stop||!s.queue.empty();});
            if(s.stop&&s.queue.empty())break;
            if(!s.queue.empty()){item=std::move(s.queue.front());s.queue.pop_front();s.writing=true;}
            dropped=std::exchange(s.dropped,0);
        }
        auto now=std::chrono::steady_clock::now();if(now-lastCleanup>=std::chrono::seconds(30)){purge(s.directory);lastCleanup=now;}
        if(!item.isEmpty())write(item);
        if(dropped)write({{"timestamp",timestamp()},{"event","logging.queue_overflow"},{"level","warning"},{"dropped",qint64(dropped)}});
        {std::lock_guard lock(s.mutex);s.writing=false;if(s.queue.empty())s.drained.notify_all();}
    }
    {std::lock_guard lock(s.mutex);s.writing=false;s.drained.notify_all();}
}
void messageHandler(QtMsgType type,const QMessageLogContext &context,const QString &message){
    QString level=type==QtWarningMsg?"warning":type==QtCriticalMsg||type==QtFatalMsg?"error":"debug";
    logEvent("qt.message",{{"message",message.left(4096)},{"category",QString::fromUtf8(context.category?context.category:"")},{"line",context.line}},level);
    if(state().previous)state().previous(type,context,message);else fprintf(stderr,"%s\n",qPrintable(message));
}
void shutdown(){
    auto &s=state();{std::lock_guard lock(s.mutex);if(!s.active)return;}
    logEvent("process.exit");flushLogs();
    {std::lock_guard lock(s.mutex);s.active=false;s.stop=true;}s.changed.notify_all();if(s.writer.joinable())s.writer.join();
    qInstallMessageHandler(s.previous);
}
}
QString logDirectory(){auto &s=state();std::lock_guard lock(s.mutex);return s.directory.isEmpty()?QStandardPaths::writableLocation(QStandardPaths::CacheLocation)+"/logs":s.directory;}
void initializeLogging(const QString &role,const QString &directory){
    auto &s=state();{
        std::lock_guard lock(s.mutex);if(s.active)return;
        s.directory=directory.isEmpty()?QStandardPaths::writableLocation(QStandardPaths::CacheLocation)+"/logs":directory;
        QDir().mkpath(s.directory);QFile::setPermissions(s.directory,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner);
        s.role=role;s.role.remove(QRegularExpression("[^a-z0-9_-]"));s.session=QUuid::createUuid().toString(QUuid::Id128);s.active=true;
    }
    s.previous=qInstallMessageHandler(messageHandler);s.writer=std::thread(writer);
    // Join before QCoreApplication destroys Qt globals used by the writer.
    qAddPostRoutine(shutdown);std::atexit(shutdown);
    logEvent("process.start",{{"os",QSysInfo::prettyProductName()},{"qt",QString(qVersion())},{"retention_hours",24},{"logs",s.directory}});
}
void logEvent(const QString &event,QJsonObject fields,const QString &level){
    auto &s=state();std::lock_guard lock(s.mutex);if(!s.active)return;
    if(s.queue.size()>=4096){++s.dropped;return;}
    // Callers pass metadata only. Never serialize requests, accessible names,
    // clipboard contents, or ordinary key text here.
    fields["timestamp"]=timestamp();fields["pid"]=QCoreApplication::applicationPid();fields["role"]=s.role;fields["session"]=s.session;fields["event"]=event;fields["level"]=level;
    s.queue.push_back(std::move(fields));s.changed.notify_one();
}
void flushLogs(){auto &s=state();std::unique_lock lock(s.mutex);s.drained.wait_for(lock,std::chrono::seconds(5),[&]{return s.queue.empty()&&!s.writing;});}
QJsonObject logWindow(const QJsonObject &window){QJsonObject result;for(auto key:{"id","pid","app","box","clientBox","bufferBox","nativeBox","nativeClientBox","popup","locked"})if(window.contains(key))result[key]=window[key];return result;}
