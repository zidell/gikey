// SPDX-License-Identifier: GPL-2.0-or-later
#include "overlay.h"
#include "hint_layout.h"
#include "hint_font.h"
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <QWindow>
#ifdef GIKEY_KDE
#include <window.h>
#else
#include "platform/native.h"
#endif
struct Overlay::LabelLayout {
    struct Label {int target;QString text;QRectF ink;QVector<QPainterPath> glyphs;};
    QVector<Label> labels;
    QVector<HintLabelGroup> groups;
    QRect screen;
    QSize size;
};
Overlay::Overlay(QScreen *screen,const Config &config,bool preview):screen(screen),cfg(config),demo(preview){
    setWindowTitle("Gikey");
    setWindowFlags(Qt::FramelessWindowHint|Qt::Tool|Qt::WindowStaysOnTopHint|Qt::WindowDoesNotAcceptFocus|Qt::WindowTransparentForInput);
    setAttribute(Qt::WA_TranslucentBackground);setAttribute(Qt::WA_ShowWithoutActivating);winId();windowHandle()->setScreen(screen);
#ifdef GIKEY_KDE
    // KWin maps an unknown scope to NormalWindow. A persistent transparent
    // surface must not be picked instead of the app by window-move gestures.
    if(!preview){auto layer=LayerShellQt::Window::get(windowHandle());layer->setScope("tooltip");layer->setLayer(LayerShellQt::Window::LayerOverlay);
        layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);layer->setExclusiveZone(0);layer->setActivateOnShow(false);
        layer->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop)|LayerShellQt::Window::AnchorLeft);}
#endif
    setGeometry(screen->geometry());
    connect(screen,&QScreen::geometryChanged,this,[this](const QRect &g){setGeometry(g);layoutDirty=true;update();});
    // Map an empty transparent surface once. No map/unmap on hint transitions,
    // hence no compositor window-added fade/zoom animation for those transitions.
    show();
#ifndef GIKEY_KDE
    if(!preview)configureNativeOverlay(this);
