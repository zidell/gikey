// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <ApplicationServices/ApplicationServices.h>
#include <utility>
template<typename T> class CFRef {
    T value=nullptr;
public:
    CFRef()=default;explicit CFRef(T p):value(p){}
    CFRef(const CFRef &o):value(o.value){if(value)CFRetain(value);}
    CFRef(CFRef &&o) noexcept:value(std::exchange(o.value,nullptr)){}
    CFRef &operator=(CFRef o){std::swap(value,o.value);return *this;}
    ~CFRef(){if(value)CFRelease(value);}
    T get() const{return value;}explicit operator bool() const{return value!=nullptr;}
};
class AXInvalidElement final : public std::runtime_error {
public:
    QString attribute;
    explicit AXInvalidElement(CFStringRef key):std::runtime_error("Accessibility 요소가 사라졌습니다"),attribute(QString::fromCFString(key)){}
};
inline CFRef<CFTypeRef> axAttribute(AXUIElementRef node,CFStringRef key,bool optional=false){
    CFTypeRef value=nullptr;auto error=AXUIElementCopyAttributeValue(node,key,&value);
    if(error==kAXErrorInvalidUIElement)throw AXInvalidElement(key);
    if(error==kAXErrorAttributeUnsupported||error==kAXErrorNoValue||(optional&&error==kAXErrorFailure))return {};
    require(error==kAXErrorSuccess,QString("Accessibility %1 속성 조회 실패: %2").arg(QString::fromCFString(key)).arg(int(error)));return CFRef<CFTypeRef>(value);
}
inline QString axText(AXUIElementRef node,CFStringRef key,bool optional=false){auto value=axAttribute(node,key,optional);if(!value||CFGetTypeID(value.get())!=CFStringGetTypeID())return {};auto s=(CFStringRef)value.get();QByteArray bytes(CFStringGetMaximumSizeForEncoding(CFStringGetLength(s),kCFStringEncodingUTF8)+1,'\0');CFStringGetCString(s,bytes.data(),bytes.size(),kCFStringEncodingUTF8);return QString::fromUtf8(bytes.constData());}
inline bool axBool(AXUIElementRef node,CFStringRef key,bool fallback){auto value=axAttribute(node,key);return value&&CFGetTypeID(value.get())==CFBooleanGetTypeID()?CFBooleanGetValue((CFBooleanRef)value.get()):fallback;}
inline QRectF axBounds(AXUIElementRef node){auto p=axAttribute(node,kAXPositionAttribute),s=axAttribute(node,kAXSizeAttribute);if(!p||!s||CFGetTypeID(p.get())!=AXValueGetTypeID()||CFGetTypeID(s.get())!=AXValueGetTypeID())return {};CGPoint position{};CGSize size{};if(!AXValueGetValue((AXValueRef)p.get(),static_cast<AXValueType>(kAXValueCGPointType),&position)||!AXValueGetValue((AXValueRef)s.get(),static_cast<AXValueType>(kAXValueCGSizeType),&size))return {};return {position.x,position.y,size.width,size.height};}
inline CFRef<AXUIElementRef> axFocusedWindow(pid_t pid){CFRef<AXUIElementRef> app(AXUIElementCreateApplication(pid));AXUIElementSetMessagingTimeout(app.get(),.12f);auto window=axAttribute(app.get(),kAXFocusedWindowAttribute);require(window&&CFGetTypeID(window.get())==AXUIElementGetTypeID(),"활성 창의 Accessibility 정보를 찾지 못했습니다");return CFRef<AXUIElementRef>((AXUIElementRef)CFRetain(window.get()));}
inline CFRef<AXUIElementRef> axContentRoot(AXUIElementRef window){
    auto children=axAttribute(window,kAXChildrenAttribute);
    if(children&&CFGetTypeID(children.get())==CFArrayGetTypeID()){
        auto array=(CFArrayRef)children.get();
        for(CFIndex i=CFArrayGetCount(array);i>0;--i){auto child=(AXUIElementRef)CFArrayGetValueAtIndex(array,i-1);if(CFGetTypeID(child)==AXUIElementGetTypeID()&&axText(child,kAXRoleAttribute)=="AXSheet"&&!axBool(child,kAXHiddenAttribute,false))return CFRef<AXUIElementRef>((AXUIElementRef)CFRetain(child));}
    }
    return CFRef<AXUIElementRef>((AXUIElementRef)CFRetain(window));
}
inline QString axName(AXUIElementRef node){auto name=axText(node,kAXTitleAttribute,true);if(name.isEmpty())name=axText(node,kAXDescriptionAttribute,true);return name;}
