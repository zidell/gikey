// SPDX-License-Identifier: GPL-2.0-or-later
#include "platform/decoration_targets.h"
#include <QCoreApplication>
#include <cstdio>
int main(int argc,char **argv){QCoreApplication app(argc,argv);try{
    Target button;button.id="native-decoration:window-a:close";button.role="title bar button";button.box={-430,40,24,24};
    QJsonObject window{{"id","window-a"},{"pid",42},{"box",rectToJson({-1200,40,800,630})},{"clientBox",rectToJson({-1200,70,800,600})},{"decorationTargets",QJsonArray{button.json()}}};
    require(decorationTargets(window).size()==1,"Visible native button missing");
    require(matchesDecorationTarget(window,button),"Own button rejected");
    auto changed=window;changed["id"]="window-b";require(!matchesDecorationTarget(changed,button),"Stale window accepted");
    changed=window;changed["popup"]=true;require(decorationTargets(changed).isEmpty(),"Obscured title bar accepted");
    changed=window;changed["menu"]=true;require(decorationTargets(changed).isEmpty(),"Popup decoration accepted");
    auto moved=button;moved.box.translate(-30,0);changed=window;changed["decorationTargets"]=QJsonArray{moved.json()};require(!matchesDecorationTarget(changed,button),"Moved button accepted");
    auto invalid=button;invalid.box.moveTop(80);changed=window;changed["decorationTargets"]=QJsonArray{invalid.json()};require(decorationTargets(changed).isEmpty(),"Client content treated as decoration");
    invalid=button;invalid.box.moveLeft(-1300);changed["decorationTargets"]=QJsonArray{invalid.json()};require(decorationTargets(changed).isEmpty(),"Outside frame accepted");
    invalid=button;invalid.kind="scroll";changed["decorationTargets"]=QJsonArray{invalid.json()};require(decorationTargets(changed).isEmpty(),"Decoration scrolling accepted");
    auto merged=withDecorationTargets({{"targets",QJsonArray{QJsonObject{{"id","content"}}}}},window);
    require(merged["targets"].toArray().size()==2,"Content targets lost when merging");
    auto assigned=cleanAndAssign(decorationTargets(window),"qwer");require(assigned.size()==1&&assigned[0].code=="q","Decoration hint not assigned");
    puts("PASS: decoration targets, merge, hint assignment, stale window/position and boundary rejection");return 0;
}catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}}
