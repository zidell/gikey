// SPDX-License-Identifier: GPL-2.0-or-later
#import <Cocoa/Cocoa.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include "mac_terminal.h"
#include "mac_window.h"
#include "terminal_targets.h"
#include <memory>

QImage captureMacTerminal(const QJsonObject &window,int budgetMs){
    // Optional capability: never prompt, grant permissions, or capture another
    // window when the expected terminal is unavailable.
    if(!terminalViewport(window)||budgetMs<100||!CGPreflightScreenCaptureAccess())return {};
    if(@available(macOS 14.0,*)){
        struct Result {QImage image;};auto result=std::make_shared<Result>();
        auto done=dispatch_semaphore_create(0);
        auto frame=rectFromJson(window["clientBox"]);auto id=window["id"].toString().toUInt();auto pid=window["pid"].toInt();
        [SCShareableContent getShareableContentExcludingDesktopWindows:YES onScreenWindowsOnly:YES completionHandler:^(SCShareableContent *content,NSError *error){
            SCWindow *selected=nil;
            if(!error)for(SCWindow *candidate in content.windows){
                auto b=candidate.frame;
                if(candidate.windowID==id&&candidate.owningApplication.processID==pid&&matchesMacWindowFrame(frame,{b.origin.x,b.origin.y,b.size.width,b.size.height})){selected=candidate;break;}
            }
            if(!selected){dispatch_semaphore_signal(done);return;}
            auto filter=[[SCContentFilter alloc] initWithDesktopIndependentWindow:selected];
            auto config=[SCStreamConfiguration new];config.showsCursor=NO;config.ignoreShadowsSingleWindow=YES;
            config.width=std::lround(frame.width()*filter.pointPixelScale);config.height=std::lround(frame.height()*filter.pointPixelScale);
            if(config.width>8192||config.height>8192){dispatch_semaphore_signal(done);return;}
            [SCScreenshotManager captureImageWithFilter:filter configuration:config completionHandler:^(CGImageRef image,NSError *captureError){
                if(image&&!captureError){
                    auto rep=[[NSBitmapImageRep alloc] initWithCGImage:image];
                    auto data=[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
                    result->image=QImage::fromData(static_cast<const uchar *>(data.bytes),int(data.length),"PNG");
                }
                dispatch_semaphore_signal(done);
            }];
        }];
        if(dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,qint64(budgetMs)*NSEC_PER_MSEC))!=0)return {};
        return result->image;
    }
    return {};
}
