// SPDX-License-Identifier: GPL-2.0-or-later
#include "core.h"
#include "tap_detector.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QSet>
#include <cstdio>
#include <algorithm>
static void check(bool value,const char *message){if(!value)throw std::runtime_error(message);}
static Target target(QString id,QString role,QString name,QRectF box,QStringList ancestors={}){Target t;t.id=id;t.role=role;t.name=name;t.box=box;t.ancestors=ancestors;return t;}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try{
        // Exercise the same detector compiled into the KWin filter.
        TapDetector d;auto tap=[&](unsigned key,int t){check(!d.key(key,true,false,false,t),"press fired trigger");return d.key(key,false,true,false,t+40);};
        check(!tap(29,0)&&tap(29,150),"default double Ctrl failed");
        check(!tap(29,300)&&!tap(29,900),"slow taps triggered");
        d.reset();check(!tap(29,0)&&!tap(97,150),"mixed sides triggered");
        d.reset();d.key(29,true,false,false,0);d.key(46,true,false,true,10);d.key(46,false,true,true,20);check(!d.key(29,false,true,false,40),"Ctrl+C triggered");
        check(!tap(29,100)&&tap(29,240),"fresh pair after chord failed");
        d.reset();d.key(29,true,false,false,0);check(!d.key(29,false,true,false,250)&&!tap(29,300),"long hold triggered");
        d.reset();d.key(29,true,false,false,0);check(!d.key(29,false,false,false,100)&&!d.key(29,false,true,false,120),"repeat triggered");
        d.reset();d.key(29,true,false,true,0);check(!d.key(29,false,true,false,40)&&!tap(29,100),"held key triggered");
        d.reset();d.side=2;check(!tap(29,0)&&!tap(29,120)&&!tap(97,240)&&tap(97,360),"side restriction failed");
        puts("PASS: double Ctrl timing, chords, repeats, held keys, side restriction");
        AccessibilityCapabilities custom;custom.enabled=custom.visible=true;custom.invokable=true;
        check(isClickCandidate(custom),"Custom-role element with a primary action was omitted");
        auto disabled=custom;disabled.enabled=false;check(!isClickCandidate(disabled),"Disabled action became a hint");
        auto hidden=custom;hidden.visible=false;check(!isClickCandidate(hidden),"Hidden action became a hint");
        AccessibilityCapabilities item;item.enabled=item.visible=true;item.selectable=true;
        check(isClickCandidate(item),"Selectable item without a button role was omitted");
        auto editable=item;editable.selectable=false;editable.editable=true;check(isClickCandidate(editable),"Editable element without an action was omitted");
        check(item.interactionClass()!=editable.interactionClass(),"Changed interaction capability could pass validation");
        AccessibilityCapabilities focus;focus.enabled=focus.visible=focus.focusable=true;
        check(!isClickCandidate(focus),"Focus support alone made static content clickable");
        focus.hasChildren=true;check(!isClickCandidate(focus),"Focusable structural container became a click hint");
        focus.hasChildren=false;focus.root=true;check(!isClickCandidate(focus),"Focusable root window became a click hint");
        auto actionableContainer=custom;actionableContainer.hasChildren=true;check(isClickCandidate(actionableContainer),"Container's explicit action was lost");
        AccessibilityCapabilities label;label.enabled=label.visible=true;check(!isClickCandidate(label),"Read-only static label became a click hint");
        puts("PASS: role-independent actions, selection, editing and focus-only/structural/static exclusions");
        for(int count:{0,1,12,13,144,145,1728}){
            QVector<Target> input;for(int i=0;i<count;++i)input.append(target(QString::number(i),"button",QString::number(i),QRectF(i*20,0,10,10)));
            auto output=cleanAndAssign(input,"qwerasdfzxcv");check(output.size()==count,"candidate count changed");QSet<QString> codes;QSet<int> lengths;
            for(auto &t:output){codes.insert(t.code);lengths.insert(t.code.size());}if(count>=12)check(std::any_of(output.cbegin(),output.cend(),[](const Target &t){return t.code.contains('x');}),"x missing from hint alphabet");check(codes.size()==count&&lengths.size()<=1,"code collision or prefix ambiguity");
        }
        QVector<Target> pageInput;for(int i=0;i<40;++i)pageInput.append(target("page"+QString::number(i),"link","link",QRectF(i*20,50,10,10)));
        auto first=assignWebTargets(pageInput,{},"aqwex");auto later=assignWebTargets(pageInput,{target("toolbar","button","Back",QRectF(0,0,20,20))},"aqwex");
        check(later.size()==first.size()+1,"Browser controls not appended");for(int i=0;i<first.size();++i)check(first[i].code==later[i].code,"Page hint reassigned after browser stage");
        for(auto &a:later)for(auto &b:later)if(a.id!=b.id)check(!a.code.startsWith(b.code),"Staged hints have prefix collision");
        auto xHints=cleanAndAssign({target("one","button","One",QRectF(0,0,10,10)),target("two","button","Two",QRectF(20,0,10,10))},"ax");check(xHints[1].code=="x","Single x hint not restored");
        check(std::any_of(first.cbegin(),first.cend(),[](const Target &t){return t.code.contains('x');}),"Staged page hints still exclude x");
        auto tab=target("tab","page tab","Report",QRectF(0,0,100,30));auto close=target("close","button","Close",QRectF(78,4,20,20),{"tab"});auto duplicate=close;duplicate.id="dupe";duplicate.ancestors.append("close");
        check(cleanAndAssign({duplicate,close,tab},"qw").size()==2,"tab close lost or duplicate kept");
        auto outer=target("outer","button","Save",QRectF(0,0,100,40));auto inner=target("inner","button","Save",QRectF(10,5,60,25),{"outer"});
        check(cleanAndAssign({inner,outer},"qw").size()==1,"nested action duplicated");
        auto row=target("row","table row","Report",QRectF(0,0,400,30));auto cell=target("cell","table cell","Report",QRectF(0,0,160,30),{"row"});
        auto checkbox=target("check","check box","Selected",QRectF(180,4,20,20),{"row","cell"});
        check(cleanAndAssign({row,cell,checkbox},"qw").size()==2,"row/cell duplicate or independent checkbox lost");
        auto folder=target("folder","tree item","Folder",QRectF(0,0,300,30));auto file=target("file","tree item","File",QRectF(20,32,280,30),{"folder"});
        check(cleanAndAssign({folder,file},"qw").size()==2,"Distinct nested tree items were collapsed");
        auto scroll=outer;scroll.id="scroll";scroll.kind="scroll";check(cleanAndAssign({outer,scroll},"qw").size()==2,"scroll collapsed into click");
        auto tabLabel=target("tab","page tab","Working",QRectF(0,0,100,30));
        check(matchesTargetLabel(tabLabel,"Done"),"Dynamic tab title invalidated the same tab");
        tabLabel.role="button";check(!matchesTargetLabel(tabLabel,"Done"),"Changed button label was accepted");
        puts("PASS: capacity boundaries, stable prefix-free codes, nested dedup and independent close/scroll");
        QRectF viewport(0,100,400,200);
        check(clipToViewport(QRectF(10,90,100,30),viewport)==QRectF(10,100,100,20),"partially visible target not clipped");
        check(clipToViewport(QRectF(10,310,100,30),viewport).isEmpty(),"offscreen row survived");
        check(clipToViewport(QRectF(10,20,100,30),viewport).isEmpty(),"row above viewport survived");
        auto nested=clipToViewport(QRectF(0,250,400,200),viewport);
        check(clipToViewport(QRectF(10,320,100,30),nested).isEmpty(),"nested viewport leaked target");
        check(clipToViewport(QRectF(10,20,100,30),QRectF()).isEmpty(),"empty ancestor expanded");
        puts("PASS: partial/offscreen/nested/empty viewport clipping");
        QTemporaryDir dir;auto path=dir.path()+"/config.toml";auto write=[&](QByteArray s){QFile f(path);check(f.open(QIODevice::WriteOnly|QIODevice::Truncate),"test file failed");f.write(s);f.close();};
        write("");auto defaults=Config::load(path);check(defaults.webAuto&&defaults.tapMs==400&&defaults.steps==5&&defaults.fontSize==10&&defaults.paddingX==4&&defaults.paddingY==4&&defaults.alphabet=="asdfqwerzxcv","Current preferences not used for missing config values");
        write("trigger='ctrl_shift'\n");auto chordConfig=Config::load(path);check(chordConfig.trigger=="ctrl_shift","Shared chord trigger rejected");
        saveConfig(path,chordConfig);check(Config::load(path).trigger=="ctrl_shift","Chord trigger save/load changed mode");
        write("trigger='ctrl_capslock'\n");auto capsConfig=Config::load(path);check(capsConfig.trigger=="ctrl_capslock","Caps+Ctrl trigger rejected");saveConfig(path,capsConfig);check(Config::load(path).trigger=="ctrl_capslock","Caps+Ctrl choice did not persist");
        write("trigger='double_ctrl'\nalphabet='qwerasdfzxcv'\n[scroll]\nup='d'\ndown='f'\n[appearance]\nfont_size=10\nmatched_opacity=0.3\n");
        auto config=Config::load(path);check(config.fontSize==10&&config.up=="d"&&config.down=="f","config defaults failed");
        write("[scroll]\nup='a'\ndown='s'\n");auto inherited=Config::load(path);check(inherited.webUp=="a"&&inherited.webDown=="s","Existing scroll preferences not inherited for missing web keys");
        write("[scroll]\nup='q'\ndown='s'\n");auto legacy=Config::load(path);check(legacy.up=="q"&&legacy.webUp=="d"&&legacy.webDown=="f","Legacy normal scroll conflicts broke web defaults");
        write("alphabet='ax'\n[scroll]\nup='x'\n");auto restoredX=Config::load(path);check(restoredX.alphabet=="ax"&&restoredX.up=="x","x is still reserved in configuration");
        write("[web]\nup='w'\ndown='e'\nclose='t'\nback='q'\n");auto migratedTabs=Config::load(path);check(migratedTabs.webUp=="w"&&migratedTabs.webDown=="e"&&migratedTabs.webClose=="t"&&migratedTabs.webPrevTab!="w"&&migratedTabs.webNextTab!="e"&&migratedTabs.webReopen!="t","New tab defaults overwrite existing custom keys");
        for(auto invalid:{"alphabet='qq'","alphabet='a'","[web]\nauto_navigation=1","[web]\nprev_tab='e'\nnext_tab='e'","[web]\nreload='f'","[web]\nauto_navigation=true\nup='q'\nback='q'","trigger='v'","ctrl_side='both'","[appearance]\nmatched_opacity=2","[appearance]\nfont_size=true"}){write(invalid);bool failed=false;try{Config::load(path);}catch(...){failed=true;}check(failed,"invalid TOML accepted");}
        write("trigger='double_ctrl'\nalphabet='qwerasdfzxcv'\ncustom='keep me'\n[scroll]\nup='d'\ndown='f'\n");
        auto edited=Config::load(path);edited.webAuto=true;edited.fontSize=8;edited.clickColor=QColor("#ff112233");saveConfig(path,edited);auto saved=Config::load(path);check(saved.webAuto&&saved.fontSize==8&&saved.clickColor==edited.clickColor,"config roundtrip failed");
        QFile read(path);read.open(QIODevice::ReadOnly);auto before=read.readAll();read.close();check(before.contains("keep me"),"unknown config key lost");edited.alphabet="qq";bool rejected=false;try{saveConfig(path,edited);}catch(...){rejected=true;}read.open(QIODevice::ReadOnly);check(rejected&&read.readAll()==before,"invalid save changed original config");
        puts("PASS: TOML defaults, D/F modes, atomic settings save and unknown key preservation");return 0;
    }catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
