// SPDX-License-Identifier: GPL-2.0-or-later
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ole2.h>
#include <UIAutomation.h>
#include <wrl/client.h>
#include "accessibility.h"
#include "coordinates.h"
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
    switch(type){case UIA_ButtonControlTypeId:return "button";case UIA_CheckBoxControlTypeId:return "check box";case UIA_RadioButtonControlTypeId:return "radio button";case UIA_EditControlTypeId:return "entry";case UIA_HyperlinkControlTypeId:return "link";case UIA_ComboBoxControlTypeId:return "combo box";case UIA_MenuItemControlTypeId:return "menu item";case UIA_TabItemControlTypeId:return "page tab";case UIA_SpinnerControlTypeId:return "spin button";case UIA_ScrollBarControlTypeId:return "scroll bar";default:return "container";}
}
bool propertyBool(IUIAutomationElement *node,PROPERTYID property){VARIANT value;VariantInit(&value);checked(node->GetCachedPropertyValue(property,&value),"cached property");bool result=value.vt==VT_BOOL&&value.boolVal==VARIANT_TRUE;VariantClear(&value);return result;}
}
struct Accessibility::Private {
    bool comOwned=false;
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomationCacheRequest> cache;
    ComPtr<IUIAutomationCondition> condition;
    ComPtr<IUIAutomationTreeWalker> walker;
    ComPtr<IUIAutomationElement> root;
    struct Stored {ComPtr<IUIAutomationElement> element;CONTROLTYPEID type;};
    QHash<QString,Stored> nodes;
    HWND observed=nullptr;
    QElapsedTimer timer;
    int budget=1000,visited=0;
    Private(){
        HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);checked(hr,"CoInitializeEx MTA");comOwned=true;
        try{
            checked(CoCreateInstance(CLSID_CUIAutomation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(automation.GetAddressOf())),"Create");
            checked(automation->CreateCacheRequest(&cache),"CreateCacheRequest");
            for(PROPERTYID p:{UIA_ControlTypePropertyId,UIA_NamePropertyId,UIA_IsEnabledPropertyId,UIA_IsOffscreenPropertyId,UIA_BoundingRectanglePropertyId,UIA_IsScrollPatternAvailablePropertyId,UIA_IsInvokePatternAvailablePropertyId})checked(cache->AddProperty(p),"AddProperty");
            checked(cache->put_TreeScope(TreeScope_Element),"cache scope");checked(automation->CreateTrueCondition(&condition),"TrueCondition");checked(automation->get_RawViewWalker(&walker),"TreeWalker");
        }catch(...){cache.Reset();condition.Reset();walker.Reset();automation.Reset();CoUninitialize();comOwned=false;throw;}
    }
    ~Private(){nodes.clear();root.Reset();walker.Reset();condition.Reset();cache.Reset();automation.Reset();if(comOwned)CoUninitialize();}
    void check(){require(timer.elapsed()<budget&&visited<5000,"UIA 조회 제한에 도달했습니다");}
    void foreground(const QJsonObject &w){auto hwnd=reinterpret_cast<HWND>(quintptr(w["id"].toString().toULongLong()));require(hwnd&&IsWindow(hwnd)&&GetForegroundWindow()==hwnd,"활성 창이 변경되었습니다");DWORD pid=0;GetWindowThreadProcessId(hwnd,&pid);require(int(pid)==w["pid"].toInt(),"창의 프로세스가 변경되었습니다");}
    QJsonObject collect(const QJsonObject &w){
        foreground(w);observed=GetForegroundWindow();nodes.clear();root.Reset();checked(automation->ElementFromHandleBuildCache(observed,cache.Get(),&root),"ElementFromHandle");
        struct Pending{ComPtr<IUIAutomationElement> node;QStringList ancestors;QRectF clip;int depth;};
        QVector<Pending> pending{{root,{},rectFromJson(w["nativeClientBox"]),0}};QVector<Target> targets;
        while(!pending.isEmpty()){
            check();auto item=pending.takeLast();++visited;auto node=item.node;BOOL enabled=FALSE,offscreen=FALSE;RECT rawRect{};CONTROLTYPEID type=0;
            checked(node->get_CachedIsEnabled(&enabled),"Enabled");checked(node->get_CachedIsOffscreen(&offscreen),"Offscreen");checked(node->get_CachedBoundingRectangle(&rawRect),"Bounds");checked(node->get_CachedControlType(&type),"ControlType");
            if(offscreen)continue;auto raw=rect(rawRect);auto clip=item.clip;
            if(!raw.isEmpty()){clip=clipToViewport(raw,clip);if(clip.isEmpty())continue;}
            auto id=runtimeId(node.Get());QString semantic=role(type);
            bool scroll=propertyBool(node.Get(),UIA_IsScrollPatternAvailablePropertyId);
            bool clickable=semantic!="container"&&semantic!="scroll bar";
            if(!clickable&&semantic=="container")clickable=propertyBool(node.Get(),UIA_IsInvokePatternAvailablePropertyId);
            if(enabled&&!raw.isEmpty()&&clip.width()>=3&&clip.height()>=3&&(clickable||scroll)){
                Target t;t.id=id;t.role=clickable?(semantic=="container"?"button":semantic):"scroll pane";t.name=name(node.Get(),true);t.ancestors=item.ancestors;t.box=nativeToLogical(clip,w["displays"].toArray());nodes.insert(id,{node,type});
                if(clickable)targets.append(t);
                if(scroll){t.kind="scroll";t.role=semantic;targets.append(t);}
            }
            ComPtr<IUIAutomationElementArray> children;checked(node->FindAllBuildCache(TreeScope_Children,condition.Get(),cache.Get(),&children),"Children");int count=0;checked(children->get_Length(&count),"Child count");require(count<=1500&&(item.depth<40||!count),"UIA 트리 크기 제한");
            auto ancestors=item.ancestors;ancestors.append(id);for(int i=count-1;i>=0;--i){ComPtr<IUIAutomationElement> child;checked(children->GetElement(i,&child),"Child");pending.append({child,ancestors,clip,item.depth+1});}
        }
        foreground(w);QJsonArray out;for(auto &t:targets)out.append(t.json());return {{"targets",out},{"visited",visited},{"query_ms",timer.elapsed()}};
    }
    QJsonObject validate(const QJsonObject &w,const Target &wanted){
        foreground(w);require(observed==GetForegroundWindow()&&nodes.contains(wanted.id),"대상 캐시가 없습니다");auto stored=nodes[wanted.id];auto node=stored.element;auto current=node;
        auto clip=rectFromJson(w["nativeClientBox"]);QRectF native;int depth=0;bool reached=false;
        while(current){check();BOOL enabled=FALSE,offscreen=FALSE;RECT bounds{};checked(current->get_CurrentIsEnabled(&enabled),"Enabled");checked(current->get_CurrentIsOffscreen(&offscreen),"Offscreen");require(!offscreen,"대상이 화면 밖에 있습니다");checked(current->get_CurrentBoundingRectangle(&bounds),"Bounds");auto r=rect(bounds);
            if(depth==0){CONTROLTYPEID type=0;checked(current->get_CurrentControlType(&type),"ControlType");require(enabled&&type==stored.type&&name(current.Get(),false)==wanted.name&&runtimeId(current.Get())==wanted.id,"대상이 변경되었습니다");native=r;}
            if(!r.isEmpty())clip=clipToViewport(r,clip);require(!clip.isEmpty(),"대상이 viewport 밖에 있습니다");
            BOOL same=FALSE;checked(automation->CompareElements(current.Get(),root.Get(),&same),"CompareElements");if(same){reached=true;break;}
            ComPtr<IUIAutomationElement> parent;checked(walker->GetParentElement(current.Get(),&parent),"Parent");current=parent;require(++depth<=40,"대상 부모 조회 제한");
        }
        require(reached,"대상의 창이 변경되었습니다");auto now=nativeToLogical(native.intersected(clip),w["displays"].toArray());
        require(std::abs(now.x()-wanted.box.x())<=2&&std::abs(now.y()-wanted.box.y())<=2&&std::abs(now.width()-wanted.box.width())<=2&&std::abs(now.height()-wanted.box.height())<=2,"대상이 이동했습니다");
        return {{"valid",true},{"query_ms",timer.elapsed()}};
    }
};
Accessibility::Accessibility():d(std::make_unique<Private>()){}
Accessibility::~Accessibility()=default;
QJsonObject Accessibility::request(const QJsonObject &r){try{d->timer.start();d->visited=0;d->budget=r["budget_ms"].toInt(1000);auto w=r["window"].toObject();if(r["operation"]=="web-context")return {{"safe",false}};if(r.contains("wanted"))return d->validate(w,Target::fromJson(r["wanted"].toObject()));return d->collect(w);}catch(const std::exception &e){return {{"error",QString::fromUtf8(e.what())}};}}
