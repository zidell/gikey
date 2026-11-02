// SPDX-License-Identifier: GPL-2.0-or-later
#include "overlay.h"
#include "hint_font.h"
#include <QFontInfo>
#include "hint_layout.h"
#include "coordinate_grid.h"
#include <QApplication>
#include <cstdio>
static void check(bool value,const char *message){if(!value)throw std::runtime_error(message);}
static long inkBrightness(const QImage &image,QRect rect){long result=0;for(int y=rect.top();y<=rect.bottom();++y)for(int x=rect.left();x<=rect.right();++x){auto c=image.pixelColor(x,y);result+=c.red()+c.green()+c.blue();}return result;}
int main(int argc,char **argv){
    QApplication q(argc,argv);
    try{
        auto font=hintFont(10);
        check(font.pixelSize()==13&&font.weight()==QFont::Bold,"Hint font lost shared logical size or weight");
        check(QFontInfo(font).family()=="Noto Sans","Hint font substituted an OS default");
        check(qAbs(QFontMetricsF(font).capHeight()-9.28125)<0.1,"Hint glyph height changed with platform DPI");
        if(q.arguments().contains("--font-only"))return 0;

        auto groups=groupHintLabels({{100,80,22,18},{110,80,22,18},{130,80,22,18},{400,80,22,18}},
                                    {{100,90,100,30},{106,90,16,16},{130,90,16,16},{400,90,16,16}},{0,0,800,600});
        check(groups.size()==2&&groups[0].members.size()==3&&groups[0].members.contains(0)&&groups[0].members.contains(1)&&groups[0].members.contains(2),"Expanded/transitive overlap group lost a member or swallowed a distant label");
        auto anchorCell=groups[0].cells[groups[0].members.indexOf(1)];
        check(anchorCell.center().x()==121,"Close/small control hint moved away from its original anchor");
        for(auto &group:groups)for(int n=0;n<group.members.size();++n){auto i=group.members[n];check(group.cells[n].left()==QVector<double>{100,110,130,400}[i],"A grouped hint moved sideways onto another control");}
        for(auto &group:groups)for(int i=0;i<group.cells.size();++i)for(int j=i+1;j<group.cells.size();++j)check(!group.cells[i].intersects(group.cells[j]),"Grouped hint cells overlap");
        QVector<QRectF> dense(30,QRectF(60,390,20,18)),denseTargets(30,QRectF(60,390,16,20));
        auto wrapped=groupHintLabels(dense,denseTargets,{0,0,96,500});
        check(wrapped.size()==1&&wrapped[0].members.size()==30&&QRectF(0,0,96,500).contains(wrapped[0].box),"Dense group did not wrap within the display");
        check(!wrapped[0].box.contains(denseTargets[0].center()),"Wrapped group covered its button center");
        QVector<QRectF> grid,gridTargets;for(int i=0;i<1728;++i){QRectF r((i%48)*36,(i/48)*28,20,18);grid.append(r);gridTargets.append(r.translated(0,10));}
        check(groupHintLabels(grid,gridTargets,{0,0,2000,2000}).size()==1728,"Distant labels were grouped by the sweep");
        QVector<QRectF> nestedLabels{{100,80,24,18},{100,78,24,18},{400,80,24,18},{570,78,24,18}};
        QVector<QRectF> nestedTargets{{100,80,200,28},{103,85,18,18},{400,80,200,28},{573,85,18,18}};
        auto separated=separateNestedHintLabels(nestedLabels,nestedTargets,{true,true,true,true},{0,0,800,600});
        check(separated[0].center().x()==nestedTargets[0].center().x(),"Containing target hint was not placed over its own free center");
        check(separated[1]==nestedLabels[1]&&separated[3]==nestedLabels[3],"Nested close hint moved from its own anchor");
        check(separated[2].center()==nestedTargets[2].center(),"Right-close row hint was not placed inside its own row");
        check(groupHintLabels(separated,nestedTargets,{0,0,800,600}).size()==4,"Title and close hints still share the close anchor");
        auto scrollLabels=separateNestedHintLabels(nestedLabels,nestedTargets,{false,true,true,true},{0,0,800,600});
        {   // Chrome toolbar: back (34pt), site info (24pt), extension (34pt) share a row; a lower row stays apart.
            QVector<QRectF> rowTargets{{397,209,34,34},{517,214,24,24},{1900,209,34,34},{397,300,24,24}};
            QVector<QRectF> rowLabels{{400,198,28,22},{515,202,28,22},{1903,198,28,22},{395,288,28,22}};
            alignHintRows(rowLabels,rowTargets,{true,true,true,true});
            check(rowLabels[0].top()==198&&rowLabels[1].top()==198&&rowLabels[2].top()==198,"Toolbar row hints not aligned");
            check(rowLabels[1].left()==515&&rowLabels[3].top()==288,"Row alignment moved a hint sideways or merged another row");
            QVector<QRectF> skipped{{400,198,28,22},{515,202,28,22}};alignHintRows(skipped,{{397,209,34,34},{517,214,24,24}},{true,false});
            check(skipped[1].top()==202,"Ineligible hint was aligned");
        }
        check(scrollLabels[0]==nestedLabels[0],"Scroll label was repositioned as a click container");
        auto clipped=separateNestedHintLabels({{0,80,24,18},{0,78,24,18}},{{-1000,80,1500,28},{0,85,18,18}},{true,true},{0,0,800,600});
        check(QRectF(0,0,800,600).contains(clipped[0]),"Partially visible container moved its label offscreen");
        // Chrome exposes overlapping tab boxes inside two clickable strip
        // containers. The title belongs inside its tab even when the X is on
        // the right and does not collide with the old upper-left title anchor.
        QVector<QRectF> chromeTargets{{381,27,1980,41},{409,27,1684,41}};
        QVector<QRectF> chromeLabels{{381,27,24,18},{409,27,24,18}};
        QVector<bool> chromeClicks{true,true};
        for(int i=0;i<7;++i){
            auto x=409.+238*i;
            chromeTargets.append({x,27,256,41});chromeLabels.append({x,27,24,18});chromeClicks.append(true);
            chromeTargets.append({x+214,33,28,28});chromeLabels.append({x+216,38,24,18});chromeClicks.append(true);
        }
        auto chromeAnchors=nestedControlAnchors(chromeTargets,chromeClicks);
        auto chromeSeparated=separateNestedHintLabels(chromeLabels,chromeTargets,chromeClicks,{0,0,3008,1692});
        auto chromeGroups=groupHintLabels(chromeSeparated,chromeTargets,{0,0,3008,1692},chromeAnchors);
        for(int i=2;i<chromeTargets.size();++i){
            auto g=std::find_if(chromeGroups.cbegin(),chromeGroups.cend(),[&](auto &group){return group.members.contains(i);});
            auto cell=g->cells[g->members.indexOf(i)];
            check(cell.center()==chromeTargets[i].center(),"Chrome tab title or X was pushed away from its own center");
        }
        // Real tab/close rectangles collected from Terminal.app and Ghostty.
        // Render-only geometry checks do not activate either application.
        for(auto pair:QVector<QPair<QRectF,QRectF>>{{{1052,582,715,28},{1055,587,18,18}},{{757,86,604,28},{761,91,18,18}},{{1125,551,469,42},{1573,562,20,20}}}){
            auto parent=pair.first,child=pair.second;
            QVector<QRectF> labels{{parent.left(),parent.top(),24,18},{child.center().x()-12,child.top()-9,24,18}};
            auto result=separateNestedHintLabels(labels,{parent,child},{true,true},{0,0,3008,1692});
            check(parent.contains(result[0])&&!result[0].intersects(result[1]),"Real tab's title hint did not stay separate inside its own tab");
            check(result[1].center().x()==child.center().x()&&result[1]==labels[1],"Real terminal close hint drifted away from its X");
            check(groupHintLabels(result,{parent,child},{0,0,3008,1692}).size()==2,"Real terminal title hint was grouped at its close button");
            auto anchored=nestedControlAnchors({parent,child},{true,true});
            check(!anchored[0]&&anchored[1],"Nested close button did not receive an exact center anchor");
            labels[1].moveCenter(child.center());
            result=separateNestedHintLabels(labels,{parent,child},{true,true},{0,0,3008,1692});
            auto exact=groupHintLabels(result,{parent,child},{0,0,3008,1692},anchored);
            auto cell=std::find_if(exact.cbegin(),exact.cend(),[](auto &g){return g.members.contains(1);});
            check(cell!=exact.cend()&&cell->cells[cell->members.indexOf(1)].center()==child.center(),"Close label is above its X rather than on the X");
        }
        auto edge=groupHintLabels({{0,0,24,18},{15,0,24,18}},{{4,4,16,16},{19,4,16,16}},{0,0,100,100});
        check(edge.size()==1&&edge[0].cells[0].left()==0&&edge[0].cells[1].left()==15,"Screen-edge grouping lost individual x anchors");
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
        for(auto target:{small,yellow,green}){auto point=target.box.center()-QPointF(origin);check(compact.pixelColor(qRound(point.x()),qRound(point.y()))==compact.pixelColor(20,20),"Staggered shared background covers a button center");}
        o.display({small,yellow,green},"qs","");q.processEvents();auto prefixGroup=o.grab().toImage();
        check(prefixGroup.pixelColor(305,35)==prefixGroup.pixelColor(20,20),"Filtered hint left an empty shared background behind");
        small.role="button";o.display({small},"","");q.processEvents();compact=o.grab().toImage();
        check(compact.pixelColor(305,35)!=compact.pixelColor(20,20),"Small toolbar hint is not above the icon");
        check(compact.pixelColor(305,52)==compact.pixelColor(20,20),"Small toolbar hint still covers the lower half of the icon");
        Target tab=small,close=small;tab.id="tab";tab.role="page tab";tab.box=QRectF(origin.x()+300,origin.y()+40,100,32);tab.code="qa";
        close.id="close";close.box=QRectF(origin.x()+300,origin.y()+44,16,16);close.code="qw";
        auto closeBounds=[&](const QImage &image){QRect found;for(int y=44;y<64;++y)for(int x=290;x<328;++x)if(image.pixelColor(x,y)==cfg.clickColor)found=found.united(QRect(x,y,1,1));return found;};
        o.display({tab,close},"","");q.processEvents();auto grouped=o.grab().toImage();
        check(grouped.pixelColor(308,52)!=grouped.pixelColor(20,20),"Nested close badge is missing from the actual X center");
        check(grouped.pixelColor(390,56)==grouped.pixelColor(20,20),"Group still draws a leader line across the tab");
        o.display({tab,close},"qw","");q.processEvents();auto filtered=o.grab().toImage();
        check(!closeBounds(grouped).isEmpty()&&closeBounds(grouped)==closeBounds(filtered),"Prefix filtering moved the close hint off its X");
        check(filtered.pixelColor(350,45)==filtered.pixelColor(20,20),"Prefix retained the title hint");
        CoordinateGrid pointGrid;pointGrid.start({origin.x()+40.,origin.y()+100.,360,300},cfg.alphabet);
        o.displayCoordinates(pointGrid.region(),pointGrid.cells(),"","");q.processEvents();auto coarse=o.grab().toImage();
        check(coarse.pixelColor(41,140)==cfg.scrollColor,"Coordinate region outline missing");
        for(int i=0;i<3;++i)check(pointGrid.choose(pointGrid.cells()[4].code),"Coordinate center refinement failed");
        o.displayCoordinates(pointGrid.region(),pointGrid.cells(),"","");q.processEvents();auto fine=o.grab().toImage();QRect badges;
        for(int y=0;y<fine.height();++y)for(int x=0;x<fine.width();++x)if(fine.pixelColor(x,y)==cfg.clickColor)badges=badges.united(QRect(x,y,1,1));
        check(badges.width()>=120&&badges.height()>=90,"Fine coordinate labels collapsed into unreadable tiny cells");
        o.clear();q.processEvents();auto cleared=o.grab().toImage();
        check(o.isVisible(),"surface unmapped on cancel (would cause compositor animation)");
        check(cleared.pixelColor(101,200)==cleared.pixelColor(20,20),"old border not cleared");
        puts("PASS: upper-left/right anchors, scroll border before/after selection, prefix opacity, persistent surface clear");return 0;
    }catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
