// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QStringList>
#include <QVector>
#include <QRectF>

// Some accessibility providers mark both the focused control and its document
// ancestors focused. Select one leaf only when every other reported focus is
// on that leaf's ancestor chain. Separate branches remain ambiguous.
inline int focusedWebLeaf(const QStringList &focused,const QVector<QStringList> &ancestors){
    if(focused.isEmpty()||focused.size()>40||ancestors.size()!=focused.size())return -1;
    for(const auto &id:focused)if(id.isEmpty())return -1;
    int selected=-1;
    for(int i=0;i<focused.size();++i){
        bool leaf=true;
        for(const auto &other:focused)if(other!=focused[i]&&!ancestors[i].contains(other)){leaf=false;break;}
        if(!leaf)continue;
        if(selected>=0&&focused[selected]!=focused[i])return -1;
        if(selected<0)selected=i;
    }
    return selected;
}

// A provider may represent default document-body focus by an empty focused
// set. This requires one measured web viewport and explicit provider support;
// it never overrides an editor/control focus or resolves competing documents.
inline bool implicitWebBodyFocus(int focusedCount,int documentCount,bool providerSupportsDefaultBody){
    return focusedCount==0&&documentCount==1&&providerSupportsDefaultBody;
}

// Prefer the main reading area over edge sidebars. Native adapters still reject
// a candidate that belongs to a nested scroller before trying the next point.
inline QVector<QPointF> webScrollPoints(const QRectF &viewport){
    return {viewport.center(),{viewport.right()-24,viewport.center().y()},{viewport.left()+24,viewport.center().y()}};
}

// A scrolled document can report SHOWING=false when its origin is above the
// viewport. A measured host viewport can establish visibility in that case;
// genuinely hidden documents (VISIBLE=false) remain excluded.
inline bool webDocumentVisible(bool visible,bool showing,bool measuredViewport){
    return visible&&(showing||measuredViewport);
}
