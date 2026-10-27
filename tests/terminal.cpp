// SPDX-License-Identifier: GPL-2.0-or-later
#include "platform/terminal_targets.h"
#include <QCoreApplication>
#include <cstdio>
int main(int argc,char **argv){QCoreApplication app(argc,argv);try{
    QJsonObject window{{"id","window-a"},{"pid",42},{"app","com.mitchellh.ghostty"},{"box",rectToJson({-1200,40,800,630})},{"clientBox",rectToJson({-1200,70,800,600})}};
    auto target=terminalViewport(window);require(target&&target->kind=="scroll"&&target->box==QRectF(-1200,70,800,600),"Native terminal viewport missing or includes decoration");
    require(matchesTerminalViewport(window,*target),"Own viewport failed validation");
    auto changed=window;changed["id"]="window-b";require(!matchesTerminalViewport(changed,*target),"Another window passed validation");
    changed=window;changed["pid"]=43;require(!matchesTerminalViewport(changed,*target),"Another process passed validation");
    changed=window;changed["clientBox"]=rectToJson({-1200,70,400,600});require(!matchesTerminalViewport(changed,*target),"Resized viewport passed validation");
    changed=window;changed["app"]="unknown";require(!terminalViewport(changed),"Unknown app was guessed to be a terminal");
    changed=window;changed["popup"]=true;require(!terminalViewport(changed),"Popup was treated as terminal content");
    changed=window;changed["clientBox"]=rectToJson({0,0,800,600});require(!terminalViewport(changed),"Viewport outside window accepted");
    puts("PASS: native terminal viewport, decoration exclusion, stale windows/processes, resize and popup rejection");return 0;
}catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
