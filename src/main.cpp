#include "app.h"
#include "window_position.h"
#include "shell_identity.h"

namespace sori {
namespace {
constexpr wchar_t windowClass[]=L"SoriPlayer.Main.1";
LRESULT CALLBACK inputProc(HWND h,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
    auto& a=*reinterpret_cast<App*>(data);
    if(m==WM_NCDESTROY) {
        RemoveWindowSubclass(h,inputProc,1);
        if(a.edit==h) a.edit=nullptr;
        return DefSubclassProc(h,m,wp,lp);
    }
    if(m==WM_KEYDOWN) {
        if(wp==VK_TAB) {a.key(VK_TAB,GetKeyState(VK_SHIFT)<0,false);return 0;}
        if(wp==VK_ESCAPE||wp==VK_RETURN) {
            if(a.modal) a.closeInput(wp==VK_RETURN);
            else {
                if(wp==VK_ESCAPE) {a.v.query.clear();a.updateEdit(true);a.rebuild(true);}
                if(wp==VK_RETURN&&!a.visible.empty()) a.select(a.visible.front().id);
                SetFocus(a.hwnd);
            }
            return 0;
        }
        if(wp=='A'&&GetKeyState(VK_CONTROL)<0) {SendMessageW(h,EM_SETSEL,0,-1);return 0;}
    }
    if(m==WM_CHAR&&(wp==VK_TAB||wp==VK_RETURN||wp==VK_ESCAPE)) return 0;
    if(m==WM_SETFOCUS||m==WM_KILLFOCUS) {a.focus=-1;a.refresh();InvalidateRect(h,nullptr,TRUE);}
    if(m==WM_PAINT && !a.modal&&a.v.query.empty()&&GetFocus()!=h) {
        PAINTSTRUCT ps;
        HDC dc=BeginPaint(h,&ps);
        RECT r; GetClientRect(h,&r);
        FillRect(dc,&r,a.editBg);
        auto old=SelectObject(dc,a.editFont);
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,colorRef(a.c.faint));
        DrawTextW(dc,a.v.page==Page::Music?L"곡, 아티스트, 앨범 검색":L"이 목록에서 찾기",-1,&r,
                  DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
        SelectObject(dc,old); EndPaint(h,&ps);return 0;
    }
    return DefSubclassProc(h,m,wp,lp);
}
void setScale(App& a,UINT dpi) {
    a.scale=dpi/96.f;
    a.updateEditFont();
    if(a.target) a.target->SetDpi(float(dpi),float(dpi));
}
}
void App::open(HWND window) {
    hwnd=window;
    init();
    edit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|ES_AUTOHSCROLL|WS_TABSTOP,
        0,0,0,0,hwnd,HMENU(101),GetModuleHandleW(nullptr),nullptr);
    if(!edit||!SetWindowSubclass(edit,inputProc,1,DWORD_PTR(this)))
        throw Error{L"검색 입력창을 초기화할 수 없습니다."};
    setScale(*this,GetDpiForWindow(hwnd));
    RECT rect;GetClientRect(hwnd,&rect);W=rect.right/scale;H=rect.bottom/scale;
    worker.start(hwnd);
    loadLibraryState();
    DragAcceptFiles(hwnd,TRUE);
    SetTimer(hwnd,1,80,nullptr);
}
void App::retryLibrary() {
    if(store.writable()||databasePath.empty()||!store.busy()) return;
    if(inFlight) {note(L"음원 추가가 끝나면 다시 시도하세요.");return;}
    if((!lib.songs.empty()||!lib.lists.empty())&&
       !confirm(L"임시 보관함과 임시 설정 대신 저장된 보관함을 열까요? 임시 변경 사항은 사라집니다.",L"보관함 다시 열기")) return;
    if(!store.open(databasePath,lib)) {
        note(store.busy()?L"아직 다른 작업에서 보관함을 사용 중입니다.":L"보관함을 읽지 못해 임시 모드를 유지합니다.");
        return;
    }
    player.stop();state=Stopped;segment={};automatic=false;deviceLost=false;sessionDirty=false;
    missing.clear();failed.clear();problem.clear();hiddenLyrics=0;
    ++lyricToken;words={};lyricHeights.clear();lyricError.clear();
    for(auto id:fetching) ++revisions[id];
    covers.clear();bitmaps.clear();lastArtUse.clear();retryArt.clear();fetching.clear();visibleArt.clear();
    leaveThemes();history.clear();v={};focus=-1;
    note(L"저장된 보관함을 열었습니다.");
    loadLibraryState();
}
void App::loadLibraryState() {
    restoreTheme();
    setGain(); rebuild(true); updateEdit(true);
    if(song()) {
        state=Paused;loadArt(q.current());loadLyrics();
        note(L"멈춘 위치를 불러왔습니다. 재생 버튼으로 이어 들으세요.");
    }
    if(!lib.songs.empty()) {
        worker.submit([this,songs=lib.songs] {
            Ids lost;
            for(auto& [id,t]:songs) {
                if(worker.quit) return;
                try {File f(t.path); if(!f.same(t)) lost.insert(id);}
                catch(...) {lost.insert(id);}
            }
            worker.done([this,lost]{
                for(auto id:lost) if(lib.songs.contains(id)&&!revisions[id]) missing.insert(id);
                if(!missing.empty()) note(L"음원 "+to_wstring(missing.size())+L"곡을 확인하세요. 곡 메뉴에서 다시 연결할 수 있습니다.",{},8000);
            });
        });
    }
}
void App::paint() {
    PAINTSTRUCT ps{};
    BeginPaint(hwnd,&ps);
    struct FinishPaint {
        HWND h; PAINTSTRUCT& ps;
        ~FinishPaint(){ EndPaint(h,&ps); }
    } finish{hwnd,ps};
#ifdef SORI_TESTING
    if(GetPropW(hwnd,L"Sori.Test.FailPaint")) throw Error{L"Test paint failure"};
#endif
    if(!target) {
        RECT r; GetClientRect(hwnd,&r);
        auto props=D2D1::RenderTargetProperties();
        props.dpiX=props.dpiY=scale*96;
        check(factory->CreateHwndRenderTarget(props,D2D1::HwndRenderTargetProperties(hwnd,
            D2D1::SizeU(UINT(max(1L,r.right)),UINT(max(1L,r.bottom)))),&target),L"재생 화면을 열 수 없습니다.");
        attach(target.Get());
    }
    rt->BeginDraw();
    try { draw(); }
    catch(...) { rt->EndDraw(); throw; }
    if(FAILED(rt->EndDraw())) {attach(nullptr);target.Reset();refresh();}
}
void App::resetWindowSize() {
    if(!hwnd||restoringWindow||interactiveMove) return;
    if(IsZoomed(hwnd)||IsIconic(hwnd)) ShowWindow(hwnd,SW_RESTORE);
    RECT live{};
    if(!GetWindowRect(hwnd,&live)) return;
    // Reuse the starting size without looking up the last saved size for this layout.
    auto r=fitWindow(currentDisplays(),WindowFrame{live.left,live.top});
    restoringWindow=true;
    bool resized=SetWindowPos(hwnd,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,
                              SWP_NOACTIVATE|SWP_NOZORDER)!=FALSE;
    restoringWindow=false;
    if(!resized) {note(L"창 크기를 조정하지 못했습니다.");return;}
    rememberWindow(hwnd,prefs);
    save(Store::Settings);
    refresh();
}
void restoreDisplays(App& a,const Displays& screens) {
    if(a.interactiveMove||a.restoringWindow||IsIconic(a.hwnd)||IsZoomed(a.hwnd)) return;
    a.displayChangeDue=0;
    RECT live{};
    if(!GetWindowRect(a.hwnd,&live)) return;
    auto& previous=a.prefs.windowPosition;
    const auto key=layoutKey(screens);
    if(previous&&previous->layout!=key) {
        // Commit the previous arrangement before selecting a different one.
        a.save(Store::Settings,true);
    } else previous=windowFrame(live,key);
    auto r=selectWindowFrame(a.store,a.prefs,screens);
    if(EqualRect(&live,&r)) return;
    a.restoringWindow=true;
    SetWindowPos(a.hwnd,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE|SWP_NOZORDER);
    a.restoringWindow=false;
}
LRESULT CALLBACK windowProc(HWND hwnd,UINT m,WPARAM wp,LPARAM lp) {
    auto p=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(m==WM_NCCREATE) {
        p=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,LONG_PTR(p));
    }
    if(!p) return DefWindowProcW(hwnd,m,wp,lp);
    auto& a=*p;
    try {
        switch(m) {
        case WM_CREATE:
            setWindowIcons(hwnd,GetDpiForWindow(hwnd));
            setTaskbarIdentity(hwnd,true);
            a.open(hwnd);return 0;
        case WM_GETMINMAXINFO: {
            auto size=minimumWindowSize(GetDpiForWindow(hwnd));
            reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize={size.cx,size.cy};return 0;
        }
        case WM_DPICHANGED: {
            setWindowIcons(hwnd,HIWORD(wp));
            setScale(a,HIWORD(wp));
            if(a.restoringWindow) return 0;
            if(!a.interactiveMove) a.displayChangeDue=GetTickCount64()+300;
            auto r=reinterpret_cast<RECT*>(lp);
            SetWindowPos(hwnd,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOACTIVATE|SWP_NOZORDER);
            return 0;
        }
        case WM_DISPLAYCHANGE:
        case WM_THEMECHANGED:
        case WM_SETTINGCHANGE:
            if(m!=WM_DISPLAYCHANGE&&a.edit) a.syncSystemTheme();
            if(m==WM_DISPLAYCHANGE||wp==SPI_SETWORKAREA) a.displayChangeDue=GetTickCount64()+300;
            break;
        case WM_ENTERSIZEMOVE: a.interactiveMove=true;break;
        case WM_MOVE:
            if(a.edit&&!a.closing&&!a.restoringWindow&&!a.interactiveMove&&!a.displayChangeDue)
                rememberWindow(hwnd,a.prefs);
            break;
        case WM_EXITSIZEMOVE:
            a.interactiveMove=false;
            rememberWindow(hwnd,a.prefs);
            a.save(Store::Settings,true);
            break;
        case WM_SIZE:
            if(wp!=SIZE_MINIMIZED&&a.edit) {
                a.remember();
                a.W=LOWORD(lp)/a.scale; a.H=HIWORD(lp)/a.scale;
                auto old=a.rowH;
                a.layout();
                if(old!=a.rowH&&indexOf(a.visible,a.v.top)>=0) a.v.scroll=clamp(a.rowH*indexOf(a.visible,a.v.top)+a.v.offset,0.f,a.limit);
                if(a.target&&FAILED(a.target->Resize(D2D1::SizeU(LOWORD(lp),HIWORD(lp))))) {a.attach(nullptr);a.target.Reset();}
                a.refresh();
            }
            return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT:
            if(!a.fatalError.empty()) {ValidateRect(hwnd,nullptr);return 0;}
            a.paint();return 0;
        case WM_CTLCOLOREDIT: {
            auto dc=HDC(wp);
            SetTextColor(dc,colorRef(a.c.text));SetBkColor(dc,colorRef(a.c.field));
            return LRESULT(a.editBg);
        }
        case WM_COMMAND:
            if(HWND(lp)==a.edit&&HIWORD(wp)==EN_CHANGE&&!a.editBusy&&!a.modal) {
                wchar_t query[256]{}; GetWindowTextW(a.edit,query,256);
                a.v.query=query; a.rebuild(true);
            }
            return 0;
        case WM_DROPFILES: {
            auto drop=HDROP(wp); vector<Str> names;
            UINT n=DragQueryFileW(drop,0xffffffff,nullptr,0);
            for(UINT i=0;i<n;++i) {
                auto len=DragQueryFileW(drop,i,nullptr,0);
                Str name(len+1,0); name.resize(DragQueryFileW(drop,i,name.data(),len+1)); names.push_back(move(name));
            }
            DragFinish(drop);
            if(!a.modal&&!a.dialogDepth&&!a.closing&&!names.empty()) {
                if(names.size()==1&&lower(names[0]).ends_with(L".soritheme")) {
                    if(a.v.page!=Page::Themes) a.go(Page::Themes);
                    a.previewThemeFile(names[0]);
                } else a.import(move(names));
            }
            return 0;
        }
        case WM_TIMER:
            if(!a.closing&&a.dialogDepth&&!a.closePending) {
                // Audio end and device events must keep progressing in native message loops.
                a.processPlayback();
            } else if(!a.closing&&!a.dialogDepth) {
                if(a.displayChangeDue&&GetTickCount64()>=a.displayChangeDue&&
                   !a.interactiveMove&&!IsIconic(hwnd)&&!IsZoomed(hwnd))
                    restoreDisplays(a,currentDisplays());
                a.tick();
            }
            return 0;
        case Ready:
            if(a.dialogDepth) a.readyDeferred=true;
            else if(!a.closing) a.worker.process();
            return 0;
        case WM_KILLFOCUS:
            if(a.rateChoice>=0) a.setRate(-1);
            break;
        case WM_KEYDOWN:
            if((lp&(1<<30))&&(wp==VK_SPACE||wp==VK_RETURN||wp=='L')) return 0;
            a.key(UINT(wp),GetKeyState(VK_SHIFT)<0,GetKeyState(VK_CONTROL)<0);return 0;
        case WM_MOUSEWHEEL: a.wheel(-GET_WHEEL_DELTA_WPARAM(wp)*.82f);return 0;
        case WM_MOUSELEAVE: a.mouseX=a.mouseY=-1;a.refresh();return 0;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,hwnd,0};TrackMouseEvent(&track);
            [[fallthrough]];
        }
        case WM_LBUTTONDOWN:case WM_LBUTTONUP:case WM_LBUTTONDBLCLK:case WM_RBUTTONUP:
            a.mouse(m,GET_X_LPARAM(lp)/a.scale,GET_Y_LPARAM(lp)/a.scale);return 0;
        case WM_CANCELMODE: a.cancelRowDrag();break;
        case WM_CAPTURECHANGED: a.cancelRowDrag();a.pressed=-1; a.drag=0; a.backgroundPress.reset();return 0;
        case WM_SETCURSOR:
            if(LOWORD(lp)==HTCLIENT&&a.which(a.mouseX,a.mouseY)>=0) {SetCursor(LoadCursorW(nullptr,IDC_HAND));return TRUE;}
            break;
        case WM_CLOSE:
            if(a.closing) return 0;
            if(a.dialogDepth) {a.closePending=a.closeDeferred=true;return 0;}
            a.closePending=false;
            if(!a.fatalError.empty()) {DestroyWindow(hwnd);return 0;}
            if(a.modal) {a.closeInput(false);return 0;}
            a.closing=true;
            rememberWindow(hwnd,a.prefs);
            if(a.state==App::Playing) a.q.pos=a.player.position;
            if(!a.save(Store::Settings|Store::Session,true)&&
                !a.confirm(L"저장하지 못했습니다. 마지막으로 저장된 데이터를 유지하고 종료할까요?",L"저장 오류")) {
                a.closing=false;return 0;
            }
            DestroyWindow(hwnd);return 0;
        case WM_DESTROY:
            a.closing=true; a.worker.quit=true; KillTimer(hwnd,1);
            a.player.stop();
            setTaskbarIdentity(hwnd,false);
            PostQuitMessage(a.fatalError.empty()?0:1);
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);
            a.hwnd=nullptr; a.edit=nullptr;
            break;
        }
    } catch(const Error& e) {
        if(m==WM_CREATE) {a.fatalError=e.why;return -1;}
        if(m==WM_PAINT) {
            // Keep App alive through the destruction of the parent and its controls.
            a.fatalError=e.why;
            if(a.dialogDepth) a.closeDeferred=true;
            else DestroyWindow(hwnd);
            return 0;
        }
        a.note(e.why);
        return 0;
    }
    return DefWindowProcW(hwnd,m,wp,lp);
}
HWND createPlayerWindow(App& app,HINSTANCE instance,const Str& database) {
    WNDCLASSEXW wc{sizeof(wc)};
    wc.style=CS_DBLCLKS;wc.lpfnWndProc=windowProc;wc.hInstance=instance;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.lpszClassName=windowClass;
    wc.hIcon=playerIcon(instance,SM_CXICON,GetDpiForSystem());
    wc.hIconSm=playerIcon(instance,SM_CXSMICON,GetDpiForSystem());
    RegisterClassExW(&wc);
    // Resolve the position before creation so the first layout uses the target monitor's DPI.
    app.databasePath=database;
    app.store.open(database,app.lib);
    auto r=selectWindowFrame(app.store,app.prefs,currentDisplays());
    app.restoringWindow=true;
    HWND window=CreateWindowExW(0,windowClass,L"Sori  ·  로컬 오디오 플레이어",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        r.left,r.top,r.right-r.left,r.bottom-r.top,nullptr,nullptr,instance,&app);
    RECT created{};
    if(window&&GetWindowRect(window,&created)&&!EqualRect(&created,&r))
        SetWindowPos(window,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE|SWP_NOZORDER);
    app.restoringWindow=false;
    return window;
}
int launch(HINSTANCE instance,int cmd) {
    App app;
    HWND window=createPlayerWindow(app,instance,dataPath());
    int result=1;
    if(window) {
        ShowWindow(window,cmd);
        if(app.hwnd) UpdateWindow(window);
        if(app.hwnd) refreshShellIconOnUpgrade(app.store);
        MSG msg{};
        while(app.hwnd) {
            auto status=GetMessageW(&msg,nullptr,0,0);
            if(status<=0) {if(!status) result=int(msg.wParam);break;}
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        if(app.hwnd) DestroyWindow(window);
        else if(app.fatalError.empty()) result=0;
    }
    if(!app.fatalError.empty()) {
        MessageBoxW(nullptr,app.fatalError.c_str(),L"Sori",MB_ICONERROR);
        return 1;
    }
    return result;
}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int cmd) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto lock=CreateMutexW(nullptr,FALSE,L"Local\\SoriPlayer.Single.1");
    if(lock&&GetLastError()==ERROR_ALREADY_EXISTS) {
        HWND previous=FindWindowW(sori::windowClass,nullptr);
        for(int attempt=0;!previous&&attempt<40;++attempt) {
            Sleep(50);
            previous=FindWindowW(sori::windowClass,nullptr);
        }
        if(previous) {
            ShowWindow(previous,SW_RESTORE);SetForegroundWindow(previous);
        }
        CloseHandle(lock);return 0;
    }
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE);
    SetCurrentProcessExplicitAppUserModelID(sori::appUserModelId);
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES};InitCommonControlsEx(&controls);
    int result=1;
    if(SUCCEEDED(MFStartup(MF_VERSION))) {
        result=sori::launch(instance,cmd);
        MFShutdown();
    } else MessageBoxW(nullptr,L"Windows 미디어 기능을 초기화할 수 없습니다.",L"Sori",MB_ICONERROR);
    CoUninitialize();
    if(lock) CloseHandle(lock);
    return result;
}
