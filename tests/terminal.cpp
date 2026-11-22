// SPDX-License-Identifier: GPL-2.0-or-later
#include "platform/terminal_panes.h"
#include <QPainter>
#include <QCoreApplication>
#include <cstdio>
int main(int argc,char **argv){QCoreApplication app(argc,argv);try{
    QJsonObject window{{"id","window-a"},{"pid",42},{"app","com.mitchellh.ghostty"},{"box",rectToJson({-1200,40,800,630})},{"clientBox",rectToJson({-1200,70,800,600})}};
    auto target=terminalViewport(window);require(target&&target->kind=="scroll"&&target->box==QRectF(-1200,70,800,600),"Native terminal viewport missing or includes decoration");
    require(matchesTerminalViewport(window,*target),"Own viewport failed validation");
    auto changed=window;changed["id"]="window-b";require(!matchesTerminalViewport(changed,*target),"Another window passed validation");
    changed=window;changed["pid"]=43;require(!matchesTerminalViewport(changed,*target),"Another process passed validation");
    changed=window;changed["clientBox"]=rectToJson({-1200,70,400,600});require(!matchesTerminalViewport(changed,*target),"Resized viewport passed validation");
    changed=window;changed["app"]="unknown";require(!terminalViewport(changed),"Unknown app was guessed to be a terminal");
    changed=window;changed["popup"]=true;require(!terminalViewport(changed),"Popup was treated as terminal content");
    changed=window;changed["clientBox"]=rectToJson({0,0,800,600});require(!terminalViewport(changed),"Viewport outside window accepted");
    QImage image(800,600,QImage::Format_RGB32);image.fill(QColor("#202020"));
    {QPainter p(&image);p.setPen(QPen(QColor("#999999"),1));p.drawRect(QRect(10,20,380,560));p.setPen(QColor("#55dd88"));p.drawRect(QRect(410,20,380,560));
     // A pane title interrupts the top stroke.
     p.fillRect(QRect(40,18,120,5),QColor("#202020"));}
    auto panes=terminalPaneTargets(window,image);require(panes.size()==2,"Two framed panes were not detected");
    require(panes[0].kind=="click"&&panes[0].box.center().x()<panes[1].box.center().x(),"Pane order or click kind incorrect");
    require(panes[0].box.center().y()<window["clientBox"].toArray()[1].toDouble()+30,"Pane click must stay on its title frame");
    auto oldId=panes[0].id;
    QImage resized(800,600,QImage::Format_RGB32);resized.fill(QColor("#202020"));
    {QPainter p(&resized);p.setPen(QColor("#999999"));p.drawRect(QRect(10,20,280,560));p.drawRect(QRect(310,20,480,560));}
    auto updated=terminalPaneTargets(window,resized);require(updated.size()==2&&updated[0].id!=oldId,"Pane resize did not invalidate identity");
    TerminalPaneSnapshot snapshot;auto cached=snapshot.collect(window,image);
    require(cached.size()==2&&snapshot.validate(window,cached[0],image),"Focused frame revalidation rejected an unchanged pane");
    require(!snapshot.validate(window,cached[0],resized),"Focused frame revalidation accepted resized pane");
    require(!snapshot.validate(changed,cached[0],image),"Focused frame revalidation ignored changed window");
    auto wrongWindow=window;wrongWindow["id"]="window-b";require(!snapshot.validate(wrongWindow,cached[0],image),"Changed window identity passed focused validation");
    require(!snapshot.validate(window,cached[0],QImage()),"Failed fresh capture passed validation");
    auto forged=cached[0];forged.box.translate(10,0);require(!snapshot.validate(window,forged,image),"Forged pane geometry bypassed snapshot");
    require(!snapshot.validate(window,cached[0],image.scaled(1600,1200)),"Changed screenshot scale passed focused validation");
    QImage notice=image;
    {QPainter p(&notice);p.setPen(Qt::gray);p.drawRect(425,100,350,160);}
    auto withNotice=terminalPaneTargets(window,notice);
    require(withNotice.size()==panes.size(),"Nested TUI notice discarded the pane layout");
    for(int i=0;i<panes.size();++i)require(withNotice[i].id==panes[i].id,"TUI notice changed pane identity");
    require(snapshot.validate(window,cached[1],notice),"Nested notice blocked fresh pane validation");
    TerminalPaneSnapshot noticeSnapshot;auto noticeCached=noticeSnapshot.collect(window,notice);
    require(noticeSnapshot.validate(window,noticeCached[1],image),"Dismissed notice invalidated the enclosing pane");
    QImage split=image;{QPainter p(&split);p.setPen(Qt::gray);p.drawLine(210,20,210,580);}
    require(!snapshot.validate(window,cached[0],split),"New vertical split passed old pane validation");
    QImage blank(800,600,QImage::Format_RGB32);blank.fill(Qt::black);require(terminalPaneTargets(window,blank).isEmpty(),"Blank terminal generated pane hints");
    QImage single(800,600,QImage::Format_RGB32);single.fill(Qt::black);{QPainter p(&single);p.setPen(Qt::gray);p.drawRect(10,20,780,560);}
    require(terminalPaneTargets(window,single).isEmpty(),"Single decorative box generated pane hints");
    QImage rounded(800,600,QImage::Format_RGB32);rounded.fill(QColor("#202020"));
    {QPainter p(&rounded);p.setRenderHint(QPainter::Antialiasing);p.setPen(QPen(Qt::gray,1.5));p.drawRoundedRect(QRectF(10,20,380,560),6,6);p.drawRoundedRect(QRectF(410,20,380,560),6,6);}
    require(terminalPaneTargets(window,rounded).size()==2,"Rounded antialiased frames missing");
    QImage stacked(800,600,QImage::Format_RGB32);stacked.fill(Qt::black);
    {QPainter p(&stacked);p.setPen(Qt::gray);p.drawRect(10,10,780,270);p.drawRect(10,310,780,270);}
    require(terminalPaneTargets(window,stacked).size()==2,"Vertically stacked panes missing");
    // A stack has only one expanded rectangle; collapsed entries are single
    // title strokes with corner stems, above and below the expanded pane.
    QImage collapsed(800,600,QImage::Format_RGB32);collapsed.fill(Qt::black);
    auto drawTitle=[](QPainter &p,int left,int right,int y,int direction=1){
        p.drawLine(left+5,y,left+25,y);p.drawLine(left+150,y,right-5,y);
        p.drawLine(left,y+direction*3,left,y+direction*8);p.drawLine(right,y+direction*3,right,y+direction*8);
    };
    {QPainter p(&collapsed);p.setPen(Qt::gray);p.drawRect(10,90,780,420);
        drawTitle(p,10,790,30);drawTitle(p,10,790,60);drawTitle(p,10,790,540,-1);drawTitle(p,10,790,570,-1);}
    auto collapsedTargets=terminalPaneTargets(window,collapsed);
    require(collapsedTargets.size()==5,"Collapsed stack titles above/below a single expanded pane missing");
    require(collapsedTargets[0].box.center().y()<collapsedTargets[1].box.center().y(),"Collapsed titles not sorted");
    for(auto &entry:collapsedTargets)require(entry.box.height()==3,"Collapsed title click escaped its title row");
    auto shiftedWindow=window;shiftedWindow["id"]="different-window";
    auto shiftedTitles=terminalPaneTargets(shiftedWindow,collapsed);
    require(shiftedTitles.size()==5&&shiftedTitles[0].id!=collapsedTargets[0].id,"Collapsed title identity ignored its window");
    TerminalPaneSnapshot stackSnapshot;auto stackCached=stackSnapshot.collect(window,collapsed);
    for(auto &entry:stackCached)require(stackSnapshot.validate(window,entry,collapsed),"Focused stack title revalidation failed");
    auto longTitles=collapsed;
    {QPainter p(&longTitles);for(int y:{30,90,540})p.fillRect(40,y-2,550,5,Qt::black);}
    auto longTitleTargets=terminalPaneTargets(window,longTitles);
    require(longTitleTargets.size()==5,"Long expanded/collapsed titles broke the stack title chain");
    TerminalPaneSnapshot longTitleSnapshot;auto longTitleCached=longTitleSnapshot.collect(window,longTitles);
    for(auto &entry:longTitleCached)require(longTitleSnapshot.validate(window,entry,longTitles),"Long title failed fresh frame validation");
    auto mixedTitles=image;
    {QPainter p(&mixedTitles);p.fillRect(35,18,275,5,QColor("#202020"));p.fillRect(435,18,275,5,QColor("#202020"));}
    require(terminalPaneTargets(window,mixedTitles).size()==2,"Long titles discarded the entire tiled layout");
    auto beforeExpand=collapsedTargets[0].id;
    QImage switched(800,600,QImage::Format_RGB32);switched.fill(Qt::black);
    {QPainter p(&switched);p.setPen(Qt::gray);p.drawRect(10,30,780,420);
        drawTitle(p,10,790,480);drawTitle(p,10,790,510);drawTitle(p,10,790,540,-1);drawTitle(p,10,790,570,-1);}
    auto switchedTargets=terminalPaneTargets(window,switched);
    require(switchedTargets.size()==5&&switchedTargets[0].id!=beforeExpand,"Expanding a stack entry did not invalidate its old target");
    require(!stackSnapshot.validate(window,stackCached[0],switched),"Expanded stack entry passed stale title validation");
    QImage vanished=collapsed;
    {QPainter p(&vanished);p.fillRect(0,15,800,32,Qt::black);}
    require(!stackSnapshot.validate(window,stackCached[0],vanished),"Missing collapsed title passed validation");
    QImage separators=collapsed;
    {QPainter p(&separators);p.fillRect(0,0,800,90,Qt::black);p.fillRect(0,520,800,80,Qt::black);p.setPen(Qt::gray);
        p.drawLine(15,60,785,60);p.drawLine(15,540,785,540);}
    require(terminalPaneTargets(window,separators).isEmpty(),"Separators without corner stems became collapsed titles");
    QImage internal(800,600,QImage::Format_RGB32);internal.fill(Qt::black);
    {QPainter p(&internal);p.setPen(Qt::gray);p.drawRect(10,20,780,560);drawTitle(p,10,790,120);}
    require(terminalPaneTargets(window,internal).isEmpty(),"Pane body content became a collapsed title");
    auto scaled=window;scaled["box"]=rectToJson({-1200,40,400,330});scaled["clientBox"]=rectToJson({-1200,70,400,300});
    auto scaledPanes=terminalPaneTargets(scaled,image);require(scaledPanes.size()==2&&scaledPanes[0].box.center().x()<-1100,"Pixel/logical coordinate mapping failed");
    require(terminalPaneTargets(window,image.scaled(800,300)).isEmpty(),"Wrong screenshot aspect ratio accepted");
    QImage text(800,600,QImage::Format_RGB32);text.fill(Qt::black);
    {QPainter p(&text);p.setPen(Qt::white);for(int y=20;y<590;y+=20)for(int x=10;x<790;x+=10)p.drawLine(x,y,x+4,y+8);}
    require(terminalPaneTargets(window,text).isEmpty(),"Terminal text generated pane frames");
    changed=window;changed["app"]="other";require(terminalPaneTargets(changed,image).isEmpty(),"Non-terminal generated pane hints");
    changed=window;changed["app"]="org.gikey.ghostty";require(terminalViewport(changed).has_value(),"Gikey Ghostty desktop class missing");
    for(auto app:{"com.apple.Terminal","com.github.wez.wezterm"}){changed=window;changed["app"]=app;require(terminalPaneTargets(changed,image).size()==2,"macOS terminal omitted shared pane detection");}
    puts("PASS: native terminal viewport, decoration exclusion, stale windows/processes, resize and popup rejection");return 0;
}catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
