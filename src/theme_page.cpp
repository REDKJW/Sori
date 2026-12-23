#include "app.h"

namespace sori {
namespace {
bool systemDark() {
    DWORD light=0,size=sizeof(light);
    auto status=RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&size);
    return status!=ERROR_SUCCESS||!light;
}
}
void App::syncSystemTheme() {
    if(prefs.baseMode==2&&skin->builtin()) syncSystemTheme(systemDark());
}
void App::syncSystemTheme(bool dark) {
    if(prefs.baseMode!=2||!skin->builtin()||prefs.dark==dark) return;
    bool showingActive=candidate==skin;
    prefs.dark=dark; theme();
    if(showingActive) candidate=skin;
    refresh();
}
void App::setMode(int mode) {
    if(mode<0||mode>2) return;
    auto next=prefs; next.baseMode=mode;
    next.dark=mode==2?systemDark():mode==0;
    if(store.writable()&&!store.applyTheme(next,L"",{})) {
        note(L"화면 모드를 저장하지 못했습니다.");return;
    }
    prefs=move(next); theme(); focus=-1; refresh();
}
void App::restoreTheme() {
    if(prefs.baseMode<0) prefs.baseMode=int(!prefs.dark);
    prefs.dark=prefs.baseMode==2?systemDark():prefs.baseMode==0;
    theme();
    try {
        Str active;
        savedThemes=store.themeNames(active);
        if(!active.empty()) {
            auto restored=parseTheme(store.themeData(active));
            if(restored->name!=active) throw Error{L"테마 이름을 확인할 수 없습니다."};
            prefs.dark=restored->dark;
            theme(restored);
        }
    } catch(const Error&) {
        note(L"저장된 테마를 열지 못해 기본 테마로 시작했습니다.",{},8500);
    }
}
void App::leaveThemes() {
    ++themeToken;themeBusy=false;
    candidate.reset();pendingTheme={};themeError.clear();pictures.clear();fonts.clear();
}
void App::chooseTheme(int index) {
    if(index<0||index>=int(savedThemes.size())+2) return;
    if(index<2) {
        leaveThemes();
        candidate=builtin(index==0);
    } else {
        auto name=savedThemes[index-2];
        if(name==skin->name) {leaveThemes();candidate=skin;}
        else requestTheme({},name);
    }
    refresh();
}
void App::previewThemeFile(const Str& path) {
    if(!path.empty()) requestTheme(path,{});
}
void App::requestTheme(const Str& path,const Str& stored) {
    // Store access stays on the UI thread. Only the immutable file data crosses threads.
    auto bytes=stored.empty()?Bytes{}:store.themeData(stored);
    themeError.clear();themeBusy=true;
    unsigned token=++themeToken;
    refresh();
    worker.submit([this,path,stored,token,bytes=move(bytes)]() mutable {
        Style result;
        Str error;
        try {
            if(stored.empty()) bytes=readThemeFile(path);
            result=parseTheme(bytes);
            if(!stored.empty() && result->name!=stored) throw Error{L"저장된 테마의 이름이 일치하지 않습니다."};
        } catch(const Error& e) {error=e.why;}
        catch(...) {error=L"테마 파일을 읽을 수 없습니다.";}
        worker.done([this,result,token,stored,error,bytes=move(bytes)]() mutable {
            if(token!=themeToken||v.page!=Page::Themes) return;
            themeBusy=false;
            if(!error.empty()) {
                themeError=error;
            } else {
                candidate=result;
                const bool loaded=stored.empty()&&
                    std::find(savedThemes.begin(),savedThemes.end(),result->name)!=savedThemes.end();
                if(stored.empty()&&(!loaded||store.themeData(result->name)!=bytes))
                    pendingTheme=move(bytes);
                else pendingTheme={};
                pictures.clear();fonts.clear();
            }
            focus=-1;refresh();
        });
    },true);
}
void App::applySelection() {
    if(!candidate||themeBusy) return;
    bool importing=!pendingTheme.empty();
    if(!importing&&candidate->name==skin->name) return;
    Str key=candidate->builtin()?L"":candidate->name;
    bool replace=importing&&std::find(savedThemes.begin(),savedThemes.end(),key)!=savedThemes.end();
    // The preview already identifies a replacement and asks for an explicit click.
    auto next=prefs; next.dark=candidate->dark;
    if(candidate->builtin()) next.baseMode=int(!next.dark);
    else if(next.baseMode<0) next.baseMode=int(!prefs.dark);
    if(store.writable()&&!store.applyTheme(next,key,pendingTheme)) {
        themeError=L"테마를 저장하지 못했습니다. 기존 테마를 유지합니다.";refresh();return;
    }
    if(importing&&!replace&&store.writable()) savedThemes.push_back(key);
    prefs=move(next);
    theme(candidate);pendingTheme={};themeError.clear();focus=-1;hoverSince=0;
    if(importing&&store.writable()) {
        int index=int(std::find(savedThemes.begin(),savedThemes.end(),key)-savedThemes.begin())+2;
        themeFirst=max(0,index-themeRows()+1);
    }
    refresh();
}
namespace {
float themeTop(float h,bool persisted) {
    return (h<535?59.f:82.f)+(persisted?0:24);
}
}
int App::themeRows() const {
    float height=barY-themeTop(H,store.writable())-(H<535?100:132);
    return max(1,int(height/(H<535?46.f:65.f)));
}
void App::themePreview(Box b) {
    // Render into the preview only. The actual navigation and player keep the applied style.
    auto current=skin;
    auto palette=c;
    skin=candidate;c=skin->colors;
    clip(b);
    fill(b,c.bg);
    picture(Part::Background,b,0,skin->backgroundOpacity);
    float x=b.x+16,y=b.y+12,w=b.w-32;
    bool compact=b.h<220;
    if(b.h>=94) {
        Box headerBox{b.x,b.y,b.w,compact?38.f:50.f};
        const auto top=paintBar(Part::Header,b,headerBox);
        float mid=headerBox.y+headerBox.h/2;
        Box logo{x,mid-11,23,23},title{x+32,mid-14,78,28},tab{x+120,mid-14,80,28};
        headerLogo(logo);
        text(L"보관함",title,16,top.at(title).text,700);
        text(L"재생 중",tab,14,top.at(tab).sub);
        fill({title.x,b.y+headerBox.h-3,48,3},top.palette.accent,2);
        fill({b.x,b.y+headerBox.h-1,b.w,1},top.palette.rule);
        if(!compact) {
            Box plus{x+w-108,mid-16,108,32};
            panel(Part::PrimaryButton,plus,c.primary,8);
            text(L"＋  파일 추가",plus,13,c.onPrimary,700,1);
        }
        y=b.y+headerBox.h+6;
    }
    float bar=compact?52.f:65.f;
    if(b.y+b.h-bar-y>112) {
        Box search{x,y,w,33};
        panel(Part::Search,search,c.field,8);
        icon(0xe721,{x+6,y,28,33},15,c.sub);
        text(L"곡, 아티스트, 앨범 검색",{x+37,y,w-46,33},13,c.sub);
        y+=44;
    }
    float remaining=b.y+b.h-bar-y-8;
    float row=min(61.f,remaining);
    for(int i=0;i<2&&row>28&&remaining>=row-1;i++) {
        Box r{x,y,w,row-2};
        if(i==0) panel(Part::SelectedRow,r,c.selected,8);
        else outline(Part::Row,r,8);
        float side=min(40.f,row-12);
        art({x+8,y+(row-side)/2,side,side},i,{});
        const auto songName=i?L"열두 시의 별":skin->fontFamily.empty()?L"녹색 수평선":L"녹색 수평선 · Horizon";
        text(songName,{x+20+side,y,w*.5f-20-side,row},14,i?c.text:c.accent,700);
        text(i?L"모래":L"여울",{x+w*.56f,y,w*.2f,row},13,c.sub);
        text(i?L"4:16":L"3:44",{x+w-68,y,52,row},13,c.sub,400,2);
        y+=row+4;remaining-=row+4;
    }
    y=b.y+b.h-bar;
    const auto lowerBar=paintBar(Part::Player,b,{b.x,y,b.w,bar});
    fill({b.x,y,b.w,1},lowerBar.palette.rule);
    float mid=y+bar/2;
    Box name{x,mid-21,108,22},artist{x,mid+1,108,20},time{x+w-54,mid-16,47,32};
    float spacing=skin->typography.playerTitleSpacing;
    if(spacing>0) measuredText(L"NOCTURNE",name,14,lowerBar.at(name).text,700,nullptr,0,spacing);
    else text(L"녹색 수평선",name,14,lowerBar.at(name).text,700);
    text(L"여울",artist,13,lowerBar.at(artist).sub);
    drawPlay({x+116,mid-18,36,36},false,false,lowerBar.palette);
    slider({x+172,mid-12,w-236,24},.36f,0,{},lowerBar.palette);
    circle(x+172+(w-236)*.36f,mid,4,lowerBar.palette.accent);
    text(L"1:21",time,13,lowerBar.at(time).text,400,2);
    outline(Part::Background,b);
    unclip();
    skin=current;c=palette;
    edge(b,c.rule,1);
}
void App::themePage() {
    float top=themeTop(H,store.writable());
    float x=max(pad,(W-956)/2),w=W-2*x;
    bool tight=H<535;
    glyph({x-6,top,36,39},0xe72b,L"뒤로",[this]{back();});
    text(L"테마",{x+42,top,100,38},24,c.text,700);
    button({x+w-164,top,164,39},L"테마 불러오기",[this]{
        auto files=pickFiles(false,false,true);
        if(!files.empty()) previewThemeFile(files.front());
    },1,0xe8b7);
    float y=top+(tight?49.f:60.f);
    float left=w*.315f;
    float right=x+left+24,wide=w-left-24;
    float end=barY-(tight?10.f:22.f);
    float bottom=end-(tight?41.f:51.f);
    int rows=themeRows(),n=int(savedThemes.size())+2;
    themeFirst=clamp(themeFirst,0,max(0,n-rows));
    float step=tight?46.f:65.f;
    for(int i=themeFirst;i<min(n,themeFirst+rows);++i) {
        Str name=i==0?darkName:i==1?lightName:savedThemes[i-2];
        bool active=skin->name==name;
        bool selected=candidate&&candidate->name==name&&pendingTheme.empty();
        Box b{x,y+(i-themeFirst)*step,left,step-6};
        panel(Part::Card,b,selected?c.selected:b.has(mouseX,mouseY)?c.field:c.hover,9);
        if(selected) edge(b,c.accent,radius(Part::Card,b,9),1.5f);
        icon(i==0?0xe708:i==1?0xe706:0xe790,{x+5,b.y,40,b.h},19,selected?c.accent:c.sub);
        text(name,{x+47,b.y,left-90,tight?b.h:35.f},14,c.text,700);
        if(!tight) text(i<2?L"기본 제공":L"가져온 테마",{x+47,b.y+30,left-78,22},12,c.sub);
        if(active) icon(0xe73e,{x+left-40,b.y,32,b.h},17,c.primary);
        hit(b,name,[this,i]{chooseTheme(i);}).tooltip=false;
    }
    if(n>rows) {
        glyph({x,bottom+5,36,32},0xe70e,L"이전 테마",[this]{themeFirst=max(0,themeFirst-1);refresh();});
        text(to_wstring(themeFirst+1)+L" – "+to_wstring(themeFirst+rows)+L"  /  "+to_wstring(n),
            {x+45,bottom+5,left-90,32},13,c.sub,400,1);
        glyph({x+left-36,bottom+5,36,32},0xe70d,L"다음 테마",[this]{++themeFirst;refresh();});
    }
    if(!candidate) candidate=skin;
    bool importing=!pendingTheme.empty();
    bool active=!importing&&candidate->name==skin->name;
    bool replace=importing&&std::find(savedThemes.begin(),savedThemes.end(),candidate->name)!=savedThemes.end();
    auto status=themeBusy?L"읽는 중…":active?L"사용 중":L"미리보기";
    float titleWidth=wide-99;
    if(!candidate->fontFamily.empty()||!candidate->typography.nowTitle.fontFamily.empty()) {
        float hintWidth=titleWidth*.57f;
        titleWidth-=hintWidth;
        const auto& title=candidate->typography.nowTitle;
        Str hint=title.fontMissing?L"곡명 글꼴 미설치 · 공통 글꼴 사용":
                 candidate->fontMissing?L"글꼴 미설치 · 맑은 고딕 사용":
                 !title.fontFamily.empty()?L"곡명 글꼴  "+title.fontFamily:L"글꼴  "+candidate->fontFamily;
        text(hint,{right+titleWidth+6,y-1,hintWidth-6,30},13,c.sub,400,2);
    }
    text(candidate->name,{right,y-1,titleWidth,30},17,c.text,700);
    text(status,{right+wide-98,y-1,98,30},13,c.accent,700,2);
    float previewTop=y+(tight?31:39);
    float cy=end-(tight?33.f:38.f),ch=tight?33.f:38.f;
    float extra=themeError.empty()?0:max(0.f,min(62.f,height(themeError,wide-122,13))-ch);
    themePreview({right,previewTop,wide,bottom-previewTop-extra});
    if(!themeError.empty()) {
        text(themeError,{right,cy-extra,wide-122,ch+extra},13,c.danger,700,0,true);
        button({right+wide-112,cy,112,ch},L"닫기",[this]{themeError.clear();refresh();});
    } else if(!themeBusy) {
        if(!active&&!importing&&!candidate->builtin()) {
            button({right,cy,76,ch},L"제거",[this]{
                Str name=candidate->name;
                if(!confirm(L"‘"+name+L"’을 테마 목록에서 제거할까요? 원본 파일은 유지됩니다.",L"테마 제거")) return;
                if(!store.removeTheme(name)) {themeError=L"테마를 제거하지 못했습니다.";refresh();return;}
                std::erase(savedThemes,name);leaveThemes();candidate=skin;focus=-1;refresh();
            },3);
        }
        if(active) {
            text(L"테마 파일을 이 창에 끌어놓을 수 있습니다.",{right,cy,wide-118,ch},13,c.sub);
            button({right+wide-110,cy,110,ch},L"설정으로",[this]{if(history.empty()||history.back().page!=Page::Settings) go(Page::Settings);else back();});
        } else {
            if(replace) text(L"같은 이름의 저장된 테마를 교체합니다.",{right,cy,wide-232,ch},13,c.sub);
            button({right+wide-220,cy,83,ch},L"취소",[this]{leaveThemes();candidate=skin;focus=-1;refresh();});
            button({right+wide-126,cy,126,ch},replace?L"교체 적용":L"테마 적용",[this]{applySelection();},1);
        }
    }
}
}
