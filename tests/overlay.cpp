// SPDX-License-Identifier: GPL-2.0-or-later
#include "overlay.h"
#include "hint_layout.h"
#include <QApplication>
#include <cstdio>
static void check(bool value,const char *message){if(!value)throw std::runtime_error(message);}
static long inkBrightness(const QImage &image,QRect rect){long result=0;for(int y=rect.top();y<=rect.bottom();++y)for(int x=rect.left();x<=rect.right();++x){auto c=image.pixelColor(x,y);result+=c.red()+c.green()+c.blue();}return result;}
int main(int argc,char **argv){
    QApplication q(argc,argv);
    try{
        auto groups=groupHintLabels({{100,80,22,18},{110,80,22,18},{140,80,22,18},{400,80,22,18}},
                                    {{100,90,100,30},{106,90,16,16},{140,90,16,16},{400,90,16,16}},{0,0,800,600});
        check(groups.size()==2&&groups[0].members.size()==3&&groups[0].members.contains(0)&&groups[0].members.contains(1)&&groups[0].members.contains(2),"Expanded/transitive overlap group lost a member or swallowed a distant label");
        auto anchorCell=groups[0].cells[groups[0].members.indexOf(1)];
        check(anchorCell.center().x()==121,"Close/small control hint moved away from its original anchor");
        for(auto &group:groups)for(int i=0;i<group.cells.size();++i)for(int j=i+1;j<group.cells.size();++j)check(!group.cells[i].intersects(group.cells[j]),"Grouped hint cells overlap");
        QVector<QRectF> dense(30,QRectF(60,390,20,18)),denseTargets(30,QRectF(60,390,16,20));
        auto wrapped=groupHintLabels(dense,denseTargets,{0,0,96,500});
        check(wrapped.size()==1&&wrapped[0].members.size()==30&&QRectF(0,0,96,500).contains(wrapped[0].box),"Dense group did not wrap within the display");
        check(!wrapped[0].box.contains(denseTargets[0].center()),"Wrapped group covered its button center");
        QVector<QRectF> grid,gridTargets;for(int i=0;i<1728;++i){QRectF r((i%48)*36,(i/48)*28,20,18);grid.append(r);gridTargets.append(r.translated(0,10));}
        check(groupHintLabels(grid,gridTargets,{0,0,2000,2000}).size()==1728,"Distant labels were grouped by the sweep");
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
        for(int y=20;y<70;++y)for(int x=400;x<450;++x)drift|=compact.pixelColor(x,y)!=compact.pixelColor(20,20);
        check(!drift,"Traffic-light group drifted far from its buttons");
        small.role="button";o.display({small},"","");q.processEvents();compact=o.grab().toImage();
        check(compact.pixelColor(305,35)!=compact.pixelColor(20,20),"Small toolbar hint is not above the icon");
        check(compact.pixelColor(305,52)==compact.pixelColor(20,20),"Small toolbar hint still covers the lower half of the icon");
        Target tab=small,close=small;tab.id="tab";tab.role="page tab";tab.box=QRectF(origin.x()+300,origin.y()+40,100,32);tab.code="qa";
        close.id="close";close.box=QRectF(origin.x()+300,origin.y()+44,16,16);close.code="qw";
        auto colorBounds=[&](const QImage &image){QRect found;for(int y=10;y<44;++y)for(int x=260;x<400;++x)if(image.pixelColor(x,y)==cfg.clickColor)found=found.united(QRect(x,y,1,1));return found;};
        o.display({tab,close},"","");q.processEvents();auto grouped=o.grab().toImage();auto both=colorBounds(grouped);
        check(grouped.pixelColor(350,56)==grouped.pixelColor(20,20),"Group still draws a leader line across the tab");
        o.display({tab,close},"qw","");q.processEvents();auto filtered=colorBounds(o.grab().toImage());
        check(!both.isEmpty()&&!filtered.isEmpty()&&filtered.left()==both.left()&&filtered.top()==both.top()&&filtered.width()<both.width(),"Prefix filtering moved the first grouped hint or kept a nonmatching code");
        o.clear();q.processEvents();auto cleared=o.grab().toImage();
        check(o.isVisible(),"surface unmapped on cancel (would cause compositor animation)");
        check(cleared.pixelColor(101,200)==cleared.pixelColor(20,20),"old border not cleared");
        puts("PASS: upper-left/right anchors, scroll border before/after selection, prefix opacity, persistent surface clear");return 0;
    }catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
