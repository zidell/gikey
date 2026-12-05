// SPDX-License-Identifier: GPL-2.0-or-later
#include "app.h"
#include <QApplication>
#include <QJsonArray>
#include <iostream>
namespace { bool inputReady=true;int clicks=0; }
struct Backend::Private {};
Backend::Backend(const Config &,bool):d(std::make_unique<Private>()){}
Backend::~Backend()=default;
QJsonObject Backend::snapshot(){return {};}
bool Backend::ready(){return inputReady;}
bool Backend::act(const QPointF &,int,bool){return false;}
bool Backend::coordinateClick(const QPointF &){++clicks;return true;}
void Backend::setWebContext(const QJsonObject &,const QJsonObject &){}
bool Backend::webAction(const QString &,int,bool,bool,const QJsonObject &){return false;}
void Backend::cancel(){}
void Backend::heartbeat(){}
static void check(bool condition,const char *message){if(!condition)throw std::runtime_error(message);}
struct AppWorkerTest {
    static void run(){
        Config cfg;App app(cfg,{});QCoreApplication::removePostedEvents(&app);
        app.backend=std::make_unique<Backend>(cfg);
        app.window={{"id","fixture"},{"pid",42},{"clientBox",QJsonArray{100,100,900,700}}};
        auto reply=[&](QString code){app.busy=true;app.currentRequestId="fixture";app.receiveData({{"request_id","fixture"},{"error","fixture unavailable"},{"error_code",code}});};
        for(auto code:{"a11y_app_not_registered","a11y_window_not_exposed"}){
            reply(code);check(app.coordinateGrid.active(),"unsupported app did not enter coordinate selection");
            check(clicks==0,"fallback clicked without a coordinate selection");app.cancel();
        }
        reply("accessibility_query_timeout");check(!app.coordinateGrid.active(),"query failure was hidden by fallback");
        app.wanted=Target{};reply("a11y_app_not_registered");check(!app.coordinateGrid.active(),"failed target validation entered coordinate selection");app.wanted.reset();
        inputReady=false;reply("a11y_app_not_registered");check(!app.coordinateGrid.active(),"lost input ownership entered coordinate selection");inputReady=true;
        app.currentRequestId="fresh";app.busy=true;
        app.receiveData({{"request_id","stale"},{"error","fixture"},{"error_code","a11y_app_not_registered"}});
        check(!app.coordinateGrid.active()&&app.busy,"stale reply started coordinate selection");app.cancel();
        reply("a11y_app_not_registered");
        for(int depth=0;app.coordinateGrid.active()&&depth<12;++depth){
            auto code=app.coordinateGrid.cells()[0].code;for(auto c:code)app.key(QString(c));
        }
        check(clicks==1&&!app.coordinateGrid.active(),"explicit coordinate selection did not complete exactly one guarded click");
    }
};
int main(int argc,char **argv){QApplication q(argc,argv);try{AppWorkerTest::run();puts("PASS: unavailable apps use guarded coordinate selection; validation failures, stale replies and lost ownership do not");return 0;}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
