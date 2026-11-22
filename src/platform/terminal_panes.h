// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "terminal_targets.h"
#include <QImage>
#include <algorithm>

// Detect framed terminal panes from geometry only. No terminal text is read.
// Require long paired sides, horizontal caps and a non-overlapping tiled layout.
inline QVector<QRect> terminalPaneFrames(const QImage &input,bool requireLayout=true){
    auto im=input.convertToFormat(QImage::Format_RGB32);
    const int w=im.width(),h=im.height();
    if(w<(requireLayout?160:100)||h<70||w>8192||h>8192)return {};
    auto contrast=[](QRgb a,QRgb b){return std::max({std::abs(qRed(a)-qRed(b)),std::abs(qGreen(a)-qGreen(b)),std::abs(qBlue(a)-qBlue(b))})>=28;};
    // Build edge flags in row order once. Repeated QImage::pixel() calls in
    // column order used to revisit the entire image and its cache lines.
    QByteArray edges(w*h,0);
    for(int y=3;y<h-3;++y){
        auto row=reinterpret_cast<const QRgb *>(im.constScanLine(y));
        auto above=reinterpret_cast<const QRgb *>(im.constScanLine(y-3));
        auto below=reinterpret_cast<const QRgb *>(im.constScanLine(y+3));
        auto flags=edges.data()+y*w;
        for(int x=3;x<w-3;++x){auto c=row[x];flags[x]=
            (contrast(c,row[x-3])&&contrast(c,row[x+3])?1:0)|
            (contrast(c,above[x])&&contrast(c,below[x])?2:0);
        }
    }
    auto edgeData=edges.constData();
    auto vertical=[&](int x,int y){return edgeData[y*w+x]&1;};
    auto horizontal=[&](int x,int y){return bool(edgeData[y*w+x]&2);};
    // Long titles can occupy most of a frame's horizontal stroke. A long
    // uninterrupted remainder still distinguishes the frame from text; the
    // callers also require paired sides or both collapsed-title corner stems.
    auto stroke=[&](int left,int right,int y){
        int count=0,run=0,longest=0;
        for(int x=left+4;x<right-3;++x){
            if(horizontal(x,y)){++count;longest=std::max(longest,++run);}else run=0;
        }
        int span=right-left-8;
        return count>span*.45||longest>=std::max(40.,span*.15)?count:0;
    };
    struct Side{int x,top,bottom;};QVector<Side> sides;
    for(int x=3;x<w-3;++x){
        int start=-1,last=-1;
        auto finish=[&]{if(start>=0&&last-start>=60){
            // Collapse the thickness of antialiased strokes.
            bool duplicate=false;for(auto &s:sides)if(x-s.x<=3&&std::abs(s.top-start)<=3&&std::abs(s.bottom-last)<=3){duplicate=true;break;}
            if(!duplicate)sides.append({x,start,last});
        }start=last=-1;};
        for(int y=3;y<h-3;++y){if(vertical(x,y)){if(start<0)start=y;last=y;}else if(start>=0&&y-last>2)finish();}
        finish();if(sides.size()>256)return {};
    }
    QVector<QRect> frames;
    for(auto &l:sides)for(auto &r:sides){
        if(r.x-l.x<100||std::abs(l.top-r.top)>4||std::abs(l.bottom-r.bottom)>4)continue;
        auto cap=[&](int edge){int best=-1,bestCount=0;
            for(int y=std::max(3,edge-12);y<=std::min(h-4,edge+12);++y){int count=stroke(l.x,r.x,y);
                if(count>bestCount){bestCount=count;best=y;}}
            return best;
        };
        int top=cap(std::min(l.top,r.top)),bottom=cap(std::max(l.bottom,r.bottom));
        if(top<0||bottom-top<60)continue;
        QRect frame(QPoint(l.x,top),QPoint(r.x,bottom));
        // A nearer right edge is the actual pane; never span several panes.
        bool split=false;for(auto &s:sides)if(s.x>l.x+4&&s.x<r.x-4&&s.top<=top+12&&s.bottom>=bottom-12){split=true;break;}
        if(!split)frames.append(frame);
    }
    if(frames.isEmpty()||frames.size()>32)return {};
    // TUI notices and dialogs can draw complete rectangles inside a pane.
    // They are content, not competing tiled panes. Keep the enclosing frame;
    // partial overlaps still fail the layout check below.
    QVector<QRect> outerFrames;
    for(int i=0;i<frames.size();++i){
        bool nested=false;
        for(int j=0;j<frames.size();++j)if(i!=j&&frames[j].adjusted(4,4,-4,-4).contains(frames[i])){nested=true;break;}
        if(!nested)outerFrames.append(frames[i]);
    }
    frames=outerFrames;
    qint64 area=0;
    for(int i=0;i<frames.size();++i){area+=qint64(frames[i].width())*frames[i].height();
        for(int j=0;j<i;++j)if(frames[i].adjusted(3,3,-3,-3).intersects(frames[j].adjusted(3,3,-3,-3)))return {};
    }
    if(requireLayout&&area<qint64(w)*h*.45)return {};
    // Collapsed Zellij stack entries are one title row, not a rectangle.
    // Only extend a verified pane's left/right edges, outside its body. Match
    // both corner stems as well as the interrupted horizontal title stroke.
    auto expanded=frames;
    auto titleAt=[&](const QRect &anchor,int y){
        if(y<3||y>=h-3)return false;
        for(auto &other:expanded)if(y>=other.top()-5&&y<=other.bottom()+5&&
            anchor.left()<other.right()-8&&anchor.right()>other.left()+8)return false;
        if(!stroke(anchor.left(),anchor.right(),y))return false;
        auto stem=[&](int edge){for(int x=std::max(3,edge-2);x<=std::min(w-4,edge+2);++x)
            for(int dy=-10;dy<=10;++dy)if(std::abs(dy)>=2&&y+dy>=3&&y+dy<h-3&&vertical(x,y+dy))return true;
            return false;};
        return stem(anchor.left())&&stem(anchor.right());
    };
    for(auto &anchor:expanded)for(int direction:{-1,1}){
        int edge=direction<0?anchor.top():anchor.bottom();
        for(int row=0;row<16;++row){int found=-1;
            // One terminal row may be up to 48 device pixels at high DPI.
            for(int distance=6;distance<=48;++distance){int y=edge+direction*distance;
                if(titleAt(anchor,y)){found=y;break;}}
            if(found<0)break;
            bool duplicate=false;for(auto &f:frames)if(std::abs(f.left()-anchor.left())<=3&&std::abs(f.right()-anchor.right())<=3&&std::abs(f.top()-found)<=4){duplicate=true;break;}
            if(!duplicate)frames.append(QRect(anchor.left(),found,anchor.width(),1));
            edge=found;if(frames.size()>32)return {};
        }
    }
    if(requireLayout&&frames.size()<2)return {};
    std::sort(frames.begin(),frames.end(),[](auto a,auto b){return a.top()==b.top()?a.left()<b.left():a.top()<b.top();});return frames;
}
inline QVector<Target> terminalPaneTargets(const QJsonObject &window,const QImage &image){
    auto viewport=terminalViewport(window);if(!viewport||image.isNull())return {};
    auto client=viewport->box;
    double sx=client.width()/image.width(),sy=client.height()/image.height();
    if(sx<.2||sx>2||sy<.2||sy>2||std::abs(sx-sy)>.02)return {};
    QVector<Target> result;
    for(auto &frame:terminalPaneFrames(image)){
        Target t;t.id="native-terminal-pane:"+viewport->id+QString(":%1:%2:%3:%4").arg(frame.x()).arg(frame.y()).arg(frame.width()).arg(frame.height());
        t.role="terminal pane frame";t.name="터미널 패널";
        // Click the title frame, so a focused TUI does not receive a content click.
        t.box={client.x()+(frame.left()+8)*sx,client.y()+(frame.top()-1)*sy,std::min(36.,frame.width()/3.)*sx,3*sy};
        if(client.contains(t.box))result.append(t);
    }
    return result;
}

