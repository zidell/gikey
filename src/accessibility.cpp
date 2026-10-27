// SPDX-License-Identifier: GPL-2.0-or-later
#include "accessibility.h"
#include "logging.h"
#include "platform/coordinates.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

#include <QHash>
#include <QSet>
#include <QTransform>
#include <algorithm>
// Qt's 'signals' macro conflicts with GLib's GDBusSignalInfo declarations.
#undef signals
#include <atspi/atspi.h>




template<typename T> using Ref=std::shared_ptr<T>;
template<typename T> Ref<T> owned(T *p){return Ref<T>(p,[](T *v){if(v)g_object_unref(v);});}
template<typename F> auto checked(F f){GError *error=nullptr;auto value=f(&error);if(error){QString s=QString::fromUtf8(error->message);g_error_free(error);throw std::runtime_error(s.toStdString());}return value;}
static QRectF bounds(AtspiComponent *c){
    auto r=checked([&](GError **e){return atspi_component_get_extents(c,ATSPI_COORD_TYPE_SCREEN,e);});
    require(r,"접근성 좌표 조회 실패");QRectF b(r->x,r->y,r->width,r->height);g_free(r);return b;
}
static QString nodeName(AtspiAccessible *node){auto p=checked([&](GError **e){return atspi_accessible_get_name(node,e);});auto s=QString::fromUtf8(p);g_free(p);return s;}
static QString roleName(AtspiAccessible *node){auto p=checked([&](GError **e){return atspi_accessible_get_role_name(node,e);});auto s=QString::fromUtf8(p).toLower();g_free(p);return s;}
static QString nodeId(AtspiAccessible *node){auto obj=ATSPI_OBJECT(node);return QString::fromUtf8(obj->app?obj->app->bus_name:"")+":"+QString::fromUtf8(obj->path);}
static bool state(AtspiStateSet *s,AtspiStateType t){return s&&atspi_state_set_contains(s,t);}
static int childCount(AtspiAccessible *n){return checked([&](GError **e){return atspi_accessible_get_child_count(n,e);});}
static Ref<AtspiAccessible> child(AtspiAccessible *n,int i){return owned(checked([&](GError **e){return atspi_accessible_get_child_at_index(n,i,e);}));}
static bool isVisible(AtspiStateSet *s){return state(s,ATSPI_STATE_SHOWING)&&state(s,ATSPI_STATE_VISIBLE)&&!state(s,ATSPI_STATE_DEFUNCT);}
struct Accessibility::Private {
    Ref<AtspiAccessible> desktop,root;
    QHash<QString,Ref<AtspiAccessible>> nodes;
    QHash<QString,QTransform> transforms;
    QPointF offset;
    QElapsedTimer timer;
    int budget=1000,visited=0;
    QJsonObject diagnostics;QString errorCode="accessibility_query_failed";
    void check(){if(timer.elapsed()>=budget){errorCode="accessibility_query_timeout";throw std::runtime_error("접근성 조회 시간 제한에 도달했습니다");}if(visited>=5000){errorCode="accessibility_tree_limit";throw std::runtime_error("접근성 트리 조회 제한에 도달했습니다");}}
    void prepare(const QJsonObject &window){
        QVector<Ref<AtspiAccessible>> roots;int matchedApps=0;QJsonArray applications;
        for(int i=0,n=childCount(desktop.get());i<n;++i){check();auto app=child(desktop.get(),i);if(!app)continue;
            auto pid=checked([&](GError **e){return atspi_accessible_get_process_id(app.get(),e);});
            applications.append(QJsonObject{{"pid",int(pid)}});
            if(int(pid)!=window["pid"].toInt())continue;
            ++matchedApps;
            atspi_accessible_clear_cache_single(app.get());
            for(int j=0,nc=childCount(app.get());j<std::min(nc,100);++j){check();auto r=child(app.get(),j);if(!r)continue;
                // Chromium lazily exports its renderer tree when an assistive
                // client queries extended attributes (AtkGetAttributes).
                auto attributes=checked([&](GError **e){return atspi_accessible_get_attributes(r.get(),e);});
                if(attributes)g_hash_table_unref(attributes);
                atspi_accessible_clear_cache_single(r.get());
                auto s=owned(atspi_accessible_get_state_set(r.get()));
                if(state(s.get(),ATSPI_STATE_ACTIVE)&&state(s.get(),ATSPI_STATE_SHOWING))roots.append(r);
            }
        }
        diagnostics={{"target_pid",window["pid"]},{"registered_processes",applications},{"matched_apps",matchedApps},{"active_roots",roots.size()}};
        logEvent("atspi.root_selection",diagnostics,roots.size()==1?"debug":"warning");
        if(matchedApps==0){errorCode="a11y_app_not_registered";throw std::runtime_error("현재 앱이 접근성 서비스에 등록되어 있지 않습니다");}
        if(roots.isEmpty()){errorCode="a11y_window_not_exposed";throw std::runtime_error("현재 앱에서 활성 접근성 창을 찾지 못했습니다");}
        errorCode="a11y_window_ambiguous";require(roots.size()==1,QString("활성 접근성 창이 여러 개입니다 (%1개)").arg(roots.size()));root=roots[0];
        auto comp=owned(atspi_accessible_get_component_iface(root.get()));require(bool(comp),"활성 창의 접근성 좌표가 없습니다");auto r=bounds(comp.get());
        QRectF match;for(auto key:{"clientBox","box"}){auto b=rectFromJson(window[key]);if(std::abs(b.width()-r.width())<=3&&std::abs(b.height()-r.height())<=3){match=b;break;}}
        diagnostics["accessible_root_box"]=rectToJson(r);errorCode="a11y_geometry_mismatch";
        require(!match.isEmpty(),"접근성 좌표와 활성 창 배율이 일치하지 않습니다");offset=match.topLeft()-r.topLeft();
    }
    QJsonObject collect(const QJsonObject &window){
        prepare(window);errorCode="accessibility_query_failed";nodes.clear();transforms.clear();QVector<Target> targets,bars;QHash<QString,Target> containers,scrolls;QSet<QString> evidence;
        const QSet<QString> clicks={"push button","button","toggle button","check box","radio button","entry","password text","link","combo box","menu item","check menu item","radio menu item","page tab","spin button"};
        const QSet<QString> scrollRoles={"scroll pane","document web","document frame","document text","viewport"};
        QHash<QString,QVector<Ref<AtspiAccessible>>> branches;bool batched=false;
        auto collection=owned(atspi_accessible_get_collection_iface(root.get()));
        if(collection){
            auto required=owned(atspi_state_set_new(nullptr));
            for(auto value:{ATSPI_STATE_SHOWING,ATSPI_STATE_VISIBLE,ATSPI_STATE_ENABLED})atspi_state_set_add(required.get(),value);
            auto roles=g_array_new(FALSE,FALSE,sizeof(AtspiRole));
            for(auto role:{ATSPI_ROLE_PUSH_BUTTON,ATSPI_ROLE_TOGGLE_BUTTON,ATSPI_ROLE_CHECK_BOX,ATSPI_ROLE_RADIO_BUTTON,ATSPI_ROLE_ENTRY,ATSPI_ROLE_PASSWORD_TEXT,ATSPI_ROLE_LINK,ATSPI_ROLE_COMBO_BOX,ATSPI_ROLE_MENU_ITEM,ATSPI_ROLE_CHECK_MENU_ITEM,ATSPI_ROLE_RADIO_MENU_ITEM,ATSPI_ROLE_PAGE_TAB,ATSPI_ROLE_SPIN_BUTTON,ATSPI_ROLE_TEXT,ATSPI_ROLE_SCROLL_PANE,ATSPI_ROLE_DOCUMENT_WEB,ATSPI_ROLE_DOCUMENT_FRAME,ATSPI_ROLE_DOCUMENT_TEXT,ATSPI_ROLE_VIEWPORT,ATSPI_ROLE_SCROLL_BAR,ATSPI_ROLE_SECTION})g_array_append_val(roles,role);
            auto rule=owned(atspi_match_rule_new(required.get(),ATSPI_Collection_MATCH_ALL,nullptr,ATSPI_Collection_MATCH_ALL,roles,ATSPI_Collection_MATCH_ANY,nullptr,ATSPI_Collection_MATCH_ALL,FALSE));g_array_unref(roles);
            GError *error=nullptr;auto matches=atspi_collection_get_matches(collection.get(),rule.get(),ATSPI_Collection_SORT_ORDER_CANONICAL,1500,TRUE,&error);
            std::shared_ptr<GArray> result(matches,[](GArray *array){if(!array)return;for(guint i=0;i<array->len;++i){auto node=g_array_index(array,AtspiAccessible*,i);if(node)g_object_unref(node);}g_array_unref(array);});
            if(error){logEvent("atspi.collection_fallback",{{"error",QString::fromUtf8(error->message)}},"debug");g_error_free(error);}
            else if(matches){
                require(matches->len<1500,"접근성 후보 수 제한에 도달했습니다");
                QSet<QString> attached;const auto rootId=nodeId(root.get());
                for(guint i=0;i<matches->len;++i){check();auto raw=g_array_index(matches,AtspiAccessible*,i);if(!raw)continue;
                    auto current=owned(static_cast<AtspiAccessible*>(g_object_ref(raw)));int depth=0;
                    while(current&&nodeId(current.get())!=rootId){check();auto id=nodeId(current.get());if(attached.contains(id))break;
                        auto parent=owned(checked([&](GError **e){return atspi_accessible_get_parent(current.get(),e);}));require(bool(parent),"접근성 후보의 창을 확인하지 못했습니다");
                        branches[nodeId(parent.get())].append(current);attached.insert(id);current=parent;require(++depth<=40,"접근성 후보 부모 조회 제한");
                    }
                }
                batched=true;logEvent("atspi.collection",{{"matches",int(matches->len)},{"ancestors",attached.size()},{"elapsed_ms",timer.elapsed()}},"debug");
            }
        }
        struct Pending {Ref<AtspiAccessible> node;QStringList ancestors,scrollAncestors;int depth;QRectF clip;QTransform transform;};
        QVector<Pending> pending{{root,{},{},0,rectFromJson(window["clientBox"]),QTransform::fromTranslate(offset.x(),offset.y())}};
        while(!pending.isEmpty()){
            check();auto item=pending.takeLast();++visited;auto node=item.node;auto states=owned(atspi_accessible_get_state_set(node.get()));
            if(state(states.get(),ATSPI_STATE_DEFUNCT))continue;
            QString role=roleName(node.get()),id=nodeId(node.get());
            // Static text cannot be selected by a click hint. Avoid a geometry
            // round trip for every text run on long documents.
            if(role=="static"||(role=="text"&&!state(states.get(),ATSPI_STATE_EDITABLE)&&childCount(node.get())==0))continue;
            auto comp=owned(atspi_accessible_get_component_iface(node.get()));bool visible=isVisible(states.get());
            if(comp&&!visible){logEvent("atspi.subtree_pruned",{{"reason","not_visible"},{"depth",item.depth},{"root",item.depth==0}},"debug");continue;}
            auto clip=item.clip;auto scrollChain=item.scrollAncestors;
            auto transform=item.transform;
            if(comp){auto native=bounds(comp.get());
                if(role=="document web"&&item.depth>0&&!native.isEmpty()&&!item.clip.isEmpty()){
                    // Chromium's UI uses logical coordinates while renderer
                    // documents may expose device pixels. Anchor the document
                    // to its native content viewport after verifying uniform scale.
                    auto adjusted=documentToViewport(native,item.clip,transform);
                    if(adjusted!=transform){transform=adjusted;
                        logEvent("atspi.document_coordinates",{{"source_box",rectToJson(native)},{"viewport",rectToJson(item.clip)},{"scale",transform.m11()}},"debug");
                    }
                }
                transforms.insert(id,transform);auto raw=transform.mapRect(native);clip=clipToViewport(raw,item.clip);
                // An empty ancestor intersection prunes the entire subtree. Never
                // fall back to the larger parent clip when a viewport is offscreen.
                if(clip.isEmpty()){logEvent("atspi.subtree_pruned",{{"reason","outside_viewport"},{"depth",item.depth}},"debug");continue;}
                if(visible&&state(states.get(),ATSPI_STATE_ENABLED)&&clip.width()>=3&&clip.height()>=3){
                    Target t;t.id=id;t.role=role;t.box=clip;t.ancestors=item.ancestors;
                    const bool clickable=clicks.contains(role)||(role=="text"&&state(states.get(),ATSPI_STATE_EDITABLE));
                    bool scrollAction=false;
                    if(scrollRoles.contains(role)||role=="section"){
                        auto action=owned(atspi_accessible_get_action_iface(node.get()));
                        if(action){auto count=checked([&](GError **e){return atspi_action_get_n_actions(action.get(),e);});
                            const bool chromium=window["app"].toString().contains("chrome",Qt::CaseInsensitive)||window["app"].toString().contains("chromium",Qt::CaseInsensitive);
                            // Chromium's two base actions are doDefault and
                            // showContextMenu; scroll actions follow those.
                            int first=chromium&&count<=2?-1:std::min(count,16)-1;
                            for(int i=first;i>=0&&!scrollAction;--i){auto name=checked([&](GError **e){return atspi_action_get_action_name(action.get(),i,e);});
                                auto value=QString::fromUtf8(name);g_free(name);scrollAction=value=="scrollUp"||value=="scrollDown"||value=="scrollForward"||value=="scrollBackward";}
                        }
                    }
                    const bool container=scrollRoles.contains(role)||scrollAction||QStringList{"filler","panel","layered pane"}.contains(role);
                    if(clickable||container||role=="scroll bar"){t.name=nodeName(node.get());nodes.insert(id,node);}
                    if(clickable)targets.append(t);
                    if(container){auto s=t;s.kind="scroll";containers.insert(id,s);}
                    if(scrollRoles.contains(role)||scrollAction){t.kind="scroll";scrolls.insert(id,t);scrollChain.append(id);if(scrollAction)evidence.insert(id);}
                    if(role=="scroll bar"){bars.append(t);if(!item.scrollAncestors.isEmpty())evidence.insert(item.scrollAncestors.last());}
                }
            }
            int count=batched?branches.value(id).size():childCount(node.get());require(count<=1500&&(item.depth<40||!count),"접근성 트리 크기 제한");
            for(int i=count-1;i>=0;--i){auto c=batched?branches.value(id)[i]:child(node.get(),i);if(c){auto ancestors=item.ancestors;ancestors.append(id);pending.append({c,ancestors,scrollChain,item.depth+1,clip,transform});}}
        }
        for(auto it=scrolls.cbegin();it!=scrolls.cend();++it)if(evidence.contains(it.key())||it->role=="scroll pane")targets.append(it.value());
        for(auto &bar:bars){bool vertical=bar.box.height()>bar.box.width();
            for(auto it=bar.ancestors.crbegin();it!=bar.ancestors.crend();++it){if(!containers.contains(*it))continue;auto p=containers[*it];
                double pa=p.box.width()*p.box.height(),ba=bar.box.width()*bar.box.height();
                if(pa>ba*4&&(vertical?p.box.width()>bar.box.width()*3:p.box.height()>bar.box.height()*3)){
                    bool exists=std::any_of(targets.cbegin(),targets.cend(),[&](auto &t){return t.id==p.id&&t.kind=="scroll";});if(!exists)targets.append(p);break;
                }
            }
        }
        check();QJsonArray result;for(auto &t:targets)result.append(t.json());return {{"targets",result},{"visited",visited},{"query_ms",timer.elapsed()}};
    }
    QJsonObject validate(const QJsonObject &window,const Target &wanted){
        require(nodes.contains(wanted.id)&&bool(root),"대상 캐시가 없습니다. 힌트를 다시 여세요");
        auto node=nodes[wanted.id];auto current=node;auto clip=rectFromJson(window["clientBox"]);QRectF raw;int depth=0;
        while(current){check();atspi_accessible_clear_cache_single(current.get());auto s=owned(atspi_accessible_get_state_set(current.get()));
            auto component=owned(atspi_accessible_get_component_iface(current.get()));
            if(component){require(isVisible(s.get()),"대상이 표시되지 않습니다");auto r=transforms.value(nodeId(current.get()),QTransform::fromTranslate(offset.x(),offset.y())).mapRect(bounds(component.get()));if(depth==0)raw=r;clip=clipToViewport(r,clip);require(!clip.isEmpty(),"대상이 viewport 밖에 있습니다");}
            if(depth==0)require(state(s.get(),ATSPI_STATE_ENABLED)&&nodeName(current.get())==wanted.name&&roleName(current.get())==wanted.role,"대상이 변경되었습니다");
            if(nodeId(current.get())==nodeId(root.get()))break;
            current=owned(checked([&](GError **e){return atspi_accessible_get_parent(current.get(),e);}));require(++depth<=40,"대상 부모 조회 제한");
        }
        require(bool(current),"대상의 창이 변경되었습니다");auto clipped=raw.intersected(clip);
        require(std::abs(clipped.x()-wanted.box.x())<=2&&std::abs(clipped.y()-wanted.box.y())<=2&&std::abs(clipped.width()-wanted.box.width())<=2&&std::abs(clipped.height()-wanted.box.height())<=2,"대상이 이동했습니다");
        return {{"valid",true},{"query_ms",timer.elapsed()}};
    }
};
Accessibility::Accessibility():d(std::make_unique<Private>()){
    require(atspi_init()==0,"AT-SPI 초기화 실패");atspi_set_timeout(120,180);d->desktop=owned(atspi_get_desktop(0));require(bool(d->desktop),"AT-SPI 데스크톱이 없습니다");
}
Accessibility::~Accessibility()=default;
QJsonObject Accessibility::request(const QJsonObject &request){
    try{d->timer.start();d->visited=0;d->diagnostics={};d->errorCode=request.contains("wanted")?"target_validation_failed":"accessibility_query_failed";d->budget=request["budget_ms"].toInt(1000);auto w=request["window"].toObject();
        require(!rectFromJson(w["clientBox"]).isEmpty(),"활성 창 영역이 없습니다");
        if(request.contains("wanted"))return d->validate(w,Target::fromJson(request["wanted"].toObject()));return d->collect(w);
    }catch(const std::exception &e){return {{"error",QString::fromUtf8(e.what())},{"error_code",d->errorCode},{"diagnostics",d->diagnostics},{"query_ms",d->timer.elapsed()},{"visited",d->visited}};}
}
