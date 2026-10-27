// SPDX-License-Identifier: GPL-2.0-or-later
#include "core.h"
#include "tap_detector.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QSet>
#include <cstdio>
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
        for(int count:{0,1,12,13,144,145,1728}){
            QVector<Target> input;for(int i=0;i<count;++i)input.append(target(QString::number(i),"button",QString::number(i),QRectF(i*20,0,10,10)));
            auto output=cleanAndAssign(input,"qwerasdfzxcv");check(output.size()==count,"candidate count changed");QSet<QString> codes;QSet<int> lengths;
            for(auto &t:output){codes.insert(t.code);lengths.insert(t.code.size());}check(codes.size()==count&&lengths.size()<=1,"code collision or prefix ambiguity");
        }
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
        write("trigger='double_ctrl'\nalphabet='qwerasdfzxcv'\n[scroll]\nup='d'\ndown='f'\n[appearance]\nfont_size=10\nmatched_opacity=0.3\n");
        auto config=Config::load(path);check(config.fontSize==10&&config.up=="d"&&config.down=="f","config defaults failed");
        for(auto invalid:{"alphabet='qq'","trigger='v'","ctrl_side='both'","[appearance]\nmatched_opacity=2","[appearance]\nfont_size=true"}){write(invalid);bool failed=false;try{Config::load(path);}catch(...){failed=true;}check(failed,"invalid TOML accepted");}
        write("trigger='double_ctrl'\nalphabet='qwerasdfzxcv'\ncustom='keep me'\n[scroll]\nup='d'\ndown='f'\n");
        auto edited=Config::load(path);edited.fontSize=8;edited.clickColor=QColor("#ff112233");saveConfig(path,edited);auto saved=Config::load(path);check(saved.fontSize==8&&saved.clickColor==edited.clickColor,"config roundtrip failed");
        QFile read(path);read.open(QIODevice::ReadOnly);auto before=read.readAll();read.close();check(before.contains("keep me"),"unknown config key lost");edited.alphabet="qq";bool rejected=false;try{saveConfig(path,edited);}catch(...){rejected=true;}read.open(QIODevice::ReadOnly);check(rejected&&read.readAll()==before,"invalid save changed original config");
        puts("PASS: TOML defaults, D/F modes, atomic settings save and unknown key preservation");return 0;
    }catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
