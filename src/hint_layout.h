// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QRectF>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <numeric>

struct HintLabelGroup {
    QVector<int> members;
    QVector<QRectF> cells;
    QRectF box;
};
// Use the smallest containing row: a whole tab strip also contains each X,
// but its label must not compete with the individual tab's title anchor.
inline QVector<int> nestedControlParents(const QVector<QRectF> &targets,const QVector<bool> &clicks){
    QVector<int> parents(targets.size(),-1);
    for(int i=0;i<targets.size();++i){
        auto child=targets[i];if(!clicks[i]||child.width()>40||child.height()>40)continue;
        for(int j=0;j<targets.size();++j){
            auto parent=targets[j];
            if(i!=j&&clicks[j]&&parent.width()>2*child.width()&&parent.height()<=2*child.height()+8&&parent.contains(child)){
                auto previous=parents[i];
                if(previous<0||parent.width()*parent.height()<targets[previous].width()*targets[previous].height())parents[i]=j;
            }
        }
    }
    return parents;
}
// Independent compact controls inside a clickable row belong on their actual
// hit box, not above the row in another control's/title-bar area.
inline QVector<bool> nestedControlAnchors(const QVector<QRectF> &targets,const QVector<bool> &clicks){
    auto parents=nestedControlParents(targets,clicks);QVector<bool> centered(targets.size(),false);
    for(int i=0;i<parents.size();++i)centered[i]=parents[i]>=0;
    return centered;
}
// Toolbar controls in one row expose different hit sizes (34, 28, 24pt), so
// badges anchored to each top edge form a ragged line. Align badges whose
// controls share a vertical center to the highest of them.
inline void alignHintRows(QVector<QRectF> &labels,const QVector<QRectF> &targets,const QVector<bool> &eligible,double tolerance=3){
    QVector<int> order;for(int i=0;i<labels.size();++i)if(eligible.value(i))order.append(i);
    std::sort(order.begin(),order.end(),[&](int a,int b){return targets[a].center().y()<targets[b].center().y();});
    for(int start=0;start<order.size();){
        int end=start+1;while(end<order.size()&&targets[order[end]].center().y()-targets[order[end-1]].center().y()<=tolerance)++end;
        double top=labels[order[start]].top();for(int k=start;k<end;++k)top=std::min(top,labels[order[k]].top());
        for(int k=start;k<end;++k)labels[order[k]].moveTop(top);
        start=end;
    }
}
// Keep a container and its independent child's labels at their own controls.
// Some providers expose close buttons as children, others as contained siblings.
inline QVector<QRectF> separateNestedHintLabels(QVector<QRectF> labels,const QVector<QRectF> &targets,const QVector<bool> &clicks,const QRectF &viewport){
    const auto original=labels;constexpr double gap=4;
    auto parents=nestedControlParents(targets,clicks);
    for(int i=0;i<labels.size();++i){
        if(!clicks[i]||targets[i].width()<=40)continue;
        auto visible=targets[i].intersected(viewport);QVector<QPair<double,double>> blocked;
        bool row=parents.contains(i),collision=row;
        // Both left-X and right-X rows use their interior. Otherwise a right-X
        // tab never collides at its upper-left anchor and remains on the edge,
        // where neighbouring strip controls can push it outside the tab.
        auto preferred=original[i];
        if(row&&visible.height()>=preferred.height())preferred.moveTop(visible.center().y()-preferred.height()/2);
        for(int j=0;j<labels.size();++j){
            if(i==j||!clicks[j]||targets[i].width()<=2*targets[j].width()||!targets[i].contains(targets[j]))continue;
            auto obstacle=original[j].united(targets[j]).adjusted(-gap,-gap,gap,gap);
            if(obstacle.bottom()<preferred.top()||obstacle.top()>preferred.bottom())continue;
            double a=std::max(visible.left(),obstacle.left()),b=std::min(visible.right(),obstacle.right());if(a>=b)continue;
            blocked.append({a,b});
            collision|=preferred.adjusted(-gap,-gap,gap,gap).intersects(original[j]);
        }
        if(!collision)continue;
        std::sort(blocked.begin(),blocked.end());
        double left=visible.left(),bestX=0,bestDistance=INFINITY;bool found=false;
        auto trySpan=[&](double right){
            if(right-left<labels[i].width())return;
            double x=std::clamp(targets[i].center().x()-labels[i].width()/2,left,right-labels[i].width());
            double distance=std::abs(x+labels[i].width()/2-targets[i].center().x());
            if(distance<bestDistance){found=true;bestDistance=distance;bestX=x;}
        };
        for(auto span:blocked){trySpan(span.first);left=std::max(left,span.second);}
        trySpan(visible.right());
        if(found){labels[i]=preferred;labels[i].moveLeft(bestX);}
    }
    return labels;
}
// Group visual collisions, never their actions. Member indices retain the
// original code/target mapping; layout is independent of the typed prefix.
inline QVector<HintLabelGroup> groupHintLabels(const QVector<QRectF> &labels,const QVector<QRectF> &targets,const QRectF &viewport,const QVector<bool> &centered={}){
    if(labels.isEmpty()||viewport.isEmpty())return {};
    constexpr double gap=3,margin=2;
    auto layout=[&](HintLabelGroup &group){
        group.cells.clear();
        if(group.members.size()==1){group.box=labels[group.members[0]];group.cells.append(group.box);return;}
        // Resolve the most specific control first. Other controls retain their
        // own horizontal anchors whenever the viewport has room for them.
        auto anchor=std::min_element(group.members.begin(),group.members.end(),[&](int a,int b){
            bool ac=centered.value(a),bc=centered.value(b);if(ac!=bc)return ac;
            auto aa=targets[a].width()*targets[a].height(),ba=targets[b].width()*targets[b].height();
            if(aa!=ba)return aa<ba;return labels[a].left()!=labels[b].left()?labels[a].left()<labels[b].left():a<b;
        });
        std::rotate(group.members.begin(),anchor,anchor+1);
        std::stable_partition(group.members.begin(),group.members.end(),[&](int index){return centered.value(index);});
        auto anchorIndex=group.members.first();
        // Preserve each control's x anchor; stagger collisions vertically.
        bool anchored=true;
        for(auto index:group.members){
            auto cell=labels[index];QVector<double> ys{cell.top(),targets[index].center().y()-5-cell.height(),targets[index].bottom()+5,viewport.top()+margin,viewport.bottom()-margin-cell.height()};
            for(auto placed:group.cells){ys.append(placed.top()-gap-cell.height());ys.append(placed.bottom()+gap);}
            std::sort(ys.begin(),ys.end(),[&](double a,double b){auto da=std::abs(a-cell.top()),db=std::abs(b-cell.top());return da==db?a<b:da<db;});
            bool found=false;
            for(auto y:ys){
                auto candidate=cell;candidate.moveTop(y);
                if(!viewport.contains(candidate))continue;
                if(std::any_of(group.members.cbegin(),group.members.cend(),[&](int member){return !(member==index&&centered.value(index))&&targets[member].width()<=40&&targets[member].height()<=40&&candidate.adjusted(-3,-3,3,3).contains(targets[member].center());}))continue;
                if(std::any_of(group.cells.cbegin(),group.cells.cend(),[&](QRectF placed){return placed.adjusted(-margin,-margin,margin,margin).intersects(candidate);}))continue;
                group.cells.append(candidate);found=true;break;
            }
            if(!found){anchored=false;break;}
        }
        if(anchored){group.box={};for(auto cell:group.cells)group.box=group.box.united(cell);return;}
        // If a dense stack cannot fit vertically, wrap within the viewport.
        group.cells.clear();
        double bottom=viewport.bottom(),x=0,y=0,rowHeight=0,usedWidth=0;
        for(auto index:group.members){
            bottom=std::min({bottom,labels[index].bottom(),targets[index].center().y()-2});
            auto size=labels[index].size();size.setWidth(std::min(size.width(),viewport.width()-2*margin));
            if(x>0&&x+gap+size.width()>viewport.width()-2*margin){usedWidth=std::max(usedWidth,x);y+=rowHeight+gap;x=0;rowHeight=0;}
            if(x>0)x+=gap;
            group.cells.append({{x,y},size});x+=size.width();rowHeight=std::max(rowHeight,size.height());
        }
        usedWidth=std::max(usedWidth,x);
        QSizeF size(usedWidth,y+rowHeight);
        QPointF origin(std::clamp(labels[anchorIndex].left(),viewport.left()+margin,std::max(viewport.left()+margin,viewport.right()-margin-size.width())),
                       std::clamp(bottom-size.height(),viewport.top()+margin,std::max(viewport.top()+margin,viewport.bottom()-margin-size.height())));
        group.box=QRectF(origin,size);
        for(auto &cell:group.cells)cell.translate(origin);
    };
    QVector<HintLabelGroup> groups;
    for(int i=0;i<labels.size();++i){HintLabelGroup group;group.members={i};layout(group);groups.append(group);}
    // Sweep by x to avoid comparing distant labels. Each non-final pass removes
    // at least one group, including collisions created by a wider merged badge.
    while(groups.size()>1){
        QVector<int> parent(groups.size()),order(groups.size());std::iota(parent.begin(),parent.end(),0);std::iota(order.begin(),order.end(),0);
        auto root=[&](int index){while(parent[index]!=index){parent[index]=parent[parent[index]];index=parent[index];}return index;};
        std::sort(order.begin(),order.end(),[&](int a,int b){return groups[a].box.left()<groups[b].box.left();});
        bool changed=false;
        for(int a=0;a<order.size();++a)for(int b=a+1;b<order.size();++b){
            auto i=order[a],j=order[b];if(groups[j].box.left()>groups[i].box.right()+margin)break;
            if(!groups[i].box.adjusted(-margin,-margin,margin,margin).intersects(groups[j].box))continue;
            auto ri=root(i),rj=root(j);if(ri!=rj){parent[rj]=ri;changed=true;}
        }
        if(!changed)break;
        QVector<HintLabelGroup> merged;QVector<int> destination(groups.size(),-1);
        for(int i=0;i<groups.size();++i){auto r=root(i);if(destination[r]<0){destination[r]=merged.size();merged.append(HintLabelGroup{});}merged[destination[r]].members+=groups[i].members;}
        for(auto &group:merged){std::sort(group.members.begin(),group.members.end());layout(group);}
        groups=std::move(merged);
    }
    return groups;
}
