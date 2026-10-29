// SPDX-License-Identifier: GPL-2.0-or-later
#include "platform/mac_scroll.h"
#include "platform/mac_window.h"
#include <QCoreApplication>
#include <cstdio>
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try{
        QRectF focused{295,27,2066,1415};
        require(matchesMacWindowFrame(focused,focused),"Focused main window rejected");
        require(!matchesMacWindowFrame(focused,{294,1421,308,22}),"Chrome status bubble selected as focused window");
        require(matchesMacWindowFrame({100,200,180,90},{100,200,180,90}),"Small focused dialog rejected by size");
        require(!matchesMacWindowFrame(focused,{295,27,2066,1400}),"Resized window matched stale focus");
        CFRef<CGEventSourceRef> source(CGEventSourceCreate(kCGEventSourceStatePrivate));require(bool(source),"Private event source unavailable");
        for(auto unit:{kCGScrollEventUnitLine,kCGScrollEventUnitPixel})for(int amount:{-19,5,19}){
            auto event=macWebWheelEvent(source.get(),{875,400},amount,unit);require(bool(event),"Wheel event missing");
            require(CGEventGetType(event.get())==kCGEventScrollWheel,"Web scrolling generated mouse motion");
            auto point=CGEventGetLocation(event.get());require(point.x==875&&point.y==400,"Wheel dispatch lost the validated point");
            require(CGEventGetFlags(event.get())==0&&CGEventGetIntegerValueField(event.get(),kCGEventSourceUserData)==0x47495649,"Wheel inherited user modifiers or lost event ownership");
            require(CGEventGetIntegerValueField(event.get(),kCGScrollWheelEventIsContinuous)==(unit==kCGScrollEventUnitPixel),"Tap/held wheel units were mixed");
        }
        // Events are inspected in memory, never posted to the user's desktop.
        puts("PASS: tap/held web wheel event type, location, units, modifiers and ownership; no input posted");return 0;
    }catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
