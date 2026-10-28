// SPDX-License-Identifier: GPL-2.0-or-later
#include "overlay.h"
#include <QPainter>
#include <algorithm>
#include <QWindow>
#ifdef GIKEY_KDE
#include <window.h>
#else
#include "platform/native.h"
#endif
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
    // Map an empty transparent surface once. No map/unmap on hint transitions,
    // hence no compositor window-added fade/zoom animation for those transitions.
    show();
#ifndef GIKEY_KDE
    if(!preview)configureNativeOverlay(this);
#endif
}
void Overlay::display(const QVector<Target> &items,const QString &p,const QString &s,const std::optional<Target> &chosen){targets=items;prefix=p;status=s;selected=chosen;update();}
void Overlay::clear(){targets.clear();prefix.clear();status.clear();selected.reset();update();}
void Overlay::paintEvent(QPaintEvent *){
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);if(demo)p.fillRect(rect(),QColor("#20252d"));
    auto origin=screen->geometry().topLeft();QPointF offset(-origin.x(),-origin.y());
    p.setFont(QFont("monospace",cfg.fontSize,QFont::Bold));auto fm=p.fontMetrics();
    auto outline=[&](const Target &t){p.setBrush(Qt::NoBrush);p.setPen(QPen(cfg.scrollColor,cfg.borderWidth));p.drawRect(t.box.translated(offset).adjusted(1,1,-1,-1));};
    for(auto &t:targets)if(t.kind=="scroll"&&t.code.startsWith(prefix))outline(t);if(selected)outline(*selected);
    QVector<QRectF> labels;
    for(auto &t:targets){
        if(!t.code.startsWith(prefix)||!QRectF(screen->geometry()).intersects(t.box))continue;
        QString text=t.code.toUpper();
        // Position ink, not fixed-width font cells: side bearings otherwise
        // leave large gaps even with zero configured padding.
        QVector<QRect> glyphs;double inkWidth=0;QRect inkBounds;
        for(auto ch:text){auto bounds=fm.tightBoundingRect(QString(ch));glyphs.append(bounds);inkBounds=inkBounds.united(bounds);inkWidth+=bounds.width();}
        inkWidth+=std::max(0,int(text.size())-1); // One pixel between visible glyphs.
        double tw=inkWidth+2*cfg.paddingX,th=inkBounds.height()+2*cfg.paddingY;
        auto r=t.box.translated(offset);bool scroll=t.kind=="scroll";
        // Anchors are the target's upper-left and the scroll region's upper-right.
        double x=scroll?r.right()-tw-3:r.left(),y=r.top();
        QRectF label(std::clamp(x,0.,std::max(0.,width()-tw)),std::clamp(y,0.,std::max(0.,height()-th)),tw,th);
        // Never drift far from the target to resolve collisions. Test adjacent
        // positions inside its top edge, otherwise preserve the requested anchor.
        auto overlaps=[&](const QRectF &box){return std::any_of(labels.cbegin(),labels.cend(),[&](auto &b){return box.adjusted(-1,-1,1,1).intersects(b);});};
        if(overlaps(label)){for(int n=1;n<=3;++n){auto next=label.translated(scroll?-n*(tw+2):n*(tw+2),0);if(r.contains(next)&&!overlaps(next)){label=next;break;}}}
        labels.append(label);QColor color=scroll?cfg.scrollColor:cfg.clickColor;
        p.setBrush(color);p.setPen(QPen(QColor("#202020"),1));p.drawRoundedRect(label,3,3);
        double baseline=label.y()+cfg.paddingY-inkBounds.top(),cursor=label.x()+cfg.paddingX;
        for(int i=0;i<text.size();++i){QColor ink("#101010");if(i<prefix.size())ink.setAlphaF(cfg.matchedOpacity);p.setPen(ink);p.drawText(QPointF(cursor-glyphs[i].left(),baseline),QString(text[i]));cursor+=glyphs[i].width()+1;}
    }
    if(!status.isEmpty()){
        // A small static mode indicator; it does not receive keyboard focus.
        double w=fm.horizontalAdvance(status)+24;QRectF box(std::max(4.,(width()-w)/2),height()-36,w,28);
        p.setPen(Qt::NoPen);p.setBrush(QColor(32,37,45,238));p.drawRoundedRect(box,5,5);p.setPen(Qt::white);p.drawText(box,Qt::AlignCenter,status);
    }
}
