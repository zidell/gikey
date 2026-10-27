// SPDX-License-Identifier: GPL-2.0-or-later
#include "accessibility.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSocketNotifier>
#include <QHash>
#include <QSet>
#include <algorithm>
// Qt's 'signals' macro conflicts with GLib's GDBusSignalInfo declarations.
#undef signals
#include <atspi/atspi.h>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>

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
    QPointF offset;
    QElapsedTimer timer;
    int budget=1000,visited=0;
    void check(){require(timer.elapsed()<budget&&visited<5000,"접근성 조회 제한에 도달했습니다");}
    void prepare(const QJsonObject &window){
        QVector<Ref<AtspiAccessible>> roots;
        for(int i=0,n=childCount(desktop.get());i<n;++i){check();auto app=child(desktop.get(),i);if(!app)continue;
            auto pid=checked([&](GError **e){return atspi_accessible_get_process_id(app.get(),e);});
            if(int(pid)!=window["pid"].toInt())continue;
            atspi_accessible_clear_cache(app.get());
            for(int j=0,nc=childCount(app.get());j<std::min(nc,100);++j){check();auto r=child(app.get(),j);if(!r)continue;auto s=owned(atspi_accessible_get_state_set(r.get()));
                if(state(s.get(),ATSPI_STATE_ACTIVE)&&state(s.get(),ATSPI_STATE_SHOWING))roots.append(r);
            }
        }
        require(roots.size()==1,QString("활성 접근성 창을 확정하지 못했습니다 (%1개)").arg(roots.size()));root=roots[0];
        auto comp=owned(atspi_accessible_get_component_iface(root.get()));require(bool(comp),"활성 창의 접근성 좌표가 없습니다");auto r=bounds(comp.get());
        QRectF match;for(auto key:{"clientBox","box"}){auto b=rectFromJson(window[key]);if(std::abs(b.width()-r.width())<=3&&std::abs(b.height()-r.height())<=3){match=b;break;}}
        require(!match.isEmpty(),"접근성 좌표와 활성 창 배율이 일치하지 않습니다");offset=match.topLeft()-r.topLeft();
    }
    QJsonObject collect(const QJsonObject &window){
        prepare(window);nodes.clear();QVector<Target> targets,bars;QHash<QString,Target> containers,scrolls;QSet<QString> evidence;
        const QSet<QString> clicks={"push button","button","toggle button","check box","radio button","entry","password text","link","combo box","menu item","check menu item","radio menu item","page tab","spin button"};
        const QSet<QString> scrollRoles={"scroll pane","document web","document frame","document text","viewport"};
        struct Pending {Ref<AtspiAccessible> node;QStringList ancestors,scrollAncestors;int depth;QRectF clip;};
        QVector<Pending> pending{{root,{},{},0,rectFromJson(window["clientBox"])}};
        while(!pending.isEmpty()){
            check();auto item=pending.takeLast();++visited;auto node=item.node;auto states=owned(atspi_accessible_get_state_set(node.get()));
            if(state(states.get(),ATSPI_STATE_DEFUNCT))continue;
            auto comp=owned(atspi_accessible_get_component_iface(node.get()));bool visible=isVisible(states.get());
            if(comp&&!visible)continue;
            QString role=roleName(node.get()),id=nodeId(node.get());auto clip=item.clip;auto scrollChain=item.scrollAncestors;
            if(comp){auto raw=bounds(comp.get()).translated(offset);clip=clipToViewport(raw,item.clip);
                // An empty ancestor intersection prunes the entire subtree. Never
                // fall back to the larger parent clip when a viewport is offscreen.
                if(clip.isEmpty())continue;
                if(visible&&state(states.get(),ATSPI_STATE_ENABLED)&&clip.width()>=3&&clip.height()>=3){
                    Target t;t.id=id;t.role=role;t.box=clip;t.ancestors=item.ancestors;
                    const bool clickable=clicks.contains(role)||(role=="text"&&state(states.get(),ATSPI_STATE_EDITABLE));
                    const bool container=scrollRoles.contains(role)||QStringList{"filler","panel","layered pane"}.contains(role);
                    if(clickable||container||role=="scroll bar"){t.name=nodeName(node.get());nodes.insert(id,node);}
                    if(clickable)targets.append(t);
                    if(container){auto s=t;s.kind="scroll";containers.insert(id,s);}
                    if(scrollRoles.contains(role)){t.kind="scroll";scrolls.insert(id,t);scrollChain.append(id);}
                    if(role=="scroll bar"){bars.append(t);if(!item.scrollAncestors.isEmpty())evidence.insert(item.scrollAncestors.last());}
                }
            }
            int count=childCount(node.get());require(count<=1500&&(item.depth<40||!count),"접근성 트리 크기 제한");
            for(int i=count-1;i>=0;--i){auto c=child(node.get(),i);if(c){auto ancestors=item.ancestors;ancestors.append(id);pending.append({c,ancestors,scrollChain,item.depth+1,clip});}}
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
            if(component){require(isVisible(s.get()),"대상이 표시되지 않습니다");auto r=bounds(component.get()).translated(offset);if(depth==0)raw=r;clip=clipToViewport(r,clip);require(!clip.isEmpty(),"대상이 viewport 밖에 있습니다");}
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
    try{d->timer.start();d->visited=0;d->budget=request["budget_ms"].toInt(1000);auto w=request["window"].toObject();
        require(!rectFromJson(w["clientBox"]).isEmpty(),"활성 창 영역이 없습니다");
        if(request.contains("wanted"))return d->validate(w,Target::fromJson(request["wanted"].toObject()));return d->collect(w);
    }catch(const std::exception &e){return {{"error",QString::fromUtf8(e.what())}};}
}
int workerMain(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try{
        Accessibility reader;QByteArray buffer;QFile output;require(output.open(STDOUT_FILENO,QIODevice::WriteOnly,QFileDevice::DontCloseHandle),"stdout 연결 실패");
        auto send=[&](const QJsonObject &o){output.write(QJsonDocument(o).toJson(QJsonDocument::Compact)+'\n');output.flush();};
        fcntl(STDIN_FILENO,F_SETFL,fcntl(STDIN_FILENO,F_GETFL)|O_NONBLOCK);
        QSocketNotifier notifier(STDIN_FILENO,QSocketNotifier::Read);
        QObject::connect(&notifier,&QSocketNotifier::activated,&app,[&]{
            char data[8192];ssize_t n;
            while((n=::read(STDIN_FILENO,data,sizeof(data)))>0)buffer.append(data,n);
            if(n==0){app.quit();return;}if(n<0&&errno!=EAGAIN&&errno!=EINTR){app.quit();return;}
            while(buffer.contains('\n')){auto end=buffer.indexOf('\n');auto line=buffer.left(end);buffer.remove(0,end+1);QJsonParseError error;auto doc=QJsonDocument::fromJson(line,&error);
                if(error.error!=QJsonParseError::NoError){send({{"error","Invalid request JSON"}});continue;}send(reader.request(doc.object()));
            }
        });
        send({{"ready",true}});return app.exec();
    }catch(const std::exception &e){fprintf(stderr,"AT-SPI: %s\n",e.what());return 1;}
}
