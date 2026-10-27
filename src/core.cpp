// SPDX-License-Identifier: GPL-2.0-or-later
#include "core.h"
#include <QJsonArray>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <toml.hpp>
Config Config::load(const QString &path){
    auto t=toml::parse_file(path.toStdString());Config c;
    auto text=[&](toml::node_view<toml::node> n,QString def){if(!n)return def;auto v=n.value<std::string>();require(bool(v),"TOML 문자열이 필요합니다");return QString::fromStdString(*v);};
    auto integer=[&](toml::node_view<toml::node> n,int def,int low,int high){if(!n)return def;auto v=n.value<int64_t>();require(v&&*v>=low&&*v<=high,QString("TOML 정수 범위: %1..%2").arg(low).arg(high));return int(*v);};
    require(text(t["trigger"],"double_ctrl")=="double_ctrl","trigger는 double_ctrl이어야 합니다");
    c.alphabet=text(t["alphabet"],c.alphabet).toLower();QSet<QChar> chars;
    for(auto ch:c.alphabet){require(ch>='a'&&ch<='z'&&!chars.contains(ch),"alphabet은 중복 없는 영문자여야 합니다");chars.insert(ch);}
    require(chars.size()>=2,"alphabet은 두 글자 이상이어야 합니다");
    c.side=text(t["ctrl_side"],c.side);require(QStringList{"left","right","either"}.contains(c.side),"ctrl_side 값 오류");
    c.tapMs=integer(t["timing"]["double_tap_ms"],c.tapMs,100,1000);
    c.holdMs=integer(t["timing"]["max_hold_ms"],c.holdMs,50,1000);
    c.timeoutMs=integer(t["timing"]["recognition_timeout_ms"],c.timeoutMs,100,10000);
    c.up=text(t["scroll"]["up"],c.up);c.down=text(t["scroll"]["down"],c.down);
    for(auto k:{c.up,c.down})require(k.size()==1&&k[0]>='a'&&k[0]<='z',"스크롤 키는 소문자 한 글자여야 합니다");
    require(c.up!=c.down,"스크롤 키가 서로 같을 수 없습니다");c.steps=integer(t["scroll"]["steps"],c.steps,1,20);
    c.fontSize=integer(t["appearance"]["font_size"],c.fontSize,6,40);
    c.paddingX=integer(t["appearance"]["padding_x"],c.paddingX,0,30);c.paddingY=integer(t["appearance"]["padding_y"],c.paddingY,0,30);
    c.borderWidth=integer(t["appearance"]["scroll_border_width"],c.borderWidth,1,10);
    if(auto n=t["appearance"]["matched_opacity"]){auto v=n.value<double>();require(v&&*v>=0&&*v<=1,"matched_opacity 범위: 0..1");c.matchedOpacity=*v;}
    c.clickColor=QColor(text(t["appearance"]["click_color"],c.clickColor.name()));c.scrollColor=QColor(text(t["appearance"]["scroll_color"],c.scrollColor.name()));
    require(c.clickColor.isValid()&&c.scrollColor.isValid(),"힌트 색상 값 오류");return c;
}
QRectF rectFromJson(const QJsonValue &v){auto a=v.toArray();return a.size()==4?QRectF(a[0].toDouble(),a[1].toDouble(),a[2].toDouble(),a[3].toDouble()):QRectF();}
QJsonArray rectToJson(const QRectF &r){return {r.x(),r.y(),r.width(),r.height()};}
QJsonObject Target::json() const {
    QJsonArray a;for(auto &id:ancestors)a.append(id);
    return {{"id",id},{"role",role},{"name",name},{"kind",kind},{"code",code},{"box",rectToJson(box)},{"ancestors",a}};
}
Target Target::fromJson(const QJsonObject &o){
    Target t;t.id=o["id"].toString();t.role=o["role"].toString();t.name=o["name"].toString();t.kind=o["kind"].toString("click");t.code=o["code"].toString();t.box=rectFromJson(o["box"]);
    for(auto a:o["ancestors"].toArray())t.ancestors.append(a.toString());return t;
}
QRectF clipToViewport(const QRectF &element,const QRectF &parentClip){return element.intersected(parentClip);}
QVector<Target> cleanAndAssign(QVector<Target> targets,const QString &alphabet){
    auto area=[](const Target &t){return t.box.width()*t.box.height();};
    std::sort(targets.begin(),targets.end(),[&](auto &a,auto &b){if(a.ancestors.size()!=b.ancestors.size())return a.ancestors.size()<b.ancestors.size();if(area(a)!=area(b))return area(a)>area(b);return a.id<b.id;});
    QVector<Target> result;
    for(auto &t:targets){if(t.box.isEmpty()||!std::isfinite(t.box.x())||!std::isfinite(t.box.y())||!std::isfinite(area(t)))continue;bool duplicate=false;
        for(auto &p:result){if(p.kind!=t.kind)continue;auto r=t.box.intersected(p.box);double overlap=r.width()*r.height();double iou=overlap/std::max(1.,area(t)+area(p)-overlap);
            if(iou>.92||(t.ancestors.contains(p.id)&&t.role==p.role&&!t.name.trimmed().isEmpty()&&t.name.trimmed()==p.name.trimmed())){duplicate=true;break;}}
        if(!duplicate)result.append(t);
    }
    std::sort(result.begin(),result.end(),[](auto &a,auto &b){auto y1=qRound(a.box.y()/8),y2=qRound(b.box.y()/8);if(y1!=y2)return y1<y2;if(a.box.x()!=b.box.x())return a.box.x()<b.box.x();return a.id<b.id;});
    int width=1;qsizetype capacity=alphabet.size();while(capacity<result.size()){capacity*=alphabet.size();++width;}
    for(qsizetype i=0;i<result.size();++i){auto n=i;QString s(width,alphabet[0]);for(int j=width-1;j>=0;--j){s[j]=alphabet[n%alphabet.size()];n/=alphabet.size();}result[i].code=s;}
    return result;
}
