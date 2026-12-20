// SPDX-License-Identifier: GPL-3.0-only
#include "app.h"
#include <QApplication>
#include <QJsonArray>
#include <iostream>
namespace { bool inputReady=true;int clicks=0;QPointF clickedPoint; }
struct Backend::Private {};
Backend::Backend(const Config &,bool):d(std::make_unique<Private>()){}
Backend::~Backend()=default;
QJsonObject Backend::snapshot(){return {};}
bool Backend::ready(){return inputReady;}
bool Backend::act(const QPointF &,int,bool){return false;}
bool Backend::coordinateClick(const QPointF &point){clickedPoint=point;++clicks;return true;}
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
        Target button;button.id="close";button.role="title bar button";button.box={950,70,24,24};
        auto collect=[&](QString name,QJsonArray items){
            app.window["app"]=name;app.currentRequestId="fixture";app.busy=true;
            app.receiveData({{"request_id","fixture"},{"targets",items}});
        };
        collect("parsecd",{button.json()});
        check(app.coordinateGrid.active()&&app.coordinateGrid.region()==QRectF(100,100,900,700),"Parsec did not start on its client area");
        app.key("backspace");
        check(!app.coordinateGrid.active()&&app.targets.size()==1&&clicks==0,"Parsec lost title hints");app.cancel();
        collect("other",{button.json()});
        check(!app.coordinateGrid.active()&&app.targets.size()==1,"other app changed");app.cancel();
        Target content;content.id="content";content.role="button";content.box={150,150,100,40};
        collect("parsecd",{button.json(),content.json()});
        check(!app.coordinateGrid.active()&&app.targets.size()==2,"Parsec content hints lost");app.cancel();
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
        for(int depth=0;depth<4;++depth){
            check(app.coordinateGrid.active()&&clicks==0,"900x700 clicked before the fourth choice");
            auto code=app.coordinateGrid.cells()[0].code;for(auto c:code)app.key(QString(c));
        }
        check(clickedPoint==QPointF(100+900./162,100+700./162),"Click missed the chosen cell center");
        check(clicks==1&&!app.coordinateGrid.active(),"explicit coordinate selection did not complete exactly one guarded click");
    }
};
int main(int argc,char **argv){QApplication q(argc,argv);try{AppWorkerTest::run();puts("PASS: unavailable apps use guarded coordinate selection; validation failures, stale replies and lost ownership do not");return 0;}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
