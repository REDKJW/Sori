#include "app.h"
#include "window_position.h"

namespace sori {
void App::lyricsPanel(Box b) {
    bool timed=!words.times.empty();
    bool paragraph=prefs.paragraph&&timed;
    auto t=song();
    bool fallback=!words.lines.empty()&&!lyricError.empty();
    nowContent.push_back(measuredText(fallback?L"연결 끊김":t->lyrics.empty()?L"내장 가사":L"가사",
        {b.x,b.y,b.w-(timed?218:0),35},W<900?14:17,fallback?c.danger:c.text,700));
    if(timed) {
        if(!follow) button({b.x+b.w-214,b.y,116,34},L"현재 가사로",[this]{follow=true;},2);
        button({b.x+b.w-92,b.y,92,34},paragraph?L"전체 보기":L"현재 문단",[this]{
            auto next=lib; next.prefs.paragraph=!prefs.paragraph;commit(move(next),Store::Settings);follow=true;
        },3);
    }
    Box body{b.x,b.y+45,b.w,b.h-92};
    if(words.lines.empty()) {
        measuredText(lyricError.empty()?L"이 곡의 LRC 또는 TXT 파일을 연결하세요.":lyricError,body,15,
                     lyricError.empty()?c.sub:c.danger,400,&nowContent);
    } else {
        Id active=words.current(q.pos);
        if(lastWidth!=body.w||lyricHeights.size()!=words.lines.size()) {
            lyricHeights.clear(); lastWidth=body.w;
            for(auto& l:words.lines) lyricHeights.push_back(height(l.text,body.w-34,17)+21);
        }
        float total=0,mark=-1,groupH=0;
        for(size_t i=0;i<words.lines.size();++i) {
            auto& l=words.lines[i];
            if(active>=0&&l.ms==active) {
                if(mark<0) mark=total;
                groupH+=lyricHeights[i];
            }
            total+=lyricHeights[i];
        }
        lyricMax=max(0.f,total-body.h);
        lyricScroll=clamp(lyricScroll,0.f,lyricMax);
        if(follow&&timed) lyricScroll=clamp(mark+groupH/2-body.h/2,0.f,lyricMax);
        float top=paragraph&&follow?body.y+(body.h-groupH)/2:body.y-lyricScroll;
        clip(body);
        for(size_t i=0;i<words.lines.size()&&top<body.y+body.h;++i) {
            auto& l=words.lines[i];
            bool current=active>=0&&l.ms==active;
            if(paragraph&&follow&&!current) continue;
            float h=lyricHeights[i];
            if(top+h>body.y) {
                Box lineBox{body.x,top,body.w-2,h-2};
                if(current) panel(Part::CurrentLyric,lineBox,c.selected,8);
                else panel(Part::Lyric,lineBox,c.hover,8,l.ms>=0&&lineBox.has(mouseX,mouseY)?1.f:0.f);
                text(l.text,{body.x+16,top,body.w-34,h},17,current?c.primary:c.sub,current?700:400,0,true);
                float lo=max(top,body.y),hi=min(top+h,body.y+body.h);
                Box row{body.x,lo,body.w-2,hi-lo};
                if(l.ms>=0) hit(row,clockText(l.ms)+L"로 이동",[this,ms=l.ms]{seek(ms);}).target=l.ms;
                else nowContent.push_back(row);
            }
            top+=h;
        }
        if(paragraph&&follow&&active<0)
            nowContent.push_back(measuredText(L"첫 가사를 기다리는 중",body,15,c.faint,400,nullptr,1));
        unclip();
        if(!paragraph||!follow) scrollBar(body.y,body.y+body.h,lyricScroll,lyricMax,4);
    }
    button({b.x,b.y+b.h-37,146,36},t->lyrics.empty()?L"가사 파일 연결":L"가사 파일 변경",[this]{attachLyrics();});
    if(!t->lyrics.empty()) button({b.x+155,b.y+b.h-37,100,36},L"연결 해제",[this]{
        auto s=*song(); s.lyrics.clear();s.cp=0;
        if(commitTrackPrefs(move(s))) loadLyrics();
    },3);
}
void App::now() {
    float y=(H<535?64.f:92.f)+(store.writable()?0:24);
    float bottom=barY-(H<535?14:30);
    auto t=song();
    if(!t) {
        empty(L"선택한 곡이 없습니다",L"보관함에서 곡을 두 번 눌러 재생하세요.",L"보관함 열기",[this]{go(Page::Music);});
        return;
    }
    const float contentTop=(H<535?51.f:64.f)+(store.writable()?0:24);
    nowBody={0,contentTop,W,barY-contentTop};
    bool hasLyrics=!t->lyrics.empty()||!words.lines.empty();
    bool wordsOpen=hasLyrics&&hiddenLyrics!=t->id;
    float split=wordsOpen?W*.55f:W-pad;
    float room=split-pad;
    float side=std::min({bottom-y-18,room*(wordsOpen?.44f:.46f),wordsOpen?345.f:440.f});
    float mid=(bottom+y)/2;
    float left=wordsOpen?pad:pad+max(0.f,(room-side-425)/2);
    loadArt(t->id);
    Box coverBox{left,mid-side/2,side,side};
    nowContent.push_back(coverBox);
    art(coverBox,t->id,covers.contains(t->id)?covers.at(t->id):Art{});
    float x=left+side+(room>620?38:21);
    float w=split-x-(wordsOpen?14:0);
    float dy=mid-(wordsOpen?96.f:116.f);
    nowContent.push_back(measuredText(audioLabel(t->path)+L"    /    "+clockText(t->ms),{x,dy,w,23},13,c.faint,700));
    Box titleBox{x,dy+30,w,78};
    const auto& title=fitTitle(t->title,titleBox.w,titleBox.h);
    if(title.layout) drawMeasured(title.layout.Get(),title.length,titleBox,c.text,&nowContent);
    else measuredText(t->title,titleBox,18,c.text,700,&nowContent);
    nowContent.push_back(measuredText(t->artistName(),{x,dy+114,w,26},17,c.accent,700));
    auto album=measuredText(t->albumName(),{x,dy+145,w,26},15,c.sub,400,nullptr,0,skin->typography.nowAlbumSpacing);
    hit(album,L"앨범 열기",[this,s=t->albumName()]{albumPage(s);}).target=t->id;
    glyph({x-7,dy+177,37,36},t->fav?0xe735:0xe734,L"즐겨찾기",[this,id=t->id]{favorite(id);},t->fav,20,Part::Favorite);
    if(hasLyrics) {
        button({x+42,dy+177,min(w-42,114.f),36},wordsOpen?L"표지 보기":L"가사 보기",
            [this,wordsOpen]{hiddenLyrics=wordsOpen?q.current():0;refresh();},2);
    } else {
        Box link{x+42,dy+177,min(w-42,160.f),36};
        bool primary=skin->primaryLyricsButton;
        button(link,L"가사 파일 연결",[this]{attachLyrics();},primary?1:2);
        // A white accent on a white primary surface needs a contrasting inner ring.
        bool focused=focus==int(hits.size())-1;
        if(primary&&(focused||link.has(mouseX,mouseY)))
            edge(link.inset(3),c.onPrimary,max(0.f,radius(Part::PrimaryButton,link,8)-3),focused?2.f:1.f);
    }
    if(wordsOpen) {
        fill({split,y+10,1,bottom-y-20},c.rule);
        float gap=W<900?19.f:32.f;
        lyricsPanel({split+gap,y,W-split-gap-pad,bottom-y});
    }
    if(!problem.empty()) {
        nowContent.push_back(measuredText(problem,{pad,barY-34,W-2*pad-102,31},13,c.danger,700));
        button({W-pad-95,barY-37,95,32},deviceLost?L"장치 선택":L"다시 시도",[this]{if(deviceLost)pickDevice();else toggle();});
    }
}
void App::switchMark(float x,float y,bool on) {
    panel(Part::Toggle,{x,y-13,49,26},on?c.primary:c.faint,13);
    circle(x+(on?36:13),y,9,on?c.onPrimary:c.bg);
}
namespace {
enum class Setting { Theme, Playback, Mode, Normalize, Eq, Resume, Output, Library };
struct SettingsRow {Setting id;const wchar_t* title;wchar_t icon;};
constexpr SettingsRow settingsRows[]={
    {Setting::Theme,L"테마",0xe790},
    {Setting::Playback,L"재생 동작",0xe768},
    {Setting::Mode,L"기본 테마 화면 모드",0xe793},
    {Setting::Normalize,L"음량 평준화",0xe767},
    {Setting::Eq,L"이퀄라이저 (EQ)",0xe9e9},
    {Setting::Resume,L"이어 듣기",0xe823},
    {Setting::Output,L"출력 장치",0xe767},
    {Setting::Library,L"로컬 보관함",0xe8f1}
};
constexpr float versionHeight=34;
}
void App::layoutSettings() {
    listY=settingsTop()+(H<535?43:49);
    rowH=82;
    limit=max(0.f,listY+std::size(settingsRows)*rowH+versionHeight-settingsBottom());
}
void App::finishSettingsList(size_t first) {
    unclip();
    // Offscreen controls stay in the tab order, but only the visible part accepts clicks.
    for(auto i=first;i<hits.size();++i) {
        auto& b=hits[i].box;
        hits[i].settingRow=int((b.y+b.h/2+v.scroll-listY)/rowH);
        float bottom=min(b.y+b.h,settingsBottom());
        b.y=clamp(b.y,listY,settingsBottom());
        b.h=max(0.f,bottom-b.y);
    }
    scrollBar(listY,settingsBottom(),v.scroll,limit,3);
}
void App::settings() {
    float top=settingsTop();
    float x=max(pad,(W-790)/2),w=W-2*x;
    glyph({x-7,top,35,40},0xe72b,L"뒤로",[this]{back();});
    text(L"설정",{x+40,top,w-348,40},25,c.text,700);
    text(to_wstring(defaultWindowDips.cx)+L" × "+to_wstring(defaultWindowDips.cy),
         {x+w-300,top,106,40},14,c.sub,400,2);
    button({x+w-180,top+2,180,36},L"기본 해상도로 재조정",[this]{resetWindowSize();},2,0xe9a6);
    auto first=hits.size();
    clip({x,listY,w,settingsBottom()-listY});
    float y=listY-v.scroll,body=rowH-8;
    for(auto row:settingsRows) {
        Box card{x,y,w,body},action{x+w-152,y+(body-36)/2,132,36};
        float mid=y+body/2;
        panel(Part::Card,card,c.hover,11);
        icon(row.icon,{x+9,y,48,body},21,c.accent);
        text(row.title,{x+64,mid-24,w-239,24},15,c.text,700);
        auto describe=[&](const Str& description,float reserve=0) {
            text(description,{x+64,mid+1,w-239-reserve,22},13,c.sub);
        };
        switch(row.id) {
        case Setting::Theme: {
            describe(skin->name,74);
            hit(card,row.title,[this]{go(Page::Themes);});
            const Color tones[]={c.primary,c.accent,c.field};
            for(int i=0;i<3;++i) {
                circle(x+w-226+22*i,mid,8,tones[i]);
                circle(x+w-226+22*i,mid,8,c.sub,1,.36f);
            }
            button(action,L"테마 관리",[this]{go(Page::Themes);},2);
            break;
        }
        case Setting::Playback: {
            const auto& opts=prefs.playback;
            describe(L"←  "+to_wstring(opts.left)+L"초 뒤로     →  "+to_wstring(opts.right)+L"초 앞으로     ·     음량 간격 "+to_wstring(opts.volumeStep)+L"%");
            hit(card,row.title,[this]{go(Page::Playback);});
            button(action,L"동작 설정",[this]{go(Page::Playback);},2);
            break;
        }
        case Setting::Mode:
            if(skin->builtin()) {
                describe(L"Windows 앱의 화면 모드를 따르거나 직접 선택하세요.",138);
                int mode=prefs.baseMode<0?int(!prefs.dark):prefs.baseMode;
                const wchar_t* names[]={L"다크",L"라이트",L"시스템 설정 따르기"};
                for(int i=0;i<3;++i) {
                    Box b{x+w-332+i*82,action.y,i==2?148.f:76.f,36};
                    button(b,names[i],[this,i]{setMode(i);},mode==i?1:2);
                }
            } else {
                describe(L"가져온 테마는 자체 화면 모드를 유지합니다.");
                button(action,L"기본 테마로",[this]{setMode(max(0,prefs.baseMode));},2);
            }
            break;
        case Setting::Normalize:
            describe(L"음량 정보가 있는 곡에만 적용됩니다. (ReplayGain)");
            switchMark(x+w-82,mid,prefs.normalize);
            hit(card,prefs.normalize?L"음량 평준화 끄기":L"음량 평준화 켜기",
                [this]{setEffects(prefs.eq,!prefs.normalize);});
            break;
        case Setting::Eq:
            describe(L"음악이나 음성에 맞게 소리의 균형을 조절합니다.");
            button(action,eqNames[prefs.eq],[this]{pickEq();},2);
            break;
        case Setting::Resume:
            describe(L"대기열과 위치를 이 PC에 저장합니다. 끄면 저장된 세션을 지웁니다.");
            switchMark(x+w-82,mid,prefs.resume);
            hit(card,prefs.resume?L"이어 듣기 끄기":L"이어 듣기 켜기",[this]{
                auto next=lib;next.prefs.resume=!prefs.resume;
                if(commit(move(next),Store::Settings|Store::Session)&&store.writable())
                    note(prefs.resume?L"다음 실행 때 멈춘 자리에서 이어 들을 수 있습니다.":L"저장된 재생 세션을 지웠습니다.");
            });
            break;
        case Setting::Output: {
            Str device=prefs.device.empty()?L"첫 재생 시 기본 장치로 고정":L"선택한 장치가 연결되어 있지 않습니다.";
            for(auto& d:outputs) if(prefs.device==d.id) device=d.name;
            describe(device);
            button(action,L"장치 선택",[this]{pickDevice();},2);
            break;
        }
        case Setting::Library:
            describe(store.busy()?L"다른 작업에서 보관함을 사용 중입니다. 임시 설정은 저장되지 않습니다.":store.writable()?L"자동 저장 중  ·  원본 음원과 가사는 변경하지 않습니다.":L"임시 모드  ·  기존 데이터는 보호됩니다.");
            if(store.busy()) button(action,L"다시 열기",[this]{retryLibrary();});
            else if(store.writable()) button(action,L"다시 저장",[this]{if(save(Store::All))note(L"저장했습니다.");});
            break;
        }
        y+=rowH;
    }
    text(L"Sori   0.13.1     ·     Windows x64     ·     로컬 오디오 플레이어",{x+3,y,w,versionHeight},13,c.faint);
    finishSettingsList(first);
}
void App::inputLayer() {
    hits.clear();
    fill({0,0,W,H},0x00070d,0,.68f);
    float x=W/2-218,y=H/2-110;
    panel(Part::Dialog,{x,y,436,220},c.bar,16);
    text(prompt,{x+24,y+19,389,42},20,c.text,700);
    Box b=nameBox();
    Box input{b.x-10,b.y-10,b.w+20,b.h+20};
    panel(Part::Search,input,c.field,8);
    edge(input,invalidNumber?c.danger:c.accent,radius(Part::Search,input,8));
    if(editingNumber) {
        const auto& n=*editingNumber;
        auto hint=to_wstring(n.low)+L"~"+to_wstring(n.high)+(n.field==&PlaybackOptions::volumeStep?L"%":L"초");
        if(n.zero) hint+=Str(L"   ·   0은 ")+n.zero;
        if(invalidNumber) hint=L"정수를 입력하세요   ·   "+hint;
        text(hint,{x+24,y+124,389,24},13,invalidNumber?c.danger:c.sub);
    }
    button({x+220,y+154,90,40},L"취소",[this]{closeInput(false);});
    button({x+321,y+154,90,40},L"저장",[this]{closeInput(true);},1);
}
void App::draw() {
    hits.clear(); nowBody={}; nowContent.clear(); visibleArt.clear();
    rt->Clear(rgb(c.bg));
    picture(Part::Background,{0,0,W,H},0,skin->backgroundOpacity);
    outline(Part::Background,{0,0,W,H});
    header();
    if(v.page==Page::Now) now();
    else if(v.page==Page::Settings) settings();
    else if(v.page==Page::Playback) playbackPage();
    else if(v.page==Page::Themes) themePage();
    else browser();
    controls();
    if(!fetching.empty()) worker.pruneArt(visibleArt,fetching);
    if(!notice.empty()||inFlight>0) {
        auto message=inFlight?L"음원 파일을 확인하고 있습니다…":notice;
        float w=min(W-2*pad,max(245.f,message.size()*13.f+(details.empty()?44.f:126.f)));
        float x=(W-w)/2,y=barY-54;
        if(v.page==Page::Themes) {
            float left=max(pad,(W-956)/2);
            w=min(w,W-2*left-324);
            x=left+133+(W-2*left-324-w)/2;
            y=(H<535?57.f:80.f)+(store.writable()?0:24);
        }
        panel(Part::Notice,{x,y,w,43},c.text,11);
        text(message,{x+16,y,w-(details.empty()?32:104),43},14,c.bg,700,1);
        if(!details.empty()) text(L"상세 보기",{x+w-87,y,77,43},13,c.bg,700,1);
        hit({x,y,w,43},L"알림 닫기",[this]{if(!details.empty())show(details);notice.clear();details.clear();refresh();});
    }
    if(modal) inputLayer();
    else if(rateChoice>=0) ratePicker();
    if(focus>=0&&focus<int(hits.size())) edge(hits[focus].box.inset(1),c.accent,5,2);
    int k=which(mouseX,mouseY);
    if(!drag&&k>=0&&hits[k].tooltip&&!hits[k].label.empty()&&hoverSince&&GetTickCount64()-hoverSince>=600) {
        auto& s=hits[k].label;
        float width=min(W-40,32+s.size()*13.f);
        float x=clamp(mouseX-width/2,10.f,W-width-10),y=mouseY>48?mouseY-42:mouseY+24;
        panel(Part::Notice,{x,y,width,32},c.text,7);
        text(s,{x+8,y,width-16,32},13,c.bg,400,1);
    }
}
}
