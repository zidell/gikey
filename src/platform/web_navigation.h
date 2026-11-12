// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QRectF>
#include <QStringList>
#include <QSet>
#include <QUrl>
inline bool validWebBindings(const QString &up,const QString &down,const QString &close,const QString &back,const QString &prevTab="w",const QString &nextTab="e",const QString &reopen="t",const QString &reload="r"){
    QSet<QString> keys;for(auto key:{up,down,close,back,prevTab,nextTab,reopen,reload}){if(key.size()!=1||key[0]<'a'||key[0]>'z'||keys.contains(key))return false;keys.insert(key);}return true;
}
enum class WebKeyAction { None, Up, Down, Close, Back, PrevTab, NextTab, Reopen, Reload };
inline WebKeyAction webKeyAction(const QString &key,const QString &up="d",const QString &down="f",const QString &close="x",const QString &back="q",const QString &prevTab="w",const QString &nextTab="e",const QString &reopen="t",const QString &reload="r"){
    if(key==close)return WebKeyAction::Close;
    if(key==back)return WebKeyAction::Back;
    if(key==prevTab)return WebKeyAction::PrevTab;
    if(key==nextTab)return WebKeyAction::NextTab;
    if(key==reopen)return WebKeyAction::Reopen;
    if(key==reload)return WebKeyAction::Reload;
    if(key==up)return WebKeyAction::Up;
    if(key==down)return WebKeyAction::Down;
    return WebKeyAction::None;
}
inline bool webScrollKey(const QString &key,const QString &up="d",const QString &down="f",const QString &close="x",const QString &back="q",const QString &prevTab="w",const QString &nextTab="e",const QString &reopen="t",const QString &reload="r"){
    auto action=webKeyAction(key,up,down,close,back,prevTab,nextTab,reopen,reload);return action==WebKeyAction::Up||action==WebKeyAction::Down;
}
struct WebShortcut { QString key;bool control=false,shift=false,alt=false,command=false; };
inline WebShortcut macWebShortcut(WebKeyAction action){
    switch(action){
    case WebKeyAction::Close:return {"w",false,false,false,true};
    case WebKeyAction::Back:return {"[",false,false,false,true};
    case WebKeyAction::PrevTab:return {"tab",true,true,false,false};
    case WebKeyAction::NextTab:return {"tab",true,false,false,false};
    case WebKeyAction::Reopen:return {"t",false,true,false,true};
    case WebKeyAction::Reload:return {"r",false,false,false,true};
    default:return {};
    }
}
inline WebShortcut linuxWebShortcut(WebKeyAction action){
    switch(action){
    case WebKeyAction::Close:return {"w",true,false,false};
    case WebKeyAction::Back:return {"left",false,false,true};
    case WebKeyAction::PrevTab:return {"tab",true,true,false};
    case WebKeyAction::NextTab:return {"tab",true,false,false};
    case WebKeyAction::Reopen:return {"t",true,true,false};
    case WebKeyAction::Reload:return {"r",true,false,false};
    default:return {};
    }
}
// Scroll intent is state, not a backlog of wheel requests. Keep the original
// physical letters separately so an editor recheck can still replay real typing.
struct PendingWebCommand {
    QString key,scrollKey,originalText;
    void clear(){key.clear();scrollKey.clear();originalText.clear();}
    void begin(const QString &value,bool scroll,bool physical=true){key=value;scrollKey=scroll?value:QString();originalText=physical?value:QString();}
    bool isScroll() const{return !scrollKey.isEmpty();}
    void redirectScroll(const QString &value){scrollKey=value;originalText+=value;}
    QString effective(const QString &heldKey) const {
        if(!isScroll())return key;
        return heldKey;
    }
};
// Keep rapid keystrokes in order until a fresh focus check classifies them.
// Confirmed commands never enter the text replay path; editor fallback replays all.
class WebInputQueue {
    QString keys;
public:
    void append(const QString &key){keys+=key;}
    void clear(){keys.clear();}
    bool isEmpty() const{return keys.isEmpty();}
    QString takeText(bool all,const QString &up="d",const QString &down="f",const QString &close="x",const QString &back="q",const QString &prevTab="w",const QString &nextTab="e",const QString &reopen="t",const QString &reload="r"){
        int count=0;while(count<keys.size()&&(all||webKeyAction(keys.mid(count,1),up,down,close,back,prevTab,nextTab,reopen,reload)==WebKeyAction::None))++count;
        auto text=keys.left(count);keys.remove(0,count);return text;
    }
    QString takeScrollRun(const QString &up="d",const QString &down="f",const QString &close="x",const QString &back="q",const QString &prevTab="w",const QString &nextTab="e",const QString &reopen="t",const QString &reload="r"){
        int count=0;while(count<keys.size()&&webScrollKey(keys.mid(count,1),up,down,close,back,prevTab,nextTab,reopen,reload))++count;
        auto result=keys.left(count);keys.remove(0,count);return result;
    }
    QString takeCommand(const QString &up="d",const QString &down="f",const QString &close="x",const QString &back="q",const QString &prevTab="w",const QString &nextTab="e",const QString &reopen="t",const QString &reload="r"){
        auto key=keys.left(1);if(key.isEmpty()||webKeyAction(key,up,down,close,back,prevTab,nextTab,reopen,reload)==WebKeyAction::None)return {};
        keys.remove(0,1);return key;
    }
};
// Chromium identity is descriptive only; web-mode eligibility is determined
// by the focused accessible document, not an application-name allowlist.
inline bool chromiumWebIdentity(const QString &identity){
    const auto app=identity.toLower();
    if(QStringList{"google-chrome","google-chrome-stable","chromium","chromium-browser","com.google.chrome","org.chromium.chromium","chrome.exe","chromium.exe"}.contains(app))return true;
    // Chromium --app/PWA windows use chrome-<app-id>-<profile> as their
    // Wayland app ID. This is only discovery: document ancestry, URL and
    // editable focus must still pass the same checks as a browser tab.
    if(app.startsWith("chrome-")&&app.size()>7&&app.lastIndexOf('-')>7&&app.lastIndexOf('-')<app.size()-1)return true;
    for(auto prefix:{QString("com.google.chrome.app."),QString("org.chromium.chromium.app.")})if(app.startsWith(prefix)&&app.size()>prefix.size())return true;
    return false;
}
inline bool supportedWebBrowser(const QJsonObject &window){
    // Terminals cannot expose a web document. Exclude them before any
    // accessibility IPC, independently of native terminal hint support.
    const auto app=window["app"].toString().trimmed().toLower();
    if(QStringList{"org.kde.konsole","konsole","org.gnome.terminal","gnome-terminal","gnome-terminal-server",
        "org.gnome.console","org.gnome.ptyxis","com.mitchellh.ghostty","ghostty","org.gikey.ghostty",
        "com.github.wez.wezterm","org.wezfurlong.wezterm","wezterm","wezterm-gui.exe",
        "com.apple.terminal","com.googlecode.iterm2","io.alacritty","alacritty","alacritty.exe",
        "net.kovidgoyal.kitty","kitty","windowsterminal.exe","openconsole.exe","conhost.exe"}.contains(app))return false;
    // Discover web views in browsers and embedded apps alike. This only
    // permits a read-only query; document ancestry, URL, editable focus,
    // geometry and hit testing must all pass before any key is captured.
    return !app.isEmpty()
        &&!window["menu"].toBool()&&!window["popup"].toBool();
}
inline bool webTextFocus(const QString &role,bool editable){return editable||QStringList{"entry","password text","combo box","spin button"}.contains(role);}
inline bool webBodyFocus(const QString &role){
    return QStringList{"document web","link","paragraph","static","text","section","heading","image","push button","push button menu","button","toggle button","check box","radio button","page tab","slider","panel","grouping","list","list item","table","table row","table cell","article","caption","label","embedded"}.contains(role);
}
inline bool webPageUrl(const QString &value){auto url=QUrl(value);return url.isValid()&&QStringList{"http","https","file"}.contains(url.scheme().toLower());}
inline bool webContextSafe(const QJsonObject &context,const QRectF &client){
    auto coordinates=context["viewport"].toArray();auto box=coordinates.size()==4?QRectF(coordinates[0].toDouble(),coordinates[1].toDouble(),coordinates[2].toDouble(),coordinates[3].toDouble()):QRectF();auto point=context["scrollPoint"].toArray();
    return point.size()==2&&box.contains(QPointF(point[0].toDouble(),point[1].toDouble()))&&context["safe"].toBool()&&!context["focus"].toString().isEmpty()&&!context["document"].toString().isEmpty()&&!box.isEmpty()&&client.contains(box)&&box.width()>=100&&box.height()>=100;
}
// A transient accessibility update is not evidence that the user left the
// document. Retain only the short-lived capture lease; every action still
// requires a fresh body/input classification before execution or text replay.
inline bool transientWebContext(const QJsonObject &context){
    return !context["textInput"].toBool()&&(context.contains("error")||QStringList{"focus-changing","hidden-node","scroll-target-changing"}.contains(context["reason"].toString()));
}
inline bool sameWebContext(const QJsonObject &a,const QJsonObject &b){
    return a["safe"].toBool()&&b["safe"].toBool()&&a["focus"]==b["focus"]&&a["document"]==b["document"]&&a["viewport"]==b["viewport"]&&a["scrollPoint"]==b["scrollPoint"];
}

// Keys already owned by Gikey may overlap during rolling single-key commands;
// a real modifier or other unowned key must keep its normal application chord.
template<class Keys> inline bool webUnmodified(const Keys &pressed,const QSet<unsigned> &owned,unsigned current=0){
    for(auto code:pressed)if(code!=current&&!owned.contains(code))return false;return true;
}
enum class WebDisposition { Execute, ReplayText, Drop };
inline WebDisposition webDisposition(const QJsonObject &previous,const QJsonObject &current,const QRectF &client,bool freshSameWindow){
    if(!freshSameWindow)return WebDisposition::Drop;
    if(current["textInput"].toBool())return WebDisposition::ReplayText;
    if(previous["safe"].toBool()&&webContextSafe(current,client))return WebDisposition::Execute;
    return WebDisposition::Drop;
}

enum class WebCapture { Pass, Command, Defer };
inline WebCapture webCapture(bool armed,bool transitioning,bool bound,bool plain,bool sameWindow){
    if(!plain||!sameWindow)return WebCapture::Pass;
    if(transitioning)return WebCapture::Defer;
    return armed&&bound?WebCapture::Command:WebCapture::Pass;
}
