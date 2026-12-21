// SPDX-License-Identifier: GPL-3.0-only
#import <Cocoa/Cocoa.h>
#include "accessibility.h"
#include "mac_ax.h"
#include "web_navigation.h"
#include "web_focus.h"
#include "mac_web_focus.h"
#include "web_hints.h"
#include "terminal_panes.h"
#include "mac_terminal.h"
#include "mac_window.h"
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QSet>
namespace {
QString semanticRole(const QString &role){
    static const QHash<QString,QString> roles={{"AXButton","button"},{"AXPopUpButton","combo box"},{"AXMenuButton","button"},{"AXCheckBox","check box"},{"AXRadioButton","radio button"},{"AXTextField","entry"},{"AXTextArea","entry"},{"AXComboBox","combo box"},{"AXLink","link"},{"AXMenuItem","menu item"},{"AXIncrementor","spin button"},{"AXDisclosureTriangle","button"},{"AXTab","page tab"},{"AXScrollArea","scroll pane"},{"AXRow","table row"},{"AXCell","table cell"},{"AXListItem","list item"},{"AXOutlineRow","tree item"},{"AXSlider","slider"},{"AXSwitch","check box"}};
    return roles.value(role);
}
QString semanticRole(AXUIElementRef node){
    auto subrole=axText(node,kAXSubroleAttribute,true);
    if(QStringList{"AXCloseButton","AXMinimizeButton","AXZoomButton","AXFullScreenButton"}.contains(subrole))return "title bar button";
    return semanticRole(axText(node,kAXRoleAttribute));
}
QString webRole(const QString &role){
    auto semantic=semanticRole(role);if(!semantic.isEmpty())return semantic;
    static const QHash<QString,QString> roles={{"AXWebArea","document web"},{"AXGroup","grouping"},{"AXUnknown","container"},{"AXHeading","heading"},{"AXStaticText","static"},{"AXImage","image"},{"AXScrollBar","scroll bar"}};
    return roles.value(role,role);
}
CFRef<AXUIElementRef> axParent(AXUIElementRef node){
    auto parent=axAttribute(node,kAXParentAttribute);
    if(!parent||CFGetTypeID(parent.get())!=AXUIElementGetTypeID())return {};
    return CFRef<AXUIElementRef>((AXUIElementRef)CFRetain(parent.get()));
}

bool settable(AXUIElementRef node,CFStringRef attribute){
    Boolean value=false;return AXUIElementIsAttributeSettable(node,attribute,&value)==kAXErrorSuccess&&value;
}
AccessibilityCapabilities capabilities(AXUIElementRef node,const QString &role,bool enabled,bool visible,bool hasChildren,bool root){
    AccessibilityCapabilities c;c.enabled=enabled;c.visible=visible;c.hasChildren=hasChildren;c.root=root;
    CFArrayRef names=nullptr;
    if(AXUIElementCopyActionNames(node,&names)==kAXErrorSuccess&&names){
        CFRef<CFArrayRef> owned(names);
        for(CFIndex i=0;i<CFArrayGetCount(names);++i){auto name=CFArrayGetValueAtIndex(names,i);
            c.invokable|=CFEqual(name,kAXPressAction)||CFEqual(name,kAXPickAction)||CFEqual(name,kAXConfirmAction);
            c.adjustable|=CFEqual(name,kAXIncrementAction)||CFEqual(name,kAXDecrementAction);
        }
    }
    // Query support only: collection must never perform an action or set a value.
    c.selectable=settable(node,kAXSelectedAttribute);
    // Chrome 156 reports AXValue as settable on every layout group, toolbar
    // and tab strip. Treat a settable value as input only on value roles, or
    // window-sized groups become hints that crowd the traffic lights.
    static const QStringList valueRoles{"AXTextField","AXTextArea","AXComboBox","AXSlider","AXIncrementor","AXCheckBox","AXRadioButton","AXSwitch","AXColorWell","AXDateTimeArea","AXPopUpButton","AXStepper"};
    c.editable=valueRoles.contains(role)&&settable(node,kAXValueAttribute);
    c.focusable=settable(node,kAXFocusedAttribute);
    return c;
}
QRectF viewport(AXUIElementRef node,const QRectF &area){
    QRectF result=area;
    for(auto attribute:{kAXVerticalScrollBarAttribute,kAXHorizontalScrollBarAttribute}){
        // Scrollbar references are optional viewport decoration. Some native
        // providers return AXFailure for an absent/overlay scrollbar instead of
        // NoValue; this must not abort discovery of the scroll area's children.
        auto bar=axAttribute(node,attribute,true);if(!bar||CFGetTypeID(bar.get())!=AXUIElementGetTypeID())continue;auto element=(AXUIElementRef)bar.get();if(axBool(element,kAXHiddenAttribute,false))continue;
        auto b=axBounds(element).intersected(area);if(b.isEmpty())continue;
        if(attribute==kAXVerticalScrollBarAttribute&&b.height()>area.height()*.7&&b.left()>area.center().x())result.setRight(std::min(result.right(),b.left()));
        if(attribute==kAXHorizontalScrollBarAttribute&&b.width()>area.width()*.7&&b.top()>area.center().y())result.setBottom(std::min(result.bottom(),b.top()));
    }
    return result;
}
}
struct Accessibility::Private {
    CFRef<AXUIElementRef> system,root;
    struct Stored {CFRef<AXUIElementRef> node;AccessibilityCapabilities capabilities;QString semantic;CFRef<AXUIElementRef> document;};
    QHash<QString,Stored> nodes;
    TerminalPaneSnapshot terminalPanes;
    QElapsedTimer timer;
    int budget=1000,visited=0,pruned=0;
    Private():system(AXUIElementCreateSystemWide()){AXUIElementSetMessagingTimeout(system.get(),.12f);}
    void check(){require(timer.elapsed()<budget&&visited<5000,"macOS 접근성 조회 제한에 도달했습니다");}
    bool hit(const Stored &stored,const QRectF &box){
        AXUIElementRef found=nullptr;auto point=box.center();
        if(AXUIElementCopyElementAtPosition(system.get(),point.x(),point.y(),&found)!=kAXErrorSuccess||!found)return false;
        return webHintHit(stored.node,CFRef<AXUIElementRef>(found),stored.document,
            [](const auto &node){return bool(node);},
            [](const auto &a,const auto &b){return bool(CFEqual(a.get(),b.get()));},
            [](const auto &node){return axParent(node.get());},[this]{check();});
    }
    CFRef<AXUIElementRef> currentRoot(const QJsonObject &w){
        require(AXIsProcessTrusted(),"손쉬운 사용 권한이 필요합니다");
        // Verify the requested application's live AXFrontmost state. The headless
        // worker cannot rely on NSWorkspace's AppKit notification cache, and the
        // system-wide AXFocusedApplication query can fail with CannotComplete.
        auto pid=w["pid"].toInt();require(pid>0,"활성 앱이 변경되었습니다");
        CFRef<AXUIElementRef> front(AXUIElementCreateApplication(pid));AXUIElementSetMessagingTimeout(front.get(),.12f);
        require(axBool(front.get(),kAXFrontmostAttribute,false),"활성 앱이 변경되었습니다");
        auto window=axFocusedWindow(pid);return axContentRoot(window.get());
    }
    void terminalCurrent(const QJsonObject &w){
        require(matchesMacWindowFrame(axBounds(currentRoot(w).get()),rectFromJson(w["clientBox"])),"터미널 활성 창이 변경되었습니다");
        CFRef<CFArrayRef> list(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly|kCGWindowListExcludeDesktopElements,kCGNullWindowID));bool found=false;
        if(list)for(CFIndex i=0;i<CFArrayGetCount(list.get());++i){
            auto info=(CFDictionaryRef)CFArrayGetValueAtIndex(list.get(),i);int pid=0,id=0;CGRect b{};
            CFNumberGetValue((CFNumberRef)CFDictionaryGetValue(info,kCGWindowOwnerPID),kCFNumberIntType,&pid);
            CFNumberGetValue((CFNumberRef)CFDictionaryGetValue(info,kCGWindowNumber),kCFNumberIntType,&id);
            if(pid==w["pid"].toInt()&&QString::number(id)==w["id"].toString()&&CGRectMakeWithDictionaryRepresentation((CFDictionaryRef)CFDictionaryGetValue(info,kCGWindowBounds),&b)&&matchesMacWindowFrame(rectFromJson(w["box"]),{b.origin.x,b.origin.y,b.size.width,b.size.height})){found=true;break;}
        }
        require(found,"터미널 창이 이동하거나 종료되었습니다");
    }
    QJsonObject terminal(const QJsonObject &w,const QJsonObject &request){
        terminalCurrent(w);
        if(request.contains("wanted")){
            auto wanted=Target::fromJson(request["wanted"].toObject());
            if(wanted.id.startsWith("native-terminal-pane:")){
                require(terminalPanes.contains(w,wanted),"터미널 패널 캐시가 변경되었습니다");
                auto image=captureMacTerminal(w,budget-int(timer.elapsed()));terminalCurrent(w);
                require(terminalPanes.validate(w,wanted,image),"터미널 패널이 변경되었거나 확인할 수 없습니다");
            }else require(matchesTerminalViewport(w,wanted),"터미널 영역이 변경되었습니다");
            return {{"valid",true},{"query_ms",timer.elapsed()}};
        }
        auto image=captureMacTerminal(w,budget-int(timer.elapsed()));terminalCurrent(w);
        auto panes=terminalPanes.collect(w,image);QJsonArray targets;for(auto &pane:panes)targets.append(pane.json());targets.append(terminalViewport(w)->json());
        try{for(auto value:collect(w)["targets"].toArray())if(value.toObject()["kind"]=="click")targets.append(value);}catch(const std::exception &){}
        QJsonObject result{{"targets",targets},{"query_ms",timer.elapsed()},{"visited",visited},{"source",panes.isEmpty()?"native-terminal-viewport":"terminal-pane-frames"}};
        if(!CGPreflightScreenCaptureAccess())result["notice"]="Zellij 패널 인식: 권한 확인…에서 화면 기록 허용 필요";
        return result;
    }
    QJsonObject webContext(const QJsonObject &w){
        if(!supportedWebBrowser(w))return {{"safe",false},{"reason","unsupported-browser"}};
        auto window=currentRoot(w);auto client=rectFromJson(w["clientBox"]),frame=axBounds(window.get());
        require(!frame.isEmpty()&&client.adjusted(-4,-4,4,4).contains(frame)&&frame.adjusted(-4,-4,4,4).contains(client),"웹 활성 창의 AX 좌표가 변경되었습니다");
        CFRef<AXUIElementRef> app(AXUIElementCreateApplication(w["pid"].toInt()));AXUIElementSetMessagingTimeout(app.get(),.08f);
        auto focus=axAttribute(app.get(),kAXFocusedUIElementAttribute);
        if(!focus||CFGetTypeID(focus.get())!=AXUIElementGetTypeID())return {{"safe",false},{"reason","focus-changing"}};
        auto node=CFRef<AXUIElementRef>((AXUIElementRef)CFRetain(focus.get()));
        auto focusId=QString::number(CFHash(node.get()));
        QVector<CFRef<AXUIElementRef>> chain;CFRef<AXUIElementRef> document;
        bool reached=false,text=false,allowed=true;QStringList roles;
        auto unavailable=[&](const QString &reason){return QJsonObject{{"safe",false},{"reason",reason},{"focusRole",roles.value(0)},{"focusPath",QJsonArray::fromStringList(roles)}};};
        for(int depth=0;node&&depth<=accessibilityMaxDepth;++depth){
            check();++visited;
            if(axBool(node.get(),kAXHiddenAttribute,false))return unavailable("hidden-node");
            auto role=axText(node.get(),kAXRoleAttribute);
            roles.append(role);
            text|=QStringList{"AXTextField","AXTextArea","AXComboBox","AXSearchField"}.contains(role)||axBool(node.get(),CFSTR("AXEditable"),false);
            if(role=="AXList")text|=webTextFocus(macWebListRole(axText(node.get(),kAXSubroleAttribute,true)),false);
            if(!text){
                // Chromium exposes editable descendants (including layout groups
                // and styled text in WYSIWYG editors) through this reference;
                // they need not have a text-field role or an AXEditable boolean.
                // AXValue is not evidence: Chrome also makes layout values settable.
                auto editor=axAttribute(node.get(),CFSTR("AXEditableAncestor"));
                text=editor&&CFGetTypeID(editor.get())==AXUIElementGetTypeID();
            }
            if(depth==0&&!QStringList{"AXWebArea","AXLink","AXStaticText","AXGroup","AXHeading","AXImage","AXButton","AXCheckBox","AXRadioButton","AXSlider","AXTab"}.contains(role))allowed=false;
            if(QStringList{"AXMenu","AXMenuBar","AXMenuItem","AXToolbar","AXDialog","AXSheet"}.contains(role))allowed=false;
            if(role=="AXWebArea"){if(document)return unavailable("nested-document");document=node;}
            chain.prepend(node);
            if(CFEqual(node.get(),window.get())){reached=true;break;}
            auto parent=axAttribute(node.get(),kAXParentAttribute);
            if(!parent||CFGetTypeID(parent.get())!=AXUIElementGetTypeID())break;
            node=CFRef<AXUIElementRef>((AXUIElementRef)CFRetain(parent.get()));
        }
        if(!reached||!CFEqual(window.get(),currentRoot(w).get()))return unavailable("focus-changing");
        if(text)return {{"safe",false},{"textInput",true},{"focus",focusId},{"focusRole",roles.value(0)},{"focusPath",QJsonArray::fromStringList(roles)}};
        if(!allowed||!document)return unavailable(allowed?"no-document":"non-body-role");
        auto urlValue=axAttribute(document.get(),kAXURLAttribute);QString url;
        if(urlValue&&CFGetTypeID(urlValue.get())==CFURLGetTypeID())url=QString::fromCFString(CFURLGetString((CFURLRef)urlValue.get()));
        else if(urlValue&&CFGetTypeID(urlValue.get())==CFStringGetTypeID())url=QString::fromCFString((CFStringRef)urlValue.get());
        if(!webPageUrl(url))return unavailable("unsupported-url");
        auto clip=client;QRectF page;
        for(auto &item:chain){check();auto r=axBounds(item.get());if(!r.isEmpty())clip=clipToViewport(r,clip);if(CFEqual(item.get(),document.get())){page=clip;break;}}
        QPointF point;bool found=false;
        for(auto candidate:webScrollPoints(page)){
            check();if(!page.contains(candidate))continue;AXUIElementRef hit=nullptr;
            if(AXUIElementCopyElementAtPosition(system.get(),candidate.x(),candidate.y(),&hit)!=kAXErrorSuccess||!hit)continue;
            auto current=CFRef<AXUIElementRef>(hit);
            for(int depth=0;current&&depth<accessibilityMaxDepth;++depth){
                check();if(CFEqual(current.get(),document.get())){point=candidate;found=true;break;}
                auto role=axText(current.get(),kAXRoleAttribute);
                if(role=="AXScrollArea"||role=="AXScrollBar"||role=="AXWebArea")break;
                auto parent=axAttribute(current.get(),kAXParentAttribute);if(!parent||CFGetTypeID(parent.get())!=AXUIElementGetTypeID())break;
                current=CFRef<AXUIElementRef>((AXUIElementRef)CFRetain(parent.get()));
            }
            if(found)break;
        }
        if(!found)return unavailable("scroll-target-changing");
        QJsonObject result{{"safe",true},{"focus",focusId},{"document",QString::number(CFHash(document.get()))},{"viewport",rectToJson(page)},{"scrollPoint",QJsonArray{point.x(),point.y()}}};
        result["focusRole"]=roles.value(0);result["focusPath"]=QJsonArray::fromStringList(roles);
        if(!webContextSafe(result,client))return unavailable("invalid-viewport");
        return result;
    }
    QJsonObject collect(const QJsonObject &w){
        root=currentRoot(w);nodes.clear();auto box=axBounds(root.get());auto expected=rectFromJson(w["clientBox"]);
        require(!box.isEmpty()&&expected.adjusted(-4,-4,4,4).contains(box),"활성 창의 AX 좌표가 변경되었습니다");
        struct Pending{CFRef<AXUIElementRef> node;QString path;QStringList ancestors;QRectF clip;int depth;CFRef<AXUIElementRef> document;QString parentRole;bool visibleChildren=false;};
        QVector<Pending> pending{{root,"0",{},expected,0,{},{}}};WebPageScrollHints pageHints;QVector<Target> targets;QJsonArray staleNodes;
        int invokable=0,selectable=0,editable=0,adjustable=0,focusable=0,structuralFocus=0,clicks=0,stale=0;
        while(!pending.isEmpty()){
            check();auto item=pending.takeLast();++visited;auto node=item.node;try {bool hidden=axBool(node.get(),kAXHiddenAttribute,false);if(hidden)continue;
            // Geometry can realize lazy native item proxies; read their role afterwards.
            auto raw=axBounds(node.get());auto role=axText(node.get(),kAXRoleAttribute),semantic=semanticRole(node.get());
            auto document=role=="AXWebArea"?node:item.document;
            bool boundary=role=="AXScrollArea"||role=="AXWebArea";
            auto geometry=webHintGeometry(raw,item.clip,webHintLayout(bool(document),webRole(role),boundary),boundary);
            auto clip=geometry.target;if(!geometry.descend)continue;
            auto children=axAttribute(node.get(),kAXVisibleChildrenAttribute);bool viaVisible=bool(children);if(!children)children=axAttribute(node.get(),kAXChildrenAttribute);
            CFArrayRef array=children&&CFGetTypeID(children.get())==CFArrayGetTypeID()?(CFArrayRef)children.get():nullptr;
            CFIndex total=array?CFArrayGetCount(array):0,count=accessibilityChildBudget(item.depth,int(total),pruned);
            QString id=QString::number(w["pid"].toInt())+":"+item.path;
            if(role=="AXWebArea")pageHints.observeDocument(id,item.ancestors,clip,bool(item.document));
            auto childClip=role=="AXScrollArea"?viewport(node.get(),geometry.children):geometry.children;
            auto ancestors=item.ancestors;ancestors.append(id);
            // Optional metadata on this node must not discard its known children.
            for(CFIndex i=count;i>0;--i){auto value=CFArrayGetValueAtIndex(array,i-1);if(CFGetTypeID(value)==AXUIElementGetTypeID())pending.append({CFRef<AXUIElementRef>((AXUIElementRef)CFRetain(value)),item.path+"/"+QString::number(i-1),ancestors,childClip,item.depth+1,document,role,viaVisible});}
            if(axBool(node.get(),kAXEnabledAttribute,true)&&!raw.isEmpty()&&clip.width()>=3&&clip.height()>=3){
                auto c=capabilities(node.get(),role,true,true,total>0,item.depth==0);bool click=document?webHintCandidate(webRole(role),c):isClickCandidate(c),scroll=role=="AXScrollArea";
                invokable+=c.invokable;selectable+=c.selectable;editable+=c.editable;adjustable+=c.adjustable;focusable+=c.focusable;
                structuralFocus+=c.focusable&&(c.hasChildren||c.root)&&!c.invokable&&!c.selectable&&!c.editable&&!c.adjustable;
                if(click||scroll){
                    if(semantic.isEmpty())semantic="button";
                    Target t;t.id=id;t.role=semantic;t.name=axName(node.get());t.box=clip;t.ancestors=item.ancestors;
                    nodes.insert(id,{node,c,semantic,document});
                    if(click){targets.append(t);++clicks;}
                    if(scroll){t.kind="scroll";targets.append(t);}
                }
            }
            } catch(const AXInvalidElement &e) {if(item.depth==0)throw;++stale;if(staleNodes.size()<32)staleNodes.append(QJsonObject{{"path",item.path},{"attribute",e.attribute},{"parent_role",item.parentRole},{"children_attribute",item.visibleChildren?"AXVisibleChildren":"AXChildren"},{"identity",QString::number(CFHash(node.get()))}});}
        }
        require(CFEqual(root.get(),currentRoot(w).get()),"활성 창이 변경되었습니다");QJsonArray result;for(auto &t:targets){if(pageHints.excludes(t))continue;auto stored=nodes[t.id];if(t.kind=="click"&&stored.document&&!hit(stored,t.box))continue;result.append(t.json());}
        return {{"targets",result},{"visited",visited},{"query_ms",timer.elapsed()},{"diagnostics",QJsonObject{{"invokable",invokable},{"selectable",selectable},{"editable",editable},{"adjustable",adjustable},{"focusable",focusable},{"structural_focus_excluded",structuralFocus},{"click_targets",clicks},{"stale_elements",stale},{"pruned_subtrees",pruned},{"stale_nodes",staleNodes}}}};
    }
    QJsonObject validate(const QJsonObject &w,const Target &wanted){
        require(nodes.contains(wanted.id)&&root&&CFEqual(root.get(),currentRoot(w).get()),"대상의 활성 창이 변경되었습니다");auto stored=nodes[wanted.id];auto node=stored.node,current=node;auto clip=rectFromJson(w["clientBox"]);QRectF raw;int depth=0;bool reached=false,inDocument=bool(stored.document);
        while(current){check();require(!axBool(current.get(),kAXHiddenAttribute,false),"대상이 숨겨졌습니다");auto r=axBounds(current.get());auto semantic=semanticRole(current.get());
            if(depth==0){
                auto children=axAttribute(current.get(),kAXVisibleChildrenAttribute);if(!children)children=axAttribute(current.get(),kAXChildrenAttribute);
                bool hasChildren=children&&CFGetTypeID(children.get())==CFArrayGetTypeID()&&CFArrayGetCount((CFArrayRef)children.get())>0;
                auto c=capabilities(current.get(),axText(current.get(),kAXRoleAttribute),axBool(current.get(),kAXEnabledAttribute,true),true,hasChildren,CFEqual(current.get(),root.get()));
                if(semantic.isEmpty())semantic="button";
                require(c.enabled&&axName(current.get())==wanted.name&&semantic==stored.semantic&&semantic==wanted.role,"대상이 변경되었습니다");
                if(wanted.kind=="scroll")require(semantic=="scroll pane","스크롤 대상이 변경되었습니다");
                else require((stored.document?webHintCandidate(webRole(axText(current.get(),kAXRoleAttribute)),c):isClickCandidate(c))&&c.interactionClass()==stored.capabilities.interactionClass(),"대상의 상호작용 방식이 변경되었습니다");
                raw=r;
            }
            {
                if(semantic=="scroll pane"&&depth>0)r=viewport(current.get(),r);
                auto role=axText(current.get(),kAXRoleAttribute);bool boundary=role=="AXScrollArea"||role=="AXWebArea";
                auto geometry=webHintGeometry(r,clip,depth>0&&webHintLayout(inDocument,webRole(role),boundary),boundary);
                clip=depth==0?geometry.target:geometry.children;require(!clip.isEmpty(),"대상이 viewport 밖에 있습니다");
            }
            if(stored.document&&CFEqual(current.get(),stored.document.get()))inDocument=false;
            if(CFEqual(current.get(),root.get())){reached=true;break;}
            auto parent=axAttribute(current.get(),kAXParentAttribute);require(parent&&CFGetTypeID(parent.get())==AXUIElementGetTypeID(),"대상 부모를 확인하지 못했습니다");current=CFRef<AXUIElementRef>((AXUIElementRef)CFRetain(parent.get()));require(++depth<=accessibilityMaxDepth,"대상 부모 조회 제한");
        }
        require(reached,"대상이 원래 창에 속하지 않습니다");auto now=raw.intersected(clip);require(std::abs(now.x()-wanted.box.x())<=2&&std::abs(now.y()-wanted.box.y())<=2&&std::abs(now.width()-wanted.box.width())<=2&&std::abs(now.height()-wanted.box.height())<=2,"대상이 이동했습니다");
        if(wanted.kind=="click"&&stored.document)require(hit(stored,now),"대상이 다른 요소에 가려졌습니다");
        return {{"valid",true},{"query_ms",timer.elapsed()}};
    }
};
Accessibility::Accessibility():d(std::make_unique<Private>()){}
Accessibility::~Accessibility()=default;
QJsonObject Accessibility::request(const QJsonObject &r){@autoreleasepool{try{d->timer.start();d->visited=0;d->pruned=0;d->budget=r["budget_ms"].toInt(1000);auto w=r["window"].toObject();if(r["operation"]=="web-context")return d->webContext(w);auto wanted=Target::fromJson(r["wanted"].toObject());if(terminalViewport(w)&&(!r.contains("wanted")||wanted.id.startsWith("native-terminal")))return d->terminal(w,r);if(r.contains("wanted"))return d->validate(w,wanted);return d->collect(w);}catch(const std::exception &e){return {{"error",QString::fromUtf8(e.what())}};}}}
