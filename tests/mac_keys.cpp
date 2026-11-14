// SPDX-License-Identifier: GPL-2.0-or-later
#include "platform/mac_keys.h"
#include "platform/input_session.h"
#include <QCoreApplication>
#include <cstdio>
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try{
        QSet<unsigned> pressed;
        Config cfg;InputSession session(cfg);int triggers=0;
        session.window=[]{return QJsonObject{{"id","window"},{"pid",42}};};
        session.emitEvent=[&](QString type,QString){if(type=="trigger")++triggers;};
        auto command=[&](bool down,qint64 time){
            if(down)pressed.insert(55);else pressed.remove(55);
            NativeKey key;key.code=29;key.down=down;key.up=!down;
            key.otherHeld=macOtherKeyHeld(55,down?kCGEventFlagMaskCommand|NX_DEVICELCMDKEYMASK:0,pressed);
            session.key(key,time);
        };
        // An unrelated key present only in Quartz's bitmap is deliberately not
        // an input: a released W/1 must not permanently block double Command.
        command(true,0);command(false,30);command(true,100);command(false,130);
        require(triggers==1,"Double Command rejected without observed companion");session.cancel();
        pressed.insert(13);command(true,200);command(false,230);command(true,300);command(false,330);
        require(triggers==1,"A genuinely held letter allowed double Command");
        pressed.remove(13);command(true,400);command(false,430);command(true,500);command(false,530);
        require(triggers==2,"Released letter kept blocking double Command");
        require(macOtherKeyHeld(55,NX_DEVICELCMDKEYMASK|NX_DEVICELALTKEYMASK,{}),"Already-held Option ignored");
        require(macOtherKeyHeld(55,NX_DEVICELCMDKEYMASK|NX_DEVICERCMDKEYMASK,{}),"Opposite Command ignored");
        require(!macOtherKeyHeld(55,NX_DEVICELCMDKEYMASK,{58}),"Missing modifier release overrode current flags");
        require(macOtherKeyHeld(59,NX_DEVICELCTLKEYMASK,{57}),"Physical Caps companion ignored");
        require(!macOtherKeyHeld(55,kCGEventFlagMaskAlphaShift,{}),"Caps Lock toggle mistaken for held key");
        puts("PASS: macOS trigger key edges, held chords, release recovery and modifier flags");return 0;
    }catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