// A hint's snapshot supplies the expected frame and pixel scale. A fresh image
// must still contain that exact frame. Cropping reduces work, not freshness.
struct TerminalPaneSnapshot {
    QJsonObject window;
    QSize size;
    QVector<Target> targets;
    QVector<Target> collect(const QJsonObject &w,const QImage &image){
        window=w;size=image.size();targets=terminalPaneTargets(w,image);return targets;
    }
    bool contains(const QJsonObject &w,const Target &wanted) const {
        auto viewport=terminalViewport(window);
        if(!viewport||!matchesTerminalViewport(w,*viewport))return false;
        return std::any_of(targets.cbegin(),targets.cend(),[&](const Target &t){return t.id==wanted.id&&t.box==wanted.box&&t.kind==wanted.kind&&t.role==wanted.role;});
    }
    bool validate(const QJsonObject &w,const Target &wanted,const QImage &image) const {
        if(!contains(w,wanted)||image.size()!=size)return false;
        auto fields=wanted.id.split(':');if(fields.size()<4)return false;
        int n=fields.size();QRect frame(fields[n-4].toInt(),fields[n-3].toInt(),fields[n-2].toInt(),fields[n-1].toInt());
        if(frame.isEmpty()||!image.rect().contains(frame))return false;
        // Collapsed titles need their expanded stack as an anchor, so keep the
        // column's full height. Expanded panes need only their own rectangle.
        auto region=frame.height()==1?QRect(frame.left()-16,0,frame.width()+32,image.height()):frame.adjusted(-16,-16,16,16);
        region=region.intersected(image.rect());
        for(auto found:terminalPaneFrames(image.copy(region),false))if(found.translated(region.topLeft())==frame)return true;
        return false;
    }
};
