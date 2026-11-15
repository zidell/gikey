// SPDX-License-Identifier: GPL-2.0-or-later
#include "platform/mac_scroll.h"
#include "platform/mac_window.h"
#include "platform/mac_event_source.h"
#include <QCoreApplication>
#include <mach/mach.h>
#include <cstdio>
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try{
        QRectF focused{295,27,2066,1415};
        require(matchesMacWindowFrame(focused,focused),"Focused main window rejected");
        require(!matchesMacWindowFrame(focused,{294,1421,308,22}),"Chrome status bubble selected as focused window");
        require(matchesMacWindowFrame({100,200,180,90},{100,200,180,90}),"Small focused dialog rejected by size");
        require(!matchesMacWindowFrame(focused,{295,27,2066,1400}),"Resized window matched stale focus");
        MacEventSource source;require(source.get(),"Private event source unavailable");
        for(auto unit:{kCGScrollEventUnitLine,kCGScrollEventUnitPixel})for(int amount:{-19,5,19}){
            auto event=macWebWheelEvent(source.get(),{875,400},amount,unit);require(bool(event),"Wheel event missing");
            require(CGEventGetType(event.get())==kCGEventScrollWheel,"Web scrolling generated mouse motion");
            auto point=CGEventGetLocation(event.get());require(point.x==875&&point.y==400,"Wheel dispatch lost the validated point");
            require(CGEventGetFlags(event.get())==0&&CGEventGetIntegerValueField(event.get(),kCGEventSourceUserData)==0x47495649,"Wheel inherited user modifiers or lost event ownership");
            require(CGEventGetIntegerValueField(event.get(),kCGScrollWheelEventIsContinuous)==(unit==kCGScrollEventUnitPixel),"Tap/held wheel units were mixed");
        }
        // This must exercise the source provider on every frame. Recreating a
        // private Quartz source per wheel leaked 16 KiB/frame on macOS 15.3,
        // even though both the event and source were CFReleased correctly.
        auto footprint=[](){
            task_vm_info_data_t info{};mach_msg_type_number_t count=TASK_VM_INFO_COUNT;
            require(task_info(mach_task_self(),TASK_VM_INFO,reinterpret_cast<task_info_t>(&info),&count)==KERN_SUCCESS,"Cannot measure wheel memory");
            return info.phys_footprint;
        };
        auto frames=[&](int count){for(int i=0;i<count;++i){auto event=macWebWheelEvent(source.get(),{875,400},5,kCGScrollEventUnitPixel);require(bool(event),"Repeated wheel creation failed");}};
        frames(512);auto before=footprint();frames(20000);auto after=footprint();
        require(after<=before+2*1024*1024,"Private wheel sources accumulated shared memory");
        // Events are inspected in memory, never posted to the user's desktop.
        puts("PASS: tap/held web wheel event type, location, units, modifiers and ownership; no input posted");return 0;
    }catch(const std::exception &e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
