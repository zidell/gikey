// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ole2.h>
#include <UIAutomation.h>
#include <wrl/client.h>
#include "accessibility.h"
#include "coordinates.h"
#include "web_hints.h"
#include "web_focus.h"
#include "web_navigation.h"
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <algorithm>
#include <cmath>
using Microsoft::WRL::ComPtr;
namespace {
void checked(HRESULT hr,const char *action){require(SUCCEEDED(hr),QString("UI Automation %1 실패 (0x%2)").arg(action).arg(quint32(hr),8,16,QChar('0')));}
QRectF rect(RECT r){return {double(r.left),double(r.top),double(r.right-r.left),double(r.bottom-r.top)};}
QString name(IUIAutomationElement *node,bool cached){BSTR value=nullptr;checked(cached?node->get_CachedName(&value):node->get_CurrentName(&value),"Name");auto result=QString::fromWCharArray(value);SysFreeString(value);return result;}
QString runtimeId(IUIAutomationElement *node){
    SAFEARRAY *array=nullptr;checked(node->GetRuntimeId(&array),"RuntimeId");require(array,"UIA RuntimeId가 없습니다");
    LONG first=0,last=-1;SafeArrayGetLBound(array,1,&first);SafeArrayGetUBound(array,1,&last);QStringList parts;
    for(LONG i=first;i<=last;++i){int value=0;HRESULT hr=SafeArrayGetElement(array,&i,&value);if(FAILED(hr)){SafeArrayDestroy(array);checked(hr,"RuntimeId element");}parts.append(QString::number(value));}SafeArrayDestroy(array);return parts.join(':');
}
QString role(CONTROLTYPEID type){
    switch(type){case UIA_ButtonControlTypeId:case UIA_SplitButtonControlTypeId:return "button";case UIA_CheckBoxControlTypeId:return "check box";case UIA_RadioButtonControlTypeId:return "radio button";case UIA_EditControlTypeId:return "entry";case UIA_HyperlinkControlTypeId:return "link";case UIA_ComboBoxControlTypeId:return "combo box";case UIA_MenuItemControlTypeId:return "menu item";case UIA_TabItemControlTypeId:return "page tab";case UIA_SpinnerControlTypeId:return "spin button";case UIA_SliderControlTypeId:return "slider";case UIA_ListItemControlTypeId:return "list item";case UIA_TreeItemControlTypeId:return "tree item";case UIA_DataItemControlTypeId:return "table cell";case UIA_ScrollBarControlTypeId:return "scroll bar";default:return "container";}
}
QString webRole(CONTROLTYPEID type){
    switch(type){case UIA_GroupControlTypeId:return "grouping";case UIA_PaneControlTypeId:return "panel";case UIA_TextControlTypeId:return "static";case UIA_DocumentControlTypeId:return "document web";case UIA_ImageControlTypeId:return "image";case UIA_ListItemControlTypeId:return "list item";case UIA_TreeItemControlTypeId:return "tree item";case UIA_DataItemControlTypeId:return "table cell";case UIA_SliderControlTypeId:return "slider";case UIA_SplitButtonControlTypeId:return "button";default:return role(type);}
}
bool propertyBool(IUIAutomationElement *node,PROPERTYID property,bool cached=true){VARIANT value;VariantInit(&value);checked(cached?node->GetCachedPropertyValue(property,&value):node->GetCurrentPropertyValue(property,&value),"property");bool result=value.vt==VT_BOOL&&value.boolVal==VARIANT_TRUE;VariantClear(&value);return result;}
bool scrollable(IUIAutomationElement *node,bool cached=true){return propertyBool(node,UIA_IsScrollPatternAvailablePropertyId,cached)&&(propertyBool(node,UIA_ScrollHorizontallyScrollablePropertyId,cached)||propertyBool(node,UIA_ScrollVerticallyScrollablePropertyId,cached));}
bool editableText(IUIAutomationElement *node,CONTROLTYPEID type){
    if(type==UIA_EditControlTypeId||type==UIA_ComboBoxControlTypeId||type==UIA_SpinnerControlTypeId||propertyBool(node,UIA_IsPasswordPropertyId,false))return true;
    // ARIA autocomplete may expose its active option as keyboard focus.
    // A selectable list ancestor owns typeahead even without a Value pattern.
    if(type==UIA_ListControlTypeId&&propertyBool(node,UIA_IsSelectionPatternAvailablePropertyId,false)&&webTextFocus("list box",false))return true;
    if(type!=UIA_DocumentControlTypeId&&propertyBool(node,UIA_IsValuePatternAvailablePropertyId,false)&&!propertyBool(node,UIA_ValueIsReadOnlyPropertyId,false))return true;
    ComPtr<IUIAutomationTextPattern> pattern;
    if(FAILED(node->GetCurrentPatternAs(UIA_TextPatternId,IID_PPV_ARGS(&pattern)))||!pattern)return false;
    ComPtr<IUIAutomationTextRange> range;checked(pattern->get_DocumentRange(&range),"Text range");
    VARIANT readOnly;VariantInit(&readOnly);checked(range->GetAttributeValue(UIA_IsReadOnlyAttributeId,&readOnly),"Text read-only");
    // A layout ancestor can contain both editors and ordinary text, yielding
    // UIA's mixed/unsupported sentinel. Only explicit writable text is editor
    // evidence; direct Edit/Value controls are handled above.
    bool editable=readOnly.vt==VT_BOOL&&readOnly.boolVal==VARIANT_FALSE;VariantClear(&readOnly);return editable;
}
AccessibilityCapabilities capabilities(IUIAutomationElement *node,bool enabled,bool visible,bool cached=true){
    AccessibilityCapabilities c;c.enabled=enabled;c.visible=visible;
    c.invokable=propertyBool(node,UIA_IsInvokePatternAvailablePropertyId,cached)||propertyBool(node,UIA_IsTogglePatternAvailablePropertyId,cached)||propertyBool(node,UIA_IsExpandCollapsePatternAvailablePropertyId,cached);
    c.selectable=propertyBool(node,UIA_IsSelectionItemPatternAvailablePropertyId,cached);
    c.editable=propertyBool(node,UIA_IsValuePatternAvailablePropertyId,cached)&&!propertyBool(node,UIA_ValueIsReadOnlyPropertyId,cached);
    c.adjustable=propertyBool(node,UIA_IsRangeValuePatternAvailablePropertyId,cached)&&!propertyBool(node,UIA_RangeValueIsReadOnlyPropertyId,cached);
    return c;
}
bool webDocument(IUIAutomationElement *node,CONTROLTYPEID type,bool cached=true){
    if(type!=UIA_DocumentControlTypeId)return false;
    BSTR value=nullptr;checked(cached?node->get_CachedFrameworkId(&value):node->get_CurrentFrameworkId(&value),"FrameworkId");auto framework=QString::fromWCharArray(value);SysFreeString(value);
    return QStringList{"Chrome","Chromium","Gecko"}.contains(framework,Qt::CaseInsensitive);
}
}
struct Accessibility::Private {
    bool comOwned=false;
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomationCacheRequest> cache;
    ComPtr<IUIAutomationCondition> condition;
    ComPtr<IUIAutomationTreeWalker> walker;
    ComPtr<IUIAutomationElement> root;
    struct Stored {ComPtr<IUIAutomationElement> element;CONTROLTYPEID type;ComPtr<IUIAutomationElement> document;AccessibilityCapabilities capabilities;};
    QHash<QString,Stored> nodes;
    HWND observed=nullptr;
    QElapsedTimer timer;
    int budget=1000,visited=0,pruned=0;
    Private(){
        HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);checked(hr,"CoInitializeEx MTA");comOwned=true;
        try{
            checked(CoCreateInstance(CLSID_CUIAutomation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(automation.GetAddressOf())),"Create");
            checked(automation->CreateCacheRequest(&cache),"CreateCacheRequest");
            for(PROPERTYID p:{UIA_ControlTypePropertyId,UIA_NamePropertyId,UIA_IsEnabledPropertyId,UIA_IsOffscreenPropertyId,UIA_BoundingRectanglePropertyId,UIA_IsScrollPatternAvailablePropertyId,UIA_IsInvokePatternAvailablePropertyId,UIA_FrameworkIdPropertyId,UIA_IsTogglePatternAvailablePropertyId,UIA_IsExpandCollapsePatternAvailablePropertyId,UIA_IsSelectionItemPatternAvailablePropertyId,UIA_IsValuePatternAvailablePropertyId,UIA_ValueIsReadOnlyPropertyId,UIA_IsRangeValuePatternAvailablePropertyId,UIA_RangeValueIsReadOnlyPropertyId})checked(cache->AddProperty(p),"AddProperty");
            for(PROPERTYID p:{UIA_ScrollHorizontallyScrollablePropertyId,UIA_ScrollVerticallyScrollablePropertyId})checked(cache->AddProperty(p),"Add scroll property");
            checked(cache->put_TreeScope(TreeScope_Element),"cache scope");checked(automation->CreateTrueCondition(&condition),"TrueCondition");checked(automation->get_RawViewWalker(&walker),"TreeWalker");
        }catch(...){cache.Reset();condition.Reset();walker.Reset();automation.Reset();CoUninitialize();comOwned=false;throw;}
    }
    ~Private(){nodes.clear();root.Reset();walker.Reset();condition.Reset();cache.Reset();automation.Reset();if(comOwned)CoUninitialize();}
    void check(){require(timer.elapsed()<budget&&visited<5000,"UIA 조회 제한에 도달했습니다");}
    bool hit(const Stored &stored,const QRectF &box,const QJsonObject &w){
        auto point=logicalToNative(box.center(),w["displays"].toArray());POINT position{LONG(std::lround(point.x())),LONG(std::lround(point.y()))};
        ComPtr<IUIAutomationElement> found;checked(automation->ElementFromPoint(position,&found),"ElementFromPoint");
        if(stored.document&&found){BOOL onlyDocument=FALSE;checked(automation->CompareElements(found.Get(),stored.document.Get(),&onlyDocument),"Hit document");if(onlyDocument)return false;}
        return webHintHit(stored.element,found,stored.document,
            [](const auto &node){return node.Get()!=nullptr;},
            [this](const auto &a,const auto &b){BOOL same=FALSE;checked(automation->CompareElements(a.Get(),b.Get(),&same),"CompareElements");return same!=FALSE;},
            [this](const auto &node){ComPtr<IUIAutomationElement> parent;checked(walker->GetParentElement(node.Get(),&parent),"Parent");return parent;},[this]{check();});
    }
    void foreground(const QJsonObject &w){auto hwnd=reinterpret_cast<HWND>(quintptr(w["id"].toString().toULongLong()));require(hwnd&&IsWindow(hwnd)&&GetForegroundWindow()==hwnd,"활성 창이 변경되었습니다");DWORD pid=0;GetWindowThreadProcessId(hwnd,&pid);require(int(pid)==w["pid"].toInt(),"창의 프로세스가 변경되었습니다");}
    QJsonObject webContext(const QJsonObject &w){
        foreground(w);ComPtr<IUIAutomationElement> window,focus,document;
        auto hwnd=reinterpret_cast<HWND>(quintptr(w["id"].toString().toULongLong()));
        checked(automation->ElementFromHandle(hwnd,&window),"Web window");
        checked(automation->GetFocusedElement(&focus),"Focused element");
        if(!focus)return {{"safe",false},{"reason","focus-changing"}};
        auto focusId=runtimeId(focus.Get());auto node=focus;
        bool reached=false,text=false,allowed=true;QStringList roles;QVector<ComPtr<IUIAutomationElement>> chain;
        auto unavailable=[&](QString reason){return QJsonObject{{"safe",false},{"reason",reason},{"focusRole",roles.value(0)},{"focusPath",QJsonArray::fromStringList(roles)}};};
        for(int depth=0;node&&depth<=accessibilityMaxDepth;++depth){
            check();++visited;CONTROLTYPEID type=0;BOOL offscreen=FALSE,enabled=FALSE;
            checked(node->get_CurrentControlType(&type),"Focus type");checked(node->get_CurrentIsOffscreen(&offscreen),"Focus visibility");checked(node->get_CurrentIsEnabled(&enabled),"Focus enabled");
            // A clicked body control can retain keyboard focus after scrolling
            // out of its viewport. The visible document/window ancestors and
            // a fresh hit point still have to pass below; editors still pass.
            // Chromium's native host Pane can report IsEnabled=false even
            // though its focused document is enabled. Structural hosts do not
            // own keyboard input; keep checking the document, window ancestry,
            // viewport and hit point instead of treating that flag as hidden.
            const bool disabledLayoutHost=!enabled&&document&&type==UIA_PaneControlTypeId
                &&webHintLayout(true,webRole(type),scrollable(node.Get(),false));
            if((!enabled&&!disabledLayoutHost)||(offscreen&&(type==UIA_DocumentControlTypeId||document))){
                auto result=unavailable("hidden-node");RECT bounds{};
                checked(node->get_CurrentBoundingRectangle(&bounds),"Hidden focus bounds");
                result["diagnostics"]=QJsonObject{{"depth",depth},{"role",webRole(type)},{"control_type",type},
                    {"enabled",bool(enabled)},{"offscreen",bool(offscreen)},{"native_bounds",rectToJson(rect(bounds))},
                    {"node",runtimeId(node.Get())},{"focus",focusId},{"document",document?runtimeId(document.Get()):QString()}};
                return result;
            }
            auto semantic=webRole(type);roles.append(semantic);
            if(!document)text|=editableText(node.Get(),type);
            if(depth==0&&!webBodyFocus(semantic))allowed=false;
            if(type==UIA_MenuControlTypeId||type==UIA_MenuBarControlTypeId||type==UIA_MenuItemControlTypeId||type==UIA_ToolBarControlTypeId)allowed=false;
            if(webDocument(node.Get(),type,false)){if(document)return unavailable("nested-document");document=node;}
            chain.prepend(node);BOOL same=FALSE;checked(automation->CompareElements(node.Get(),window.Get(),&same),"Focus window");if(same){reached=true;break;}
            ComPtr<IUIAutomationElement> parent;checked(walker->GetParentElement(node.Get(),&parent),"Focus parent");node=parent;
        }
        foreground(w);if(!reached)return unavailable("focus-changing");
        if(text)return {{"safe",false},{"textInput",true},{"focus",focusId},{"focusRole",roles.value(0)},{"focusPath",QJsonArray::fromStringList(roles)}};
        if(!allowed||!document)return unavailable(allowed?"no-document":"non-body-role");
        // Read only the document URL; never read an editor's Value property.
        VARIANT value;VariantInit(&value);checked(document->GetCurrentPropertyValue(UIA_ValueValuePropertyId,&value),"Document URL");
        auto url=value.vt==VT_BSTR?QString::fromWCharArray(value.bstrVal):QString();VariantClear(&value);
        if(!webPageUrl(url))return unavailable("unsupported-url");
        auto clip=rectFromJson(w["nativeClientBox"]);QRectF page;
        for(auto &item:chain){check();RECT bounds{};checked(item->get_CurrentBoundingRectangle(&bounds),"Web bounds");auto r=rect(bounds);if(!r.isEmpty())clip=clipToViewport(r,clip);
            BOOL same=FALSE;checked(automation->CompareElements(item.Get(),document.Get(),&same),"Web document");if(same){page=clip;break;}}
        if(page.isEmpty())return unavailable("invalid-viewport");
        QPointF point;bool found=false;
        for(auto candidate:webScrollPoints(page)){
            check();ComPtr<IUIAutomationElement> current;POINT p{LONG(std::lround(candidate.x())),LONG(std::lround(candidate.y()))};checked(automation->ElementFromPoint(p,&current),"Web scroll hit");
            for(int depth=0;current&&depth<accessibilityMaxDepth;++depth){
                check();BOOL same=FALSE;checked(automation->CompareElements(current.Get(),document.Get(),&same),"Scroll document");if(same){point=candidate;found=true;break;}
                CONTROLTYPEID type=0;checked(current->get_CurrentControlType(&type),"Scroll type");if(type==UIA_DocumentControlTypeId||type==UIA_ScrollBarControlTypeId||scrollable(current.Get(),false))break;
                ComPtr<IUIAutomationElement> parent;checked(walker->GetParentElement(current.Get(),&parent),"Scroll parent");current=parent;
            }
            if(found)break;
        }
        if(!found)return unavailable("scroll-target-changing");
        auto logical= nativeToLogical(page,w["displays"].toArray());
        auto displayPoint=nativeToLogical(QRectF(point,QSizeF(1,1)),w["displays"].toArray()).topLeft();
        QJsonObject result{{"safe",true},{"focus",focusId},{"document",runtimeId(document.Get())},{"viewport",rectToJson(logical)},{"scrollPoint",QJsonArray{displayPoint.x(),displayPoint.y()}}};
        if(!webContextSafe(result,rectFromJson(w["clientBox"])))return unavailable("invalid-viewport");
        return result;
    }
    QJsonObject collect(const QJsonObject &w){
        foreground(w);observed=GetForegroundWindow();nodes.clear();root.Reset();checked(automation->ElementFromHandleBuildCache(observed,cache.Get(),&root),"ElementFromHandle");
        struct Pending{ComPtr<IUIAutomationElement> node;QStringList ancestors;QRectF clip;int depth;ComPtr<IUIAutomationElement> document;};
        QVector<Pending> pending{{root,{},rectFromJson(w["nativeClientBox"]),0}};WebPageScrollHints pageHints;QVector<Target> targets;
        while(!pending.isEmpty()){
            check();auto item=pending.takeLast();++visited;auto node=item.node;BOOL enabled=FALSE,offscreen=FALSE;RECT rawRect{};CONTROLTYPEID type=0;
            checked(node->get_CachedIsEnabled(&enabled),"Enabled");checked(node->get_CachedIsOffscreen(&offscreen),"Offscreen");checked(node->get_CachedBoundingRectangle(&rawRect),"Bounds");checked(node->get_CachedControlType(&type),"ControlType");
            auto raw=rect(rawRect);
            const bool isDocument=webDocument(node.Get(),type);
            auto document=isDocument?node:item.document;
            auto id=runtimeId(node.Get());QString semantic=document.Get()?webRole(type):role(type);
            bool scroll=scrollable(node.Get())||isDocument;
            bool boundary=scroll||(document.Get()&&type==UIA_DocumentControlTypeId);
            bool layout=webHintLayout(document.Get()!=nullptr,semantic,boundary);
            if(!webHintTraverse(layout,true,!offscreen))continue;
            auto geometry=webHintGeometry(raw,item.clip,layout,boundary);
            auto clip=geometry.target;if(!geometry.descend)continue;
            if(isDocument)pageHints.observeDocument(id,item.ancestors,nativeToLogical(clip,w["displays"].toArray()),item.document.Get()!=nullptr);
            auto c=capabilities(node.Get(),enabled,!offscreen);
            bool clickable=document.Get()?webHintCandidate(semantic,c):semantic!="scroll bar"&&semantic!="container"&&webHintCandidate(semantic,c);
            if(!document.Get()&&semantic=="container")clickable=type==UIA_CustomControlTypeId?isClickCandidate(c):type==UIA_DocumentControlTypeId&&c.editable;
            if(enabled&&!raw.isEmpty()&&clip.width()>=3&&clip.height()>=3&&(clickable||scroll)){
                Target t;t.id=id;t.role=clickable?(semantic=="container"?"button":semantic):"scroll pane";t.name=name(node.Get(),true);t.ancestors=item.ancestors;t.box=nativeToLogical(clip,w["displays"].toArray());nodes.insert(id,{node,type,document,c});
                if(clickable)targets.append(t);
                if(scroll){t.kind="scroll";t.role=semantic;targets.append(t);}
            }
            ComPtr<IUIAutomationElementArray> children;checked(node->FindAllBuildCache(TreeScope_Children,condition.Get(),cache.Get(),&children),"Children");int count=0;checked(children->get_Length(&count),"Child count");count=accessibilityChildBudget(item.depth,count,pruned);
            auto ancestors=item.ancestors;ancestors.append(id);for(int i=count-1;i>=0;--i){ComPtr<IUIAutomationElement> child;checked(children->GetElement(i,&child),"Child");pending.append({child,ancestors,geometry.children,item.depth+1,document});}
        }
        foreground(w);QJsonArray out;for(auto &t:targets){if(pageHints.excludes(t))continue;auto stored=nodes[t.id];if(t.kind=="click"&&stored.document.Get()&&!hit(stored,t.box,w))continue;out.append(t.json());}return {{"targets",out},{"visited",visited},{"pruned_subtrees",pruned},{"query_ms",timer.elapsed()}};
    }
    QJsonObject validate(const QJsonObject &w,const Target &wanted){
        foreground(w);require(observed==GetForegroundWindow()&&nodes.contains(wanted.id),"대상 캐시가 없습니다");auto stored=nodes[wanted.id];auto node=stored.element;auto current=node;
        auto clip=rectFromJson(w["nativeClientBox"]);QRectF native;int depth=0;bool reached=false,inDocument=stored.document.Get()!=nullptr;
        while(current){check();BOOL enabled=FALSE,offscreen=FALSE;RECT bounds{};checked(current->get_CurrentIsEnabled(&enabled),"Enabled");checked(current->get_CurrentIsOffscreen(&offscreen),"Offscreen");checked(current->get_CurrentBoundingRectangle(&bounds),"Bounds");auto r=rect(bounds);
            CONTROLTYPEID type=0;checked(current->get_CurrentControlType(&type),"ControlType");
            if(depth==0){require(enabled&&type==stored.type&&matchesTargetLabel(wanted,name(current.Get(),false))&&runtimeId(current.Get())==wanted.id,"대상이 변경되었습니다");native=r;
                if(wanted.kind=="click"&&stored.document.Get()){auto c=capabilities(current.Get(),enabled,!offscreen,false);require(webHintCandidate(webRole(type),c)&&c.interactionClass()==stored.capabilities.interactionClass(),"대상의 상호작용 방식이 변경되었습니다");}}
            bool boundary=scrollable(current.Get(),false)||(inDocument&&type==UIA_DocumentControlTypeId);
            bool layout=depth>0&&webHintLayout(inDocument,webRole(type),boundary);
            require(webHintTraverse(layout,true,!offscreen),"대상이 화면 밖에 있습니다");
            auto geometry=webHintGeometry(r,clip,layout,boundary);
            clip=depth==0?geometry.target:geometry.children;require(!clip.isEmpty(),"대상이 viewport 밖에 있습니다");
            if(stored.document.Get()){BOOL document=FALSE;checked(automation->CompareElements(current.Get(),stored.document.Get(),&document),"Compare document");if(document)inDocument=false;}
            BOOL same=FALSE;checked(automation->CompareElements(current.Get(),root.Get(),&same),"CompareElements");if(same){reached=true;break;}
            ComPtr<IUIAutomationElement> parent;checked(walker->GetParentElement(current.Get(),&parent),"Parent");current=parent;require(++depth<=accessibilityMaxDepth,"대상 부모 조회 제한");
        }
        require(reached,"대상의 창이 변경되었습니다");auto now=nativeToLogical(native.intersected(clip),w["displays"].toArray());
        require(std::abs(now.x()-wanted.box.x())<=2&&std::abs(now.y()-wanted.box.y())<=2&&std::abs(now.width()-wanted.box.width())<=2&&std::abs(now.height()-wanted.box.height())<=2,"대상이 이동했습니다");
        if(wanted.kind=="click"&&stored.document.Get())require(hit(stored,now,w),"대상이 다른 요소에 가려졌습니다");
        return {{"valid",true},{"query_ms",timer.elapsed()}};
    }
};
Accessibility::Accessibility():d(std::make_unique<Private>()){}
Accessibility::~Accessibility()=default;
QJsonObject Accessibility::request(const QJsonObject &r){try{d->timer.start();d->visited=0;d->pruned=0;d->budget=r["budget_ms"].toInt(1000);auto w=r["window"].toObject();if(r["operation"]=="web-context")return d->webContext(w);if(r.contains("wanted"))return d->validate(w,Target::fromJson(r["wanted"].toObject()));return d->collect(w);}catch(const std::exception &e){return {{"error",QString::fromUtf8(e.what())}};}}
