#pragma once
#include "model.h"
#include <array>
#include <string_view>

namespace sori {
using Color=UINT32;
struct Theme {
    Color bg,bar,field,hover,selected,rule,text,sub,faint,accent,primary,onPrimary,danger;
};
constexpr Theme night{0x0c222d,0x12323f,0x1b3b48,0x183541,0x1d4a50,0x284550,0xf1f8f6,0xb3cbd0,0x8eaab3,
                      0x70e2c3,0xb5f598,0x11352b,0xffaf97};
constexpr Theme day{0xf8fbfa,0xe7f2ef,0xe3efec,0xecf4f1,0xd1ede4,0xd5e2df,0x0c3039,0x426369,0x547278,
                    0x00795f,0x096856,0xffffff,0xa73517};
constexpr wchar_t darkName[]=L"다크 모드", lightName[]=L"라이트 모드";
constexpr wchar_t defaultFont[]=L"Malgun Gothic";
constexpr size_t maxThemeSize=12*1024*1024;
enum class Part {
    Background, Header, Player, Logo, Empty, Cover, Play, Pause, Previous, Next, Stop, Shuffle,
    Repeat, Mute, Settings, Favorite, Search, Tab, Chip, Button, PrimaryButton, Icon, Card,
    Row, SelectedRow, Lyric, CurrentLyric, Toggle, Slider, Dialog, Notice, Count
};
struct Border {
    Color color=0;
    float width=0,radius=-1;
};
struct BarStyle {
    std::optional<Color> text,sub,accent,primary,onPrimary,rule,hover,faint,danger,field;
    bool autoText=false,autoSub=false;
    Theme apply(Theme t) const {
        t.text=text.value_or(t.text); t.sub=sub.value_or(t.sub);
        t.accent=accent.value_or(t.accent); t.primary=primary.value_or(t.primary);
        t.onPrimary=onPrimary.value_or(t.onPrimary); t.rule=rule.value_or(t.rule);
        t.hover=hover.value_or(t.hover); t.faint=faint.value_or(t.faint);
        t.danger=danger.value_or(t.danger); t.field=field.value_or(t.field);
        return t;
    }
};
struct TitleStyle {
    int maxSize=0,weight=700; // Zero size keeps the width-dependent starting size.
    float letterSpacing=0;
    Str fontFamily;
    bool fontMissing=false;
};
struct Typography {
    TitleStyle nowTitle;
    float nowAlbumSpacing=0,playerTitleSpacing=0;
};
struct Skin {
    Typography typography;
    bool primaryLyricsButton=false;
    Str name;
    Str fontFamily; // Optional family as requested in the theme, never a font file.
    Str editFamily=defaultFont; // The native Windows EDIT control uses a GDI face name.
    bool fontMissing=false;
    bool legacyLogo=false,legacyRecord=false;
    const wchar_t* textFamily() const {
        return fontFamily.empty()||fontMissing?defaultFont:fontFamily.c_str();
    }
    const wchar_t* titleFamily() const {
        const auto& title=typography.nowTitle;
        return title.fontFamily.empty()||title.fontMissing?textFamily():title.fontFamily.c_str();
    }
    bool dark=true;
    Theme colors=night;
    BarStyle header,player;
    std::optional<Color> headerBase;
    float backgroundOpacity=.22f,playerOpacity=.18f,headerOpacity=.18f;
    std::array<Art,size_t(Part::Count)> pictures{};
    std::array<std::optional<Border>,size_t(Part::Count)> frames{};
    explicit Skin(bool useDark=true):name(useDark?darkName:lightName),dark(useDark),colors(useDark?night:day){}
    bool builtin() const {return name==darkName||name==lightName;}
    const Art& picture(Part part) const {return pictures[size_t(part)];}
    Border border(Part part) const {
        if(frames[size_t(part)]) return *frames[size_t(part)];
        if(part==Part::Pause) return border(Part::Play);
        if(part>=Part::Previous&&part<=Part::Favorite) return border(Part::Icon);
        if(part==Part::SelectedRow) return border(Part::Row);
        if(part==Part::CurrentLyric) return border(Part::Lyric);
        if(part==Part::PrimaryButton||part==Part::Chip) return border(Part::Button);
        return {};
    }
};
using Style=std::shared_ptr<const Skin>;
Style builtin(bool dark);
Bytes readThemeFile(const Str& path);
Style parseTheme(const Bytes& data,Bytes* originalBackground=nullptr);
}
