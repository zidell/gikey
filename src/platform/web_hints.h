// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "core.h"
#include <QStringList>
#include <QSet>
#include <QHash>
#include <optional>

// D/F already targets the page. Some providers expose its viewport as a
// separate scroll area around the document. Keep both for traversal and
// clipping, but omit their scroll labels before hint assignment.
class WebPageScrollHints {
    QSet<QString> pages;
    QHash<QString,QRectF> wrappers;
public:
    void observeDocument(const QString &id,const QStringList &ancestors,const QRectF &viewport,bool nested){
        if(nested||viewport.isEmpty())return;
        pages.insert(id);
        for(const auto &ancestor:ancestors)wrappers.insert(ancestor,viewport);
    }
    bool excludes(const Target &target) const {
        return target.kind=="scroll"&&(pages.contains(target.id)||
            (wrappers.contains(target.id)&&wrappers.value(target.id)==target.box));
    }
};

// Shared accessibility tree bounds. A subtree past them is pruned, never
// fatal: one deep wrapper chain (Google's AI overview sits past depth 40 from
// the window) must not discard every hint on the page. The node and time
// budgets still bound the whole query.
constexpr int accessibilityMaxDepth=128,accessibilityMaxChildren=1500;
inline int accessibilityChildBudget(int depth,int count,int &pruned){
    if(count>0&&depth>=accessibilityMaxDepth){++pruned;return 0;}
    if(count>accessibilityMaxChildren){++pruned;return accessibilityMaxChildren;}
    return count;
}

// Collection APIs can briefly retain detached nodes while a web page changes.
// Build the complete ancestry first so an unreachable candidate cannot poison
// the shared branch cache or discard unrelated browser controls.
template<class Node,class Valid,class Terminal,class Parent,class Check>
std::optional<QVector<Node>> accessibilityAncestorPath(Node node,Valid valid,Terminal terminal,Parent parent,Check check){
    QVector<Node> path;
    for(int depth=0;valid(node)&&depth<=accessibilityMaxDepth;++depth){
        check();path.append(node);if(terminal(node))return path;node=parent(node);
    }
    return std::nullopt;
}

// Vimium's LocalHints considers explicit click handlers as well as native/ARIA
// roles. Chromium exports the equivalent default-action verb through AT-SPI.
// doDefault/showContextMenu are exposed on noninteractive nodes too.
inline bool webClickAction(const QString &action){
    return QStringList{"click","press","jump","open","check","uncheck","select","activate"}.contains(action);
}

// A layout wrapper is not a CSS overflow boundary. Its own rectangle can be
// empty while positioned descendants remain visible. Actual scroll containers
// and documents still clip descendants to their viewport.
inline bool webLayoutRole(const QString &role){
    return QStringList{"section","panel","grouping","container","filler","paragraph","heading","label","static","text","landmark"}.contains(role);
}

// All adapters normalize native roles/capabilities before applying this policy.
// Native APIs supply evidence; candidate, clipping and hit relationships are
// deliberately shared so an improvement cannot silently remain OS-specific.
inline bool webHintCandidate(const QString &role,const AccessibilityCapabilities &c){
    const bool control=QStringList{"push button","push button menu","button","toggle button","check box","radio button","entry","password text","link","combo box","menu item","check menu item","radio menu item","page tab","spin button","slider"}.contains(role);
    return c.enabled&&c.visible&&(control||isClickCandidate(c));
}
inline bool webHintLayout(bool inDocument,const QString &role,bool scrollBoundary){
    return inDocument&&webLayoutRole(role)&&!scrollBoundary;
}
// Offscreen layout boxes can have onscreen descendants (e.g. a scrolled
// document body). Explicitly hidden nodes and actual viewports still stop us.
inline bool webHintTraverse(bool layout,bool visible,bool showing){
    return visible&&(showing||layout);
}
struct WebHintGeometry {
    QRectF target,children;
    bool descend=false;
};
inline WebHintGeometry webHintGeometry(const QRectF &raw,const QRectF &parent,bool layout,bool viewport=false){
    auto target=raw.intersected(parent);
    auto children=!viewport&&(layout||raw.isEmpty())?parent:target;
    return {target,children,!children.isEmpty()};
}

// Providers can return either a leaf inside the target or a containing node.
// Ascending an unrelated sibling to a shared parent must never authorize it.
// Both walks stop at the document boundary, not at the application/window.
template<class Node,class Valid,class Same,class Parent,class Check>
bool webHintHit(Node target,Node hit,Node document,Valid valid,Same same,Parent parent,Check check){
    if(!valid(target)||!valid(hit)||!valid(document))return false;
    auto initial=hit;
    for(int depth=0;valid(hit)&&depth<accessibilityMaxDepth;++depth){
        check();if(same(hit,target))return true;if(same(hit,document))break;hit=parent(hit);
    }
    for(int depth=0;valid(target)&&depth<accessibilityMaxDepth;++depth){
        check();if(same(target,initial))return true;if(same(target,document))break;target=parent(target);
    }
    return false;
}
