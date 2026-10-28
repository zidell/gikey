// SPDX-License-Identifier: GPL-2.0-or-later
#include "overlay.h"
#include <QApplication>
#include <cstdio>
static void check(bool value,const char *message){if(!value)throw std::runtime_error(message);}
static long inkBrightness(const QImage &image,QRect rect){long result=0;for(int y=rect.top();y<=rect.bottom();++y)for(int x=rect.left();x<=rect.right();++x){auto c=image.pixelColor(x,y);result+=c.red()+c.green()+c.blue();}return result;}
int main(int argc,char **argv){
    QApplication q(argc,argv);
    try{
        Config cfg;auto screen=q.primaryScreen();auto origin=screen->geometry().topLeft();Overlay o(screen,cfg,true);
        Target a;a.id="button";a.box=QRectF(origin.x()+40,origin.y()+40,100,40);a.code="qa";
        Target b;b.id="scroll";b.kind="scroll";b.box=QRectF(origin.x()+100,origin.y()+100,400,300);b.code="qw";
        o.display({a,b},"","");q.processEvents();auto plain=o.grab().toImage();
        check(plain.pixelColor(101,200)==cfg.scrollColor,"scroll border missing before selection");
        check(plain.pixelColor(40,45)!=plain.pixelColor(20,20),"click label not at upper-left");
        check(plain.pixelColor(490,108)!=plain.pixelColor(200,200),"scroll label not at upper-right");
        o.display({a,b},"","",{},true);q.processEvents();auto orange=o.grab().toImage();
        check(orange.pixelColor(41,48)==QColor("#ff9b40"),"Modified click hint not orange");
        check(orange.pixelColor(101,200)==cfg.scrollColor,"Modified click recolored scroll region");
        o.display({a,b},"q","");q.processEvents();auto matched=o.grab().toImage();
        check(inkBrightness(matched,QRect(42,42,10,14))>inkBrightness(plain,QRect(42,42,10,14)),"matched prefix not translucent");
        o.display({},"","",b);q.processEvents();check(o.grab().toImage().pixelColor(101,200)==cfg.scrollColor,"selected scroll border missing");
        Target small;small.id="small";small.role="title bar button";small.box=QRectF(origin.x()+300,origin.y()+40,20,20);small.code="qa";
        o.display({small},"","");q.processEvents();auto compact=o.grab().toImage();
        check(compact.pixelColor(305,35)!=compact.pixelColor(20,20),"Small-control hint is not above the button");
        check(compact.pixelColor(305,40)!=compact.pixelColor(20,20),"Small-control hint is not straddling the top edge");
        check(compact.pixelColor(305,50)==compact.pixelColor(20,20),"Small-control hint covers the button center");
        check(compact.pixelColor(305,75)==compact.pixelColor(20,20),"title bar hint extends too far below button");
        Target yellow=small,green=small;
        small.box=QRectF(origin.x()+300,origin.y()+40,16,16);
        yellow.box=small.box.translated(20,0);yellow.id="yellow";yellow.code="qs";
        green.box=small.box.translated(40,0);green.id="green";green.code="qd";
        o.display({small,yellow,green},"","");q.processEvents();compact=o.grab().toImage();
        bool drift=false;
        for(int y=20;y<70;++y)for(int x=370;x<450;++x)drift|=compact.pixelColor(x,y)!=compact.pixelColor(20,20);
        check(!drift,"Traffic-light labels drifted right to resolve collisions");
        small.role="button";o.display({small},"","");q.processEvents();compact=o.grab().toImage();
        check(compact.pixelColor(305,35)!=compact.pixelColor(20,20),"Small toolbar hint is not above the icon");
        check(compact.pixelColor(305,52)==compact.pixelColor(20,20),"Small toolbar hint still covers the lower half of the icon");
        o.clear();q.processEvents();auto cleared=o.grab().toImage();
        check(o.isVisible(),"surface unmapped on cancel (would cause compositor animation)");
        check(cleared.pixelColor(101,200)==cleared.pixelColor(20,20),"old border not cleared");
        puts("PASS: upper-left/right anchors, scroll border before/after selection, prefix opacity, persistent surface clear");return 0;
    }catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
