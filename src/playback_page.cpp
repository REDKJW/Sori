#include "app.h"

namespace sori {
namespace {
using Opt=PlaybackOptions;
constexpr NumberSetting options[]{
    {&Opt::left,1,Opt::maxJump,L"왼쪽 방향키",L"뒤로 이동",nullptr,0xe72b},
    {&Opt::right,1,Opt::maxJump,L"오른쪽 방향키",L"앞으로 이동",nullptr,0xe72a},
    {&Opt::up,0,Opt::maxJump,L"위쪽 방향키",L"재생 중 · 앞으로 이동",L"가사 스크롤",0xe74a},
    {&Opt::down,0,Opt::maxJump,L"아래쪽 방향키",L"재생 중 · 뒤로 이동",L"가사 스크롤",0xe74b},
    {&Opt::volumeStep,1,100,L"음량 조절 간격",L"음량 막대에서 ← →",nullptr,0xe767},
    {&Opt::restartAfter,0,Opt::maxRestart,L"이전 곡 버튼",L"이 시간부터 곡 처음으로",L"항상 이전 곡",0xe892}
};
constexpr int optionRows=(int(std::size(options))+1)/2;
constexpr float clickHeight=62,hintHeight=36;
}
void App::layoutPlayback() {
    listY=settingsTop()+(H<535?46:62);
    rowH=clamp((settingsBottom()-listY-clickHeight-hintHeight)/optionRows,84.f,124.f);
    limit=max(0.f,listY+optionRows*rowH+clickHeight+hintHeight-settingsBottom());
}
bool App::setPlayback(PlaybackOptions next) {
    auto before=prefs.playback;
    if(before==next) return true;
    prefs.playback=next;
    if(!save(Store::Settings,true)) {
        prefs.playback=before;
        note(L"재생 동작을 저장하지 못해 이전 설정을 유지합니다.");
        return false;
    }
    if(before.showJumps!=next.showJumps) focus=-1;
    refresh();
    return true;
}
void App::editNumber(const NumberSetting& setting) {
    editingNumber=setting;
    prompt=setting.title;
    if(setting.field!=&Opt::volumeStep) prompt+=L"  ·  초 단위";
    else prompt+=L"  ·  %";
    openInput(to_wstring(prefs.playback.*setting.field));
}
void App::playbackPage() {
    bool compact=H<535;
    float top=settingsTop();
    float x=max(pad,(W-914)/2),w=W-2*x;
    glyph({x-7,top,35,40},0xe72b,L"뒤로",[this]{back();});
    text(L"재생 동작",{x+40,top,188,40},25,c.text,700);
    const auto& opt=prefs.playback;
    Box toggleBox{x+w-338,top,192,40};
    text(L"시간 이동 버튼 표시",{toggleBox.x,top,130,40},14,c.text,700);
    switchMark(toggleBox.x+135,top+20,opt.showJumps);
    hit(toggleBox,L"하단에 뒤로 · 앞으로 버튼 표시",[this]{
        auto next=prefs.playback;
        next.showJumps=!next.showJumps;
        setPlayback(next);
    });
    button({x+w-128,top+2,128,36},L"기본값 복원",[this]{
        if(setPlayback({})) note(L"재생 동작을 기본값으로 복원했습니다.");
    },2,0xe72c);

    const float gap=compact?7.f:12.f;
    auto first=hits.size();
    clip({x,listY,w,settingsBottom()-listY});
    float y=listY-v.scroll,height=rowH-gap;
    float width=(w-gap)/2;
    bool narrow=width<405;
    float side=narrow?34.f:38.f,field=narrow?77.f:91.f;
    for(int i=0;i<int(std::size(options));++i) {
        auto option=options[i];
        int n=opt.*option.field;
        Box card{x+(i%2)*(width+gap),y+(i/2)*rowH,width,height};
        float mid=card.y+height/2;
        panel(Part::Card,card,c.hover,11);
        float label=card.x+(narrow?44:60);
        float start=card.x+width-(narrow?10:17)-side*2-field-10;
        float room=start-label-4;
        icon(option.icon,{card.x+(narrow?5.f:12.f),mid-20,36,40},20,c.accent);
        text(option.title,{label,mid-24,room,25},15,c.text,700);
        auto desc=n==0&&option.field==&Opt::restartAfter?L"곡 위치와 관계없이":option.description;
        text(desc,{label,mid+2,room,21},narrow?12:13,c.sub);
        auto step=[&](float left,int dir) {
            bool enabled=dir>0?n<option.high:n>option.low;
            Box box{left,mid-side/2,side,side};
            panel(Part::Button,box,box.has(mouseX,mouseY)&&enabled?c.selected:c.field,8);
            float cx=left+side/2;
            Color tint=enabled?c.accent:c.faint;
            fill({cx-6,mid-1,12,2},tint,1);
            if(dir>0) fill({cx-1,mid-6,2,12},tint,1);
            hit(box,Str(option.title)+(dir>0?L" 늘리기":L" 줄이기"),[this,option,dir]{
                auto next=prefs.playback;
                auto& value=next.*option.field;
                value=clamp(value+dir,option.low,option.high);
                setPlayback(next);
            });
        };
        step(start,-1);
        Box value{start+side+5,mid-side/2,field,side};
        Str amount=n?to_wstring(n)+(option.field==&Opt::volumeStep?L"%":L"초"):
            option.field==&Opt::restartAfter?L"항상 이전":L"스크롤";
        panel(Part::Button,value,c.selected,8);
        if(value.has(mouseX,mouseY)) edge(value,c.accent,radius(Part::Button,value,8));
        text(amount,value,n?16:13,c.accent,700,1);
        hit(value,Str(option.title)+L" 직접 입력",[this,option]{editNumber(option);});
        step(start+side+field+10,1);
    }
    float clickY=y+optionRows*rowH;
    panel(Part::Card,{x,clickY,w,clickHeight},c.hover,11);
    icon(0xe962,{x+(narrow?5.f:12.f),clickY,36,clickHeight},20,c.accent);
    float titleX=x+(narrow?44:60);
    text(L"재생 화면 여백 클릭",{titleX,clickY,153,clickHeight},15,c.text,700);
    text(opt.stopOnBlank?L"다시 누르면 처음부터 재생합니다.":L"다시 누르면 멈춘 위치에서 이어 듣습니다.",
         {titleX+165,clickY,x+w-252-titleX-165,clickHeight},13,c.sub);
    auto choose=[&](bool reset) {
        float h=min(36.f,clickHeight-8);
        button({x+w-(reset?124:237),clickY+(clickHeight-h)/2,106,h},
               reset?L"정지":L"일시정지",[this,reset]{
            auto next=prefs.playback;
            next.stopOnBlank=reset;
            setPlayback(next);
        },opt.stopOnBlank==reset?1:0);
    };
    choose(false);choose(true);
    text(L"값을 누르면 직접 입력할 수 있습니다. 위아래 키는 ‘재생 중’ 화면에서만 바뀝니다.",
         {x+2,clickY+clickHeight+6,w-4,29},13,c.sub);
    finishSettingsList(first);
}
}
