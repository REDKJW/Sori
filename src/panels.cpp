#include "app.h"

namespace sori {
void App::lyricsPanel(Box b) {
    bool timed=!words.times.empty();
    bool paragraph=prefs.paragraph&&timed;
    auto t=song();
    nowContent.push_back(measuredText(L"가사",{b.x,b.y,55,35},18,c.text,700));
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
                if(l.ms>=0) hit(row,clockText(l.ms)+L"로 이동",[this,ms=l.ms]{seek(ms);});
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
        auto next=lib; auto& s=next.songs.at(q.current()); s.lyrics.clear();s.cp=0;
        if(commit(move(next),Store::Catalog)) loadLyrics();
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
    bool wordsOpen=!t->lyrics.empty();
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
    int titleSize=w>320?32:w>218?25:20;
    float dy=mid-(wordsOpen?96.f:116.f);
    nowContent.push_back(measuredText(L"MP3    /    "+clockText(t->ms),{x,dy,w,23},13,c.faint,700));
    Str display=t->title;
    while(titleSize>18 && height(display,w,titleSize)>78) --titleSize;
    if(height(display,w,titleSize)>78) {
        size_t low=0,high=display.size();
        while(low+1<high) {
            auto n=(low+high)/2;
            if(height(display.substr(0,n)+L"…",w,titleSize)<=78) low=n;
            else high=n;
        }
        if(low&&IS_HIGH_SURROGATE(display[low-1])) --low;
        display=display.substr(0,low)+L"…";
    }
    measuredText(display,{x,dy+30,w,78},titleSize,c.text,700,&nowContent);
    nowContent.push_back(measuredText(t->artistName(),{x,dy+114,w,26},17,c.accent,700));
    auto album=measuredText(t->albumName(),{x,dy+145,w,26},15,c.sub);
    hit(album,L"앨범 열기",[this,s=t->albumName()]{albumPage(s);});
    glyph({x-7,dy+177,37,36},t->fav?0xe735:0xe734,L"즐겨찾기",[this,id=t->id]{favorite(id);},t->fav,20,Part::Favorite);
    if(!wordsOpen) button({x+42,dy+177,min(w-42,160.f),36},L"가사 파일 연결",[this]{attachLyrics();},2);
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
void App::settings() {
    float top=(H<535?56.f:83.f)+(store.writable()?0:24);
    float x=max(pad,(W-790)/2),w=W-2*x;
    glyph({x-7,top,35,40},0xe72b,L"뒤로",[this]{back();});
    text(L"설정",{x+40,top,w-60,40},25,c.text,700);
    float y=top+(H<535?43:49);
    float step=min(86.f,(barY-y-6)/5),body=step-(step>=60?7:4);
    float bh=min(36.f,body-4);
    auto action=[&]{return Box{x+w-152,y+(body-bh)/2,132,bh};};
    auto card=[&](Str name,Str description,wchar_t glyphCode,float reserve=0) {
        panel(Part::Card,{x,y,w,body},c.hover,11);
        icon(glyphCode,{x+9,y,48,body},21,c.accent);
        float mid=y+body/2;
        if(body<51) {
            text(name,{x+60,y,96,body},15,c.text,700);
            text(description,{x+164,y,w-332-reserve,body},13,c.sub);
        } else {
            text(name,{x+64,mid-24,w-239,24},15,c.text,700);
            text(description,{x+64,mid+1,w-239-reserve,22},13,c.sub);
        }
    };
    card(L"테마",skin->name,0xe790,74);
    hit({x,y,w,body},L"테마",[this]{go(Page::Themes);});
    const Color tones[]={c.primary,c.accent,c.field};
    for(int i=0;i<3;++i) {
        circle(x+w-226+22*i,y+body/2,8,tones[i]);
        circle(x+w-226+22*i,y+body/2,8,c.sub,1,.36f);
    }
    button(action(),L"테마 관리",[this]{go(Page::Themes);},2);
    y+=step;
    const auto& opts=prefs.playback;
    card(L"재생 동작",L"←  "+to_wstring(opts.left)+L"초 뒤로     →  "+to_wstring(opts.right)+L"초 앞으로     ·     음량 간격 "+to_wstring(opts.volumeStep)+L"%",0xe768);
    hit({x,y,w,body},L"재생 동작",[this]{go(Page::Playback);});
    button(action(),L"동작 설정",[this]{go(Page::Playback);},2);
    y+=step;
    card(L"이어 듣기",L"대기열과 위치를 이 PC에 저장합니다. 끄면 저장된 세션을 지웁니다.",0xe823);
    switchMark(x+w-82,y+body/2,prefs.resume);
    hit({x,y,w,body},prefs.resume?L"이어 듣기 끄기":L"이어 듣기 켜기",[this]{
        auto next=lib; next.prefs.resume=!prefs.resume;
        if(commit(move(next),Store::Settings|Store::Session)&&store.writable())
            note(prefs.resume?L"다음 실행 때 멈춘 자리에서 이어 들을 수 있습니다.":L"저장된 재생 세션을 지웠습니다.");
    });
    y+=step;
    Str device=prefs.device.empty()?L"첫 재생 시 기본 장치로 고정":L"선택한 장치가 연결되어 있지 않습니다.";
    for(auto& d:outputs) if(prefs.device==d.id) device=d.name;
    card(L"출력 장치",device,0xe767);
    button(action(),L"장치 선택",[this]{pickDevice();},2);
    y+=step;
    card(L"로컬 보관함",store.writable()?L"자동 저장 중  ·  원본 음원과 가사는 변경하지 않습니다.":L"임시 모드  ·  기존 데이터는 보호됩니다.",0xe8f1);
    if(store.writable()) button(action(),L"다시 저장",[this]{if(save(Store::All))note(L"저장했습니다.");});
    y+=step;
    if(barY-y>34) text(L"Sori   0.5.0     ·     Windows x64     ·     로컬 MP3 플레이어",{x+3,y,w,34},13,c.faint);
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
    hits.clear(); nowBody={}; nowContent.clear();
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
    if(!notice.empty()||inFlight>0) {
        auto message=inFlight?L"MP3 파일을 확인하고 있습니다…":notice;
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
