// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "native.h"
#include "coordinates.h"
#include <QGuiApplication>
#include <QScreen>
#include <QSet>
#include <QJsonArray>
#include <QSettings>
#include "windows_keys.h"
#include "pointer_visibility.h"
#include <QCoreApplication>
#include <iterator>
#include <algorithm>
#include <cmath>
namespace {
constexpr ULONG_PTR marker=0x47495649; // GIVI; only our own replay bypasses the hook.
bool reverseWheel(){QSettings mouse("HKEY_CURRENT_USER\\Control Panel\\Mouse",QSettings::NativeFormat);return mouse.value("ReverseMouseWheelDirection",0).toInt()!=0;}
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
// A background process cannot hide another app's pointer, so replace the
// system cursors with a blank one and reload the user's scheme to show it.
bool hideSystemCursors(){
    static constexpr DWORD ids[]{32512,32513,32514,32515,32516,32642,32643,32644,32645,32646,32648,32649,32650,32651};
    BYTE andMask[128],xorMask[128]{};std::fill(std::begin(andMask),std::end(andMask),BYTE(0xFF));
    bool hidden=false;
    for(auto id:ids)if(auto blank=CreateCursor(nullptr,0,0,32,32,andMask,xorMask)){if(SetSystemCursor(blank,id))hidden=true;else DestroyCursor(blank);}
    return hidden;
}
void showSystemCursors(){SystemParametersInfoW(SPI_SETCURSORS,0,nullptr,0);}
class WindowsPlatform:public NativePlatform {
    HHOOK keyboard=nullptr,mouse=nullptr;
    PointerVisibility pointerVisibility{hideSystemCursors,showSystemCursors};
    POINT pointerHome{};
    QSet<DWORD> pressed;
    static WindowsPlatform *active;
    static LRESULT CALLBACK keyboardProc(int code,WPARAM message,LPARAM data){
        if(code<0||!active)return CallNextHookEx(nullptr,code,message,data);
        auto e=reinterpret_cast<KBDLLHOOKSTRUCT*>(data);
        if(windowsTextPacket(e->vkCode))return CallNextHookEx(nullptr,code,message,data);
        NativeKey k;DWORD vk=e->vkCode;bool extended=(e->flags&LLKHF_EXTENDED)!=0;
        const DWORD scan=e->scanCode?e->scanCode:MapVirtualKeyW(vk,MAPVK_VK_TO_VSC);
        if(vk==VK_CONTROL)vk=extended?VK_RCONTROL:VK_LCONTROL;
        if(vk==VK_SHIFT)vk=scan==54?VK_RSHIFT:VK_LSHIFT;
        k.code=vk==VK_LCONTROL?29:vk==VK_RCONTROL?97:scan+(extended?256:0);
        k.down=message==WM_KEYDOWN||message==WM_SYSKEYDOWN;k.up=message==WM_KEYUP||message==WM_SYSKEYUP;
        const bool own=!windowsShouldHandleKey((e->flags&LLKHF_INJECTED)!=0,e->dwExtraInfo,marker);
        const bool ignored=own;
        const bool tracked=active->pressed.contains(vk);
        if(windowsTrackedHeldKeyAfterEvent(vk,tracked,k.down,k.up,ignored))active->pressed.insert(vk);else active->pressed.remove(vk);
        if(own)return CallNextHookEx(nullptr,code,message,data);
        k.repeat=k.down&&tracked;
        k.capsLock=vk==VK_CAPITAL;
        k.controlSide=vk==VK_LCONTROL?1:vk==VK_RCONTROL?2:0;
        k.shift=scan==42||scan==54;
        if(k.code==29||k.code==97){
            for(int i=1;i<256;++i){
                if(i==VK_CONTROL||i==int(vk))continue;
                const bool tracked=active->pressed.contains(i);
                const bool blocks=windowsModifierKeyBlocks(i,(GetAsyncKeyState(i)&0x8000)!=0);
                if(tracked&&!blocks)active->pressed.remove(i);
                if(blocks)k.otherHeld=true;
            }
        }else if(k.shift||k.capsLock){
            for(int i=1;i<256;++i)if(i!=VK_CONTROL&&(!k.shift||i!=VK_SHIFT)&&i!=int(vk)&&(active->pressed.contains(i)||(windowsAsyncHeldKey(i)&&(GetAsyncKeyState(i)&0x8000)))){k.otherHeld=true;break;}
        }
        k.escape=vk==VK_ESCAPE;k.backspace=vk==VK_BACK;k.letter=physicalLetter(scan);
        auto held=[&](DWORD key){return active->pressed.contains(key)||(GetAsyncKeyState(key)&0x8000);};
        k.modified=held(VK_LCONTROL)||held(VK_RCONTROL)||held(VK_LMENU)||held(VK_RMENU)||held(VK_LSHIFT)||held(VK_RSHIFT)||held(VK_LWIN)||held(VK_RWIN);
        const auto original=*e;const bool release=k.up;
        k.retain=[original,release]{return [original,release]{
            auto i=keyInput(WORD(original.vkCode),release);
            i.ki.wScan=WORD(original.scanCode);
            if(original.scanCode){i.ki.wVk=0;i.ki.dwFlags|=KEYEVENTF_SCANCODE;}
            if(original.flags&LLKHF_EXTENDED)i.ki.dwFlags|=KEYEVENTF_EXTENDEDKEY;
            return sendSequence(&i,1);
        };};
        try{if(active->onKey&&active->onKey(k))return 1;}catch(...){NativeActivity a;a.cause=NativeActivity::KeyException;a.nativeType=unsigned(message);active->activity(a);}
        return CallNextHookEx(nullptr,code,message,data);
    }
    static LRESULT CALLBACK mouseProc(int code,WPARAM message,LPARAM data){
        if(code>=0&&active){auto e=reinterpret_cast<MSLLHOOKSTRUCT*>(data);if(e->dwExtraInfo!=marker){NativeActivity a;a.nativeType=unsigned(message);a.injected=(e->flags&LLMHF_INJECTED)!=0;
            // Reloading the cursor scheme is too slow for a low-level hook.
            if(active->pointerVisibility.isHidden()&&message!=WM_MOUSEWHEEL&&message!=WM_MOUSEHWHEEL){
                double dx=message==WM_MOUSEMOVE?e->pt.x-active->pointerHome.x:1,dy=message==WM_MOUSEMOVE?e->pt.y-active->pointerHome.y:0;
                QMetaObject::invokeMethod(qApp,[dx,dy]{if(active)active->pointerVisibility.moved(dx,dy);},Qt::QueuedConnection);
            }
            switch(message){case WM_MOUSEMOVE:a.pointerEvent=NativeActivity::Move;break;case WM_LBUTTONDOWN:a.pointerEvent=NativeActivity::LeftDown;break;case WM_RBUTTONDOWN:a.pointerEvent=NativeActivity::RightDown;break;case WM_MBUTTONDOWN:case WM_XBUTTONDOWN:a.pointerEvent=NativeActivity::OtherDown;break;case WM_MOUSEWHEEL:case WM_MOUSEHWHEEL:a.pointerEvent=NativeActivity::Scroll;break;default:break;}
            active->activity(a);}}
        return CallNextHookEx(nullptr,code,message,data);
    }
public:
    ~WindowsPlatform() override {pointerVisibility.reveal();if(keyboard)UnhookWindowsHookEx(keyboard);if(mouse)UnhookWindowsHookEx(mouse);if(active==this)active=nullptr;}
    void start() override {
        require(!active,"다른 Gikey 입력 훅이 실행 중입니다");active=this;
        showSystemCursors(); // Recover cursors left blank by an abnormal exit.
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
        QString app;HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        if(process){wchar_t path[32768]{};DWORD size=32768;if(QueryFullProcessImageNameW(process,0,path,&size))app=QString::fromWCharArray(path,int(size)).section('\\',-1).toLower();CloseHandle(process);}
        return {{"id",QString::number(reinterpret_cast<quintptr>(hwnd))},{"pid",int(pid)},{"app",app},{"title",QString::fromWCharArray(title)},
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
        if(wheel)return wheelAt(point,windowsWheelDelta(wheel*WHEEL_DELTA,reverseWheel()));
        inputs[1].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;inputs[2].mi.dwFlags=MOUSEEVENTF_LEFTUP;
        pointerVisibility.clicked();
        if(newTab){INPUT modified[]{inputs[0],keyInput(VK_LCONTROL),keyInput(VK_LSHIFT),inputs[1],inputs[2],keyInput(VK_LSHIFT,true),keyInput(VK_LCONTROL,true)};return sendSequence(modified,7);}
        return sendSequence(inputs,3);
    }
    bool plainWindow(const QJsonObject &expected){
        if(!sameWindow(expected,snapshot())||!unlocked())return false;
        for(int key:{VK_CONTROL,VK_MENU,VK_SHIFT,VK_LWIN,VK_RWIN})if(GetAsyncKeyState(key)&0x8000)return false;
        return true;
    }
    bool shortcut(const WebShortcut &chord,const QJsonObject &expected) override {
        if(!plainWindow(expected))return false;
        WORD key=chord.key=="tab"?VK_TAB:chord.key=="["?VK_BROWSER_BACK:chord.key=="w"?'W':chord.key=="t"?'T':chord.key=="r"?'R':0;
        if(!key)return false;
        QVector<INPUT> inputs;QVector<WORD> modifiers;
        bool back=chord.key=="["&&chord.command;
        if(!back&&(chord.control||chord.command))modifiers.append(VK_LCONTROL);
        if(chord.shift)modifiers.append(VK_LSHIFT);
        if(chord.alt&&!back)modifiers.append(VK_LMENU);
        for(auto modifier:modifiers)inputs.append(keyInput(modifier));
        inputs.append(keyInput(key));inputs.append(keyInput(key,true));
        for(auto it=modifiers.crbegin();it!=modifiers.crend();++it)inputs.append(keyInput(*it,true));
        return sendSequence(inputs.data(),UINT(inputs.size()));
    }
    bool replay(const QString &text,const QJsonObject &expected) override {
        if(!plainWindow(expected))return false;
        QVector<INPUT> inputs;
        for(auto ch:text){if(ch<'a'||ch>'z')return false;for(bool up:{false,true}){auto i=keyInput(0,up);i.ki.wScan=WORD(MapVirtualKeyW(ch.toUpper().unicode(),MAPVK_VK_TO_VSC));i.ki.dwFlags|=KEYEVENTF_SCANCODE;inputs.append(i);}}
        return inputs.isEmpty()||sendSequence(inputs.data(),UINT(inputs.size()));
    }
    bool scrollPixels(const QPointF &point,int pixels,const QJsonObject &expected) override {
        // Shared ScrollPolicy uses 120 wheel units per configured step; the
        // web engine presents that as 48 pixel units. Preserve half-units.
        wheelRemainder+=pixels*120.0/48.0;auto amount=int(std::lround(wheelRemainder));wheelRemainder-=amount;
        if(!amount)return true;
        if(!plainWindow(expected))return false;
        auto native=logicalToNative(point,expected["displays"].toArray());
        POINT position{LONG(std::lround(native.x())),LONG(std::lround(native.y()))};
        auto under=WindowFromPoint(position);if(!under||GetAncestor(under,GA_ROOT)!=reinterpret_cast<HWND>(quintptr(expected["id"].toString().toULongLong())))return false;
        if(!rectFromJson(expected["clientBox"]).contains(point))return false;
        return wheelAt(native,windowsWheelDelta(amount,reverseWheel()));
    }
private:
    // The wheel goes to the window under the pointer, so the pointer visits the
    // validated point for the wheel and returns in the same SendInput batch.
    // Input is processed in order, so the user's pointer stays where it was.
    static INPUT absoluteMove(const QPointF &native){
        int left=GetSystemMetrics(SM_XVIRTUALSCREEN),top=GetSystemMetrics(SM_YVIRTUALSCREEN),width=GetSystemMetrics(SM_CXVIRTUALSCREEN),height=GetSystemMetrics(SM_CYVIRTUALSCREEN);
        INPUT i{};i.type=INPUT_MOUSE;i.mi.dwExtraInfo=marker;i.mi.dwFlags=MOUSEEVENTF_MOVE|MOUSEEVENTF_ABSOLUTE|MOUSEEVENTF_VIRTUALDESK;
        i.mi.dx=LONG(std::clamp((native.x()-left)*65535./std::max(1,width-1),0.,65535.));i.mi.dy=LONG(std::clamp((native.y()-top)*65535./std::max(1,height-1),0.,65535.));
        return i;
    }
    bool wheelAt(const QPointF &native,int delta){
        if(GetSystemMetrics(SM_CXVIRTUALSCREEN)<2||GetSystemMetrics(SM_CYVIRTUALSCREEN)<2)return false;
        POINT home{};if(!GetCursorPos(&home))return false;
        INPUT inputs[3]{absoluteMove(native),{},absoluteMove(QPointF(home.x,home.y))};
        inputs[1].type=INPUT_MOUSE;inputs[1].mi.dwExtraInfo=marker;inputs[1].mi.dwFlags=MOUSEEVENTF_WHEEL;inputs[1].mi.mouseData=DWORD(delta);
        UINT sent=SendInput(3,inputs,sizeof(INPUT));
        if(sent>0&&sent<3)SendInput(1,&inputs[2],sizeof(INPUT));
        if(sent==3){pointerHome=home;pointerVisibility.scrolled();}
        return sent==3;
    }
    double wheelRemainder=0;
};
WindowsPlatform *WindowsPlatform::active=nullptr;
}
void prepareNativeApplication(){SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);}
std::unique_ptr<NativePlatform> makeNativePlatform(){return std::make_unique<WindowsPlatform>();}
QJsonObject nativeDiagnostics(){UINT lines=0;SystemParametersInfoW(SPI_GETWHEELSCROLLLINES,0,&lines,0);return {{"accessibility","UI Automation"},{"trigger","double_ctrl"},{"inputDesktopDefault",unlocked()},{"wheelScrollLines",int(lines)},{"reverseMouseWheelDirection",reverseWheel()}};}

void openNativePermissionSettings(const QString &){}
