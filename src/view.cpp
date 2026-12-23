#include "app.h"

namespace sori {
namespace {
// WIC stores premultiplied BGRA. Combine layers in the same order as paintBar.
struct Sample {
    float r,g,b;
    explicit Sample(Color c):r(float(c>>16)),g(float((c>>8)&255)),b(float(c&255)){}
    void over(const Art& img,Box box,float opacity,float x,float y) {
        if(!img||opacity<=0||box.w<=0||box.h<=0) return;
        ImageFit fit(box,*img);
        int u=clamp(int((x-fit.x)/fit.scale),0,int(img->w)-1);
        int v=clamp(int((y-fit.y)/fit.scale),0,int(img->h)-1);
        auto p=img->pixels.data()+4*(v*img->w+u);
        float through=1-opacity*p[3]/255;
        r=r*through+opacity*p[2]; g=g*through+opacity*p[1]; b=b*through+opacity*p[0];
    }
    float luminance() const {
        static const auto linear=[] {
            std::array<float,256> table{};
            for(int i=0;i<256;i++) {
                float v=i/255.f;
                table[i]=v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);
            }
            return table;
        }();
        auto channel=[](float v){return linear[clamp(int(v+.5f),0,255)];};
        return .2126f*channel(r)+.7152f*channel(g)+.0722f*channel(b);
    }
};
}
Theme BarPaint::at(Box target,bool tabHover) const {
    if(!style.autoText&&!style.autoSub) return palette;
    const bool top=part==Part::Header;
    float lum=0;
    if(tabHover) lum=Sample(palette.hover).luminance();
    else {
        // Sample each label independently, including gradients and transparent PNGs.
        constexpr int cols=9,rows=5;
        for(int j=0;j<rows;++j) for(int i=0;i<cols;++i) {
            float x=target.x+target.w*(i+.5f)/cols,y=target.y+target.h*(j+.5f)/rows;
            Sample bg(top?skin.headerBase.value_or(palette.bg):palette.bar);
            if(top&&!skin.headerBase)
                bg.over(skin.picture(Part::Background),window,skin.backgroundOpacity,x,y);
            bg.over(skin.picture(part),strip,top?skin.headerOpacity:skin.playerOpacity,x,y);
            lum+=bg.luminance();
        }
        lum/=cols*rows;
    }
    Theme result=palette;
    const bool lightInk=1.05f/(lum+.05f)>(lum+.05f)/.05f;
    const Color ink=lightInk?0xffffff:0x000000;
    if(style.autoText) result.text=ink;
    if(style.autoSub) {
        const Color soft=lightInk?0xe5e5e5:0x242424;
        float l=Sample(soft).luminance();
        result.sub=(max(l,lum)+.05f)/(min(l,lum)+.05f)>=4.5f?soft:ink;
    }
    return result;
}
Hit& App::hit(Box b,Str label,Fn fn,Id row,int sliderType) {
    hits.push_back({b,move(label),move(fn),row,sliderType});
    return hits.back();
}
void App::button(Box b,Str label,Fn fn,int mode,wchar_t code) {
    bool hover=b.has(mouseX,mouseY);
    Color fg=mode==1?c.onPrimary:mode==2?c.accent:mode==3?c.sub:c.text;
    auto part=mode==1?Part::PrimaryButton:mode>=2?Part::Chip:Part::Button;
    float r=radius(part,b,8);
    if(mode!=3||hover) fill(b,mode==1?c.primary:mode==2?c.selected:mode==3?c.hover:c.field,r);
    if(hover) fill(b,c.text,r,.07f);
    outline(part,b,8);
    if(code) icon(code,{b.x+10,b.y,20,b.h},15,fg);
    text(label,{b.x+(code?23:0),b.y,b.w-(code?23:0),b.h},14,fg,mode==3?400:700,1);
    hit(b,label,move(fn)).tooltip=false;
}
void App::glyph(Box b,wchar_t code,Str label,Fn fn,bool active,int size,Part part,const BarPaint* bar) {
    const auto ink=bar?bar->at(b):c;
    bool hover=b.has(mouseX,mouseY);
    auto face=b.inset(2);
    if(hover) fill(face,ink.text,radius(part,face,7),.08f);
    float dim=min(float(size+3),min(face.w,face.h));
    Box symbol{b.x+(b.w-dim)/2,b.y+(b.h-dim)/2,dim,dim};
    if(((part==Part::Mute||part==Part::Favorite)&&!active)||!picture(part,symbol))
        icon(code,b,size,active?ink.primary:hover?ink.text:ink.sub);
    else if(active) circle(b.x+b.w/2,b.y+b.h-6,2,ink.primary);
    outline(part,face,7);
    hit(b,label,move(fn));
}
void Canvas::mediaMark(Box b) {
    if(b.w<=0||b.h<=0) return;
    auto at=[&](double x,double y) { return Pt{b.x+b.w*float(x/512),b.y+b.h*float(y/512)}; };
    // The outer polygon extends slightly beyond the SVG viewport on both sides.
    clip(b);
#include "MediaPlayer.inc"
    unclip();
}
void App::header() {
    float h=H<535?51.f:64.f;
    Box strip{0,0,W,h}, logo{pad-2,h/2-15,30,30};
    const auto bar=paintBar(Part::Header,{0,0,W,H},strip);
    headerLogo(logo);
    Box brand{pad+37,0,68,h-2};
    text(L"Sori",brand,23,bar.at(brand).text,700);
    float x=pad+121;
    auto tab=[&](float width,Str name,Page page,bool active) {
        Box b{x,0,width,h};
        bool hover=b.has(mouseX,mouseY);
        auto ink=bar.at({x,h/2-10,width,20},hover);
        if(hover) fill(b.inset(5),ink.hover,radius(Part::Tab,b.inset(5),8));
        outline(Part::Tab,b.inset(5),8);
        text(name,b,15,active?ink.text:ink.sub,active?700:400,1);
        if(active) fill({x+15,h-3,width-30,3},ink.accent,2);
        hit(b,name,[this,page]{go(page);}).tooltip=false; x+=width+4;
    };
    auto p=v.page;
    tab(85,L"보관함",Page::Music,p==Page::Music||p==Page::Favorites||p==Page::Album||p==Page::Albums);
    tab(88,L"재생 중",Page::Now,p==Page::Now);
    tab(126,L"플레이리스트",Page::Lists,p==Page::List||p==Page::Lists);
    x=W-pad-187;
    tab(116,L"대기열  "+to_wstring(q.rows.size()),Page::Queue,p==Page::Queue);
    glyph({W-pad-43,(h-40)/2,43,40},0xe713,L"설정",[this]{go(Page::Settings);},
          p==Page::Settings||p==Page::Themes||p==Page::Playback,21,Part::Settings,&bar);
    fill({0,h-1,W,1},bar.palette.rule);
    if(!store.writable()) text(store.busy()?L"보관함 사용 중   ·   설정에서 다시 열 수 있습니다. 임시 변경 사항은 저장되지 않습니다.":L"임시 모드   ·   보관함을 읽지 못했습니다. 변경 사항은 이번 실행에서만 유지됩니다.",
        {pad,h,W-2*pad,24},13,c.danger,700);
}
void App::slider(Box b,float f,int type,Str label,const Theme& ink) {
    f=clamp(f,0.f,1.f);
    float y=b.y+b.h/2;
    Box rail{b.x,y-2,b.w,4};
    fill(rail,ink.faint,radius(Part::Slider,rail,2),.42f);
    fill({b.x,y-2,b.w*f,4},ink.accent,radius(Part::Slider,rail,2));
    outline(Part::Slider,rail.inset(-1),3);
    if(type) {
        circle(b.x+b.w*f,y,b.has(mouseX,mouseY)||drag==type?6.5f:5,ink.accent);
        hit(b,label,{},0,type);
    }
}
void App::drawPlay(Box b,bool pause,bool hover,const Theme& ink) {
    auto part=pause?Part::Pause:Part::Play;
    float x=b.x+b.w/2,y=b.y+b.h/2,r=radius(part,b,b.w/2);
    fill(b,ink.primary,r);
    if(!picture(part,b,b.w/2)) {
        if(pause) {
            fill({x-7,y-9,5,18},ink.onPrimary,1);
            fill({x+2,y-9,5,18},ink.onPrimary,1);
        } else poly({{x-5,y-10},{x+10,y},{x-5,y+10}},ink.onPrimary);
    }
    if(hover) fill(b,ink.text,r,.14f);
    outline(part,b,b.w/2);
}
void App::controls() {
    float y=(H+barY)/2;
    const auto bar=paintBar(Part::Player,{0,0,W,H},{0,barY,W,H-barY});
    const auto& ink=bar.palette;
    fill({0,barY,W,1},ink.rule);
    auto t=song();
    float dim=H<535?48.f:56.f;
    const auto& opts=prefs.playback;
    float start=opts.showJumps?clamp(W*.24f,186.f,320.f):clamp(W*.263f,205.f,338.f);
    Box sleeve{pad,y-dim/2,dim,dim};
    if(t) {
        loadArt(t->id); art(sleeve,t->id,covers.contains(t->id)?covers.at(t->id):Art{});
    } else {
        if(!picture(Part::Cover,sleeve,8)) {
            fill(sleeve,ink.field,radius(Part::Cover,sleeve,8));
            mediaMark(sleeve.inset(dim*.2f));
        }
        outline(Part::Cover,sleeve,8);
    }
    Str title=t?t->title:L"재생 대기";
    Str sub=t?t->artistName():L"곡을 선택하세요";
    if(state==Preparing) sub=L"준비 중…";
    if(state==Failure) sub=L"재생 오류  ·  다시 시도";
    if(state==Paused) sub=deviceLost?L"출력 장치 확인":L"일시정지";
    float tx=pad+dim+13;
    Box nameBox{tx,y-26,start-tx-6,26},subBox{tx,y+1,start-tx-6,22};
    auto nameArea=measuredText(title,nameBox,15,bar.at(nameBox).text,700,nullptr,0,
                               t?skin->typography.playerTitleSpacing:0.f);
    auto subArea=measuredText(sub,subBox,13,state==Failure?ink.danger:bar.at(subBox).sub);
    if(v.page!=Page::Now) {
        auto open=[this]{go(Page::Now);};
        hit(sleeve,L"재생 중 화면 열기",open);
        hit(nameArea,title,open).tooltip=false;
        hit(subArea,sub,open).tooltip=false;
    }
    bool tight=W<930;
    // Reserve room for the seek rail when both jump buttons are visible.
    float step=(tight?31.f:39.f)-(opts.showJumps?1.f:0.f);
    float x=start;
    auto ctl=[&](Part part,wchar_t code,Str tip,Fn fn,bool active=false,int size=17) {
        glyph({x,y-20,step,40},code,tip,move(fn),active,size,part,&bar);x+=step;
    };
    ctl(Part::Shuffle,0xe8b1,q.shuffled?L"셔플 끄기":L"셔플 켜기",[this]{
        auto next=q; next.shuffled=!q.shuffled;next.order();
        if(commitQueue(move(next))) {if(v.page==Page::Queue) rebuild();note(q.shuffled?L"셔플 켜짐":L"셔플 꺼짐");}
    },q.shuffled);
    ctl(Part::Previous,0xe892,L"이전 곡",[this]{previous();},false,19);
    auto jumpButton=[&](int seconds) {
        float width=tight?46.f:52.f;
        Box b{x,y-20,width,40};
        auto label=to_wstring(abs(seconds))+L"초";
        const auto colors=bar.at(b);
        bool hover=b.has(mouseX,mouseY);
        if(hover) fill(b.inset(2),colors.text,radius(Part::Icon,b.inset(2),7),.08f);
        text((seconds<0?L"−":L"+")+label,b,abs(seconds)>=100?12:14,
             hover?colors.text:colors.sub,700,1);
        outline(Part::Icon,b.inset(2),7);
        hit(b,label+(seconds<0?L" 뒤로":L" 앞으로"),[this,seconds]{jump(seconds);});
        x+=width;
    };
    if(opts.showJumps) jumpButton(-opts.left);
    float r=tight?21.f:24.f;
    Box play{x+3,y-r,2*r,2*r};
    drawPlay(play,sounding(),play.has(mouseX,mouseY),bar.at(play));
    hit(play,sounding()?L"일시정지":state==Failure?L"다시 시도":L"재생",[this]{toggle();});
    x+=2*r+6;
    if(opts.showJumps) jumpButton(opts.right);
    ctl(Part::Next,0xe893,L"다음 곡",[this]{advance();},false,19);
    rateButton={x,y-20,tight?48.f:54.f,40};
    {
        const auto palette=bar.at(rateButton);
        Box pill=rateButton.inset(2);
        pill.y+=4; pill.h-=8;
        bool active=rateChoice>=0||rateIndex!=normalRate,hover=rateButton.has(mouseX,mouseY);
        float round=radius(Part::Icon,pill,8);
        if(active) fill(pill,palette.accent,round,.15f);
        if(hover) fill(pill,palette.text,round,.09f);
        auto label=playbackRates[rateIndex].label;
        text(label,rateButton,tight?13:14,active?palette.accent:hover?palette.text:palette.sub,700,1);
        outline(Part::Icon,pill,8);
        hit(rateButton,Str(L"재생 속도  ")+label,[this]{
            rateChoice=rateIndex;
            focus=-1;
            hoverSince=0;
            refresh();
        });
        x+=rateButton.w;
    }
    ctl(Part::Repeat,q.repeat==2?0xe8ed:0xe8ee,q.repeat==2?L"한 곡 반복":q.repeat?L"전체 반복":L"반복 꺼짐",[this]{
        auto next=q; next.repeat=(q.repeat+1)%3;
        if(commitQueue(move(next))) note(q.repeat==2?L"한 곡 반복":q.repeat?L"전체 반복":L"반복 꺼짐");
    },q.repeat!=0);
    const bool marked=segment.a>=0,looping=segment.active();
    Box ab{x,y-20,tight?42.f:46.f,40};
    auto face=ab.inset(3);
    auto colors=bar.at(face);
    bool hover=ab.has(mouseX,mouseY);
    float corner=radius(Part::Icon,face,7);
    if(looping) fill(face,colors.primary,corner);
    else if(marked) edge(face,colors.accent,corner,1.5f);
    if(hover) fill(face,colors.text,corner,.08f);
    text(marked&&!looping?L"A…":L"A–B",ab,13,looping?colors.onPrimary:marked||hover?colors.text:colors.sub,700,1);
    outline(Part::Icon,face,7);
    hit(ab,looping?L"구간 반복 해제 (L)":marked?L"끝점 B 지정 (L)":L"구간 반복 시작 (L)",[this]{markSegment();});
    x+=ab.w;
    Id pos=drag==1?seekDraft:q.pos,duration=t?t->ms:0;
    float volumeX=W-pad-(tight?111.f:165.f);
    float span=volumeX-x;
    bool compact=span<210;
    Box elapsed=compact?Box{x,y+8,52,23}:Box{x+1,y-14,48,28};
    Box total=compact?Box{volumeX-55,y+8,52,23}:Box{volumeX-59,y-14,50,28};
    Box rail=compact?Box{x+8,y-16,span-17,26}:Box{x+54,y-17,span-117,34};
    text(clockText(pos),elapsed,13,bar.at(elapsed).text,700,1);
    text(clockText(duration),total,13,bar.at(total).sub,400,1);
    slider(rail,duration?float(pos)/duration:0,duration?1:0,L"재생 위치",ink);
    if(marked) {
        auto precise=[](Id ms) {
            wchar_t part[8];swprintf_s(part,L".%03lld",ms%1000);
            return clockText(ms)+part;
        };
        Box status{x,y-35,span,18};
        Str range=precise(segment.a);
        if(looping) range=compact?range+L" – "+precise(segment.b):L"A  "+range+L"     B  "+precise(segment.b);
        else range=L"A  "+range+L"   측정 중";
        text(range,status,compact?11:12,bar.at(status).text,600,1);
        if(duration) {
            auto point=[&](Id ms){return rail.x+rail.w*clamp(float(ms)/duration,0.f,1.f);};
            float left=point(segment.a),right=point(looping?segment.b:pos),cy=rail.y+rail.h/2;
            fill({left,cy-5,right-left,10},ink.accent,2,.32f);
            fill({left-1,cy-7,2,14},ink.accent,1);
            if(looping) fill({right-1,cy-7,2,14},ink.accent,1);
        }
    }
    glyph({volumeX,y-19,36,38},prefs.muted?0xe74f:0xe767,prefs.muted?L"음소거 해제":L"음소거",[this]{
        auto next=lib; next.prefs.muted=!prefs.muted;commit(move(next),Store::Settings);
    },prefs.muted,18,Part::Mute,&bar);
    slider({volumeX+42,y-17,W-pad-volumeX-(tight?45.f:90.f),34},prefs.volume/100.f,2,L"음량 "+to_wstring(prefs.volume)+L"%",ink);
    Box level{W-pad-43,y-14,44,28};
    if(!tight) text(to_wstring(prefs.volume)+L"%",level,13,bar.at(level).text,400,2);
}
void App::ratePicker() {
    // The first click outside the strip closes it without seeking or pausing.
    hits.clear();
    hit({0,0,W,H},L"",[this]{setRate(-1);}).tooltip=false;
    const float step=min(57.f,(W-2*pad-16)/rateCount);
    const float width=step*rateCount+16;
    const float x=clamp(rateButton.x+rateButton.w/2-width/2,pad,W-width-pad);
    Box menu{x,barY-65,width,56};
    fill({x,menu.y+3,width,56},0x000000,13,.16f);
    fill(menu,c.bar,13);
    edge(menu,c.rule,13);
    for(int i=0;i<rateCount;++i) {
        Box item{x+8+i*step,menu.y+8,step,40};
        auto face=item.inset(2);
        bool active=i==rateIndex;
        if(active) fill(face,c.primary,9);
        else if(item.has(mouseX,mouseY)) fill(face,c.hover,9);
        if(i==rateChoice&&!active) edge(face,c.accent,9,1.5f);
        text(playbackRates[i].label,item,14,active?c.onPrimary:c.text,700,1);
        hit(item,playbackRates[i].label,[this,i]{setRate(i);}).tooltip=false;
    }
}
void App::empty(Str title,Str subtitle,Str action,Fn fn) {
    float room=barY-listY;
    float x=W/2,y=listY+room/2;
    float r=clamp((room-154)/2,0.f,55.f);
    if(r<27) r=0;
    float top=y-(r?r+66:54);
    if(r) {
        Box b{x-r,top,2*r,2*r};
        if(!picture(Part::Empty,b,8)) record(x,top+r,r);
        else if(skin->legacyRecord) mediaMark(b.inset(b.w*.355f));
        outline(Part::Empty,b,8);
        top+=2*r+15;
    }
    text(title,{pad,top,W-2*pad,34},22,c.text,700,1);
    text(subtitle,{pad,top+38,W-2*pad,25},14,c.sub,400,1);
    if(!action.empty()) button({x-87,top+80,174,41},action,move(fn),1,0xe710);
}
void App::scrollBar(float top,float bottom,float off,float maximum,int kind) {
    if(maximum<=0) return;
    float h=bottom-top,thumb=max(24.f,h*h/(maximum+h));
    fill({W-11,top+(h-thumb)*off/maximum,5,thumb},c.faint,3,.7f);
    hit({W-17,top,17,h},L"스크롤",{},0,kind);
}
void App::browser() {
    auto page=v.page;
    bool music=page==Page::Music||page==Page::Favorites||page==Page::Albums;
    bool pl=page==Page::Lists||page==Page::List;
    float y=editBox.y-8,w=editBox.w+75,x=editBox.x-38;
    float tx=pad;
    if(!history.empty()) {glyph({pad-6,y,36,40},0xe72b,L"뒤로",[this]{back();});tx+=39;}
    Str title=music?L"내 음악":page==Page::Album?v.album:page==Page::Lists?L"플레이리스트":
        page==Page::List?lib.lists.at(v.list).name:L"대기열";
    text(title,{tx,y-2,x-tx-15,44},25,c.text,700);
    Box search{x,y,w,40};
    panel(Part::Search,search,c.field,9);
    if(!modal&&edit&&GetFocus()==edit) edge(search,c.accent,radius(Part::Search,search,9),1.5f);
    if(modal||!edit) {
        Str hint=v.page==Page::Music?L"곡, 아티스트, 앨범 검색":L"이 목록에서 찾기";
        text(v.query.empty()?hint:v.query,editBox,14,c.faint);
    }
    icon(0xe721,{x+5,y,32,40},17,c.sub);
    hit(search,L"검색",[this]{SetFocus(edit);});
    if(!v.query.empty()) glyph({x+w-35,y+3,32,34},0xe711,L"검색 지우기",[this]{
        v.query.clear();updateEdit(true);rebuild(true);SetFocus(edit);
    },false,13);
    if(page==Page::Lists) button({W-pad-134,y,134,40},L"새 목록",[this]{listName(0);},1,0xe710);
    else button({W-pad-134,y,134,40},L"파일 추가",[this]{import(pickFiles());},1,0xe710);
    y+=H<535?49:54; x=pad;
    auto chip=[&](float width,Str label,Fn fn,int mode=3) {
        button({x,y,width,33},label,move(fn),mode);x+=width+7;
    };
    if(music) {
        chip(84,L"전체 곡",[this]{go(Page::Music);},page==Page::Music?2:3);
        chip(102,L"즐겨찾기",[this]{go(Page::Favorites);},page==Page::Favorites?2:3);
        chip(67,L"앨범",[this]{go(Page::Albums);},page==Page::Albums?2:3);
    } else if(page==Page::List) {
        chip(95,L"이름 변경",[this]{listName(v.list);});
        chip(92,L"목록 삭제",[this]{
            if(!confirm(L"이 플레이리스트를 삭제할까요?\n보관함과 원본 파일은 유지됩니다.",L"목록 삭제")) return;
            if(commitPlaylist({v.list,{},{}},true)) go(Page::Lists);
        });
    } else if(page==Page::Queue) {
        chip(112,L"현재 곡 보기",[this]{if(q.current())reveal(q.rows[q.at].id);});
    }
    auto n=page==Page::Albums?albums.size():page==Page::Lists?lists.size():visible.size();
    text(to_wstring(n)+(page==Page::Albums||page==Page::Lists?L"개":L"곡"),{x+5,y,73,33},13,c.faint);
    if(v.selected.size()&&rowsPage()) {
        float right=W-pad;
        auto rightButton=[&](float width,Str label,Fn fn){
            right-=width; button({right,y,width,33},label,move(fn),0); right-=7;
        };
        rightButton(73,L"더보기",[this]{menu(v.selected.contains(v.anchor)?v.anchor:*v.selected.begin());});
        if(page==Page::List||page==Page::Queue) {
            if(!v.query.empty()||v.sort) rightButton(108,L"원래 순서",[this]{v.sort=0;v.query.clear();updateEdit(true);rebuild();});
            else {
                rightButton(59,L"아래",[this]{moveRows(1);});
                rightButton(59,L"위",[this]{moveRows(-1);});
            }
            rightButton(66,L"제거",[this]{eraseRows();});
        } else {
            rightButton(116,L"다음에 재생",[this]{reserve();});
            if(W>840) rightButton(104,L"목록 추가",[this]{menu(v.selected.contains(v.anchor)?v.anchor:*v.selected.begin(),true);});
        }
    } else if(page!=Page::Music) {
        button({W-pad-124,y,124,33},L"전체 곡 검색",[this]{go(Page::Music);SetFocus(edit);},3,0xe721);
    }
    if(!n) {
        if(!v.query.empty()) empty(L"검색 결과가 없습니다",L"다른 제목, 아티스트 또는 앨범 이름으로 찾아보세요.",L"",{});
        else if(page==Page::Lists) empty(L"첫 플레이리스트를 만들어 보세요",L"곡의 더보기 메뉴에서 원하는 목록에 추가할 수 있습니다.",L"새 목록 만들기",[this]{listName(0);});
        else if(page==Page::List) empty(L"아직 곡이 없습니다",L"보관함에서 곡을 선택하고 ‘더보기’에서 이 목록에 추가하세요.",L"보관함 열기",[this]{go(Page::Music);});
        else if(page==Page::Favorites) empty(L"즐겨찾는 곡을 모아 보세요",L"곡 옆의 별을 누르면 여기에 표시됩니다.",L"보관함 열기",[this]{go(Page::Music);});
        else if(page==Page::Queue) empty(L"대기열이 비어 있습니다",L"보관함의 곡을 두 번 누르면 보이는 순서대로 재생됩니다.",L"보관함 열기",[this]{go(Page::Music);});
        else empty(L"첫 곡을 추가해 보세요",L"내 PC의 음원 파일을 이 창에 끌어놓거나 직접 선택하세요.",L"음원 파일 추가",[this]{import(pickFiles());});
        return;
    }
    if(rowsPage()) lines();
    else {
        clip({0,listY,W,barY-listY});
        for(int i=int(v.scroll/rowH);i<int(n);++i) {
            float top=listY+rowH*i-v.scroll;
            if(top>=barY) break;
            Box b{pad,top,W-2*pad,rowH};
            Str name=pl?lib.lists.at(lists[i]).name:albums[i];
            Id id=pl?lists[i]:0;
            panel(Part::Row,b.inset(1),c.hover,8,b.has(mouseX,mouseY)?1.f:0.f);
            icon(pl?0xe8fd:0xe93c,{pad+8,top,42,rowH},22,c.accent);
            text(name,{pad+64,top,b.w-202,rowH},15,c.text,700);
            if(pl) text(to_wstring(lib.lists.at(id).rows.size())+L"곡",{W-pad-123,top,68,rowH},14,c.sub,400,2);
            icon(0xe76c,{W-pad-46,top,37,rowH},14,c.sub);
            fill({pad,top+rowH-1,b.w,1},c.rule);
            float visibleTop=max(top,listY);
            hit({pad,visibleTop,b.w,min(top+rowH,barY)-visibleTop},name,[this,id,name]{if(id)go(Page::List,id);else albumPage(name);}).target=id;
        }
        unclip();
    }
    scrollBar(listY,barY-5,v.scroll,limit,3);
}
void App::lines() {
    float width=W-pad*2, artist=pad+width*.39f,album=pad+width*.59f,star=W-pad-146;
    float time=W-pad-105,dots=W-pad-44;
    bool queue=v.page==Page::Queue;
    float y=listY-33;
    auto col=[&](float x,float w,Str title,int code){
        Box b{x,y,w,32};
        if(abs(v.sort)==code) title+=v.sort>0?L"  ↑":L"  ↓";
        text(title,b,13,abs(v.sort)==code?c.accent:c.faint,400,code==4?1:0);
        if(!queue) hit(b,title+L" 정렬",[this,code]{changeSort(code);});
    };
    col(pad+68,artist-pad-74,L"제목",1); col(artist,album-artist-10,L"아티스트",2);
    col(album,star-album-4,L"앨범",3); col(time,57,L"길이",4);
    fill({pad,listY-1,width,1},c.rule);
    clip({0,listY,W,barY-listY});
    for(int i=int(v.scroll/rowH);i<int(visible.size());++i) {
        auto r=visible[i];
        auto& t=lib.songs.at(r.song);
        float top=listY+i*rowH-v.scroll;
        if(top>=barY) break;
        float mid=top+rowH/2,dim=min(43.f,rowH-10);
        Box b{pad,top+1,width,rowH-2};
        bool playing=queue?q.at>=0&&r.id==q.rows[q.at].id:t.id==q.current();
        bool selected=v.selected.contains(r.id);
        if(playing||selected) panel(Part::SelectedRow,b,c.selected,8);
        else panel(Part::Row,b,c.hover,8,b.has(mouseX,mouseY)?1.f:0.f);
        if(selected) {
            float inset=skin->border(Part::SelectedRow).width>0?5.f:0.f;
            fill({pad+inset,top+11,3,rowH-22},c.accent,2);
        }
        loadArt(t.id);
        art({pad+11,mid-dim/2,dim,dim},t.id,covers.contains(t.id)?covers.at(t.id):Art{});
        bool bad=missing.contains(t.id);
        text((bad?L"확인 필요  ·  ":queue&&r.reserved?L"예약  ·  ":L"")+t.title,
            {pad+68,top,artist-pad-104,rowH},15,bad?c.danger:playing?c.accent:c.text,700);
        if(playing) mediaMark({artist-34,mid-10,20,20});
        text(t.artistName(),{artist,top,album-artist-16,rowH},14,c.sub);
        float lo=max(listY,top),high=min(barY,top+rowH);
        hit({pad,lo,width,high-lo},t.title,[this,id=r.id]{select(id,GetKeyState(VK_CONTROL)<0,GetKeyState(VK_SHIFT)<0);},r.id).tooltip=false;
        Box alb=measuredText(t.albumName(),{album,top,star-album-4,rowH},14,c.sub);
        float linkTop=max(lo,alb.y),linkEnd=min(high,alb.y+alb.h);
        if(linkEnd>linkTop) {
            Box link{alb.x,linkTop,alb.w,linkEnd-linkTop};
            if(link.has(mouseX,mouseY)) fill({link.x,linkEnd-1,link.w,1},c.accent);
            hit(link,L"앨범 열기  ·  "+t.albumName(),[this,s=t.albumName()]{albumPage(s);}).target=r.id;
        }
        if(!t.fav||!picture(Part::Favorite,{star+10,mid-10,20,20}))
            icon(t.fav?0xe735:0xe734,{star,top,41,rowH},18,t.fav?c.primary:c.faint);
        outline(Part::Favorite,{star+3,mid-17,34,34},7);
        hit({star,lo,41,high-lo},t.fav?L"즐겨찾기 해제":L"즐겨찾기 추가",[this,id=t.id]{favorite(id);}).target=r.id;
        text(t.ms?clockText(t.ms):L"–",{time,top,57,rowH},14,c.sub,400,1);
        icon(0xe712,{dots,top,42,rowH},18,c.sub);
        hit({dots,lo,43,high-lo},L"곡 메뉴",[this,id=r.id]{menu(id);}).target=r.id;
    }
    if(rowDrag&&rowDrag->slot>=0) {
        float at=clamp(listY+rowDrag->slot*rowH-v.scroll,listY+2,barY-2);
        fill({pad,at-1.5f,width,3},c.accent,1.5f);
        circle(pad+3,at,4,c.accent);
    }
    unclip();
}
}