#endif
}
Overlay::~Overlay()=default;
void Overlay::display(const QVector<Target> &items,const QString &p,const QString &s,const std::optional<Target> &chosen,bool modified){
    coordinateRegion.reset();
    if(items.size()!=targets.size())layoutDirty=true;
    else for(int i=0;i<items.size();++i)if(items[i].id!=targets[i].id||items[i].box!=targets[i].box||items[i].code!=targets[i].code||items[i].kind!=targets[i].kind||items[i].role!=targets[i].role){layoutDirty=true;break;}
    newTab=modified;targets=items;prefix=p;status=s;selected=chosen;update();
}
void Overlay::clear(){newTab=false;coordinateRegion.reset();targets.clear();layoutDirty=true;prefix.clear();status.clear();selected.reset();update();}
void Overlay::displayCoordinates(const QRectF &region,const QVector<Target> &cells,const QString &p,const QString &s){
    coordinateRegion=region;targets=cells;prefix=p;status=s;selected.reset();newTab=false;layoutDirty=true;update();
}
void Overlay::rebuildLabels(){
    layout=std::make_unique<LabelLayout>();layout->screen=screen->geometry();layout->size=size();
    auto origin=layout->screen.topLeft();QPointF offset(-origin.x(),-origin.y());
    auto font=hintFont(cfg.fontSize);QVector<QRectF> desired,boxes;QVector<bool> clicks,rowControl;
    for(int i=0;i<targets.size();++i){
        auto &t=targets[i];if(!QRectF(layout->screen).intersects(t.box))continue;
        LabelLayout::Label label;label.target=i;label.text=t.code.toUpper();double inkWidth=0;
        for(auto ch:label.text){QPainterPath glyph;glyph.addText(0,0,font,QString(ch));auto bounds=glyph.boundingRect();label.glyphs.append(glyph);label.ink=label.ink.united(bounds);inkWidth+=bounds.width();}
        inkWidth+=std::max(0,int(label.text.size())-1)*.75;
        double tw=inkWidth+2*cfg.paddingX,th=label.ink.height()+2*cfg.paddingY;
        auto r=t.box.translated(offset);bool scroll=t.kind=="scroll";
        bool compact=!scroll&&(t.role=="title bar button"||(r.width()<=40&&r.height()<=40));
        double x=scroll?r.right()-tw-3:r.left(),y=r.top();
        if(compact){x=r.center().x()-tw/2;y=std::min(r.top()-th/2,r.center().y()-2-th);}
        desired.append({std::clamp(x,0.,std::max(0.,width()-tw)),std::clamp(y,0.,std::max(0.,height()-th)),tw,th});
        boxes.append(r);clicks.append(!scroll);rowControl.append(!scroll&&t.role!="terminal pane frame"&&r.height()<=40&&(compact||t.role.contains("button")||t.role=="combo box"));layout->labels.append(std::move(label));
    }
    auto centered=nestedControlAnchors(boxes,clicks);
    for(int i=0;i<desired.size();++i)if(centered[i]){
        desired[i].moveCenter(boxes[i].center());
        desired[i].moveLeft(std::clamp(desired[i].left(),0.,std::max(0.,width()-desired[i].width())));
        desired[i].moveTop(std::clamp(desired[i].top(),0.,std::max(0.,height()-desired[i].height())));
        rowControl[i]=false;
    }
    alignHintRows(desired,boxes,rowControl);
    layout->groups=groupHintLabels(separateNestedHintLabels(desired,boxes,clicks,rect()),boxes,rect(),centered);layoutDirty=false;
}
void Overlay::paintEvent(QPaintEvent *){
    if(!screen)return;
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);if(demo)p.fillRect(rect(),QColor("#20252d"));
    auto origin=screen->geometry().topLeft();QPointF offset(-origin.x(),-origin.y());
    p.setFont(hintFont(cfg.fontSize));auto fm=p.fontMetrics();
    auto outline=[&](const Target &t){p.setBrush(Qt::NoBrush);p.setPen(QPen(cfg.scrollColor,cfg.borderWidth));p.drawRect(t.box.translated(offset).adjusted(1,1,-1,-1));};
    if(coordinateRegion){
        auto region=coordinateRegion->translated(offset);p.setPen(QPen(cfg.scrollColor,2));p.setBrush(Qt::NoBrush);p.drawRect(region.adjusted(1,1,-1,-1));
        double textWidth=0;for(auto &t:targets)textWidth=std::max(textWidth,double(fm.horizontalAdvance(t.code.toUpper())));
        auto board=region;bool panel=region.width()/3<textWidth+16||region.height()/3<fm.height()+16;
        // A fixed-size relative-position board stays readable when the selected
        // screen region is only a few pixels wide. The blue outline marks it.
        bool render=!panel||QRectF(screen->geometry()).contains(coordinateRegion->center());
        if(panel){
            QSizeF size(std::min(double(width()),std::max(180.,3*(textWidth+16))),std::min(double(height()-45),std::max(150.,3.*(fm.height()+16))));
            double x=region.right()+16;if(x+size.width()>width())x=region.left()-16-size.width();
            board={std::clamp(x,0.,std::max(0.,width()-size.width())),std::clamp(region.top(),0.,std::max(0.,height()-45-size.height())),size.width(),size.height()};
            if(board.intersects(region))board.moveTop(std::clamp(region.top()-size.height()-16,0.,std::max(0.,height()-45-size.height())));
            if(render){p.setPen(QPen(cfg.scrollColor,1));p.setBrush(QColor(32,37,45,245));p.drawRoundedRect(board,6,6);}
        }
        if(render)for(int i=0;i<targets.size();++i){
            QRectF cell(board.x()+(i%3)*board.width()/3,board.y()+(i/3)*board.height()/3,board.width()/3,board.height()/3);
            p.setPen(QPen(cfg.scrollColor,1));p.setBrush(Qt::NoBrush);p.drawRect(cell);
            if(!targets[i].code.startsWith(prefix))continue;
            auto text=targets[i].code.toUpper();QSizeF size(fm.horizontalAdvance(text)+12,fm.height()+8);QRectF badge(cell.center()-QPointF(size.width()/2,size.height()/2),size);
            p.setPen(Qt::NoPen);p.setBrush(cfg.clickColor);p.drawRoundedRect(badge,3,3);p.setPen(QColor("#101010"));p.drawText(badge,Qt::AlignCenter,text);
        }
    }else{
      for(auto &t:targets)if(t.kind=="scroll"&&t.code.startsWith(prefix))outline(t);if(selected)outline(*selected);
      if(layoutDirty||!layout||layout->screen!=screen->geometry()||layout->size!=size())rebuildLabels();
      for(auto &group:layout->groups){
        auto visible=[&](int member){return targets[layout->labels[member].target].code.startsWith(prefix);};
        if(std::none_of(group.members.cbegin(),group.members.cend(),visible))continue;
        bool shared=group.members.size()>1;
        if(shared){
            QPainterPath background;background.setFillRule(Qt::WindingFill);
            for(int n=0;n<group.members.size();++n)if(visible(group.members[n]))background.addRoundedRect(group.cells[n].adjusted(-2,-2,2,2),4,4);
            p.setPen(QPen(QColor("#202020"),1));p.setBrush(QColor("#202020"));p.drawPath(background);
        }
        for(int n=0;n<group.members.size();++n){auto index=group.members[n];if(!visible(index))continue;
            auto &item=layout->labels[index];auto &t=targets[item.target];auto label=group.cells[n];
            QColor color=t.kind=="scroll"?cfg.scrollColor:(newTab?QColor("#ff9b40"):cfg.clickColor);
            p.setBrush(color);p.setPen(QPen(QColor("#202020"),shared?0:1));p.drawRoundedRect(label,3,3);
            double baseline=label.y()+cfg.paddingY-item.ink.top(),cursor=label.x()+cfg.paddingX;
            for(int i=0;i<item.text.size();++i){QColor ink("#101010");if(i<prefix.size())ink.setAlphaF(cfg.matchedOpacity);auto bounds=item.glyphs[i].boundingRect();p.fillPath(item.glyphs[i].translated(cursor-bounds.left(),baseline),ink);cursor+=bounds.width()+.75;}
        }
      }
    }
    if(!status.isEmpty()){
        // A small static mode indicator; it does not receive keyboard focus.
        auto text=fm.elidedText(status,Qt::ElideRight,std::max(1,width()-32));double w=fm.horizontalAdvance(text)+24;QRectF box(std::max(4.,(width()-w)/2),height()-36,w,28);
        p.setPen(Qt::NoPen);p.setBrush(QColor(32,37,45,238));p.drawRoundedRect(box,5,5);p.setPen(Qt::white);p.drawText(box,Qt::AlignCenter,text);
    }
}
