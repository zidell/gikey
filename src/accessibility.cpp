// SPDX-License-Identifier: GPL-3.0-only
#include "accessibility.h"
#include "logging.h"
#include "platform/coordinates.h"
#include "platform/terminal_targets.h"
#include "platform/terminal_capture.h"
#include "platform/decoration_targets.h"
#include "platform/web_navigation.h"
#include "platform/web_hints.h"
#include "platform/web_focus.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

#include <QHash>
#include <QSet>
#include <QTransform>
#include <QScopeGuard>
#include <algorithm>
// Qt's 'signals' macro conflicts with GLib's GDBusSignalInfo declarations.
#undef signals
#include <atspi/atspi.h>
#include "platform/atspi_batch.h"
extern "C" int gtools_atspi_runtime_revision(void);




template<typename T> using Ref=std::shared_ptr<T>;
template<typename T> Ref<T> owned(T *p){return Ref<T>(p,[](T *v){if(v)g_object_unref(v);});}
template<typename F> auto checked(F f){GError *error=nullptr;auto value=f(&error);if(error){QString s=QString::fromUtf8(error->message);g_error_free(error);throw std::runtime_error(s.toStdString());}return value;}
static QRectF bounds(AtspiComponent *c,AtspiCoordType coordinates=ATSPI_COORD_TYPE_SCREEN){
    auto r=checked([&](GError **e){return atspi_component_get_extents(c,coordinates,e);});
    require(r,"접근성 좌표 조회 실패");QRectF b(r->x,r->y,r->width,r->height);g_free(r);return b;
}
static QString nodeName(AtspiAccessible *node){auto p=checked([&](GError **e){return atspi_accessible_get_name(node,e);});auto s=QString::fromUtf8(p);g_free(p);return s;}
static QString roleName(AtspiAccessible *node){auto p=checked([&](GError **e){return atspi_accessible_get_role_name(node,e);});auto s=QString::fromUtf8(p).toLower();g_free(p);return s;}
static QString nodeId(AtspiAccessible *node){auto obj=ATSPI_OBJECT(node);return QString::fromUtf8(obj->app?obj->app->bus_name:"")+":"+QString::fromUtf8(obj->path);}
static bool state(AtspiStateSet *s,AtspiStateType t){return s&&atspi_state_set_contains(s,t);}
static int childCount(AtspiAccessible *n){return checked([&](GError **e){return atspi_accessible_get_child_count(n,e);});}
static Ref<AtspiAccessible> child(AtspiAccessible *n,int i){return owned(checked([&](GError **e){return atspi_accessible_get_child_at_index(n,i,e);}));}
static bool isEnabled(AtspiStateSet *s){return state(s,ATSPI_STATE_ENABLED)||state(s,ATSPI_STATE_SENSITIVE);}
static bool isVisible(AtspiStateSet *s){return state(s,ATSPI_STATE_SHOWING)&&state(s,ATSPI_STATE_VISIBLE)&&!state(s,ATSPI_STATE_DEFUNCT);}
struct Accessibility::Private {
    TerminalPaneSnapshot terminalPanes;
    Ref<AtspiAccessible> desktop,root,webDocument,preparedRoot;
    QRectF webViewport;
    QTransform webTransform;
    QHash<QString,Ref<AtspiAccessible>> nodes;
    QHash<QString,QTransform> transforms;
    QHash<QString,AtspiCoordType> nodeCoordinates;
    QHash<QString,QString> customActions;
    QSet<QString> layoutNodes,bridgeNodes;
    QHash<QString,Ref<AtspiAccessible>> targetDocuments;
    QHash<QString,Ref<AtspiAccessible>> parentCache;
    Ref<AtspiAccessible> cachedParent(AtspiAccessible *node){
        auto id=nodeId(node);auto it=parentCache.constFind(id);if(it!=parentCache.cend())return it.value();
        auto parent=owned(checked([&](GError **e){return atspi_accessible_get_parent(node,e);}));
        if(parentCache.size()<5000)parentCache.insert(id,parent);return parent;
    }
    bool webHit(AtspiAccessible *document,const QTransform &transform,const Target &target){
        auto component=owned(atspi_accessible_get_component_iface(document));if(!component)return false;
        // Keep the center as the actual click point. A corner-only match must
        // not authorize clicking an occluder at the center.
        auto point=transform.inverted().map(target.box.center());
        auto hit=owned(checked([&](GError **e){return atspi_component_get_accessible_at_point(component.get(),qRound(point.x()),qRound(point.y()),nodeCoordinates.value(nodeId(document),coordinates),e);}));
        return webHintHit(nodes.value(target.id),hit,owned(static_cast<AtspiAccessible*>(g_object_ref(document))),
            [](const auto &node){return bool(node);},
            [](const auto &a,const auto &b){return nodeId(a.get())==nodeId(b.get());},
            [this](const auto &node){return cachedParent(node.get());},
            [this]{check();});
    }
    struct NodeActions {QString primary;bool scroll=false;};
    QHash<QString,NodeActions> actionCache;
    NodeActions actions(AtspiAccessible *node){
        auto id=nodeId(node);auto it=actionCache.constFind(id);if(it!=actionCache.cend())return it.value();
        NodeActions result;auto action=owned(atspi_accessible_get_action_iface(node));
        if(action){auto count=checked([&](GError **e){return atspi_action_get_n_actions(action.get(),e);});
            if(count){auto value=checked([&](GError **e){return atspi_action_get_action_name(action.get(),0,e);});auto name=QString::fromUtf8(value);g_free(value);if(webClickAction(name))result.primary=name;}
            for(int i=2;i<std::min(count,16);++i){auto value=checked([&](GError **e){return atspi_action_get_action_name(action.get(),i,e);});auto name=QString::fromUtf8(value);g_free(value);if(name.startsWith("scroll"))result.scroll=true;}
        }
        actionCache.insert(id,result);return result;
    }
    QString primaryClick(AtspiAccessible *node){return actions(node).primary;}
    bool scrollAction(AtspiAccessible *node){return actions(node).scroll;}
    QHash<QString,Ref<AtspiStateSet>> stateCache;
    QHash<QString,QRectF> boundsCache;
    QHash<QString,QString> nameCache;
    void batchMetadata(GArray *matches,bool pageOnly){
        QHash<QString,AtspiAccessible*> known;known.insert(nodeId(root.get()),root.get());
        for(guint i=0;i<matches->len;++i)if(auto n=g_array_index(matches,AtspiAccessible*,i))known.insert(nodeId(n),n);
        auto rootBus=QString::fromUtf8(ATSPI_OBJECT(root.get())->app->bus_name);
        for(guint first=0;first<matches->len;first+=24){
            AtspiBatch roles;
            for(guint i=first;i<std::min(first+24,matches->len);++i){auto n=g_array_index(matches,AtspiAccessible*,i);if(!n)continue;
                auto object=ATSPI_OBJECT(n);if(!object->app||QString::fromUtf8(object->app->bus_name)!=rootBus)continue;auto id=nodeId(n);
                roles.add(n,"org.a11y.atspi.Accessible","GetRole",{},[&,id](auto &it){if(dbus_message_iter_get_arg_type(&it)!=DBUS_TYPE_UINT32)return;dbus_uint32_t role;dbus_message_iter_get_basic(&it,&role);auto text=atspi_role_get_name(AtspiRole(role));roleCache.insert(id,QString::fromUtf8(text).toLower());g_free(text);});
            }
            roles.finish([this]{check();});
            AtspiBatch batch;QHash<QString,int> counts;QHash<QString,QString> primary;
            for(guint i=first;i<std::min(first+24,matches->len);++i){auto n=g_array_index(matches,AtspiAccessible*,i);if(!n)continue;
                auto object=ATSPI_OBJECT(n);if(!object->app||QString::fromUtf8(object->app->bus_name)!=rootBus)continue;auto id=nodeId(n);

                if(roleCache.value(id)!="image")
                batch.add(n,"org.a11y.atspi.Accessible","GetState",{},[&,id](auto &it){if(dbus_message_iter_get_arg_type(&it)!=DBUS_TYPE_ARRAY)return;DBusMessageIter a;dbus_message_iter_recurse(&it,&a);auto states=owned(atspi_state_set_new(nullptr));
                    for(int word=0;word<2&&dbus_message_iter_get_arg_type(&a)==DBUS_TYPE_UINT32;++word){dbus_uint32_t bits;dbus_message_iter_get_basic(&a,&bits);for(int b=0;b<32;++b)if(word*32+b<ATSPI_STATE_LAST_DEFINED&&(bits&(1u<<b)))atspi_state_set_add(states.get(),AtspiStateType(word*32+b));dbus_message_iter_next(&a);}stateCache.insert(id,states);});

                AccessibilityCapabilities native;native.enabled=native.visible=true;
                const bool nativeControl=pageOnly&&webHintCandidate(roleCache.value(id),native);
                if(nativeControl)actionCache.insert(id,{});
                else {
                batch.add(n,"org.freedesktop.DBus.Properties","Get",[](auto m){const char *iface="org.a11y.atspi.Action",*name="NActions";dbus_message_append_args(m,DBUS_TYPE_STRING,&iface,DBUS_TYPE_STRING,&name,DBUS_TYPE_INVALID);},[&,id](auto &it){if(dbus_message_iter_get_arg_type(&it)!=DBUS_TYPE_VARIANT)return;DBusMessageIter v;dbus_message_iter_recurse(&it,&v);if(dbus_message_iter_get_arg_type(&v)!=DBUS_TYPE_INT32)return;int count;dbus_message_iter_get_basic(&v,&count);counts.insert(id,count);});
                batch.add(n,"org.a11y.atspi.Action","GetName",[](auto m){dbus_int32_t index=0;dbus_message_append_args(m,DBUS_TYPE_INT32,&index,DBUS_TYPE_INVALID);},[&,id](auto &it){if(dbus_message_iter_get_arg_type(&it)!=DBUS_TYPE_STRING)return;const char *name;dbus_message_iter_get_basic(&it,&name);primary.insert(id,QString::fromUtf8(name));});
                }

            }
            batch.finish([this]{check();});
            for(auto it=counts.cbegin();it!=counts.cend();++it)if(it.value()>=0&&it.value()<=2&&(it.value()==0||primary.contains(it.key()))){auto name=primary.value(it.key());actionCache.insert(it.key(),{webClickAction(name)?name:QString(),false});}
            // Classify before requesting rectangles. Passive layout ancestors
            // preserve their children's viewport and never become click hints.
            // Keep live state/parent/action reads: hidden and scrollable wrappers
            // must still be distinguished from transparent layout containers.
            AtspiBatch geometryBatch;
            for(guint i=first;i<std::min(first+24,matches->len);++i){auto n=g_array_index(matches,AtspiAccessible*,i);if(!n)continue;
                auto object=ATSPI_OBJECT(n);if(!object->app||QString::fromUtf8(object->app->bus_name)!=rootBus)continue;auto id=nodeId(n);
                if(pageOnly&&inertImage(n))continue;
                if(roleCache.value(id)=="image"){
                geometryBatch.add(n,"org.a11y.atspi.Accessible","GetState",{},[&,id](auto &it){if(dbus_message_iter_get_arg_type(&it)!=DBUS_TYPE_ARRAY)return;DBusMessageIter a;dbus_message_iter_recurse(&it,&a);auto states=owned(atspi_state_set_new(nullptr));
                    for(int word=0;word<2&&dbus_message_iter_get_arg_type(&a)==DBUS_TYPE_UINT32;++word){dbus_uint32_t bits;dbus_message_iter_get_basic(&a,&bits);for(int b=0;b<32;++b)if(word*32+b<ATSPI_STATE_LAST_DEFINED&&(bits&(1u<<b)))atspi_state_set_add(states.get(),AtspiStateType(word*32+b));dbus_message_iter_next(&a);}stateCache.insert(id,states);});
                }
                if(pageOnly&&passiveLayout(n)&&parentCache.contains(id))continue;
                geometryBatch.add(n,"org.freedesktop.DBus.Properties","GetAll",[](auto m){const char *iface="org.a11y.atspi.Accessible";dbus_message_append_args(m,DBUS_TYPE_STRING,&iface,DBUS_TYPE_INVALID);},[&,id](auto &it){if(dbus_message_iter_get_arg_type(&it)!=DBUS_TYPE_ARRAY)return;DBusMessageIter a;dbus_message_iter_recurse(&it,&a);
                    for(int j=0;j<32&&dbus_message_iter_get_arg_type(&a)==DBUS_TYPE_DICT_ENTRY;++j){DBusMessageIter entry;dbus_message_iter_recurse(&a,&entry);if(dbus_message_iter_get_arg_type(&entry)!=DBUS_TYPE_STRING)break;const char *key;dbus_message_iter_get_basic(&entry,&key);dbus_message_iter_next(&entry);if(dbus_message_iter_get_arg_type(&entry)!=DBUS_TYPE_VARIANT)break;DBusMessageIter v;dbus_message_iter_recurse(&entry,&v);
                        if(!strcmp(key,"Name")&&dbus_message_iter_get_arg_type(&v)==DBUS_TYPE_STRING){const char *name;dbus_message_iter_get_basic(&v,&name);nameCache.insert(id,QString::fromUtf8(name));}
                        if(!strcmp(key,"Parent")&&dbus_message_iter_get_arg_type(&v)==DBUS_TYPE_STRUCT){DBusMessageIter ref;dbus_message_iter_recurse(&v,&ref);if(dbus_message_iter_get_arg_type(&ref)==DBUS_TYPE_STRING){const char *bus,*path;dbus_message_iter_get_basic(&ref,&bus);dbus_message_iter_next(&ref);if(dbus_message_iter_get_arg_type(&ref)==DBUS_TYPE_OBJECT_PATH){dbus_message_iter_get_basic(&ref,&path);auto parent=known.value(QString::fromUtf8(bus)+":"+QString::fromUtf8(path));if(parent)parentCache.insert(id,owned(static_cast<AtspiAccessible*>(g_object_ref(parent))));}}}
                        dbus_message_iter_next(&a);
                    }
                });
                if(pageOnly&&passiveLayout(n))continue;
                geometryBatch.add(n,"org.a11y.atspi.Component","GetExtents",[&](auto m){dbus_uint32_t type=coordinates;dbus_message_append_args(m,DBUS_TYPE_UINT32,&type,DBUS_TYPE_INVALID);},[&,id](auto &it){if(dbus_message_iter_get_arg_type(&it)!=DBUS_TYPE_STRUCT)return;DBusMessageIter a;dbus_message_iter_recurse(&it,&a);int v[4];for(int j=0;j<4;++j){if(dbus_message_iter_get_arg_type(&a)!=DBUS_TYPE_INT32)return;dbus_message_iter_get_basic(&a,&v[j]);dbus_message_iter_next(&a);}boundsCache.insert(id,{double(v[0]),double(v[1]),double(v[2]),double(v[3])});});
            }
            geometryBatch.finish([this]{check();});
        }
    }
    bool inertImage(AtspiAccessible *node){
        auto id=nodeId(node);auto action=actionCache.constFind(id);
        return roleCache.value(id)=="image"&&action!=actionCache.cend()
            &&action->primary.isEmpty()&&!action->scroll;
    }
    bool passiveLayout(AtspiAccessible *node){
        auto id=nodeId(node);auto action=actionCache.constFind(id);auto states=stateCache.value(id);
        return webLayoutRole(roleCache.value(id))&&action!=actionCache.cend()
            &&action->primary.isEmpty()&&!action->scroll&&states
            &&!state(states.get(),ATSPI_STATE_EDITABLE)&&!isItemRole(roleCache.value(id));
    }
    QHash<QString,QString> roleCache;
    QString cachedRole(AtspiAccessible *node){auto id=nodeId(node);auto it=roleCache.constFind(id);if(it!=roleCache.cend())return it.value();auto role=roleName(node);roleCache.insert(id,role);return role;}
    QPointF offset;
    AtspiCoordType coordinates=ATSPI_COORD_TYPE_SCREEN;
    QRectF nodeBounds(AtspiComponent *component){return bounds(component,coordinates);}
    QElapsedTimer timer;
    int budget=1000,visited=0,pruned=0;
    qint64 metadataNs=0,geometryNs=0,actionNs=0;
    QJsonObject profile(){QJsonObject roles;for(auto &role:roleCache)roles[role]=roles[role].toInt()+1;return {{"visited",visited},{"roles",roles},{"metadata_ms",metadataNs/1000000},{"geometry_ms",geometryNs/1000000},{"actions_ms",actionNs/1000000},{"elapsed_ms",timer.elapsed()}};}
    QJsonObject preparedWindow;
    AtspiCoordType preparedCoordinates=ATSPI_COORD_TYPE_SCREEN;
    QJsonObject diagnostics;QString errorCode="accessibility_query_failed";
    void check(){if(timer.elapsed()>=budget){errorCode="accessibility_query_timeout";throw std::runtime_error("접근성 조회 시간 제한에 도달했습니다");}if(visited>=5000){errorCode="accessibility_tree_limit";throw std::runtime_error("접근성 트리 조회 제한에 도달했습니다");}}
    void prepare(const QJsonObject &window){
        // GTK4 on Wayland cannot supply global widget origins. Window-relative
        // coordinates retain each tab/button's actual position within the client.
        coordinates=window["app"].toString().contains("ghostty",Qt::CaseInsensitive)?ATSPI_COORD_TYPE_WINDOW:ATSPI_COORD_TYPE_SCREEN;
        // A compositor window ID is stable across focus/scroll checks. Reuse
        // the already identified root only after re-reading its live metadata.
        // This avoids a desktop/application sweep for every held-scroll frame.
        if(preparedRoot&&!window["menu"].toBool()&&!preparedWindow["menu"].toBool()
           &&!window["id"].toString().isEmpty()&&preparedWindow["id"]==window["id"]&&preparedWindow["pid"]==window["pid"]){
            coordinates=preparedCoordinates;
            try{atspi_accessible_clear_cache_single(preparedRoot.get());auto s=owned(atspi_accessible_get_state_set(preparedRoot.get()));
                if(!state(s.get(),ATSPI_STATE_DEFUNCT)&&state(s.get(),ATSPI_STATE_SHOWING)){
                    // A tab change does not replace the Chrome frame. Keep the
                    // verified KWin ID -> AT-SPI object binding across title changes.
                    const bool boundFrame=preparedWindow["app"]==window["app"]&&
                        chromiumWebIdentity(window["app"].toString())&&cachedRole(preparedRoot.get())=="frame";
                    const auto caption=window["title"].toString();
                    const auto name=boundFrame?QString():nodeName(preparedRoot.get());
                    if(boundFrame||(!caption.isEmpty()&&(name==caption||chromiumAppAccessibleTitle(name,window)))){
                        auto c=owned(atspi_accessible_get_component_iface(preparedRoot.get()));if(c){offset=accessibleWindowOffset(nodeBounds(c.get()),window);root=preparedRoot;preparedWindow=window;return;}
                    }
                }
            }catch(const std::exception &){check();}
        }
        QVector<Ref<AtspiAccessible>> roots,windowCandidates;QVector<AccessibleWindowEvidence> windowEvidence;int matchedApps=0;QJsonArray applications;
        atspi_accessible_clear_cache_single(desktop.get());
        for(int i=0,n=childCount(desktop.get());i<n;++i){check();auto app=child(desktop.get(),i);if(!app)continue;
            GError *pidError=nullptr;auto pid=atspi_accessible_get_process_id(app.get(),&pidError);
            if(pidError){logEvent("atspi.application_skipped",{{"stage","process_id"},{"error",QString::fromUtf8(pidError->message)}},"debug");g_error_free(pidError);continue;}
            applications.append(QJsonObject{{"pid",int(pid)}});
            if(int(pid)!=window["pid"].toInt())continue;
            ++matchedApps;
            atspi_accessible_clear_cache_single(app.get());
            if(window["menu"].toBool()){
                QVector<Ref<AtspiAccessible>> pending;
                for(int j=0,n=childCount(app.get());j<std::min(n,100);++j)if(auto r=child(app.get(),j))pending.append(r);
                int scanned=0;
                while(!pending.isEmpty()){
                    check();require(++scanned<=500,"메뉴 조회 제한에 도달했습니다");auto r=pending.takeLast();
                    auto states=owned(atspi_accessible_get_state_set(r.get()));if(!isVisible(states.get()))continue;
                    auto role=cachedRole(r.get());
                    if(role=="popup menu"){
                        auto comp=owned(atspi_accessible_get_component_iface(r.get()));
                        if(comp){auto b=nodeBounds(comp.get()),native=rectFromJson(window["clientBox"]);
                            logEvent("atspi.menu_geometry",{{"box",rectToJson(b)},{"native",rectToJson(native)}},"debug");
                            if(std::abs(b.width()-native.width())<=3&&std::abs(b.height()-native.height())<=3)roots.append(r);
                        }
                    }
                    if(isItemRole(role)||QStringList{"list","tree","table","text","static","document web"}.contains(role))continue;
                    for(int j=0,n=childCount(r.get());j<std::min(n,100);++j)if(auto c=child(r.get(),j))pending.append(c);
                }
                logEvent("atspi.menu_scan",{{"visited",scanned},{"matched",roots.size()}},"debug");
                continue;
            }
            for(int j=0,nc=childCount(app.get());j<std::min(nc,100);++j){check();auto r=child(app.get(),j);if(!r)continue;
                // Chromium lazily exports its renderer tree when an assistive
                // client queries extended attributes (AtkGetAttributes).
                auto attributes=checked([&](GError **e){return atspi_accessible_get_attributes(r.get(),e);});
                if(attributes)g_hash_table_unref(attributes);
                atspi_accessible_clear_cache_single(r.get());
                auto s=owned(atspi_accessible_get_state_set(r.get()));
                if(state(s.get(),ATSPI_STATE_DEFUNCT)||!state(s.get(),ATSPI_STATE_SHOWING))continue;
                auto comp=owned(atspi_accessible_get_component_iface(r.get()));if(!comp)continue;
                auto rootBox=nodeBounds(comp.get());
                // Native Wayland toolkits cannot know their desktop origin.
                // AT-SPI marks SCREEN coordinates unavailable with INT_MIN;
                // use WINDOW coordinates and the compositor's measured origin.
                if(coordinates==ATSPI_COORD_TYPE_SCREEN&&(rootBox.x()<=-1e9||rootBox.y()<=-1e9)){
                    coordinates=ATSPI_COORD_TYPE_WINDOW;rootBox=nodeBounds(comp.get());
                }
                const bool frame=chromiumWebIdentity(window["app"].toString())&&cachedRole(r.get())=="frame";
                windowCandidates.append(r);windowEvidence.append({nodeName(r.get()),rootBox,true,state(s.get(),ATSPI_STATE_ACTIVE),frame});
            }
        }
        if(!window["menu"].toBool()){
            int selected=accessibleWindowIndex(windowEvidence,window);
            if(selected>=0){roots.append(windowCandidates[selected]);
                if(!windowEvidence[selected].active)logEvent("atspi.window_identity_fallback",{{"candidates",windowCandidates.size()},{"matched",1}},"debug");
            }else if(selected==-2){errorCode="a11y_window_ambiguous";throw std::runtime_error("활성 접근성 창을 구분하지 못했습니다. 같은 제목과 크기의 창을 확인하세요");}
        }
        diagnostics={{"target_pid",window["pid"]},{"registered_processes",applications},{"matched_apps",matchedApps},{"active_roots",roots.size()}};
        logEvent("atspi.root_selection",diagnostics,roots.size()==1?"debug":"warning");
        if(matchedApps==0){errorCode="a11y_app_not_registered";throw std::runtime_error("현재 앱이 접근성 서비스에 등록되어 있지 않습니다");}
        if(roots.isEmpty()){errorCode="a11y_window_not_exposed";throw std::runtime_error("현재 앱에서 활성 접근성 창을 찾지 못했습니다");}
        errorCode="a11y_window_ambiguous";require(roots.size()==1,QString("활성 접근성 창이 여러 개입니다 (%1개)").arg(roots.size()));root=roots[0];
        auto comp=owned(atspi_accessible_get_component_iface(root.get()));require(bool(comp),"활성 창의 접근성 좌표가 없습니다");auto r=nodeBounds(comp.get());
        diagnostics["accessible_root_box"]=rectToJson(r);errorCode="a11y_geometry_mismatch";
        // GTK may expose the full Wayland surface including CSD shadows.
        // Match KWin's measured buffer rectangle instead of inferring margins
        // from the accessibility tree or stretching the root to client size.
        offset=accessibleWindowOffset(r,window);
        diagnostics["coordinate_offset"]=QJsonArray{offset.x(),offset.y()};preparedWindow=window;preparedRoot=root;preparedCoordinates=coordinates;

    }
    struct DocumentViewport {QRectF box;QTransform transform;AtspiCoordType type=ATSPI_COORD_TYPE_SCREEN;};
    QVector<Ref<AtspiAccessible>> documentChain(AtspiAccessible *document){
        QVector<Ref<AtspiAccessible>> chain;auto current=owned(static_cast<AtspiAccessible*>(g_object_ref(document)));
        for(int depth=0;current&&depth<=accessibilityMaxDepth;++depth){
            check();chain.prepend(current);if(nodeId(current.get())==nodeId(root.get()))return chain;
            current=cachedParent(current.get());
        }
        throw std::runtime_error("웹 문서의 활성 창을 확인하지 못했습니다");
    }
    QString documentUrl(AtspiAccessible *document){
        auto doc=owned(atspi_accessible_get_document_iface(document));if(!doc)return {};
        for(auto key:{"DocURL","URI"}){
            auto value=checked([&](GError **e){return atspi_document_get_document_attribute_value(doc.get(),key,e);});auto url=QString::fromUtf8(value);g_free(value);if(!url.isEmpty())return url;
        }
        return {};
    }
    DocumentViewport documentViewport(const QVector<Ref<AtspiAccessible>> &chain,AtspiAccessible *document,const QJsonObject &window){
        auto clip=rectFromJson(window["clientBox"]);auto transform=QTransform::fromTranslate(offset.x(),offset.y());
        const auto rootBus=QString::fromUtf8(ATSPI_OBJECT(root.get())->app->bus_name);
        for(auto &item:chain){
            check();auto role=cachedRole(item.get());auto obj=ATSPI_OBJECT(item.get());
            const bool remote=obj->app&&QString::fromUtf8(obj->app->bus_name)!=rootBus;
            if(remote&&(role=="filler"||role=="embedded"))continue;
            auto comp=owned(atspi_accessible_get_component_iface(item.get()));if(!comp)continue;
            auto type=remote?ATSPI_COORD_TYPE_WINDOW:coordinates;auto raw=bounds(comp.get(),type);
            if(remote&&role=="scroll pane"){transform=embeddedViewportToHost(raw,clip);raw.moveTopLeft({0,0});}
            if(nodeId(item.get())==nodeId(document)){
                if(!remote)transform=documentToViewport(raw,clip,transform);
                return {clipToViewport(transform.mapRect(raw),clip),transform,type};
            }
            if(!raw.isEmpty())clip=clipToViewport(transform.mapRect(raw),clip);
        }
        throw std::runtime_error("웹 문서 viewport를 확인하지 못했습니다");
    }
    // Manual hints do not intercept body shortcuts and do not need a safe
    // scroll point. Discover the single visible top-level document directly.
    bool hintDocument(const QJsonObject &window){
        if(!supportedWebBrowser(window)||window["menu"].toBool()||window["popup"].toBool())return false;
        prepare(window);auto saved=budget;budget=std::min(budget,int(timer.elapsed())+150);
        auto restore=qScopeGuard([&]{budget=saved;});
        auto collection=owned(atspi_accessible_get_collection_iface(root.get()));if(!collection)return false;
        auto required=owned(atspi_state_set_new(nullptr));atspi_state_set_add(required.get(),ATSPI_STATE_VISIBLE);
        auto roles=g_array_new(FALSE,FALSE,sizeof(AtspiRole));AtspiRole role=ATSPI_ROLE_DOCUMENT_WEB;g_array_append_val(roles,role);
        auto rule=owned(atspi_match_rule_new(required.get(),ATSPI_Collection_MATCH_ALL,nullptr,ATSPI_Collection_MATCH_ALL,roles,ATSPI_Collection_MATCH_ANY,nullptr,ATSPI_Collection_MATCH_ALL,FALSE));g_array_unref(roles);
        auto matches=checked([&](GError **e){return atspi_collection_get_matches(collection.get(),rule.get(),ATSPI_Collection_SORT_ORDER_CANONICAL,33,TRUE,e);});
        std::shared_ptr<GArray> result(matches,[](GArray *a){if(a){for(guint i=0;i<a->len;++i)if(auto n=g_array_index(a,AtspiAccessible*,i))g_object_unref(n);g_array_unref(a);}});
        if(!matches||matches->len>=33)return false;
        Ref<AtspiAccessible> selected;DocumentViewport view;
        for(guint i=0;i<matches->len;++i){check();auto node=g_array_index(matches,AtspiAccessible*,i);if(!node)continue;
            auto chain=documentChain(node);bool nested=false;
            for(auto &ancestor:chain)if(nodeId(ancestor.get())!=nodeId(node)&&cachedRole(ancestor.get())=="document web"){nested=true;break;}
            if(nested)continue;
            auto states=owned(atspi_accessible_get_state_set(node));
            if(!state(states.get(),ATSPI_STATE_VISIBLE)||state(states.get(),ATSPI_STATE_DEFUNCT)||!webPageUrl(documentUrl(node)))continue;
            auto candidate=documentViewport(chain,node,window);if(candidate.box.isEmpty())continue;
            if(selected)return false;selected=owned(static_cast<AtspiAccessible*>(g_object_ref(node)));view=candidate;
        }
        if(!selected)return false;
        webDocument=selected;webViewport=view.box;webTransform=view.transform;nodeCoordinates.insert(nodeId(selected.get()),view.type);
        return true;
    }
    QJsonObject webContext(const QJsonObject &window){
        if(!supportedWebBrowser(window)||window["menu"].toBool()||window["popup"].toBool())return {{"safe",false},{"reason","unsupported-window"}};
        prepare(window);
        auto focused=[&](AtspiAccessible *scope){
            QVector<Ref<AtspiAccessible>> result;
            // Collection.GetMatches searches descendants, not the scope itself.
            // WebKit can keep body focus on the document root.
            atspi_accessible_clear_cache_single(scope);
            auto ownState=owned(atspi_accessible_get_state_set(scope));
            if(state(ownState.get(),ATSPI_STATE_FOCUSED))result.append(owned(static_cast<AtspiAccessible*>(g_object_ref(scope))));
            auto collection=owned(atspi_accessible_get_collection_iface(scope));if(!collection)return result;
            auto required=owned(atspi_state_set_new(nullptr));atspi_state_set_add(required.get(),ATSPI_STATE_FOCUSED);
            auto rule=owned(atspi_match_rule_new(required.get(),ATSPI_Collection_MATCH_ALL,nullptr,ATSPI_Collection_MATCH_ALL,nullptr,ATSPI_Collection_MATCH_ALL,nullptr,ATSPI_Collection_MATCH_ALL,FALSE));
            auto values=checked([&](GError **e){return atspi_collection_get_matches(collection.get(),rule.get(),ATSPI_Collection_SORT_ORDER_CANONICAL,41,TRUE,e);});
            if(values){for(guint i=0;i<values->len;++i)if(auto value=g_array_index(values,AtspiAccessible*,i))result.append(owned(value));g_array_unref(values);}
            return result;
        };
        auto matches=focused(root.get());QVector<Ref<AtspiAccessible>> bodyCandidates,bodyChain;DocumentViewport bodyView;bool implicitBody=false;
        if(matches.isEmpty()){
            // Collection does not necessarily cross ATK socket boundaries.
            // Inspect only structural bridges, then query the remote document.
            struct Scope{Ref<AtspiAccessible> node;int depth;};QVector<Scope> pending{{root,0}};int scanned=0;
            while(!pending.isEmpty()&&matches.isEmpty()){
                check();require(++scanned<=100,"웹 포커스 탐색 제한");auto item=pending.takeLast();auto role=cachedRole(item.node.get());
                if(role=="document web"||role=="scroll pane"){
                    matches=focused(item.node.get());
                    if(role=="document web"&&matches.isEmpty()){
                        auto attrs=checked([&](GError **e){return atspi_accessible_get_attributes(item.node.get(),e);});
                        const auto toolkit=attrs?QString::fromUtf8(static_cast<const char*>(g_hash_table_lookup(attrs,"toolkit"))):QString();
                        if(attrs)g_hash_table_unref(attrs);
                        // WebKit reports default body focus as no focused AX
                        // object. Its editor/control focus remains explicit.
                        if(toolkit=="WebKitGTK"&&webPageUrl(documentUrl(item.node.get()))){
                            auto states=owned(atspi_accessible_get_state_set(item.node.get()));
                            if(state(states.get(),ATSPI_STATE_VISIBLE)&&!state(states.get(),ATSPI_STATE_DEFUNCT)&&!state(states.get(),ATSPI_STATE_EDITABLE)){
                                try{auto candidateChain=documentChain(item.node.get());auto view=documentViewport(candidateChain,item.node.get(),window);
                                    if(webDocumentVisible(state(states.get(),ATSPI_STATE_VISIBLE),state(states.get(),ATSPI_STATE_SHOWING),view.box.width()>=100&&view.box.height()>=100&&rectFromJson(window["clientBox"]).contains(view.box))){bodyCandidates.append(item.node);bodyChain=candidateChain;bodyView=view;}
                                }catch(const std::exception &){check();}
                            }
                        }
                    }
                    if(!matches.isEmpty()||role=="document web")continue;
                }
                if(item.depth>=8||!QStringList{"frame","window","panel","filler","embedded","grouping","root pane","layered pane","scroll pane"}.contains(role))continue;
                auto states=owned(atspi_accessible_get_state_set(item.node.get()));if(state(states.get(),ATSPI_STATE_DEFUNCT))continue;
                auto count=childCount(item.node.get());require(count<=100,"웹 포커스 탐색 제한");
                for(int i=count-1;i>=0;--i)if(auto c=child(item.node.get(),i))pending.append({c,item.depth+1});
            }
        }
        if(implicitWebBodyFocus(matches.size(),bodyCandidates.size(),true)){
            matches={bodyCandidates[0]};implicitBody=true;
        }
        if(matches.size()>1){
            QStringList ids,focusRoles;QVector<QStringList> ancestry;
            for(auto &match:matches){
                ids.append(nodeId(match.get()));focusRoles.append(cachedRole(match.get()));QStringList parents;auto current=match;
                for(int depth=0;current&&depth<=accessibilityMaxDepth;++depth){
                    check();current=cachedParent(current.get());
                    if(!current)break;auto id=nodeId(current.get());if(parents.contains(id))break;parents.append(id);
                    if(id==nodeId(root.get()))break;
                }
                ancestry.append(parents);
            }
            auto leaf=focusedWebLeaf(ids,ancestry);
            if(leaf<0)return {{"safe",false},{"reason","focus-changing"},{"diagnostic",QJsonObject{{"focused_matches",matches.size()},{"ambiguous_ancestry",true},{"focus_roles",QJsonArray::fromStringList(focusRoles)}}}};
            auto selected=matches[leaf];matches={selected};
        }
        if(matches.size()!=1)return {{"safe",false},{"reason","focus-changing"},{"diagnostic",QJsonObject{{"focused_matches",matches.size()},{"body_candidates",bodyCandidates.size()}}}};
        auto node=matches[0];
        auto focusId=nodeId(node.get());QStringList focusRoles;QVector<Ref<AtspiAccessible>> chain;Ref<AtspiAccessible> document;bool reached=false;
        if(implicitBody){chain=bodyChain;document=node;reached=true;}
        for(int depth=0;!implicitBody&&node&&depth<=accessibilityMaxDepth;++depth){check();++visited;atspi_accessible_clear_cache_single(node.get());auto states=owned(atspi_accessible_get_state_set(node.get()));auto role=cachedRole(node.get());focusRoles.append(role);
            // A clicked link/group may retain focus after scrolling offscreen.
            // SHOWING describes viewport visibility, not keyboard ownership.
            // Only the active document/root must remain visible; a defunct
            // node is still retried rather than treated as confirmed body focus.
            if(state(states.get(),ATSPI_STATE_DEFUNCT)||(role=="document web"&&!state(states.get(),ATSPI_STATE_VISIBLE))||(nodeId(node.get())==nodeId(root.get())&&!isVisible(states.get())))return {{"safe",false},{"reason","hidden-node"}};
            if(webTextFocus(role,state(states.get(),ATSPI_STATE_EDITABLE)))return {{"safe",false},{"textInput",true},{"focus",focusId},{"focusRole",focusRoles.value(0)},{"focusPath",QJsonArray::fromStringList(focusRoles)},{"diagnostic",QJsonObject{{"editable",state(states.get(),ATSPI_STATE_EDITABLE)},{"ancestor_depth",depth}}}};
            if(QStringList{"terminal","application","list box","menu","popup menu"}.contains(role))return {{"safe",false},{"reason","blocking-role"},{"focusRole",role}};
            if(depth==0&&!webBodyFocus(role))return {{"safe",false},{"reason","non-body-role"},{"focusRole",role}};
            if(role=="document web"){if(document)return {{"safe",false},{"reason","nested-document"}};document=node;}
            chain.prepend(node);
            if(nodeId(node.get())==nodeId(root.get())){reached=true;break;}
            node=cachedParent(node.get());
        }
        require(reached&&document,"웹 본문 밖에 포커스가 있습니다");
        if(!implicitBody&&!webPageUrl(documentUrl(document.get())))return {{"safe",false},{"reason","document-url"},{"diagnostic",QJsonObject{{"url",documentUrl(document.get())}}}};
        auto view=implicitBody?bodyView:documentViewport(chain,document.get(),window);auto viewport=view.box;auto transform=view.transform;auto webType=view.type;
        nodeCoordinates.insert(nodeId(document.get()),webType);
        QPointF scrollPoint;bool pointFound=false;
        auto documentComponent=owned(atspi_accessible_get_component_iface(document.get()));require(bool(documentComponent),"웹 문서 좌표가 없습니다");
        for(auto point:webScrollPoints(viewport)){
            check();auto nativePoint=transform.inverted().map(point);auto hit=owned(checked([&](GError **e){return atspi_component_get_accessible_at_point(documentComponent.get(),qRound(nativePoint.x()),qRound(nativePoint.y()),webType,e);}));
            for(int depth=0;hit&&depth<accessibilityMaxDepth;++depth){check();auto role=cachedRole(hit.get());if(nodeId(hit.get())==nodeId(document.get())){scrollPoint=point;pointFound=true;break;}
                if(role=="scroll pane"||role=="scroll bar"||role=="document web")break;
                if(auto action=owned(atspi_accessible_get_action_iface(hit.get()))){auto count=checked([&](GError **e){return atspi_action_get_n_actions(action.get(),e);});bool nestedScroll=false;for(int i=2;i<std::min(count,16);++i){auto text=checked([&](GError **e){return atspi_action_get_action_name(action.get(),i,e);});auto name=QString::fromUtf8(text);g_free(text);if(name.startsWith("scroll")){nestedScroll=true;break;}}if(nestedScroll)break;}
                hit=cachedParent(hit.get());
            }
            if(pointFound)break;
        }
        if(!pointFound)return {{"safe",false},{"reason","scroll-target-changing"}};
        QJsonObject result{{"focusRole",focusRoles.value(0)},{"focusPath",QJsonArray::fromStringList(focusRoles)},{"focusKind",implicitBody?"document-default":"element"},{"scrollPoint",QJsonArray{scrollPoint.x(),scrollPoint.y()}},{"safe",true},{"focus",focusId},{"document",nodeId(document.get())},{"viewport",rectToJson(viewport)}};
        if(!webContextSafe(result,rectFromJson(window["clientBox"])))return {{"safe",false},{"reason","geometry"},{"diagnostic",QJsonObject{{"viewport",result["viewport"]},{"scrollPoint",result["scrollPoint"]},{"clientBox",window["clientBox"]},{"focusKind",result["focusKind"]}}}};
        webDocument=document;webViewport=viewport;webTransform=transform;return result;
    }
    QJsonObject collect(const QJsonObject &window,bool pageOnly=false,bool chromeOnly=false,bool standardOnly=false){
        // Each worker validates only its latest collection. Retaining controls
        // from older browser windows keeps their entire accessible trees alive.
        nodes.clear();transforms.clear();if(!pageOnly)nodeCoordinates.clear();customActions.clear();layoutNodes.clear();bridgeNodes.clear();targetDocuments.clear();
        if(pageOnly)root=webDocument;else prepare(window);errorCode="accessibility_query_failed";WebPageScrollHints pageHints;QVector<Target> targets,bars;QHash<QString,Target> containers,scrolls;QSet<QString> evidence;
        const QSet<QString> clicks={"push button","push button menu","button","toggle button","check box","radio button","entry","password text","link","combo box","menu item","check menu item","radio menu item","page tab","spin button"};
        const QSet<QString> scrollRoles={"scroll pane","document web","document frame","document text","viewport"};
        QHash<QString,QVector<Ref<AtspiAccessible>>> branches;bool batched=false;
        auto collection=owned(atspi_accessible_get_collection_iface(root.get()));
        if(collection&&!chromeOnly){
            auto required=owned(atspi_state_set_new(nullptr));
            for(auto value:{ATSPI_STATE_SHOWING,ATSPI_STATE_VISIBLE})atspi_state_set_add(required.get(),value);
            auto rootState=owned(atspi_accessible_get_state_set(root.get()));
            if(state(rootState.get(),ATSPI_STATE_SENSITIVE))atspi_state_set_add(required.get(),ATSPI_STATE_SENSITIVE);
            else if(state(rootState.get(),ATSPI_STATE_ENABLED))atspi_state_set_add(required.get(),ATSPI_STATE_ENABLED);
            auto roles=g_array_new(FALSE,FALSE,sizeof(AtspiRole));
            for(auto role:{ATSPI_ROLE_PUSH_BUTTON,ATSPI_ROLE_PUSH_BUTTON_MENU,ATSPI_ROLE_TOGGLE_BUTTON,ATSPI_ROLE_CHECK_BOX,ATSPI_ROLE_RADIO_BUTTON,ATSPI_ROLE_ENTRY,ATSPI_ROLE_PASSWORD_TEXT,ATSPI_ROLE_LINK,ATSPI_ROLE_COMBO_BOX,ATSPI_ROLE_MENU_ITEM,ATSPI_ROLE_CHECK_MENU_ITEM,ATSPI_ROLE_RADIO_MENU_ITEM,ATSPI_ROLE_PAGE_TAB,ATSPI_ROLE_SPIN_BUTTON,ATSPI_ROLE_TABLE_CELL,ATSPI_ROLE_LIST_ITEM,ATSPI_ROLE_TREE_ITEM,ATSPI_ROLE_TABLE_ROW,ATSPI_ROLE_COLUMN_HEADER,ATSPI_ROLE_ROW_HEADER,ATSPI_ROLE_TEXT,ATSPI_ROLE_SCROLL_PANE,ATSPI_ROLE_DOCUMENT_WEB,ATSPI_ROLE_DOCUMENT_FRAME,ATSPI_ROLE_DOCUMENT_TEXT,ATSPI_ROLE_VIEWPORT,ATSPI_ROLE_SCROLL_BAR,ATSPI_ROLE_SECTION})g_array_append_val(roles,role);
            for(auto role:{ATSPI_ROLE_PANEL,ATSPI_ROLE_GROUPING,ATSPI_ROLE_IMAGE,ATSPI_ROLE_HEADING,ATSPI_ROLE_LABEL,ATSPI_ROLE_LANDMARK,ATSPI_ROLE_CANVAS,ATSPI_ROLE_SLIDER,ATSPI_ROLE_FILLER,ATSPI_ROLE_EMBEDDED})g_array_append_val(roles,role);
            if(standardOnly){
                g_array_set_size(roles,0);
                for(auto role:{ATSPI_ROLE_PUSH_BUTTON,ATSPI_ROLE_PUSH_BUTTON_MENU,ATSPI_ROLE_TOGGLE_BUTTON,ATSPI_ROLE_CHECK_BOX,ATSPI_ROLE_RADIO_BUTTON,ATSPI_ROLE_ENTRY,ATSPI_ROLE_PASSWORD_TEXT,ATSPI_ROLE_LINK,ATSPI_ROLE_COMBO_BOX,ATSPI_ROLE_MENU_ITEM,ATSPI_ROLE_CHECK_MENU_ITEM,ATSPI_ROLE_RADIO_MENU_ITEM,ATSPI_ROLE_PAGE_TAB,ATSPI_ROLE_SPIN_BUTTON,ATSPI_ROLE_SLIDER,ATSPI_ROLE_TEXT})g_array_append_val(roles,role);
            }
            auto rule=owned(atspi_match_rule_new(required.get(),ATSPI_Collection_MATCH_ALL,nullptr,ATSPI_Collection_MATCH_ALL,roles,ATSPI_Collection_MATCH_ANY,nullptr,ATSPI_Collection_MATCH_ALL,FALSE));g_array_unref(roles);
            GError *error=nullptr;auto matches=atspi_collection_get_matches(collection.get(),rule.get(),ATSPI_Collection_SORT_ORDER_CANONICAL,1500,TRUE,&error);
            std::shared_ptr<GArray> result(matches,[](GArray *array){if(!array)return;for(guint i=0;i<array->len;++i){auto node=g_array_index(array,AtspiAccessible*,i);if(node)g_object_unref(node);}g_array_unref(array);});
            if(error){logEvent("atspi.collection_fallback",{{"error",QString::fromUtf8(error->message)}},"debug");g_error_free(error);}
            else if(matches){
                require(matches->len<1500,"접근성 후보 수 제한에 도달했습니다");
                batchMetadata(matches,pageOnly);
                QSet<QString> attached;const auto rootId=nodeId(root.get());int unreachable=0;
                for(guint i=0;i<matches->len;++i){check();auto raw=g_array_index(matches,AtspiAccessible*,i);if(!raw)continue;if(pageOnly&&inertImage(raw))continue;
                    auto role=cachedRole(raw);
                    if(isItemRole(role)||((window["app"].toString().contains("chrome",Qt::CaseInsensitive)||window["app"].toString().contains("chromium",Qt::CaseInsensitive))&&role.contains("header"))){
                        auto states=owned(atspi_accessible_get_state_set(raw));
                        if(!state(states.get(),ATSPI_STATE_SELECTABLE)&&!state(states.get(),ATSPI_STATE_EXPANDABLE)&&!state(states.get(),ATSPI_STATE_FOCUSABLE))continue;
                    }
                    auto path=accessibilityAncestorPath(owned(static_cast<AtspiAccessible*>(g_object_ref(raw))),
                        [](const auto &node){return bool(node);},
                        [&](const auto &node){auto id=nodeId(node.get());return id==rootId||attached.contains(id);},
                        [&](const auto &node){return cachedParent(node.get());},[this]{check();});
                    if(!path){++unreachable;continue;}
                    for(int j=0;j+1<path->size();++j){auto current=path->at(j),parent=path->at(j+1);auto id=nodeId(current.get());
                        branches[nodeId(parent.get())].append(current);attached.insert(id);
                    }
                }
                if(unreachable)logEvent("atspi.unreachable_candidates",{{"skipped",unreachable}},"debug");
                if(standardOnly){
                    // Only ancestors of actual controls need verification. Read
                    // those together rather than serializing each nesting level.
                    auto ancestors=g_array_new(FALSE,FALSE,sizeof(AtspiAccessible*));
                    std::shared_ptr<GArray> keepAncestors(ancestors,[](GArray *a){g_array_unref(a);});
                    QSet<QString> queued;
                    for(auto it=branches.cbegin();it!=branches.cend();++it)for(const auto &ancestor:it.value()){
                        auto raw=ancestor.get();auto id=nodeId(raw);
                        if(!stateCache.contains(id)&&!queued.contains(id)){queued.insert(id);g_array_append_val(ancestors,raw);}
                    }
                    batchMetadata(ancestors,true);
                }
                batched=true;logEvent("atspi.collection",{{"matches",int(matches->len)},{"ancestors",attached.size()},{"elapsed_ms",timer.elapsed()}},"debug");
            }
        }
        struct Pending {Ref<AtspiAccessible> node;QStringList ancestors,scrollAncestors;int depth;QRectF clip;QTransform transform;bool insideDocument=false;Ref<AtspiAccessible> document;bool liveTree=false,remoteTree=false;};
        QVector<Pending> pending{{root,{},{},0,pageOnly?webViewport:rectFromJson(window["clientBox"]),pageOnly?webTransform:QTransform::fromTranslate(offset.x(),offset.y()),pageOnly,pageOnly?root:Ref<AtspiAccessible>(),false,pageOnly&&nodeCoordinates.value(nodeId(root.get()),coordinates)!=coordinates}};
        while(!pending.isEmpty()){
            check();auto item=pending.takeLast();++visited;auto node=item.node;auto metadataStart=timer.nsecsElapsed();auto states=stateCache.value(nodeId(node.get()));if(!states)states=owned(atspi_accessible_get_state_set(node.get()));
            if(state(states.get(),ATSPI_STATE_DEFUNCT))continue;
            QString role=cachedRole(node.get()),id=nodeId(node.get());metadataNs+=timer.nsecsElapsed()-metadataStart;if(chromeOnly&&role=="document web")continue;
            // Static text cannot be selected by a click hint. Avoid a geometry
            // round trip for every text run on long documents.
            auto explicitClick=QString();
            if(item.insideDocument&&!clicks.contains(role)&&!isItemRole(role))explicitClick=primaryClick(node.get());
            if(explicitClick.isEmpty()&&(role=="static"||(role=="text"&&!state(states.get(),ATSPI_STATE_EDITABLE)&&childCount(node.get())==0)))continue;
            const bool passive=pageOnly&&item.insideDocument&&passiveLayout(node.get());
            if(passive&&!state(states.get(),ATSPI_STATE_VISIBLE))continue;
            auto comp=passive?Ref<AtspiComponent>():boundsCache.contains(id)?owned(ATSPI_COMPONENT(g_object_ref(node.get()))):owned(atspi_accessible_get_component_iface(node.get()));bool visible=isVisible(states.get());
            if(role=="document web"&&item.remoteTree)visible=webDocumentVisible(state(states.get(),ATSPI_STATE_VISIBLE),state(states.get(),ATSPI_STATE_SHOWING),!item.clip.isEmpty());
            bool remoteBridge=false;
            if((role=="filler"||role=="embedded")&&childCount(node.get())==1){
                auto remote=child(node.get(),0);
                if(remote){
                    const auto ownBus=QString::fromUtf8(ATSPI_OBJECT(node.get())->app?ATSPI_OBJECT(node.get())->app->bus_name:"");
                    const auto childBus=QString::fromUtf8(ATSPI_OBJECT(remote.get())->app?ATSPI_OBJECT(remote.get())->app->bus_name:"");
                    remoteBridge=!ownBus.isEmpty()&&!childBus.isEmpty()&&ownBus!=childBus;
                }
            }
            // ATK sockets can omit VISIBLE/SHOWING and widget geometry while
            // their cross-process document is visible. Only traverse the
            // measured remote bridge; its children still validate themselves.
            if(remoteBridge){bridgeNodes.insert(id);comp.reset();}
            const bool layout=webHintLayout(item.insideDocument,role,item.insideDocument&&webLayoutRole(role)&&scrollAction(node.get()));
            const bool traverseLayout=webHintTraverse(layout,state(states.get(),ATSPI_STATE_VISIBLE),state(states.get(),ATSPI_STATE_SHOWING));
            const bool remoteContainer=item.remoteTree&&!item.insideDocument&&role=="scroll pane";
            if(remoteContainer)bridgeNodes.insert(id);
            if(!visible&&!traverseLayout&&!remoteBridge&&!remoteContainer&&(comp||isItemRole(role))){
                // Some item views (Dolphin) expose their viewport and offscreen
                // items but no scrollbar. Use geometric overflow as evidence,
                // never label hidden items themselves.
                if(!item.ancestors.isEmpty()&&(isItemRole(role)||scrolls.contains(item.ancestors.last()))){
                    auto parent=item.ancestors.last();
                    if(containers.contains(parent)){
                        // Virtualized lists may return an empty rectangle for
                        // offscreen items. Hidden direct items in a visible list
                        // still demonstrate content beyond its viewport.
                        if(containers[parent].role=="list")evidence.insert(parent);
                        if(comp){auto r=item.transform.mapRect(nodeBounds(comp.get()));
                            if(!r.isEmpty()&&r.width()>2&&r.height()>2&&r.right()>item.clip.left()&&r.left()<item.clip.right()&&(r.top()<item.clip.top()-2||r.bottom()>item.clip.bottom()+2))evidence.insert(parent);
                        }
                    }
                }
                logEvent("atspi.subtree_pruned",{{"reason","not_visible"},{"depth",item.depth},{"root",item.depth==0}},"debug");continue;
            }
            auto clip=item.clip,childClip=item.clip;auto scrollChain=item.scrollAncestors;
            auto transform=item.transform;
            if(layout)layoutNodes.insert(id);
            auto document=role=="document web"?node:item.document;
            if(comp){auto geometryStart=timer.nsecsElapsed();auto type=item.remoteTree?ATSPI_COORD_TYPE_WINDOW:coordinates;auto native=boundsCache.contains(id)?boundsCache.value(id):bounds(comp.get(),type);geometryNs+=timer.nsecsElapsed()-geometryStart;
                nodeCoordinates.insert(id,type);
                if(remoteContainer){
                    try{transform=embeddedViewportToHost(native,item.clip);native.moveTopLeft({0,0});}
                    catch(const std::exception &){logEvent("atspi.subtree_pruned",{{"reason","unmatched_remote_viewport"},{"box",rectToJson(native)},{"viewport",rectToJson(item.clip)}},"debug");continue;}
                }
                if(role=="document web"&&item.depth>0&&!native.isEmpty()&&!item.clip.isEmpty()){
                    // Chromium's UI uses logical coordinates while renderer
                    // documents may expose device pixels. Anchor the document
                    // to its native content viewport after verifying uniform scale.
                    auto adjusted=documentToViewport(native,item.clip,transform,item.insideDocument||item.remoteTree);
                    if(adjusted!=transform){transform=adjusted;
                        logEvent("atspi.document_coordinates",{{"source_box",rectToJson(native)},{"viewport",rectToJson(item.clip)},{"scale",transform.m11()}},"debug");
                    }
                }
                transforms.insert(id,transform);auto raw=transform.mapRect(native);
                auto geometry=webHintGeometry(raw,item.clip,layout,role=="document web"||scrollRoles.contains(role));
                clip=geometry.target;childClip=geometry.children;
                if(role=="document web"&&visible)pageHints.observeDocument(id,item.ancestors,clip,item.depth>0&&item.insideDocument);
                if(!item.ancestors.isEmpty()&&(isItemRole(role)||scrolls.contains(item.ancestors.last()))){
                    auto parent=item.ancestors.last();
                    if(containers.contains(parent)&&!raw.isEmpty()&&raw.right()>item.clip.left()&&raw.left()<item.clip.right()&&(raw.top()<item.clip.top()-2||raw.bottom()>item.clip.bottom()+2))evidence.insert(parent);
                }
                // Viewports clip descendants. Ordinary web layout wrappers do
                // not: positioned descendants can paint outside their box.
                if(!geometry.descend){logEvent("atspi.subtree_pruned",{{"reason","outside_viewport"},{"depth",item.depth}},"debug");continue;}
                if(visible&&isEnabled(states.get())&&clip.width()>=3&&clip.height()>=3){
                    Target t;t.id=id;t.role=role;t.box=clip;t.ancestors=item.ancestors;
                    bool itemClick=isItemRole(role)&&(state(states.get(),ATSPI_STATE_SELECTABLE)||state(states.get(),ATSPI_STATE_EXPANDABLE)||state(states.get(),ATSPI_STATE_FOCUSABLE));
                    if(itemClick&&role=="table cell"){
                        auto cell=owned(atspi_accessible_get_table_cell(node.get()));
                        if(cell){int row=-1,column=-1;checked([&](GError **e){return atspi_table_cell_get_position(cell.get(),&row,&column,e);});itemClick=column==0;}
                    }
                    AccessibilityCapabilities capability;capability.enabled=capability.visible=true;capability.invokable=!explicitClick.isEmpty();
                    capability.selectable=itemClick||role=="table column header"||role=="table row header"||role=="column header"||role=="row header";
                    capability.editable=role=="text"&&state(states.get(),ATSPI_STATE_EDITABLE);
                    const bool clickable=item.insideDocument?webHintCandidate(role,capability):clicks.contains(role)||capability.selectable||capability.editable;
                    auto actionStart=timer.nsecsElapsed();bool scrollAction=false;
                    if(scrollRoles.contains(role)||role=="section"||role=="landmark"){
                        auto action=owned(atspi_accessible_get_action_iface(node.get()));
                        if(action){auto count=checked([&](GError **e){return atspi_action_get_n_actions(action.get(),e);});
                            const bool chromium=window["app"].toString().contains("chrome",Qt::CaseInsensitive)||window["app"].toString().contains("chromium",Qt::CaseInsensitive);
                            // Chromium's two base actions are doDefault and
                            // showContextMenu; scroll actions follow those.
                            int first=chromium&&count<=2?-1:std::min(count,16)-1;
                            for(int i=first;i>=0&&!scrollAction;--i){auto name=checked([&](GError **e){return atspi_action_get_action_name(action.get(),i,e);});
                                auto value=QString::fromUtf8(name);g_free(name);scrollAction=value=="scrollUp"||value=="scrollDown";}
                        }
                    }
                    actionNs+=timer.nsecsElapsed()-actionStart;
                    const bool container=scrollRoles.contains(role)||scrollAction||QStringList{"filler","panel","layered pane","tree","table","list"}.contains(role);
                    if(clickable||scrollRoles.contains(role)||scrollAction)t.name=nameCache.contains(id)?nameCache.value(id):nodeName(node.get());
                    if(clickable||container||role=="scroll bar")nodes.insert(id,node);
                    if(clickable&&(!standardOnly||clicks.contains(role)||role=="slider"||capability.editable)){targets.append(t);if(document)targetDocuments.insert(id,document);if(!explicitClick.isEmpty())customActions.insert(id,explicitClick);}
                    if(container){auto s=t;s.kind="scroll";containers.insert(id,s);}
                    if(scrollRoles.contains(role)||scrollAction){t.kind="scroll";scrolls.insert(id,t);scrollChain.append(id);}
                    // A web panel may contain only paragraphs omitted by the batch query.
                    // Explicit scrollUp/scrollDown still proves vertical scrolling.
                    if(item.insideDocument&&scrollAction)evidence.insert(id);
                    if(role=="scroll bar"&&!state(states.get(),ATSPI_STATE_HORIZONTAL)&&(state(states.get(),ATSPI_STATE_VERTICAL)||t.box.height()>t.box.width())){bars.append(t);if(!item.scrollAncestors.isEmpty())evidence.insert(item.scrollAncestors.last());}
                }
            }
            // Toolkit Collection results can stop at a lazy embedded WebView.
            // Query these bridge wrappers directly and keep their remote
            // subtree live instead of assuming the batch was exhaustive.
            const bool liveTree=item.liveTree||role=="filler"||role=="embedded";
            const bool useBatch=batched&&!liveTree;
            int count=accessibilityChildBudget(item.depth,useBatch?branches.value(id).size():childCount(node.get()),pruned);
            for(int i=count-1;i>=0;--i){auto c=useBatch?branches.value(id)[i]:child(node.get(),i);if(c){auto ancestors=item.ancestors;ancestors.append(id);pending.append({c,ancestors,scrollChain,item.depth+1,childClip,transform,item.insideDocument||role=="document web",document,liveTree,item.remoteTree||remoteBridge});}}
        }
        // Virtualized item views can mark all children showing while returning
        // no usable rectangle for offscreen items. Compare the exported direct
        // item count with the rendered items rather than inventing coordinates.
        for(auto it=containers.cbegin();it!=containers.cend();++it)if(it->role=="list"){
            int rendered=0;for(auto &t:targets)if(isItemRole(t.role)&&!t.ancestors.isEmpty()&&t.ancestors.last()==it.key())++rendered;
            if(rendered>0&&childCount(nodes[it.key()].get())>rendered)evidence.insert(it.key());
        }
        for(auto it=scrolls.cbegin();it!=scrolls.cend();++it)if(!standardOnly&&evidence.contains(it.key()))targets.append(it.value());
        for(auto &id:evidence)if(!standardOnly&&containers.contains(id)&&!scrolls.contains(id)){
            auto t=containers[id];t.name=nodeName(nodes[id].get());targets.append(t);
        }
        for(auto &bar:bars){if(standardOnly)continue;bool vertical=bar.box.height()>bar.box.width();
            for(auto it=bar.ancestors.crbegin();it!=bar.ancestors.crend();++it){if(!containers.contains(*it))continue;auto p=containers[*it];
                double pa=p.box.width()*p.box.height(),ba=bar.box.width()*bar.box.height();
                if(pa>ba*4&&(vertical?p.box.width()>bar.box.width()*3:p.box.height()>bar.box.height()*3)){
                    bool exists=std::any_of(targets.cbegin(),targets.cend(),[&](auto &t){return t.id==p.id&&t.kind=="scroll";});if(!exists){p.name=nodeName(nodes[p.id].get());targets.append(p);}break;
                }
            }
        }
        int occluded=0;QJsonArray result;for(auto &t:targets){
            if(pageHints.excludes(t))continue;
            if(t.kind=="click"&&targetDocuments.contains(t.id)){
                auto document=targetDocuments[t.id];
                if(!webHit(document.get(),transforms.value(nodeId(document.get()),webTransform),t)){++occluded;continue;}
            }
            result.append(t.json());
        }
        logEvent("atspi.web_hints",{{"occluded",occluded},{"custom_actions",customActions.size()}},"debug");
        logEvent("atspi.scan_profile",profile(),"debug");check();return {{"targets",result},{"visited",visited},{"pruned_subtrees",pruned},{"query_ms",timer.elapsed()}};
    }
    QJsonObject validate(const QJsonObject &window,const Target &wanted){
        require(nodes.contains(wanted.id)&&bool(root),"대상 캐시가 없습니다. 힌트를 다시 여세요");
        auto node=nodes[wanted.id];auto current=node;auto clip=rectFromJson(window["clientBox"]);QRectF raw;int depth=0;
        while(current){check();atspi_accessible_clear_cache_single(current.get());auto s=owned(atspi_accessible_get_state_set(current.get()));
            auto component=owned(atspi_accessible_get_component_iface(current.get()));
            const bool embeddedAncestor=depth>0&&targetDocuments.contains(wanted.id)
                &&nodeCoordinates.value(nodeId(targetDocuments[wanted.id].get()),coordinates)==ATSPI_COORD_TYPE_WINDOW;
            const auto ancestorRole=embeddedAncestor?cachedRole(current.get()):QString();
            // WebKit's parent chain can contain extra virtual socket wrappers
            // that are not returned by GetChildren. They are not click targets.
            if(depth>0&&(bridgeNodes.contains(nodeId(current.get()))
                ||(embeddedAncestor&&QStringList{"filler","embedded","scroll pane"}.contains(ancestorRole)))){
                require(!state(s.get(),ATSPI_STATE_DEFUNCT),"웹 연결이 변경되었습니다");component.reset();
            }
            const bool embeddedDocument=depth>0&&targetDocuments.contains(wanted.id)
                &&nodeId(current.get())==nodeId(targetDocuments[wanted.id].get())
                &&nodeCoordinates.value(nodeId(current.get()),coordinates)==ATSPI_COORD_TYPE_WINDOW;
            // Embedded document containers may omit visibility even when their
            // actual target is visible. Recheck that target and its document hit
            // below; the container still supplies clipping and ancestry.
            if(component){
                const bool layout=depth>0&&layoutNodes.contains(nodeId(current.get()))&&webLayoutRole(cachedRole(current.get()))&&!scrollAction(current.get());
                require(!state(s.get(),ATSPI_STATE_DEFUNCT)&&(webHintTraverse(layout,state(s.get(),ATSPI_STATE_VISIBLE),state(s.get(),ATSPI_STATE_SHOWING))||embeddedDocument),"대상이 표시되지 않습니다");
                auto r=transforms.value(nodeId(current.get()),QTransform::fromTranslate(offset.x(),offset.y())).mapRect(bounds(component.get(),nodeCoordinates.value(nodeId(current.get()),coordinates)));if(depth==0)raw=r;
                auto geometry=webHintGeometry(r,clip,layout,cachedRole(current.get())=="document web");
                clip=depth==0?geometry.target:geometry.children;require(!clip.isEmpty(),"대상이 viewport 밖에 있습니다");}
            if(depth==0){
                auto name=nodeName(current.get());
                bool enabled=isEnabled(s.get()),label=matchesTargetLabel(wanted,name),role=roleName(current.get())==wanted.role;
                if(!enabled||!label||!role)logEvent("accessibility.target_mismatch",{{"enabled",enabled},{"label_match",label},{"role_match",role}},"debug");
                require(enabled&&label&&role,"대상이 변경되었습니다");
                if(customActions.contains(wanted.id))require(primaryClick(current.get())==customActions[wanted.id],"대상의 클릭 동작이 변경되었습니다");
                if(name!=wanted.name)logEvent("accessibility.tab_label_changed",{},"debug");
            }
            if(nodeId(current.get())==nodeId(root.get()))break;
            current=cachedParent(current.get());require(++depth<=accessibilityMaxDepth,"대상 부모 조회 제한");
        }
        require(bool(current),"대상의 창이 변경되었습니다");auto clipped=raw.intersected(clip);
        require(std::abs(clipped.x()-wanted.box.x())<=2&&std::abs(clipped.y()-wanted.box.y())<=2&&std::abs(clipped.width()-wanted.box.width())<=2&&std::abs(clipped.height()-wanted.box.height())<=2,"대상이 이동했습니다");
        if(wanted.kind=="click"&&targetDocuments.contains(wanted.id)){
            auto document=targetDocuments[wanted.id];
            require(webHit(document.get(),transforms.value(nodeId(document.get()),webTransform),wanted),"대상이 다른 요소에 가려졌습니다");
        }
        return {{"valid",true},{"query_ms",timer.elapsed()}};
    }
};
Accessibility::Accessibility():d(std::make_unique<Private>()){
    require(gtools_atspi_runtime_revision()==1,"접근성 런타임 버전이 일치하지 않습니다");
    require(atspi_init()==0,"AT-SPI 초기화 실패");atspi_set_timeout(120,180);d->desktop=owned(atspi_get_desktop(0));require(bool(d->desktop),"AT-SPI 데스크톱이 없습니다");
    // Reuse roles only within a query. Toolkit dynamic state, names and
    // geometry stay fresh; this avoids Qt/GLib global-cache interactions.
    logEvent("atspi.cache_policy",{{"properties","role"},{"scope","single query"}});
}
Accessibility::~Accessibility()=default;
QJsonObject Accessibility::request(const QJsonObject &request){
    try{d->timer.start();d->visited=0;d->pruned=0;d->roleCache.clear();d->actionCache.clear();d->parentCache.clear();d->stateCache.clear();d->boundsCache.clear();d->nameCache.clear();d->metadataNs=d->geometryNs=d->actionNs=0;d->diagnostics={};d->errorCode=request.contains("wanted")?"target_validation_failed":"accessibility_query_failed";d->budget=request["budget_ms"].toInt(1000);auto w=request["window"].toObject();
        if(request["operation"]=="web-context")return d->webContext(w);
        require(!rectFromJson(w["clientBox"]).isEmpty(),"활성 창 영역이 없습니다");
        if(request.contains("wanted")){
            auto target=Target::fromJson(request["wanted"].toObject());
            if(target.id.startsWith("native-decoration:")){require(matchesDecorationTarget(w,target),"제목 표시줄 버튼이 변경되었습니다");return {{"valid",true},{"query_ms",d->timer.elapsed()}};}
            if(target.id.startsWith("native-terminal-pane:")){
                bool valid=validateTerminalPane(w,target,d->budget-int(d->timer.elapsed()),d->terminalPanes);
                require(valid,"터미널 패널이 변경되었거나 확인할 수 없습니다");return {{"valid",true},{"query_ms",d->timer.elapsed()},{"source","terminal-pane-frames"}};
            }
            if(target.id.startsWith("native-terminal:")){require(matchesTerminalViewport(w,target),"터미널 영역이 변경되었습니다");return {{"valid",true},{"query_ms",d->timer.elapsed()},{"source","native-terminal-viewport"}};}
            return d->validate(w,target);
        }
        if(terminalViewport(w)){
            auto panes=captureTerminalPanes(w,d->budget-int(d->timer.elapsed()),d->terminalPanes);
            if(!panes.isEmpty()){QJsonArray targets;for(auto &pane:panes)targets.append(pane.json());targets.append(terminalViewport(w)->json());
                // Native pane frames complement Ghostty's accessible tab bar.
                // Keep working pane hints even if optional toolkit collection fails.
                try{for(auto value:d->collect(w)["targets"].toArray())if(value.toObject()["kind"].toString()=="click")targets.append(value);}
                catch(const std::exception &e){logEvent("terminal.controls_failed",{{"error",QString::fromUtf8(e.what())}},"debug");}
                return withDecorationTargets({{"targets",targets},{"source","terminal-pane-frames"},{"query_ms",d->timer.elapsed()}},w);}
        }
        if(request["operation"]=="web-supplement"){auto result=withDecorationTargets(d->collect(w),w);result["stage"]="browser";return result;}
        if(request["operation"]=="browser-controls"){auto browser=withDecorationTargets(d->collect(w,false,true),w);browser["stage"]="browser";return browser;}
        if(request["page_priority"].toBool()){
            auto phase=d->timer.elapsed();bool pageFound=false;
            try{pageFound=d->hintDocument(w);}catch(const std::exception &e){logEvent("atspi.hint_document_fallback",{{"error",QString::fromUtf8(e.what())}},"debug");}
            logEvent("atspi.hint_document",{{"found",pageFound},{"elapsed_ms",d->timer.elapsed()-phase}},"debug");
            if(pageFound){auto page=d->collect(w,true,false,true);if(!page["targets"].toArray().isEmpty()){page["stage"]="web";page["supplement"]=true;return page;}}
        }
        auto result=d->collect(w);
        if(result["targets"].toArray().isEmpty())if(auto target=terminalViewport(w)){result["targets"]=QJsonArray{target->json()};result["source"]="native-terminal-viewport";}
        return withDecorationTargets(result,w);
    }catch(const std::exception &e){
        d->diagnostics["timings"]=d->profile();
        if(request["operation"]!="web-context"&&!request.contains("wanted")&&(d->errorCode=="a11y_app_not_registered"||d->errorCode=="a11y_window_not_exposed")){
            if(auto target=terminalViewport(request["window"].toObject())){
                logEvent("accessibility.terminal_fallback",{{"cause",d->errorCode},{"box",rectToJson(target->box)}},"info");
                return withDecorationTargets({{"targets",QJsonArray{target->json()}},{"source","native-terminal-viewport"},{"query_ms",d->timer.elapsed()},{"visited",d->visited}},request["window"].toObject());
            }
            if(!decorationTargets(request["window"].toObject()).isEmpty())return withDecorationTargets({{"query_ms",d->timer.elapsed()},{"visited",d->visited}},request["window"].toObject());
        }
        return {{"error",QString::fromUtf8(e.what())},{"error_code",d->errorCode},{"diagnostics",d->diagnostics},{"query_ms",d->timer.elapsed()},{"visited",d->visited}};}
}
