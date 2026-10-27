// SPDX-License-Identifier: GPL-2.0-or-later
#include "accessibility.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QMetaObject>
#include <thread>
#include <iostream>
int workerMain(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try{
        Accessibility reader;
        auto send=[](const QJsonObject &o){auto data=QJsonDocument(o).toJson(QJsonDocument::Compact);std::cout.write(data.constData(),data.size());std::cout<<'\n'<<std::flush;};
        std::thread input([&]{
            std::string line;
            while(std::getline(std::cin,line)){
                if(line.size()>1024*1024)break;auto data=QByteArray::fromStdString(line);
                QMetaObject::invokeMethod(&app,[&,data]{QJsonParseError error;auto doc=QJsonDocument::fromJson(data,&error);if(error.error!=QJsonParseError::NoError){send({{"error","Invalid request JSON"}});return;}send(reader.request(doc.object()));},Qt::QueuedConnection);
            }
            QMetaObject::invokeMethod(&app,&QCoreApplication::quit,Qt::QueuedConnection);
        });
        send({{"ready",true}});int result=app.exec();input.join();return result;
    }catch(const std::exception &e){std::cerr<<"Accessibility: "<<e.what()<<'\n';return 1;}
}
