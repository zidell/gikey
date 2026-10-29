// SPDX-License-Identifier: GPL-2.0-or-later
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "native.h"
#include "coordinates.h"
#include <QGuiApplication>
#include <QScreen>
#include <QSet>
#include <QJsonArray>
#include <algorithm>
#include <cmath>
namespace {
constexpr ULONG_PTR marker=0x47495649; // GIVI; only our injected events bypass cancellation.
QString physicalLetter(DWORD scan){
    switch(scan){
#define K(code,text) case code:return QStringLiteral(text);
    K(16,"q") K(17,"w") K(18,"e") K(19,"r") K(20,"t") K(21,"y") K(22,"u") K(23,"i") K(24,"o") K(25,"p")
    K(30,"a") K(31,"s") K(32,"d") K(33,"f") K(34,"g") K(35,"h") K(36,"j") K(37,"k") K(38,"l")
    K(44,"z") K(45,"x") K(46,"c") K(47,"v") K(48,"b") K(49,"n") K(50,"m")
#undef K
    default:return {};
    }
}
INPUT keyInput(WORD key,bool up=false){INPUT i{};i.type=INPUT_KEYBOARD;i.ki.wVk=key;i.ki.dwFlags=up?KEYEVENTF_KEYUP:0;i.ki.dwExtraInfo=marker;return i;}
bool sendSequence(INPUT *inputs,UINT count){
    UINT sent=SendInput(count,inputs,sizeof(INPUT));if(sent==count)return true;
    // Release only keys/buttons whose press was delivered by this sequence.
    QSet<WORD> keys;bool left=false;
    for(UINT i=0;i<sent;++i){auto &e=inputs[i];if(e.type==INPUT_KEYBOARD){if(e.ki.dwFlags&KEYEVENTF_KEYUP)keys.remove(e.ki.wVk);else keys.insert(e.ki.wVk);}else {if(e.mi.dwFlags&MOUSEEVENTF_LEFTDOWN)left=true;if(e.mi.dwFlags&MOUSEEVENTF_LEFTUP)left=false;}}
    if(left){INPUT up{};up.type=INPUT_MOUSE;up.mi.dwFlags=MOUSEEVENTF_LEFTUP;up.mi.dwExtraInfo=marker;SendInput(1,&up,sizeof(INPUT));}
    for(auto key:keys){auto up=keyInput(key,true);SendInput(1,&up,sizeof(INPUT));}return false;
}
bool unlocked(){
    HDESK desktop=OpenInputDesktop(0,FALSE,DESKTOP_READOBJECTS);if(!desktop)return false;
    wchar_t name[256]{};DWORD size=0;bool ok=GetUserObjectInformationW(desktop,UOI_NAME,name,sizeof(name),&size)&&QString::fromWCharArray(name).compare("Default",Qt::CaseInsensitive)==0;CloseDesktop(desktop);return ok;
}
QJsonArray displayMap(){
    QJsonArray result;
    EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR monitor,HDC,LPRECT,LPARAM context)->BOOL{
        auto result=reinterpret_cast<QJsonArray*>(context);MONITORINFOEXW info{};info.cbSize=sizeof(info);if(!GetMonitorInfoW(monitor,&info))return TRUE;
        auto name=QString::fromWCharArray(info.szDevice);QScreen *screen=nullptr;
        for(auto s:QGuiApplication::screens())if(s->name().compare(name,Qt::CaseInsensitive)==0){screen=s;break;}
        if(!screen&&QGuiApplication::screens().size()==1)screen=QGuiApplication::primaryScreen();
        if(screen){auto r=info.rcMonitor;result->append(QJsonObject{{"name",name},{"native",rectToJson(QRectF(r.left,r.top,r.right-r.left,r.bottom-r.top))},{"logical",rectToJson(screen->geometry())}});}return TRUE;
    },reinterpret_cast<LPARAM>(&result));
    require(!result.isEmpty(),"Windows 모니터와 Qt 화면을 연결하지 못했습니다");return result;
}
class WindowsPlatform:public NativePlatform {
    HHOOK keyboard=nullptr,mouse=nullptr;
    QSet<DWORD> pressed;
    static WindowsPlatform *active;
    static LRESULT CALLBACK keyboardProc(int code,WPARAM message,LPARAM data){
        if(code<0||!active)return CallNextHookEx(nullptr,code,message,data);
        auto e=reinterpret_cast<KBDLLHOOKSTRUCT*>(data);
        if(e->dwExtraInfo==marker)return CallNextHookEx(nullptr,code,message,data);
        if(e->flags&LLKHF_INJECTED){NativeActivity a;a.cause=NativeActivity::InjectedKey;a.nativeType=unsigned(message);a.injected=true;active->activity(a);return CallNextHookEx(nullptr,code,message,data);}
        NativeKey k;DWORD vk=e->vkCode;bool extended=(e->flags&LLKHF_EXTENDED)!=0;
        if(vk==VK_CONTROL)vk=extended?VK_RCONTROL:VK_LCONTROL;
        if(vk==VK_SHIFT)vk=e->scanCode==54?VK_RSHIFT:VK_LSHIFT;
        k.code=vk==VK_LCONTROL?29:vk==VK_RCONTROL?97:e->scanCode+(extended?256:0);
        k.down=message==WM_KEYDOWN||message==WM_SYSKEYDOWN;k.up=message==WM_KEYUP||message==WM_SYSKEYUP;
        k.repeat=k.down&&active->pressed.contains(vk);if(k.down)active->pressed.insert(vk);if(k.up)active->pressed.remove(vk);
        k.capsLock=vk==VK_CAPITAL;
        k.controlSide=vk==VK_LCONTROL?1:vk==VK_RCONTROL?2:0;
        k.shift=e->scanCode==42||e->scanCode==54;
        if(k.code==29||k.code==97||k.shift||k.capsLock){for(int i=1;i<256;++i)if(i!=VK_CONTROL&&(!k.shift||i!=VK_SHIFT)&&i!=int(vk)&&(GetAsyncKeyState(i)&0x8000)){k.otherHeld=true;break;}}
        k.escape=vk==VK_ESCAPE;k.backspace=vk==VK_BACK;k.letter=physicalLetter(e->scanCode);
        try{if(active->onKey&&active->onKey(k))return 1;}catch(...){NativeActivity a;a.cause=NativeActivity::KeyException;a.nativeType=unsigned(message);active->activity(a);}
        return CallNextHookEx(nullptr,code,message,data);
    }
    static LRESULT CALLBACK mouseProc(int code,WPARAM message,LPARAM data){
        if(code>=0&&active){auto e=reinterpret_cast<MSLLHOOKSTRUCT*>(data);if(e->dwExtraInfo!=marker){NativeActivity a;a.nativeType=unsigned(message);a.injected=(e->flags&LLMHF_INJECTED)!=0;
            switch(message){case WM_MOUSEMOVE:a.pointerEvent=NativeActivity::Move;break;case WM_LBUTTONDOWN:a.pointerEvent=NativeActivity::LeftDown;break;case WM_RBUTTONDOWN:a.pointerEvent=NativeActivity::RightDown;break;case WM_MBUTTONDOWN:case WM_XBUTTONDOWN:a.pointerEvent=NativeActivity::OtherDown;break;case WM_MOUSEWHEEL:case WM_MOUSEHWHEEL:a.pointerEvent=NativeActivity::Scroll;break;default:break;}
            active->activity(a);}}
        return CallNextHookEx(nullptr,code,message,data);
    }
public:
    ~WindowsPlatform() override {if(keyboard)UnhookWindowsHookEx(keyboard);if(mouse)UnhookWindowsHookEx(mouse);if(active==this)active=nullptr;}
    void start() override {
        require(!active,"다른 Gikey 입력 훅이 실행 중입니다");active=this;
        keyboard=SetWindowsHookExW(WH_KEYBOARD_LL,keyboardProc,GetModuleHandleW(nullptr),0);
        mouse=SetWindowsHookExW(WH_MOUSE_LL,mouseProc,GetModuleHandleW(nullptr),0);
        if(!keyboard||!mouse){if(keyboard)UnhookWindowsHookEx(keyboard);if(mouse)UnhookWindowsHookEx(mouse);keyboard=mouse=nullptr;active=nullptr;throw std::runtime_error("Windows 전역 입력 훅을 설치하지 못했습니다");}
    }
    QJsonObject snapshot() override {
        HWND hwnd=GetForegroundWindow();if(!hwnd)return {};
        DWORD pid=0,thread=GetWindowThreadProcessId(hwnd,&pid);RECT frame{},client{};POINT origin{};
        if(!GetWindowRect(hwnd,&frame)||!GetClientRect(hwnd,&client)||!ClientToScreen(hwnd,&origin))return {};
        auto native=QRectF(frame.left,frame.top,frame.right-frame.left,frame.bottom-frame.top);
        auto nativeClient=QRectF(origin.x,origin.y,client.right-client.left,client.bottom-client.top);
        if(nativeClient.isEmpty())return {};
        auto displays=displayMap();GUITHREADINFO gui{};gui.cbSize=sizeof(gui);bool popup=GetGUIThreadInfo(thread,&gui)&&(gui.flags&(GUI_INMENUMODE|GUI_POPUPMENUMODE));
        wchar_t title[1024]{};GetWindowTextW(hwnd,title,1024);
        return {{"id",QString::number(reinterpret_cast<quintptr>(hwnd))},{"pid",int(pid)},{"title",QString::fromWCharArray(title)},
            {"box",rectToJson(nativeToLogical(native,displays))},{"clientBox",rectToJson(nativeToLogical(nativeClient,displays))},
            {"nativeBox",rectToJson(native)},{"nativeClientBox",rectToJson(nativeClient)},{"displays",displays},{"popup",popup},{"locked",!unlocked()}};
    }
    bool actuate(const QPointF &logical,int wheel,const QJsonObject &expected,bool newTab) override {
        if(wheel&&newTab)return false;
        auto current=snapshot();if(!sameWindow(expected,current)||current["locked"].toBool())return false;
        auto point=logicalToNative(logical,current["displays"].toArray());if(!rectFromJson(current["nativeClientBox"]).contains(point))return false;
        for(int key:{VK_CONTROL,VK_MENU,VK_SHIFT,VK_LWIN,VK_RWIN})if(GetAsyncKeyState(key)&0x8000)return false;
        POINT pos{LONG(std::lround(point.x())),LONG(std::lround(point.y()))};HWND under=WindowFromPoint(pos);
        if(!under||reinterpret_cast<quintptr>(GetAncestor(under,GA_ROOT))!=expected["id"].toString().toULongLong())return false;
        int left=GetSystemMetrics(SM_XVIRTUALSCREEN),top=GetSystemMetrics(SM_YVIRTUALSCREEN),width=GetSystemMetrics(SM_CXVIRTUALSCREEN),height=GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if(width<2||height<2)return false;
        INPUT inputs[3]{};for(auto &i:inputs){i.type=INPUT_MOUSE;i.mi.dwExtraInfo=marker;}
        inputs[0].mi.dwFlags=MOUSEEVENTF_MOVE|MOUSEEVENTF_ABSOLUTE|MOUSEEVENTF_VIRTUALDESK;
        inputs[0].mi.dx=LONG(std::clamp((point.x()-left)*65535./(width-1),0.,65535.));inputs[0].mi.dy=LONG(std::clamp((point.y()-top)*65535./(height-1),0.,65535.));
        if(wheel){inputs[1].mi.dwFlags=MOUSEEVENTF_WHEEL;inputs[1].mi.mouseData=DWORD(-wheel*WHEEL_DELTA);return SendInput(2,inputs,sizeof(INPUT))==2;}
        inputs[1].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;inputs[2].mi.dwFlags=MOUSEEVENTF_LEFTUP;
        if(newTab){INPUT modified[]{inputs[0],keyInput(VK_LCONTROL),keyInput(VK_LSHIFT),inputs[1],inputs[2],keyInput(VK_LSHIFT,true),keyInput(VK_LCONTROL,true)};return sendSequence(modified,7);}
        return sendSequence(inputs,3);
    }
};
WindowsPlatform *WindowsPlatform::active=nullptr;
}
void prepareNativeApplication(){SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);}
std::unique_ptr<NativePlatform> makeNativePlatform(){return std::make_unique<WindowsPlatform>();}
QJsonObject nativeDiagnostics(){return {{"accessibility","UI Automation"},{"trigger","double_ctrl"},{"inputDesktopDefault",unlocked()}};}

void openNativePermissionSettings(const QString &){}
