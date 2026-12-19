#pragma once
#include "model.h"
#include <shellscalingapi.h>

namespace sori {
inline SIZE minimumWindowSize(UINT dpi) {
    RECT r{0,0,MulDiv(780,dpi,96),MulDiv(405,dpi,96)};
    AdjustWindowRectExForDpi(&r,WS_OVERLAPPEDWINDOW,FALSE,0,dpi);
    return {r.right-r.left,r.bottom-r.top};
}

struct Display {
    RECT area,work;
    UINT dpi;
    bool primary;
};
using Displays=vector<Display>;
inline BOOL CALLBACK collectDisplay(HMONITOR monitor,HDC,LPRECT,LPARAM data) {
    MONITORINFO info{sizeof(info)};
    if(GetMonitorInfoW(monitor,&info)) {
        UINT dpi=96,dy=96;
        if(FAILED(GetDpiForMonitor(monitor,MDT_EFFECTIVE_DPI,&dpi,&dy))) dpi=GetDpiForSystem();
        reinterpret_cast<Displays*>(data)->push_back({info.rcMonitor,info.rcWork,dpi,
                                                      (info.dwFlags&MONITORINFOF_PRIMARY)!=0});
    }
    return TRUE;
}
inline Displays currentDisplays() {
    Displays screens;
    EnumDisplayMonitors(nullptr,nullptr,collectDisplay,reinterpret_cast<LPARAM>(&screens));
    if(screens.empty()) {
        RECT area{0,0,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN)},work=area;
        SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
        screens.push_back({area,work,GetDpiForSystem(),true});
    }
    return screens;
}
inline Str layoutKey(const Displays& screens) {
    // Enumeration order can change after a cable is reconnected. Store only geometry and DPI.
    vector<Str> parts;
    for(auto& s:screens) {
        auto& r=s.area;
        parts.push_back(to_wstring(r.left)+L","+to_wstring(r.top)+L","+to_wstring(r.right)+L","+
                        to_wstring(r.bottom)+L"@"+to_wstring(s.dpi));
    }
    std::sort(parts.begin(),parts.end());
    Str key;
    for(auto& part:parts) key+=part+L";";
    return key;
}
inline WindowFrame windowFrame(RECT r,const Str& key) {
    return {r.left,r.top,r.right-r.left,r.bottom-r.top,key};
}
// Outer frame, including the Windows caption and resize borders, at 100% scaling.
inline constexpr SIZE defaultWindowDips{1280,720};
inline SIZE defaultWindowSize(const Display& screen) {
    auto& work=screen.work;
    LONG sw=work.right-work.left,sh=work.bottom-work.top;
    return {min<LONG>(sw,MulDiv(defaultWindowDips.cx,screen.dpi,96)),
            min<LONG>(sh,MulDiv(defaultWindowDips.cy,screen.dpi,96))};
}
inline RECT fitWindow(const Displays& screens,const std::optional<WindowFrame>& saved) {
    const Display* primary=&screens.front();
    for(auto& s:screens) if(s.primary) primary=&s;
    const Display* anchor=primary;
    if(saved&&saved->x<=LONG_MAX-16&&saved->y<=LONG_MAX-16)
        for(auto& s:screens) if(PtInRect(&s.area,{saved->x+16,saved->y+16})) {anchor=&s;break;}

    // 0.8 stored only the origin. Newer frames include the actual outside size.
    auto size=defaultWindowSize(*anchor);
    if(saved&&saved->width>0&&saved->height>0) size={saved->width,saved->height};
    const Display* best=primary;
    Id most=0;
    int hits=0;
    bool canDrag=false;
    if(saved&&saved->x<=LONG_MAX-size.cx&&saved->y<=LONG_MAX-size.cy) {
        RECT proposed{saved->x,saved->y,saved->x+size.cx,saved->y+size.cy};
        for(auto& s:screens) {
            RECT visible{};
            if(!IntersectRect(&visible,&s.area,&proposed)) continue;
            ++hits;
            Id area=Id(visible.right-visible.left)*(visible.bottom-visible.top);
            if(area>most) {most=area;best=&s;}
            // Keep a usable section of the title bar, including on staggered screens.
            LONG top=proposed.top+MulDiv(16,s.dpi,96);
            if(top>=s.work.top&&top<s.work.bottom&&
               min(s.work.right,proposed.right-MulDiv(145,s.dpi,96))-max(s.work.left,proposed.left)>=96)
                canDrag=true;
        }
        if(hits>=2&&canDrag) return proposed;
    }
    const auto& work=best->work;
    auto minimum=minimumWindowSize(best->dpi);
    LONG w=min(work.right-work.left,max(size.cx,minimum.cx));
    LONG h=min(work.bottom-work.top,max(size.cy,minimum.cy));
    // A removed screen may leave only a thin strip visible. Move before shrinking.
    LONG x=hits?clamp(saved->x,work.left,work.right-w):work.left+(work.right-work.left-w)/2;
    LONG y=hits?clamp(saved->y,work.top,work.bottom-h):work.top+(work.bottom-work.top-h)/2;
    return {x,y,x+w,y+h};
}

inline RECT selectWindowFrame(Store& store,Prefs& prefs,const Displays& screens) {
    auto key=layoutKey(screens);
    auto frame=prefs.windowPosition;
    if(!frame||frame->layout!=key) {
        if(auto previous=store.windowFor(key)) frame=previous;
    }
    auto result=fitWindow(screens,frame);
    prefs.windowPosition=windowFrame(result,key);
    return result;
}

inline void rememberWindow(HWND hwnd,Prefs& prefs) {
    RECT r{};
    if(IsIconic(hwnd)||IsZoomed(hwnd)||!GetWindowRect(hwnd,&r)) return;
    auto key=layoutKey(currentDisplays());
    // Windows may move the window before sending WM_DISPLAYCHANGE.
    if(prefs.windowPosition&&prefs.windowPosition->layout!=key) return;
    prefs.windowPosition=windowFrame(r,key);
}
}
