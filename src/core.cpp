// SPDX-License-Identifier: GPL-2.0-or-later
#include "core.h"
#include "platform/web_navigation.h"
#include <QJsonArray>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <toml.hpp>
unsigned AccessibilityCapabilities::interactionClass() const {
    return unsigned(invokable)|(unsigned(selectable)<<1)|(unsigned(editable)<<2)|(unsigned(adjustable)<<3)|(unsigned(focusable)<<4);
}
bool isClickCandidate(const AccessibilityCapabilities &c){
    return c.enabled&&c.visible&&(c.invokable||c.selectable||c.editable||c.adjustable);
}
Config Config::load(const QString &path){
    auto t=toml::parse_file(path.toStdString());Config c;
    auto text=[&](toml::node_view<toml::node> n,QString def){if(!n)return def;auto v=n.value<std::string>();require(bool(v),"TOML 문자열이 필요합니다");return QString::fromStdString(*v);};
    auto integer=[&](toml::node_view<toml::node> n,int def,int low,int high){if(!n)return def;auto v=n.value<int64_t>();require(v&&*v>=low&&*v<=high,QString("TOML 정수 범위: %1..%2").arg(low).arg(high));return int(*v);};
#ifdef Q_OS_MACOS
    const QString platform="macos",expectedTrigger="double_cmd";c.triggerLabel="Cmd";
#elif defined(Q_OS_WIN)
    const QString platform="windows",expectedTrigger="double_ctrl";
#else
    const QString platform="linux",expectedTrigger="double_ctrl";
#endif
    // Top-level trigger remains a Linux/Windows-compatible default for existing
    // configs; the macOS default is always Cmd unless explicitly overridden here.
    QString globalTrigger=text(t["trigger"],"double_ctrl");
    require(globalTrigger=="double_ctrl"||globalTrigger=="double_cmd"||(globalTrigger=="ctrl_shift"||globalTrigger=="ctrl_capslock"),"trigger 값 오류");
    auto platformTrigger=t["platform"][platform.toStdString()]["trigger"];
    QString trigger=text(platformTrigger,
#ifdef Q_OS_MACOS
                         (globalTrigger=="ctrl_shift"||globalTrigger=="ctrl_capslock")?globalTrigger:expectedTrigger
#else
                         text(t["trigger"],expectedTrigger)
#endif
    );
    require(trigger==expectedTrigger||trigger=="ctrl_shift"||trigger=="ctrl_capslock","이 OS의 trigger는 "+expectedTrigger+" 또는 ctrl_shift/ctrl_capslock이어야 합니다");
    c.trigger=trigger;
    if(auto n=t["web"]["auto_navigation"]){require(n.is_boolean(),"web.auto_navigation은 참/거짓이어야 합니다");auto v=n.value<bool>();c.webAuto=*v;}
    c.alphabet=text(t["alphabet"],c.alphabet).toLower();QSet<QChar> chars;
    for(auto ch:c.alphabet){require(ch>='a'&&ch<='z'&&!chars.contains(ch),"alphabet은 중복 없는 영문자여야 합니다");chars.insert(ch);}
    require(c.alphabet.size()>=2,"alphabet은 두 글자 이상이어야 합니다");
    c.side=text(t["ctrl_side"],c.side);require(QStringList{"left","right","either"}.contains(c.side),"ctrl_side 값 오류");
    c.tapMs=integer(t["timing"]["double_tap_ms"],c.tapMs,100,1000);
    c.holdMs=integer(t["timing"]["max_hold_ms"],c.holdMs,50,1000);
    c.timeoutMs=integer(t["timing"]["recognition_timeout_ms"],c.timeoutMs,100,10000);
    c.up=text(t["scroll"]["up"],c.up);c.down=text(t["scroll"]["down"],c.down);
    for(auto k:{c.up,c.down})require(k.size()==1&&k[0]>='a'&&k[0]<='z',"스크롤 키는 소문자 한 글자여야 합니다");
    bool inheritScroll=validWebBindings(c.up,c.down,"x","q");
    c.webUp=text(t["web"]["up"],inheritScroll?c.up:c.webUp).toLower();c.webDown=text(t["web"]["down"],inheritScroll?c.down:c.webDown).toLower();
    c.webClose=text(t["web"]["close"],c.webClose).toLower();c.webBack=text(t["web"]["back"],c.webBack).toLower();
    QSet<QString> usedWebKeys{c.webUp,c.webDown,c.webClose,c.webBack};
    auto tabKey=[&](const char *name,const QString &preferred){auto node=t["web"][name];auto key=text(node,preferred).toLower();
        // Preserve existing custom bindings when new default tab keys collide.
        if(!node&&usedWebKeys.contains(key))for(auto letter:QString("wetryuiopasghjklzcvbnmdfqx"))if(!usedWebKeys.contains(QString(letter))){key=QString(letter);break;}
        usedWebKeys.insert(key);return key;};
    c.webPrevTab=tabKey("prev_tab",c.webPrevTab);c.webNextTab=tabKey("next_tab",c.webNextTab);c.webReopen=tabKey("reopen_tab",c.webReopen);c.webReload=tabKey("reload",c.webReload);
    require(validWebBindings(c.webUp,c.webDown,c.webClose,c.webBack,c.webPrevTab,c.webNextTab,c.webReopen,c.webReload),"웹 단축키 여덟 개는 중복 없는 영문자 한 글자씩 지정하세요");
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
QVector<Target> cleanAndAssign(QVector<Target> targets,const QString &configuredAlphabet){
    auto alphabet=configuredAlphabet;
    require(alphabet.size()>=2,"힌트 문자는 두 글자 이상이어야 합니다");
    auto area=[](const Target &t){return t.box.width()*t.box.height();};
    std::sort(targets.begin(),targets.end(),[&](auto &a,auto &b){if(a.ancestors.size()!=b.ancestors.size())return a.ancestors.size()<b.ancestors.size();if(area(a)!=area(b))return area(a)>area(b);return a.id<b.id;});
    QVector<Target> result;
    for(auto &t:targets){if(t.box.isEmpty()||!std::isfinite(t.box.x())||!std::isfinite(t.box.y())||!std::isfinite(area(t)))continue;bool duplicate=false;
        for(auto &p:result){if(p.kind!=t.kind)continue;auto r=t.box.intersected(p.box);double overlap=r.width()*r.height();double iou=overlap/std::max(1.,area(t)+area(p)-overlap);
            if((p.role=="table row"&&t.role=="table cell"&&!t.ancestors.isEmpty()&&t.ancestors.last()==p.id)||iou>.92||(t.ancestors.contains(p.id)&&t.role==p.role&&!t.name.trimmed().isEmpty()&&t.name.trimmed()==p.name.trimmed())){duplicate=true;break;}}
        if(!duplicate)result.append(t);
    }
    std::sort(result.begin(),result.end(),[](auto &a,auto &b){auto y1=qRound(a.box.y()/8),y2=qRound(b.box.y()/8);if(y1!=y2)return y1<y2;if(a.box.x()!=b.box.x())return a.box.x()<b.box.x();return a.id<b.id;});
    int width=1;qsizetype capacity=alphabet.size();while(capacity<result.size()){capacity*=alphabet.size();++width;}
    for(qsizetype i=0;i<result.size();++i){auto n=i;QString s(width,alphabet[0]);for(int j=width-1;j>=0;--j){s[j]=alphabet[n%alphabet.size()];n/=alphabet.size();}result[i].code=s;}
    return result;
}

QVector<Target> assignWebTargets(QVector<Target> page,QVector<Target> browser,const QString &configuredAlphabet){
    auto alphabet=configuredAlphabet;require(alphabet.size()>=3,"웹 우선 힌트는 세 글자 이상 필요합니다");
    auto reserved=alphabet.back();auto pageAlphabet=alphabet;pageAlphabet.chop(1);
    auto result=cleanAndAssign(page,alphabet);int width=1;qsizetype capacity=pageAlphabet.size();while(capacity<result.size()){capacity*=alphabet.size();++width;}
    for(qsizetype i=0;i<result.size();++i){auto n=i;QString code(width,alphabet[0]);for(int j=width-1;j>0;--j){code[j]=alphabet[n%alphabet.size()];n/=alphabet.size();}code[0]=pageAlphabet[n];result[i].code=code;}
    auto controls=cleanAndAssign(browser,alphabet);
    for(auto &target:controls){target.code.prepend(reserved);result.append(target);}return result;
}

#include <QSaveFile>
#include <QTemporaryDir>
#include <QFile>
#include <sstream>
void saveConfig(const QString &path,const Config &c){
    auto table=toml::parse_file(path.toStdString());
    auto group=[](toml::table &parent,const char *name)->toml::table &{if(!parent[name].is_table())parent.insert_or_assign(name,toml::table{});return *parent[name].as_table();};
    auto &web=group(table,"web");web.insert_or_assign("auto_navigation",c.webAuto);
    web.insert_or_assign("up",c.webUp.toStdString());web.insert_or_assign("down",c.webDown.toStdString());
    web.insert_or_assign("close",c.webClose.toStdString());web.insert_or_assign("back",c.webBack.toStdString());
    web.insert_or_assign("prev_tab",c.webPrevTab.toStdString());web.insert_or_assign("next_tab",c.webNextTab.toStdString());web.insert_or_assign("reopen_tab",c.webReopen.toStdString());web.insert_or_assign("reload",c.webReload.toStdString());
    table.insert_or_assign("alphabet",c.alphabet.toStdString());table.insert_or_assign("ctrl_side",c.side.toStdString());
#ifdef Q_OS_MACOS
    const char *platform="macos";
#elif defined(Q_OS_WIN)
    const char *platform="windows";
#else
    const char *platform="linux";
#endif
    group(group(table,"platform"),platform).insert_or_assign("trigger",c.trigger.toStdString());
    auto &timing=group(table,"timing");timing.insert_or_assign("double_tap_ms",c.tapMs);timing.insert_or_assign("max_hold_ms",c.holdMs);timing.insert_or_assign("recognition_timeout_ms",c.timeoutMs);
    auto &scroll=group(table,"scroll");scroll.insert_or_assign("up",c.up.toStdString());scroll.insert_or_assign("down",c.down.toStdString());scroll.insert_or_assign("steps",c.steps);
    auto &appearance=group(table,"appearance");appearance.insert_or_assign("font_size",c.fontSize);appearance.insert_or_assign("padding_x",c.paddingX);appearance.insert_or_assign("padding_y",c.paddingY);appearance.insert_or_assign("matched_opacity",c.matchedOpacity);appearance.insert_or_assign("scroll_border_width",c.borderWidth);appearance.insert_or_assign("click_color",c.clickColor.name(QColor::HexArgb).toStdString());appearance.insert_or_assign("scroll_color",c.scrollColor.name(QColor::HexArgb).toStdString());
    std::ostringstream out;out<<table;auto bytes=QByteArray::fromStdString(out.str())+'\n';
    QTemporaryDir temp;require(temp.isValid(),"설정 검증용 임시 폴더 생성 실패");auto verify=temp.filePath("config.toml");QFile candidate(verify);require(candidate.open(QIODevice::WriteOnly),"설정 검증 파일 열기 실패");require(candidate.write(bytes)==bytes.size(),"설정 검증 파일 쓰기 실패");candidate.close();Config::load(verify);
    QSaveFile file(path);require(file.open(QIODevice::WriteOnly),"설정 파일 열기 실패: "+path);require(file.write(bytes)==bytes.size(),"설정 파일 쓰기 실패");require(file.commit(),"설정 파일 저장 실패");
}
