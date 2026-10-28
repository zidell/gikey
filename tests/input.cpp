// SPDX-License-Identifier: GPL-2.0-or-later
#include "platform/input_session.h"
#include "platform/coordinates.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <cstdio>
int main(int argc,char **argv){QCoreApplication app(argc,argv);try{
    Config cfg;InputSession session(cfg);QVector<QPair<QString,QString>> events;
    QJsonObject w{{"id","window"},{"pid",42},{"box",rectToJson({0,0,500,500})},{"clientBox",rectToJson({0,20,500,480})}};
    session.window=[&]{return w;};session.emitEvent=[&](QString type,QString key){events.append({type,key});};
    auto key=[&](unsigned code,bool down,qint64 time,QString letter="",bool escape=false,bool backspace=false){NativeKey e;e.code=code;e.down=down;e.up=!down;e.letter=letter;e.escape=escape;e.backspace=backspace;return session.key(e,time);};
    key(29,true,0);key(29,false,30);key(29,true,100);key(29,false,130);require(session.state()==1&&events.last().first=="trigger","Double modifier failed");
    require(key(53,true,150,"",true)&&session.state()==0,"Escape during loading not consumed");require(key(53,false,160,"",true),"Escape release leaked");
    key(29,true,200);key(29,false,230);key(29,true,300);key(29,false,330);require(session.ready(),"Ready failed");
    require(key(16,true,350,"q")&&events.last()==qMakePair(QString("key"),QString("q")),"Hint key not delivered");session.cancel();require(key(16,false,360,"q"),"Swallowed release leaked after cancellation");
    key(29,true,400);key(29,false,430);key(29,true,500);key(29,false,530);w["id"]="other";require(!session.ready()&&session.state()==0,"Window switch not rejected");
    key(29,true,600);key(29,false,630);key(29,true,700);key(29,false,730);NativeKey typed;typed.code=30;typed.down=true;typed.letter="a";require(!session.key(typed,740)&&session.state()==0,"Typing during recognition should pass through and cancel");
    session.cancel();NativeKey expired;expired.code=29;expired.down=true;require(!session.key(expired,800,false),"Expired lease consumed key");expired.down=false;expired.up=true;session.key(expired,830,false);expired.down=true;expired.up=false;session.key(expired,900,false);expired.down=false;expired.up=true;session.key(expired,930,false);require(session.state()==0,"Expired lease armed mode");
    QJsonArray displays{QJsonObject{{"native",rectToJson({-1920,0,1920,1080})},{"logical",rectToJson({-1920,0,1920,1080})}},QJsonObject{{"native",rectToJson({0,0,3840,2160})},{"logical",rectToJson({0,0,1920,1080})}}};
    auto scaled=nativeToLogical({400,200,200,100},displays);require(scaled==QRectF(200,100,100,50),"DPI rectangle mapping failed");require(logicalToNative({250,125},displays)==QPointF(500,250),"DPI point mapping failed");require(nativeToLogical({-1800,100,300,50},displays)==QRectF(-1800,100,300,50),"Negative screen mapping failed");
    auto doc=documentToViewport({334,65,2226,1375},{239,47,1590,982},{});
    auto button=doc.mapRect(QRectF{422,309,159,78});require(std::abs(button.x()-301.857)<.01&&std::abs(button.y()-221.286)<.01,"Chromium mixed coordinate mapping failed");
    require(documentToViewport({400,200,1800,2400},{300,150,900,500},doc,true)==doc,"Clipped nested document must retain renderer coordinates");
    require(documentToViewport({0,0,1000,2000},{0,0,1000,500},{},true).isIdentity(),"Nested logical document must not infer scale from overflow");
    auto negative=documentToViewport({-2240,140,1400,700},{-1600,100,1000,500},{});
    require(negative.mapRect(QRectF{-2100,280,140,70})==QRectF(-1500,200,100,50),"Document mapping on negative origins failed");
    require(documentToViewport({10,20,500,300},{10,20,500,300},{}).isIdentity(),"Logical document coordinates were scaled twice");
    bool rejected=false;try{documentToViewport({0,0,1400,900},{0,0,1000,500},{});}catch(...){rejected=true;}require(rejected,"Inconsistent document scale should be rejected");
    key(29,true,1000);key(29,false,1030);key(29,true,1100);key(29,false,1130);require(session.ready(),"Modifier regression setup failed");
    require(!key(125,true,1150)&&session.state()==0,"Meta press must cancel hints and reach window manager");
    require(!key(125,false,1160),"Meta release must reach window manager");
    puts("PASS: native session, Escape/loading, releases, modifier passthrough, window changes, mixed DPI and negative origins");return 0;
}catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
