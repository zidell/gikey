// SPDX-License-Identifier: GPL-3.0-only
#include "coordinate_grid.h"
#include "platform/point_guard.h"
#include "platform/input_session.h"
#include <QCoreApplication>
#include <cstdio>
#include <limits>
static void check(bool value,const char *message){if(!value)throw std::runtime_error(message);}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try{
        CoordinateGrid grid;Config cfg;QRectF parsec(688,305,1889,1057);
        for(auto size:{QSizeF(16,16),QSizeF(16.01,16),QSizeF(16,16.01)}){
            grid.start(QRectF(QPointF(),size),cfg.alphabet);
            check(grid.precise()==(size==QSizeF(16,16)),"Both sides must be at most 16 logical pixels");
        }
        grid.start(parsec,cfg.alphabet);auto cells=grid.cells();QSet<QString> codes;
        for(auto &t:cells){check(parsec.contains(t.box)&&t.kind=="coordinate"&&t.role=="manual grid region","Grid fabricated an AX control or escaped the active window");codes.insert(t.code);}
        check(cells.size()==9&&codes.size()==9,"Grid codes are not unique");
        auto wanted=QPointF(2000,1000);int levels=0;
        while(!grid.precise()){
            bool found=false;for(auto &t:grid.cells())if(t.box.contains(wanted)){check(grid.choose(t.code),"Valid region rejected");found=true;break;}
            check(found&&++levels<20,"Grid failed to converge on the chosen point");
        }
        check(std::abs(grid.region().center().x()-wanted.x())<=8&&std::abs(grid.region().center().y()-wanted.y())<=8,"Coordinate click exceeded its logical precision bound");
        check(levels==5,"1889x1057 should take five choices");
        check(grid.back()&&!grid.precise(),"Backspace did not restore the parent region");
        while(grid.back()){}check(grid.region()==parsec&&!grid.back(),"Backtracking escaped the root window");
        auto root=grid.region();check(!grid.choose("invalid")&&grid.region()==root,"Invalid code changed the region");
        grid.start({-1800,-200,1400,900},"ab");cells=grid.cells();codes.clear();
        for(auto &t:cells){codes.insert(t.code);check(t.code.size()==4,"Custom alphabet is not prefix-free");}
        check(codes.size()==9&&grid.choose(cells[8].code)&&std::abs(grid.region().right()+400)<1e-9,"Negative-monitor coordinates were lost");
        grid.clear();check(!grid.active()&&grid.cells().isEmpty(),"Cancel retained grid state");
        bool rejected=false;try{grid.start({0,0,std::numeric_limits<double>::infinity(),400},cfg.alphabet);}catch(...){rejected=true;}
        check(rejected,"Nonfinite coordinate region accepted");

        QJsonObject window{{"id","7"},{"pid",20},{"clientBox",rectToJson(parsec)}};QPointF point(1000,600);
        NativeWindowHit target{"7",20,parsec,1},ownOverlay{"99",42,{0,0,3008,1692},1};
        check(coordinateHitMatches(window,point,{ownOverlay,target},42),"Input-transparent own overlay blocked a coordinate click");
        check(!coordinateHitMatches(window,point,{{"8",21,parsec,1},target},42),"Covering app was clicked through");
        check(!coordinateHitMatches(window,point,{{"8",20,parsec,1},target},42),"Same-app popup was clicked through");
        check(!coordinateHitMatches(window,point,{{"8",21,parsec,0},target},42),"Alpha-zero foreign window was incorrectly treated as input-transparent");
        check(!coordinateHitMatches(window,point,{},42)&&!coordinateHitMatches(window,{1,1},{target},42),"Unverified or out-of-window point accepted");
        window["locked"]=true;check(!coordinateHitMatches(window,point,{target},42),"Locked desktop accepted a click");
        window["locked"]=false;window["popup"]=true;check(!coordinateHitMatches(window,point,{target},42),"Popup desktop accepted a click");
        window["popup"]=false;window["box"]=window["clientBox"];
        CoordinateGrid inputGrid;inputGrid.start(parsec,cfg.alphabet);InputSession session(cfg);
        session.window=[&]{return window;};session.emitEvent=[&](QString type,QString value){if(type=="cancel")inputGrid.clear();else if(type=="key")inputGrid.choose(value);};
        auto modifier=[&](bool down,qint64 time){NativeKey e;e.code=29;e.down=down;e.up=!down;session.key(e,time);};
        modifier(true,0);modifier(false,20);modifier(true,100);modifier(false,120);check(session.ready(),"Coordinate keyboard session could not arm");
        NativeKey letter;letter.code=100;letter.letter="a";letter.down=true;check(session.key(letter,150),"Grid letter leaked to the application");
        check(inputGrid.depth()==1,"Grid did not consume its first region code");letter.repeat=true;session.key(letter,200);
        check(inputGrid.depth()==1,"Held key repeatedly refined the grid toward an accidental click");
        letter.down=false;letter.up=true;check(session.key(letter,210),"Grid key release leaked");
        window["id"]="moved";check(!session.valid()&&!inputGrid.active()&&!session.actAllowed(),"Window switch retained a usable coordinate session");
        puts("PASS: coordinate refinement, precision, prefix codes, backtrack, monitors, cancel and native hit guards");return 0;
    }catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
