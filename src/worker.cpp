// SPDX-License-Identifier: GPL-2.0-or-later
#include "accessibility.h"
#include "logging.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonArray>
#include <QMetaObject>
#include <thread>
#include <iostream>
#include <condition_variable>
#include <mutex>
#include <chrono>
#include <cstdlib>
int workerMain(int argc,char **argv){
    QCoreApplication app(argc,argv);app.setApplicationName("gikey");initializeLogging("worker");
    try{
        std::unique_ptr<Accessibility> reader;
        auto send=[](const QJsonObject &o){auto data=QJsonDocument(o).toJson(QJsonDocument::Compact);std::cout.write(data.constData(),data.size());std::cout<<'\n'<<std::flush;};
        std::mutex shutdownMutex;std::condition_variable shutdownChanged;bool shuttingDown=false;
        std::thread input([&]{
            std::string line;
            while(std::getline(std::cin,line)){
                if(line.size()>1024*1024)break;auto data=QByteArray::fromStdString(line);
                QMetaObject::invokeMethod(&app,[&,data]{QJsonParseError error;auto doc=QJsonDocument::fromJson(data,&error);if(error.error!=QJsonParseError::NoError){send({{"error","Invalid request JSON"}});return;}auto request=doc.object();auto id=request["request_id"].toString();auto operation=request["operation"]=="web-context"?"web-context":request.contains("wanted")?"validate":"collect";
                    logEvent("accessibility.request",{{"request_id",id},{"operation",operation},{"window",logWindow(request["window"].toObject())},{"budget_ms",request["budget_ms"]}});
                    auto result=reader->request(request);result["request_id"]=id;
                    QJsonObject details{{"request_id",id},{"operation",operation},{"query_ms",result["query_ms"]},{"visited",result["visited"]},{"targets",result["targets"].toArray().size()}};
                    for(auto key:{"error","error_code","diagnostics"})if(result.contains(key))details[key]=result[key];
                    logEvent("accessibility.result",details,result.contains("error")?"error":"info");send(result);},Qt::QueuedConnection);
            }
            QMetaObject::invokeMethod(&app,&QCoreApplication::quit,Qt::QueuedConnection);
            // EOF also means the controller disappeared. A native accessibility
            // call can block the event loop indefinitely, including its queued
            // quit. Reuse the input thread as an independent shutdown deadline.
            std::unique_lock lock(shutdownMutex);
            if(!shutdownChanged.wait_for(lock,std::chrono::seconds(5),[&]{return shuttingDown;}))std::_Exit(EXIT_FAILURE);
        });
        // Start EOF observation before initializing native APIs: provider/COM
        // initialization itself can block before the first ready message.
        try{reader=std::make_unique<Accessibility>();}
        catch(const std::exception &e){
            logEvent("worker.failure",{{"error",QString::fromUtf8(e.what())}},"error");
            std::cerr<<"Accessibility: "<<e.what()<<'\n'<<std::flush;flushLogs();
            // stdin may still be waiting for a live controller. Exit this
            // worker without waiting for that thread or native destructors.
            std::_Exit(EXIT_FAILURE);
        }
        send({{"ready",true}});int result=app.exec();
        {std::lock_guard lock(shutdownMutex);shuttingDown=true;}shutdownChanged.notify_one();
        input.join();return result;
    }catch(const std::exception &e){logEvent("worker.failure",{{"error",QString::fromUtf8(e.what())}},"error");std::cerr<<"Accessibility: "<<e.what()<<'\n';return 1;}
}
