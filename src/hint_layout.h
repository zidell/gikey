// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QRectF>
#include <QVector>
#include <algorithm>
#include <numeric>

struct HintLabelGroup {
    QVector<int> members;
    QVector<QRectF> cells;
    QRectF box;
};
// Group visual collisions, never their actions. Member indices retain the
// original code/target mapping; layout is independent of the typed prefix.
inline QVector<HintLabelGroup> groupHintLabels(const QVector<QRectF> &labels,const QVector<QRectF> &targets,const QRectF &viewport){
    if(labels.isEmpty()||viewport.isEmpty())return {};
    constexpr double gap=3,margin=2;
    auto layout=[&](HintLabelGroup &group){
        group.cells.clear();
        if(group.members.size()==1){group.box=labels[group.members[0]];group.cells.append(group.box);return;}
        // Keep the most specific (smallest) control at its own label anchor.
        // Related, larger controls expand beside it instead of pulling it away.
        auto anchor=std::min_element(group.members.begin(),group.members.end(),[&](int a,int b){
            auto aa=targets[a].width()*targets[a].height(),ba=targets[b].width()*targets[b].height();
            if(aa!=ba)return aa<ba;return labels[a].left()!=labels[b].left()?labels[a].left()<labels[b].left():a<b;
        });
        std::rotate(group.members.begin(),anchor,anchor+1);
        auto anchorIndex=group.members.first();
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
