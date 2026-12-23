#include "render.h"
#include "tempo.h"
#include "window_position.h"
#include "shell_identity.h"
#include <shlwapi.h>
#include <fstream>
#include <iostream>
#include <filesystem>
#include <mfapi.h>
#include <winsqlite/winsqlite3.h>
using namespace sori;
using namespace std::chrono_literals;
namespace sori {
struct StoreTest { static void full(Store& s){s.limitPagesForTest();} };
struct PlayerTest {
    static void emit(Player& p,Event::Kind kind){p.post({kind,p.epoch.load(),{}});}
    static unsigned request(const Player& p){return p.epoch.load();}
    static void inject(Player& p,unsigned old){
        p.post({Event::Started,old,{}});
        p.post({Event::Ended,old,{}});
        p.post({Event::Failed,old,L"delayed failure"});
    }
};
}
#define REQUIRE(cond) do { if(!(cond)) throw std::runtime_error("line "+std::to_string(__LINE__)+" " #cond); } while(false)
void pass(const char* s){std::cout<<"PASS "<<s<<std::endl;}
template<class F> bool rejects(F f) {try{f();return false;}catch(Error&){return true;}}
template<class F> void waitFor(F ready,int timeout=5000) {
    auto start=GetTickCount64();
    while(!ready()) {
        if(GetTickCount64()-start>unsigned(timeout)) throw std::runtime_error("timeout");
        Sleep(15);
    }
}
Str root;
void create(const Str& file,const std::string& data) {
    std::ofstream stream(root+file,std::ios::binary);
    stream.write(data.data(),data.size());
    REQUIRE(stream.good());
}
void checkpoint() {
    Store store; Library lib;
    REQUIRE(store.open(root+L"resume.db",lib));
    auto t=inspect(root+L"a.mp3"); t.id=lib.newId(); lib.songs.emplace(t.id,t);
    lib.queue.start({{1,1},{2,1}},1); lib.queue.reserve({{1,1}});
    lib.queue.shuffled=true; lib.queue.repeat=1;
    lib.prefs.resume=true;lib.prefs.volume=35;lib.prefs.muted=true;lib.prefs.dark=false;
    REQUIRE(store.save(lib,Store::All));
    lib.queue.pos=65000; REQUIRE(store.save(lib,Store::Position));
    TerminateProcess(GetCurrentProcess(),37);
}
void database() {
    {
        Store s; Library lib; REQUIRE(s.open(root+L"resume.db",lib));
        auto& q=lib.queue;
        REQUIRE(q.at==1&&q.pos==65000&&q.rows.size()==3&&q.rows[2].reserved&&q.shuffled&&q.repeat==1);
        REQUIRE(lib.prefs.muted&&lib.prefs.volume==35&&!lib.prefs.dark);
        lib.prefs.resume=false;
        REQUIRE(s.save(lib,Store::Session|Store::Settings));
    }
    {
        Store s; Library lib; REQUIRE(s.open(root+L"resume.db",lib)); REQUIRE(!lib.prefs.resume&&lib.queue.rows.empty());
        pass("T11 abrupt exit at 65s, restore row, bookings, settings, clear session");
        auto id=lib.newId();
        lib.lists[id]={id,L"baseline",{{lib.newId(),1},{lib.newId(),1}}};
        REQUIRE(s.save(lib,Store::Catalog));
        StoreTest::full(s);
        lib.lists[id].name=Str(200000,L'A');
        REQUIRE(!s.save(lib,Store::Catalog));
    }
    {
        Store s; Library lib; REQUIRE(s.open(root+L"resume.db",lib));
        REQUIRE(lib.lists.begin()->second.name==L"baseline"&&lib.lists.begin()->second.rows.size()==2);
        REQUIRE(lib.affected({1})==1); lib.forget({1}); REQUIRE(lib.lists.begin()->second.rows.empty());
        REQUIRE(s.save(lib,Store::Catalog));
    }
    create(L"broken.db","corrupt data for test");
    Store broken; Library lib;
    REQUIRE(!broken.open(root+L"broken.db",lib)); REQUIRE(!broken.writable()&&!broken.save(lib,Store::All));
    std::ifstream f(root+L"broken.db",std::ios::binary);
    std::string value;std::getline(f,value);REQUIRE(value=="corrupt data for test");
    pass("T13 SQLite page quota rollback, unreadable DB preserved");
}
void shellIconUpgradeTests() {
    Store store;
    Library lib;
    const auto fresh=root+L"icon-fresh.db",legacy=root+L"icon-legacy.db";
    REQUIRE(!store.updateShellIcon(L"new"));
    REQUIRE(store.open(fresh,lib));
    REQUIRE(!store.updateShellIcon(L"new"));
    REQUIRE(store.open(fresh,lib));
    REQUIRE(!store.updateShellIcon(L"new"));
    REQUIRE(store.updateShellIcon(L"changed"));
    REQUIRE(!store.updateShellIcon(L"changed"));
    REQUIRE(store.open(fresh,lib));
    REQUIRE(!store.updateShellIcon(L"changed"));

    REQUIRE(store.open(legacy,lib));
    lib.prefs.volume=39;
    REQUIRE(store.save(lib,Store::Settings));
    REQUIRE(store.open(legacy,lib));
    REQUIRE(store.updateShellIcon(L"new"));
    REQUIRE(store.open(legacy,lib));
    REQUIRE(lib.prefs.volume==39&&!store.updateShellIcon(L"new"));
    StoreTest::full(store);
    REQUIRE(!store.updateShellIcon(Str(200000,L'X')));
    REQUIRE(store.open(legacy,lib));
    REQUIRE(!store.updateShellIcon(L"new")&&lib.prefs.volume==39);
    pass("T55 shell icon refresh only on legacy upgrade or icon change, fresh start, reopen and write failure");
}
void queueTests() {
    Rows list{{10,1},{11,2},{12,1}};
    Queue q;q.start(list,0);q.reserve({{4,3}});q.reserve({{5,4}});q.erase({3});
    REQUIRE(list.size()==3&&q.rows.size()==4);
    for(Id expected:{1,3,4,2}) {REQUIRE(q.current()==expected);q.next(false);}
    REQUIRE(q.at==3&&q.current()==2);
    q.pos=3000;q.previous();REQUIRE(q.at==3&&q.pos==0);
    q.previous(); REQUIRE(q.at==2);
    q.erase({q.rows[q.at].id});REQUIRE(q.current()==2);
    shiftRows(list,{11,12},-1);REQUIRE(list[0].id==11&&list[1].id==12);
    pass("T07 FIFO, duplicate row identity, previous threshold, remove, multiselect move");
    Rows many;for(int i=1;i<=50;i++) many.push_back({i,i});
    q.shuffled=true; q.start(many,0);q.reserve({{40,70},{41,71}});
    q.order(); REQUIRE(q.rows[1].song==70&&q.rows[2].song==71);
    Ids ids;do {REQUIRE(ids.insert(q.rows[q.at].id).second);}while(q.next(true));
    REQUIRE(ids.size()==52);
    q.start(many,0); q.shuffled=false;q.order(); REQUIRE(q.rows[1].song==2&&q.rows.back().song==50);
    q.repeat=2; REQUIRE(q.next(true)&&q.at==0); REQUIRE(q.next(false)&&q.at==1);
    pass("T08 shuffle cycle, restore base order, repeat-one bypass");
}
void fileTests() {
    create(L"bad.mp3","RIFF-not-a-song");
    REQUIRE(rejects([]{inspect(root+L"bad.mp3");}));
    for(auto p:{L"\\\\server\\share\\x.mp3",L"https://example.invalid/t.mp3",L"\\\\?\\C:\\x.mp3",
        L"C:\\..\\a.mp3",L"C:\\.\\a.mp3",L"C:\\a.mp3:other.mp3",L"C:\\a.mp3.lnk"})
        REQUIRE(rejects([&]{File f(p);}));
    pass("T14 path rejection before open (UNC, URL, device, parent, ADS, shortcut)");
    auto coverTrack=inspect(root+L"cover.mp3"); auto img=cover(coverTrack,96);
    REQUIRE(img&&img->pixels.size()==96*96*4);
    {
        std::ifstream source(root+L"a.mp3",std::ios::binary);
        std::string audio((std::istreambuf_iterator<char>(source)),{});
        size_t skip=10;
        for(int i=0;i<4;i++) skip+=size_t(audio[6+i]&127)<<(7*(3-i));
        std::string image(8*1024*1024+5000,'x');
        size_t n=image.size()+10;
        std::string id3("ID3\3\0\0",6);
        for(int i=3;i>=0;--i) id3+=char((n>>(i*7))&127);
        id3+="APIC";
        for(int i=3;i>=0;--i) id3+=char((image.size()>>(i*8))&255);
        id3+=std::string(2,0);
        create(L"large.mp3",id3+image+audio.substr(skip));
        auto t=inspect(root+L"large.mp3");
        REQUIRE(t.ms>179000&&!cover(t,96));
        pass("T15 oversize ID3 picture skipped, audio still decodes");
    }
    auto a=inspect(root+L"a.mp3");
    REQUIRE(a.number==3&&a.disk==1&&a.title==L"Horizon"&&a.album==L"Still"&&a.ms>=179900&&a.ms<180300);
    create(L"large.txt",std::string(1048577,'x')); REQUIRE(rejects([]{parseLyrics(root+L"large.txt",0);}));
    create(L"bad.txt",std::string("\xff\0\xff",3)); REQUIRE(rejects([]{parseLyrics(root+L"bad.txt",0);}));
    create(L"song.lrc","[00:10.00]ten\r\n[00:20.000]twenty\r\n[00:20]twenty again\n[00:30][00:40]repeated");
    create(L"cp.txt","[00:10]\xb0\xa1\xbb\xe7");
    create(L"wide.txt",std::string("\xff\xfe\x00\xac",4));
    auto w=parseLyrics(root+L"song.lrc",0);
    REQUIRE(w.current(9999)==-1&&w.current(19000)==10000&&w.current(20000)==20000);
    REQUIRE(w.lines.size()==5&&w.lines[1].ms==w.lines[2].ms);
    REQUIRE(parseLyrics(root+L"cp.txt",949).lines[0].text==L"[00:10]가사"&&parseLyrics(root+L"cp.txt",949).times.empty());
    REQUIRE(parseLyrics(root+L"wide.txt",0).lines[0].text==L"가");
    pass("T09 LRC duplicate timestamps, multiple tags, TXT CP949, UTF-16, broken and oversize");
    std::filesystem::copy_file(root+L"b.mp3",root+L"moved.mp3");
    auto old=inspect(root+L"moved.mp3");
    std::filesystem::rename(root+L"moved.mp3",root+L"new.mp3");
    std::filesystem::copy_file(root+L"c.mp3",root+L"moved.mp3");
    REQUIRE(!File(old.path).same(old)&&File(root+L"new.mp3").same(old));
    pass("T12 moved file recognized, same-name replacement refused");
    pass("T15 fake MP3 rejection, real APIC image decoding, ID3 fields");
}
Bytes themeBytes(const std::string& s) {return Bytes(s.begin(),s.end());}
Str sample(const Str& name) {
    return (std::filesystem::current_path()/L"output"/L"windows"/L"themes"/(name+L".soritheme")).make_preferred().wstring();
}
constexpr wchar_t contemporaryName[]=L"테마 - 컨템포러리";
constexpr wchar_t modernName[]=L"테마 - 모던 블랙";
void themeTests(bool core) {
    const auto darkPath=root+L"fixture-dark.soritheme",lightPath=root+L"fixture-light.soritheme";
    auto dark=readThemeFile(darkPath),light=readThemeFile(lightPath);
    auto d=parseTheme(dark),l=parseTheme(light);
    REQUIRE(d->dark&&!l->dark&&d->name==L"fixture-dark"&&l->name==L"fixture-light");
    REQUIRE(d->picture(Part::Background)&&d->picture(Part::Cover)&&l->picture(Part::Play));
    REQUIRE(!d->legacyLogo&&!l->legacyLogo&&!d->legacyRecord&&!l->legacyRecord);
    REQUIRE(d->colors.primary==0xffc1a1&&l->colors.text==0x16383e);
    REQUIRE(d->border(Part::Search).radius==18&&l->border(Part::Play).width==1.5f);
    REQUIRE(l->border(Part::Pause).radius==10);
    auto minimal=parseTheme(themeBytes(R"({"version":1,"name":"Minimal","base":"dark","borders":{"next":{"radius":0,"width":3}}})"));
    REQUIRE(minimal->colors.bg==night.bg&&minimal->border(Part::Next).width==3&&minimal->border(Part::Previous).width==0);
    pass("T16 portable themes, two palettes, pictures, per-object border and inheritance");
    for(auto bad:{R"({"version":2,"base":"dark","name":"v2"})",R"({bad json})",
        R"({"version":1,"base":"dark","name":"X","colors":{"text":"#BEG000"}})",
        R"({"version":1,"base":"dark","name":"X","images":{"cover":"https://example.invalid/x.png"}})",
        R"({"version":1,"base":"dark","name":"X","images":{"cover":"..\\test.png"}})",
        R"({"version":1,"base":"dark","name":"X","images":{"cover":"data:image/png;base64,ERERERERERER"}})",
        R"({"version":1,"base":"dark","name":"X","borders":{"button":{"width":11}}})",
        R"({"version":1,"base":"dark","name":"X","script":"ignored"})"})
        REQUIRE(rejects([&]{parseTheme(themeBytes(bad));}));
    REQUIRE(rejects([]{parseTheme(Bytes(maxThemeSize+1));}));
    REQUIRE(rejects([]{readThemeFile(L"\\\\server\\share\\fake.soritheme");}));
    REQUIRE(rejects([]{readThemeFile(root+L"art.png");}));
    pass("T17 invalid formats, unsafe paths, malformed pictures and oversize files rejected");
    if(core) return;
    const auto db=root+L"theme.db";
    {
        Store s; Library old;
        REQUIRE(s.open(db,old));
        old.prefs.dark=false;old.prefs.volume=38;
        REQUIRE(s.save(old,Store::Settings));
    }
    {
        App a;a.init();a.W=1280;a.H=720;a.worker.start(nullptr);
        REQUIRE(a.store.open(db,a.lib));a.restoreTheme();
        REQUIRE(a.skin->name==lightName&&a.c.bg==day.bg&&a.savedThemes.empty());
        a.go(Page::Settings);a.go(Page::Themes);
        auto ready=[&]{a.worker.process();return !a.themeBusy;};
        a.previewThemeFile(darkPath);
        waitFor(ready);
        REQUIRE(a.c.bg==day.bg&&a.candidate->name==d->name&&a.pendingTheme==dark);
        capture(a,root+L"preview.png",1);
        REQUIRE(a.c.bg==day.bg&&a.skin->name==lightName);
        a.back();
        REQUIRE(a.pendingTheme.empty()&&!a.candidate&&a.savedThemes.empty());
        a.go(Page::Themes);
        a.previewThemeFile(darkPath);a.chooseTheme(1);
        a.previewThemeFile(lightPath);a.previewThemeFile(darkPath);
        waitFor(ready);
        REQUIRE(a.candidate->name==d->name);
        a.applySelection();
        REQUIRE(a.savedThemes.size()==1&&a.skin->name==d->name&&a.prefs.dark&&a.prefs.volume==38);
        capture(a,root+L"theme-dark.png",1);
        a.go(Page::Music);capture(a,root+L"theme-empty.png",1);
        a.go(Page::Themes);a.previewThemeFile(lightPath);waitFor(ready);
        capture(a,root+L"preview-compact.png",1.5f);
        a.applySelection();
        REQUIRE(!a.prefs.dark&&a.savedThemes.size()==2&&a.c.primary==l->colors.primary);
        a.go(Page::Settings);capture(a,root+L"theme-light.png",1.5f);
        a.go(Page::Themes);
        create(L"bad.soritheme","{oops");
        a.previewThemeFile(root+L"bad.soritheme");waitFor(ready);
        REQUIRE(!a.themeError.empty()&&a.skin->name==l->name&&a.savedThemes.size()==2);
        REQUIRE(a.store.save(a.lib,Store::All));
        pass("T18 legacy preference, preview/cancel, latest request, application and malformed file recovery");
    }
    {
        App b;b.init();b.W=1280;b.H=720;b.worker.start(nullptr);
        REQUIRE(b.store.open(db,b.lib));b.restoreTheme();
        REQUIRE(b.savedThemes.size()==2&&b.c.bg==l->colors.bg&&b.prefs.volume==38);
        REQUIRE(b.store.themeData(d->name)==dark&&!b.store.removeTheme(l->name));
        b.go(Page::Themes);b.chooseTheme(2);
        waitFor([&]{b.worker.process();return !b.themeBusy;});
        b.applySelection();
        REQUIRE(b.c.bg==d->colors.bg&&b.skin->picture(Part::Play));
        b.chooseTheme(0);b.applySelection();
        REQUIRE(b.skin->name==darkName&&b.c.bg==night.bg&&!b.skin->picture(Part::Play));
        REQUIRE(b.store.removeTheme(l->name));
        Str active;
        REQUIRE(b.store.themeNames(active).size()==1&&active.empty());
        StoreTest::full(b.store);
        REQUIRE(!b.store.applyTheme(b.prefs,L"full",Bytes(1024*1024,1)));
        REQUIRE(b.store.themeNames(active).size()==1&&active.empty());
        pass("T19 DB restart, switch stored themes, remove inactive, restore built-in, rollback on full");
    }
    {
        App c; c.init();c.W=1280;c.H=720;
        REQUIRE(c.store.open(db,c.lib));
        REQUIRE(c.store.applyTheme(c.prefs,d->name,themeBytes("broken")));
        c.restoreTheme();
        REQUIRE(c.skin->builtin()&&c.prefs.volume==38&&c.store.writable());
        REQUIRE(c.store.applyTheme(c.prefs,d->name,dark));
        c.restoreTheme(); REQUIRE(c.skin->name==d->name);
        c.go(Page::Themes);
        c.key(VK_HOME,false,false); REQUIRE(c.candidate->name==darkName&&c.skin->name==d->name);
        c.key(VK_DOWN,false,false); REQUIRE(c.candidate->name==lightName);
        c.candidate=parseTheme(themeBytes(R"({"version":1,"name":"Long theme name with round alternative artwork","base":"light","borders":{"cover":{"width":2,"color":"#007965","radius":28}}})"));
        capture(c,root+L"round-edges.png",1.5f);
        pass("T21 damaged theme fallback, replacement, keyboard selection and rounded artwork");
    }
}
// The same background can be cropped under any column. Check the brightest
// source pixel, not just the colour under one fixed-size sample row.
void afterglowContrast(const Skin& skin) {
    const auto& wall=*skin.picture(Part::Background);
    REQUIRE(wall.w==1920&&wall.h==1080&&skin.backgroundOpacity==1);
    double linear[256];
    for(int i=0;i<256;++i) {
        const double s=i/255.0;
        linear[i]=s<=.04045?s/12.92:std::pow((s+.055)/1.055,2.4);
    }
    auto luminance=[&](int r,int g,int b){return .2126*linear[r]+.7152*linear[g]+.0722*linear[b];};
    double peak=0;
    auto& p=wall.pixels;
    for(size_t i=0;i<p.size();i+=4) {
        REQUIRE(p[i+3]==255);
        peak=max(peak,luminance(p[i+2],p[i+1],p[i]));
    }
    auto& c=skin.colors;
    for(auto ink:{c.text,c.sub,c.faint,c.primary,c.accent,c.danger})
        REQUIRE((luminance(ink>>16,(ink>>8)&255,ink&255)+.05)/(peak+.05)>=4.5);
}
constexpr wchar_t highEndName[]=L"테마 - 하이엔드";
void afterglowTests() {
    const auto file=sample(highEndName),db=root+L"afterglow.db";
    {
        App a;a.init();a.W=1280;a.H=720;a.worker.start(nullptr);
        REQUIRE(a.store.open(db,a.lib));
        a.go(Page::Themes);a.previewThemeFile(file);
        waitFor([&]{a.worker.process();return !a.themeBusy;});
        REQUIRE(a.themeError.empty()&&a.candidate&&a.candidate->name==highEndName);
        capture(a,root+L"afterglow-preview.png",1);
        REQUIRE(a.skin->builtin()&&a.savedThemes.empty());
        a.applySelection();
        REQUIRE(a.skin->name==highEndName&&a.pendingTheme.empty());
    }
    App a;a.init();a.W=1280;a.H=720;
    REQUIRE(a.store.open(db,a.lib));a.restoreTheme();
    REQUIRE(a.skin->name==highEndName&&a.skin->dark&&a.store.themeData(highEndName)==readThemeFile(file));
    REQUIRE(a.skin->legacyLogo&&a.skin->legacyRecord);
    for(auto part:{Part::Background,Part::Header,Part::Logo,Part::Empty,Part::Player,Part::Cover,Part::Play,Part::Pause})
        REQUIRE(a.skin->picture(part));
    REQUIRE(a.skin->picture(Part::Play)->pixels!=a.skin->picture(Part::Pause)->pixels);
    afterglowContrast(*a.skin);
    const auto& type=a.skin->typography;
    REQUIRE(Str(a.skin->textFamily())==defaultFont&&Str(a.skin->titleFamily())==defaultFont);
    REQUIRE(type.nowTitle.maxSize==44&&type.nowTitle.weight==600&&type.nowTitle.letterSpacing==1.2f);
    REQUIRE(type.nowAlbumSpacing==2&&!type.playerTitleSpacing&&!a.skin->primaryLyricsButton);
    auto views=[&](Str name) {
        capture(a,root+L"afterglow-"+name+L"-150.png",1.5f);
        capture(a,root+L"afterglow-"+name+L".png",1);
    };
    a.rebuild(true);views(L"empty");
    struct Example { Str title,artist,album; Id seconds; };
    const Example songs[]={
        {L"유리창 너머",L"오후의 정원",L"창가",203},
        {L"천천히 걷는 밤",L"이나영",L"작은 산책",226},
        {L"빛이 머문 자리",L"한여울",L"Still Hours",248},
        {L"창문을 열면",L"오후의 정원",L"창가",212},
        {L"온도",L"서림",L"모래시계",192},
        {L"Last Tram",L"윤해",L"Night Lines",256},
        {L"남은 계절",L"한여울",L"Still Hours",234},
        {L"새벽의 끝",L"서림",L"모래시계",258}
    };
    for(auto& s:songs) {
        auto id=a.lib.newId();auto& t=a.lib.songs[id];t.id=id;t.ms=s.seconds*1000;
        t.title=s.title;t.artist=s.artist;t.album=s.album;t.fav=id==3||id==6;
        a.covers[id]={};
    }
    a.rebuild(true);a.q.start(a.visible,2);a.state=App::Playing;a.q.pos=97000;a.prefs.volume=62;
    views(L"library");
    a.go(Page::Now);views(L"now");
    capture(a,root+L"afterglow-window.png",1,1124,713);
    capture(a,root+L"afterglow-min.png",1,780,405);
    capture(a,root+L"afterglow-wide.png",1,1680,720);
    create(L"afterglow.lrc","[01:15]한 칸씩 불이 켜지고\n[01:21]가게들은 문을 닫네\n"
        "[01:27]먼저 떠난 버스가\n[01:31]모퉁이를 돌아가면\n[01:36]빛이 머문 자리에\n"
        "[01:41]내 그림자만 길어져\n[01:46]한 걸음 더 걸을까\n[01:51]아직 저녁인데");
    a.song()->lyrics=root+L"afterglow.lrc";a.words=parseLyrics(a.song()->lyrics,0);
    REQUIRE(a.words.current(a.q.pos)==96000);
    views(L"lyrics");
    a.prefs.paragraph=true;capture(a,root+L"afterglow-paragraph.png",1.5f);
    a.prefs.paragraph=false;
    a.song()->title=L"빛이 머문 자리에서 아직 오지 않은 계절을 기다리며 (Live Session)";
    capture(a,root+L"afterglow-long.png",1.5f);
    a.song()->title=songs[2].title;
    a.covers[a.q.current()]=cover(inspect(root+L"cover.mp3"),120);
    REQUIRE(a.covers.at(a.q.current()));
    a.state=App::Paused;capture(a,root+L"afterglow-embedded.png",1);
    a.covers[a.q.current()]={};
    a.go(Page::Queue);a.select(a.visible[4].id);views(L"queue");
    a.missing.insert(1);capture(a,root+L"afterglow-missing.png",1);
    a.missing.clear();
    a.go(Page::Favorites);capture(a,root+L"afterglow-favorites.png",1);
    a.go(Page::Albums);capture(a,root+L"afterglow-albums.png",1);
    a.go(Page::Lists);views(L"lists");
    a.listName(0);capture(a,root+L"afterglow-dialog.png",1);a.closeInput(false);
    a.go(Page::Settings);views(L"settings");
    a.go(Page::Themes);views(L"themes");
    REQUIRE(a.q.current()==3&&a.q.pos==97000&&a.q.rows.size()==8&&a.prefs.volume==62);
    pass("T22 High-end theme preview, import, stored bytes, restore, multi-page and window-size captures");
}
void barTests() {
    Box window{0,0,100,100},top{0,0,100,20},bottom{0,80,100,20};
    // A theme may specify no palette, a single override, or only common colours.
    auto minimal=parseTheme(themeBytes(R"({"version":1,"name":"Simple","base":"light"})"));
    auto simple=BarPaint(*minimal,Part::Header,window,top).at(top);
    REQUIRE(simple.text==day.text&&simple.sub==day.sub&&!minimal->headerBase);
    REQUIRE(minimal->headerOpacity==minimal->playerOpacity);
    auto partial=parseTheme(themeBytes(R"({"version":1,"name":"One","base":"dark","playerOpacity":0.71,
        "colors":{"headerText":"#000000","text":"#F8F6EE","sub":"#B3D8EF"}})"));
    auto h=BarPaint(*partial,Part::Header,window,top).at(top);
    auto p=BarPaint(*partial,Part::Player,window,bottom).at(bottom);
    REQUIRE(h.text==0&&h.sub==0xb3d8ef&&h.accent==night.accent&&partial->headerOpacity==.71f);
    REQUIRE(p.text==0xf8f6ee&&p.sub==h.sub&&partial->colors.text==p.text);
    auto legacy=parseTheme(readThemeFile(sample(highEndName)));
    REQUIRE(BarPaint(*legacy,Part::Header,window,top).at(top).sub==legacy->colors.sub);
    REQUIRE(BarPaint(*legacy,Part::Player,window,bottom).at(bottom).text==legacy->colors.text);
    for(auto bad:{R"({"version":1,"name":"bad","base":"light","headerOpacity":1.01})",
                  R"({"version":1,"name":"bad","base":"light","colors":{"headerText":"#42"}})",
                  R"({"version":1,"name":"bad","base":"light","colors":{"playerPrimary":"auto"}})",
                  R"({"version":1,"name":"bad","base":"light","colors":{"playerTetx":"#000000"}})"})
        REQUIRE(rejects([&]{parseTheme(themeBytes(bad));}));
    pass("T23 optional keys, common and base fallback, old opacity, explicit black and invalid input");

    auto automatic=parseTheme(themeBytes(R"({"version":1,"name":"Auto","base":"dark","headerOpacity":0,
        "backgroundOpacity":1,"playerOpacity":1,"colors":{"headerText":"auto","headerSub":"#AABBCC",
        "headerHover":"#040404","headerAccent":"#F1F2F3","headerPrimary":"#DDEE00","headerRule":"#303030",
        "playerText":"auto","playerSub":"auto","player":"#101010"}})"));
    Skin s=*automatic;
    auto split=std::make_shared<Image>();
    split->w=2;split->h=1;split->pixels={255,255,255,255,0,0,0,255};
    s.pictures[size_t(Part::Background)]=s.pictures[size_t(Part::Player)]=split;
    auto layer=std::make_shared<Image>();
    layer->w=layer->h=1;layer->pixels={0,0,0,255};
    s.pictures[size_t(Part::Header)]=layer;
    Box left{5,2,18,12},right{75,2,18,12},below{5,84,18,12};
    auto head=BarPaint(s,Part::Header,window,top);
    auto foot=BarPaint(s,Part::Player,window,bottom);
    REQUIRE(head.at(left).text==0&&head.at(right).text==0xffffff&&head.at(left,true).text==0xffffff);
    REQUIRE(head.at(right).sub==0xaabbcc&&head.at(left).accent==0xf1f2f3);
    REQUIRE(head.palette.primary==0xddee00&&head.palette.rule==0x303030);
    REQUIRE(foot.at(below).text==0&&foot.at(below).sub==0x242424&&foot.at({76,84,15,12}).text==0xffffff);
    s.headerOpacity=.18f;
    REQUIRE(head.at(left).text==0&&head.at(right).text==0xffffff);
    s.headerOpacity=1;
    REQUIRE(head.at(left).text==0xffffff);
    layer->pixels={64,64,64,64};
    REQUIRE(head.at(left).text==0&&head.at(right).text==0xffffff);
    s.playerOpacity=.1f;
    REQUIRE(foot.at(below).text==0xffffff);
    auto base=parseTheme(themeBytes(R"({"version":1,"name":"Base","base":"dark","colors":{"header":"#FFFFFF","headerSub":"auto"}})"));
    auto baseInk=BarPaint(*base,Part::Header,window,top).at(top);
    REQUIRE(baseInk.text==night.text&&baseInk.sub==0x242424);
    pass("T24 opt-in contrast per label, transparent layers, opacity, hover and explicit override");

    const Str name=contemporaryName,db=root+L"bars.db";
    {
        App a;a.init();a.W=1280;a.H=720;a.worker.start(nullptr);
        REQUIRE(a.store.open(db,a.lib));
        a.go(Page::Themes);a.previewThemeFile(sample(name));
        waitFor([&]{a.worker.process();return !a.themeBusy;});
        REQUIRE(a.themeError.empty()&&a.candidate&&a.candidate->name==name);
        capture(a,root+L"bars-preview.png",1);
        capture(a,root+L"bars-preview-small.png",1,780,405);
        REQUIRE(a.skin->builtin()&&a.c.text==night.text&&a.savedThemes.empty());
        a.applySelection();
        REQUIRE(a.skin->name==name&&a.c.text==0xfaf9f4);
    }
    App a;a.init();a.W=1280;a.H=720;
    REQUIRE(a.store.open(db,a.lib));a.restoreTheme();
    REQUIRE(a.skin->name==name&&a.store.themeData(name)==readThemeFile(sample(name)));
    auto palette=a.skin->player.apply(a.c);
    REQUIRE(palette.text==0x191b1a&&palette.sub==0x2a2c2c&&palette.accent==0x223d36);
    REQUIRE(palette.primary==0x222a28&&palette.onPrimary==0xf8f9f4&&palette.rule==0x999b97);
    REQUIRE(palette.field==0xf2f2ef&&palette.faint==0x343635&&palette.danger==0x742e23);
    REQUIRE(a.skin->header.apply(a.c).text==0xf7f7f3&&a.c.text==0xfaf9f4);
    REQUIRE(a.skin->border(Part::Chip).width==1.6f&&a.skin->border(Part::Button).width==1.4f);
    for(int i=1;i<=8;++i) {
        auto& t=a.lib.songs[i];t.id=i;t.ms=248000;
        t.title=L"빛이 머문 자리";t.artist=L"한여울";t.album=L"Still Hours";t.fav=true;
        a.covers[i]={};
    }
    a.rebuild(true);a.q.start(a.visible,2);a.state=App::Playing;a.q.pos=97000;
    a.prefs.volume=62;a.go(Page::Now);
    capture(a,root+L"bars-now.png",1);
    capture(a,root+L"bars-now-150.png",1.5f);
    REQUIRE(a.c.text==0xfaf9f4&&a.q.pos==97000&&a.prefs.volume==62);
    a.go(Page::Settings);capture(a,root+L"contemporary-settings.png",1,1098,714);
    a.go(Page::Playback);capture(a,root+L"contemporary-playback.png",1);
    a.back();a.back();REQUIRE(a.v.page==Page::Now&&a.q.pos==97000);
    a.theme(minimal);
    REQUIRE(a.skin->player.apply(a.c).text==day.text&&a.c.primary==day.primary);
    pass("T25 mixed bar theme preview, apply, reopen, controls, two scales and isolated theme switch");
}
void playbackTests() {
    const auto db=root+L"controls.db";
    const PlaybackOptions custom{7,23,40,17,8,6,true};
    {
        App a;a.init();a.W=1280;a.H=720;
        REQUIRE(a.store.open(db,a.lib));
        REQUIRE(a.prefs.playback==PlaybackOptions{});
        a.prefs.muted=true;a.prefs.volume=35;
        for(int i=1;i<=2;++i) {
            auto& t=a.lib.songs[i];t.id=i;t.title=i==1?L"파도":L"빛이 머문 자리";
            t.artist=L"한여울";t.ms=180000;
            a.covers[i]={};
        }
        a.q.start({{1,1},{2,2}},1);a.q.pos=90000;a.state=App::Paused;
        a.key(VK_LEFT,false,false);REQUIRE(a.q.pos==85000);
        a.key(VK_RIGHT,false,false);REQUIRE(a.q.pos==90000);
        a.go(Page::Settings);
        capture(a,root+L"controls-settings.png",1);
        auto index=[&](const Str& label) {
            for(int i=0;i<int(a.hits.size());++i) if(a.hits[i].label==label) return i;
            throw std::runtime_error("Missing control");
        };
        auto click=[&](const Str& label) {
            auto b=a.hits[index(label)].box;
            float x=b.x+b.w/2,y=b.y+b.h/2;
            a.mouse(WM_LBUTTONDOWN,x,y);a.mouse(WM_LBUTTONUP,x,y);
            a.mouseX=a.mouseY=-1;a.hoverSince=0;
        };
        click(L"동작 설정");REQUIRE(a.v.page==Page::Playback);
        capture(a,root+L"controls-default.png",1);
        click(L"왼쪽 방향키 늘리기");click(L"왼쪽 방향키 늘리기");
        REQUIRE(a.prefs.playback.left==7&&a.prefs.playback.right==5);
        click(L"오른쪽 방향키 줄이기");REQUIRE(a.prefs.playback.right==4);
        // Exercise the actual EDIT text and dialog commit path without showing a desktop window.
        a.edit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD,0,0,1,1,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
        REQUIRE(a.edit);
        click(L"오른쪽 방향키 직접 입력");
        REQUIRE(a.modal&&a.editingNumber);
        for(auto bad:{L"0",L"-7",L"601",L"23초",L"",L"3.6",L"999999999999"}) {
            SetWindowTextW(a.edit,bad);a.closeInput(true);
            REQUIRE(a.modal&&a.invalidNumber&&a.prefs.playback.right==4);
        }
        a.key(VK_LEFT,false,false);REQUIRE(a.q.pos==90000);
        SetWindowTextW(a.edit,L"23");a.closeInput(true);
        REQUIRE(!a.modal&&a.prefs.playback.right==23);
        auto input=[&](Str label,Str value) {
            click(label+L" 직접 입력");REQUIRE(a.modal);
            SetWindowTextW(a.edit,value.c_str());a.closeInput(true);REQUIRE(!a.modal);
        };
        input(L"위쪽 방향키",L"40");input(L"아래쪽 방향키",L"17");
        input(L"음량 조절 간격",L"8");input(L"이전 곡 버튼",L"6");
        click(L"왼쪽 방향키 직접 입력");
        SetWindowTextW(a.edit,L"21");a.key(VK_ESCAPE,false,false);
        REQUIRE(!a.modal&&a.prefs.playback.left==7);
        DestroyWindow(a.edit);a.edit=nullptr;
        click(L"하단에 뒤로 · 앞으로 버튼 표시");
        REQUIRE(a.prefs.playback==custom&&a.q.pos==90000&&a.state==App::Paused);
        capture(a,root+L"controls-custom.png",1);
        click(L"7초 뒤로");REQUIRE(a.q.pos==83000);
        click(L"23초 앞으로");REQUIRE(a.q.pos==106000);
        a.focus=index(L"재생 위치");a.key(VK_LEFT,false,false);REQUIRE(a.q.pos==99000);
        a.key(VK_RIGHT,false,false);REQUIRE(a.q.pos==122000);
        a.focus=index(L"음량 35%");a.key(VK_RIGHT,false,false);
        REQUIRE(a.q.pos==122000&&a.prefs.volume==43&&a.prefs.muted&&a.player.gain==0);
        a.key(VK_LEFT,false,false);REQUIRE(a.prefs.volume==35);
        a.focus=index(L"기본값 복원");a.key(VK_RIGHT,false,false);REQUIRE(a.q.pos==122000);
        a.focus=-1;a.key(VK_LEFT,false,false);a.key(VK_LEFT,false,false);REQUIRE(a.q.pos==108000);
        a.key(VK_RIGHT,false,false);REQUIRE(a.q.pos==131000&&a.state==App::Paused);
        a.q.pos=4000;a.key(VK_LEFT,false,false);REQUIRE(!a.q.pos);
        a.q.pos=179500;a.key(VK_RIGHT,false,false);REQUIRE(a.q.pos==180000&&a.state==App::Paused);
        a.go(Page::Now);a.q.pos=51000;a.key(VK_UP,false,false);REQUIRE(a.q.pos==91000);
        a.key(VK_DOWN,false,false);REQUIRE(a.q.pos==74000);
        a.go(Page::Music);a.select(1);a.key(VK_DOWN,false,false);
        REQUIRE(a.v.anchor==2&&a.q.pos==74000);
        a.go(Page::Themes);a.key(VK_DOWN,false,false);a.applySelection();
        REQUIRE(a.skin->name==lightName&&a.q.pos==74000);
        a.go(Page::Playback);capture(a,root+L"controls-light-150.png",1.5f);
        a.theme(parseTheme(readThemeFile(sample(contemporaryName))));
        capture(a,root+L"controls-themed.png",1);
        a.back();a.back();REQUIRE(a.v.page==Page::Music);
        pass("T26 independent arrows, numeric validation/cancel, timeline, buttons, focus, volume and bounds");
    }
    {
        App a;a.init();a.W=780;a.H=405;
        REQUIRE(a.store.open(db,a.lib)&&!a.prefs.resume&&a.prefs.playback==custom);
        REQUIRE(!a.prefs.dark&&a.prefs.muted&&a.prefs.volume==35);
        a.restoreTheme();a.go(Page::Settings);
        capture(a,root+L"controls-settings-min.png",1,780,405);
        a.go(Page::Playback);
        auto extreme=custom;
        extreme.left=extreme.right=extreme.up=extreme.down=600;
        extreme.restartAfter=0;extreme.volumeStep=100;
        REQUIRE(a.setPlayback(extreme));
        capture(a,root+L"controls-min.png",1,780,405);
        capture(a,root+L"controls-930.png",1,930,535);
        auto reset=std::find_if(a.hits.begin(),a.hits.end(),[](const Hit& h){return h.label==L"기본값 복원";});
        REQUIRE(reset!=a.hits.end());reset->fn();
        REQUIRE(a.prefs.playback==PlaybackOptions{}&&!a.prefs.dark&&a.prefs.muted&&a.prefs.volume==35);
        a.go(Page::Now);a.follow=true;a.lyricMax=300;a.key(VK_DOWN,false,false);
        REQUIRE(!a.follow&&a.lyricScroll==100);
    }
    {
        Store s;Library lib;REQUIRE(s.open(db,lib)&&lib.prefs.playback==PlaybackOptions{});
        lib.prefs.playback=custom;lib.prefs.playback.right=601;lib.prefs.playback.up=-5;
        REQUIRE(s.save(lib,Store::Settings));
    }
    {
        Store s;Library lib;REQUIRE(s.open(db,lib));
        auto expected=custom;expected.right=5;expected.up=0;
        REQUIRE(lib.prefs.playback==expected);
        Queue q;q.start({{1,1},{2,2}},1);q.pos=6000;
        REQUIRE(q.previous(custom.restartAfter)&&q.at==1&&q.pos==0);
        q.pos=5999;REQUIRE(q.previous(custom.restartAfter)&&q.at==0&&q.pos==0);
        q.select(1);q.pos=120000;REQUIRE(q.previous(0)&&q.at==0&&q.pos==0);
    }
    pass("T27 restore without session, theme coexistence, partial fallback, reset and previous-track timing");
    const auto older=root+L"playback-v1.db";
    {
        Store s;Library lib;REQUIRE(s.open(older,lib));
        lib.lists[1]={1,L"목록 보존",{}};
        REQUIRE(s.save(lib,Store::Catalog));
    }
    {
        // Simulate a populated 0.3.x preferences row without the new table.
        sqlite3* db1=nullptr;REQUIRE(sqlite3_open16(older.c_str(),&db1)==SQLITE_OK);
        int rc=sqlite3_exec(db1,"INSERT INTO prefs VALUES(1,0,1,27,0,1,'old device')",nullptr,nullptr,nullptr);
        REQUIRE(sqlite3_close(db1)==SQLITE_OK&&rc==SQLITE_OK);
    }
    {
        App a;REQUIRE(a.store.open(older,a.lib));
        REQUIRE(a.prefs.playback==PlaybackOptions{}&&a.prefs.volume==27&&a.prefs.paragraph);
        StoreTest::full(a.store);
        REQUIRE(!a.setPlayback(custom)&&a.prefs.playback==PlaybackOptions{}&&!a.notice.empty());
    }
    {
        App a;REQUIRE(a.store.open(older,a.lib));
        REQUIRE(a.prefs.playback==PlaybackOptions{}&&a.setPlayback(custom));
    }
    {
        Store s;Library lib;REQUIRE(s.open(older,lib));
        REQUIRE(lib.prefs.playback==custom&&lib.lists.at(1).name==L"목록 보존");
        REQUIRE(lib.prefs.volume==27&&lib.prefs.muted&&lib.prefs.paragraph&&!lib.prefs.dark&&lib.prefs.device==L"old device");
    }
    pass("T29 version 1 settings, rollback on quota, retry and intact library");
}
void clickTests() {
    const Str db=root+L"clicks.db";
    {
        App a;a.init();a.W=1280;a.H=720;a.worker.start(nullptr);
        REQUIRE(a.store.open(db,a.lib));
        auto click=[&](float x,float y) {
            a.mouse(WM_LBUTTONDOWN,x,y);a.mouse(WM_LBUTTONUP,x,y);
        };
        auto byName=[&](const Str& label) {
            auto it=std::find_if(a.hits.begin(),a.hits.end(),[&](const Hit& h){return h.label==label;});
            if(it==a.hits.end()) throw std::runtime_error("Missing action");
            auto b=it->box;click(b.x+b.w/2,b.y+b.h/2);
        };
        auto pump=[&]{a.worker.process();a.tick();};
        a.go(Page::Now);capture(a,root+L"click-empty.png",1);
        REQUIRE(!a.backgroundAt(15,300));click(15,300);
        REQUIRE(a.state==App::Stopped&&!a.q.current());
        auto t=inspect(root+L"a.mp3");t.id=1;t.title=L"별";t.album=L"밤";t.artist=L"하늘";
        a.lib.songs[1]=t;a.covers[1]={};a.q.start({{1,1}},0);a.state=App::Paused;a.q.pos=12000;
        a.prefs.muted=true;
        capture(a,root+L"click-now.png",1);
        REQUIRE(a.which(700,297)<0&&!a.backgroundAt(700,297)&&a.backgroundAt(741,297));
        REQUIRE(!a.backgroundAt(692,241)&&a.backgroundAt(900,241));
        REQUIRE(!a.backgroundAt(692,355)&&a.backgroundAt(800,355));
        REQUIRE(!a.backgroundAt(400,300)&&!a.backgroundAt(10,30)&&!a.backgroundAt(1100,670));
        REQUIRE(a.backgroundAt(751,386)&&a.which(692,386)>=0);
        click(700,297);click(400,300);click(692,355);
        REQUIRE(a.state==App::Paused&&a.q.pos==12000&&a.focus==-1&&a.notice.empty());
        a.mouse(WM_LBUTTONDOWN,741,297);a.mouse(WM_MOUSEMOVE,821,297);a.mouse(WM_LBUTTONUP,741,297);
        a.mouse(WM_LBUTTONDOWN,741,297);a.mouse(WM_LBUTTONUP,700,297);
        a.mouse(WM_RBUTTONUP,741,297);
        REQUIRE(a.state==App::Paused&&a.q.pos==12000);
        click(741,297);waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>12100;});
        click(700,297);REQUIRE(a.state==App::Playing);
        click(751,386);REQUIRE(a.state==App::Paused&&a.q.pos>=12100);
        Id pausedAt=a.q.pos;
        a.mouse(WM_LBUTTONDBLCLK,751,386);a.mouse(WM_LBUTTONUP,751,386);
        REQUIRE(a.state==App::Paused&&a.q.pos==pausedAt);
        click(29,210);waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>pausedAt+80;});
        click(29,210);REQUIRE(a.state==App::Paused);
        click(692,386);REQUIRE(a.v.page==Page::Album&&a.v.album==L"밤");
        a.back();REQUIRE(a.v.page==Page::Now);
        a.song()->title=L"별이 머무는 시간\n별";
        capture(a,root+L"click-wrapped.png",1);
        REQUIRE(!a.backgroundAt(805,280)&&a.backgroundAt(805,316)&&!a.backgroundAt(694,316));
        a.song()->title=L"별";
        capture(a,root+L"click-150.png",1.5f);
        auto album=std::find_if(a.hits.begin(),a.hits.end(),[](const Hit& h){return h.label==L"앨범 열기";});
        REQUIRE(album!=a.hits.end()&&album->box.w<25&&a.backgroundAt(album->box.x+40,album->box.y+10));
        capture(a,root+L"click-min.png",1,780,405);
        REQUIRE(a.backgroundAt(755,80)&&a.backgroundAt(43,206)&&!a.backgroundAt(75,206));
        pass("T30 text and blank clicks, wrapped title, album link, scale, drag and muted playback pause/resume");

        a.song()->lyrics=root+L"song.lrc";a.words=parseLyrics(a.song()->lyrics,0);a.q.pos=19000;
        capture(a,root+L"click-lyrics.png",1);
        REQUIRE(!a.backgroundAt(780,152)&&a.backgroundAt(815,471));
        byName(L"0:20로 이동");
        REQUIRE(a.state==App::Paused&&a.q.pos==20000);
        click(815,471);REQUIRE(a.sounding());
        click(815,471);REQUIRE(a.state==App::Paused&&a.q.pos==20000);
        a.modal=true;REQUIRE(!a.backgroundAt(10,210));a.modal=false;
        a.go(Page::Playback);capture(a,root+L"click-settings.png",1);
        REQUIRE(!a.backgroundAt(15,300));byName(L"정지");REQUIRE(a.prefs.playback.stopOnBlank);
        capture(a,root+L"click-settings-min.png",1,780,405);
        a.back();capture(a,root+L"click-stop.png",1);
        click(15,300);waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>20000;});
        click(15,300);REQUIRE(a.state==App::Stopped&&a.q.pos==0);
        click(15,300);waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>50;});
        REQUIRE(a.q.pos<1000);a.stop();
        pass("T31 lyric seek, modal exclusion and click-to-stop with restart from zero");

        const auto file=root+L"repeat.soritheme";
        const std::string first=R"({"version":1,"name":"A theme with a longer title","base":"dark"})";
        const std::string second=R"({"version":1,"name":"A theme with a longer title","base":"light"})";
        a.go(Page::Themes);
        auto preview=[&](const std::string& data) {
            create(L"repeat.soritheme",data);a.previewThemeFile(file);
            waitFor([&]{pump();return !a.themeBusy;});
            REQUIRE(a.themeError.empty());
        };
        preview(first);capture(a,root+L"click-import.png",1);
        REQUIRE(a.which(550,157)<0);click(550,157);
        byName(L"테마 적용");REQUIRE(!a.hoverSince&&a.savedThemes.size()==1);
        preview(first);REQUIRE(a.pendingTheme.empty()&&a.candidate->name==a.skin->name);
        preview(second);capture(a,root+L"click-replace.png",1,780,405);
        REQUIRE(a.skin->dark&&a.store.themeData(a.skin->name)==themeBytes(first));
        byName(L"취소");REQUIRE(a.pendingTheme.empty()&&a.skin->dark);
        preview(second);capture(a,root+L"click-replace-wide.png",1);
        byName(L"교체 적용");
        REQUIRE(!a.skin->dark&&a.savedThemes.size()==1&&a.pendingTheme.empty()&&a.notice.empty());
        REQUIRE(a.store.themeData(a.skin->name)==themeBytes(second));
    }
    Store s;Library lib;REQUIRE(s.open(db,lib)&&lib.prefs.playback.stopOnBlank&&!lib.prefs.dark);
    pass("T32 theme title, identical reimport, inline replacement, cancellation and persisted click setting");
}
void fontTests() {
    const Str db=root+L"fonts.db";
    const Str path=root+L"font.soritheme";
    create(L"font.soritheme",R"({"version":1,"base":"dark","name":"Font test","fontFamily":"바탕"})");
    const auto original=readThemeFile(path);
    const auto example=parseTheme(original);
    REQUIRE(example->fontFamily==L"바탕");
    const auto missing=R"({"version":1,"name":"Missing","base":"light","fontFamily":"Sori unavailable 070","colors":{"primary":"#00559A"}})";
    const auto trimmed=parseTheme(themeBytes(R"({"version":1,"name":"Trim","base":"dark","fontFamily":"  Arial  "})"));
    REQUIRE(trimmed->fontFamily==L"Arial"&&!trimmed->fontMissing);
    for(auto data:{R"({"version":1,"name":"Old","base":"dark"})",
                   R"({"version":1,"name":"Empty","base":"light","fontFamily":"   "})"}) {
        auto s=parseTheme(themeBytes(data));
        REQUIRE(s->fontFamily.empty()&&!s->fontMissing&&Str(s->textFamily())==defaultFont);
    }
    for(auto bad:{R"({"version":1,"name":"Bad","base":"dark","fontFamily":2})",
                  R"({"version":1,"name":"Bad","base":"dark","fontFamily":"C:\\fonts\\a.ttf"})",
                  R"({"version":1,"name":"Bad","base":"dark","fontFamily":"https://example.invalid/x"})",
                  R"({"version":1,"name":"Bad","base":"dark","fontFamily":"Ab\u0000cd"})"})
        REQUIRE(rejects([&]{parseTheme(themeBytes(bad));}));
    for(auto name:{highEndName,contemporaryName}) {
        auto s=parseTheme(readThemeFile(sample(name)));
        REQUIRE(s->fontFamily.empty()&&Str(s->textFamily())==defaultFont);
    }
    pass("T37 optional family, blanks, installed name, invalid inputs and legacy theme imports");

    auto family=[](App& a,int weight=700) {
        auto f=a.font(14,weight,0);
        wchar_t value[160]{};
        REQUIRE(SUCCEEDED(f->GetFontFamilyName(value,UINT32(std::size(value)))));
        return Str(value);
    };
    auto editInfo=[](App& a) {
        LOGFONTW info{};
        auto handle=HFONT(SendMessageW(a.edit,WM_GETFONT,0,0));
        REQUIRE(handle&&GetObjectW(handle,sizeof(info),&info)==sizeof(info));
        return info;
    };
    // Batang is an optional Windows language feature. Test an installed family
    // even on PCs without Korean supplementary fonts.
    const Str installed=example->fontMissing?L"Arial":example->fontFamily;
    const Str installedPath=example->fontMissing?root+L"arial.soritheme":path;
    if(example->fontMissing) create(L"arial.soritheme",R"({"version":1,"name":"Arial","base":"dark","fontFamily":"Arial"})");
    {
        App a;a.init();a.W=1280;a.H=720;a.worker.start(nullptr);
        REQUIRE(a.store.open(db,a.lib));
        a.edit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD,0,0,1,1,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
        REQUIRE(a.edit);a.updateEditFont();a.restoreTheme();
        REQUIRE(family(a)==defaultFont&&Str(editInfo(a).lfFaceName)==defaultFont);
        auto ready=[&]{a.worker.process();return !a.themeBusy;};
        a.go(Page::Themes);a.previewThemeFile(installedPath);waitFor(ready);
        REQUIRE(a.candidate&&!a.candidate->fontMissing&&a.candidate->fontFamily==installed);
        capture(a,root+L"font-preview.png",1);
        REQUIRE(a.fonts.at(installed).contains({14,700,0,false}));
        REQUIRE(family(a)==defaultFont&&Str(editInfo(a).lfFaceName)==defaultFont);
        a.chooseTheme(0);REQUIRE(a.pendingTheme.empty()&&family(a)==defaultFont);
        a.previewThemeFile(installedPath);waitFor(ready);a.applySelection();
        REQUIRE(family(a)==installed&&family(a,400)==installed&&family(a,0)==L"Segoe Fluent Icons");
        REQUIRE(Str(editInfo(a).lfFaceName)==installed&&a.notice.empty());
        REQUIRE(a.store.themeData(a.skin->name)==readThemeFile(installedPath));
        a.scale=1.5f;a.updateEditFont();
        REQUIRE(Str(editInfo(a).lfFaceName)==installed&&editInfo(a).lfHeight==-22);
        capture(a,root+L"font-applied-150.png",1.5f);
        DestroyWindow(a.edit);a.edit=nullptr;
        pass("T38 preview isolation, cancel, applied DirectWrite, icon and real EDIT at 100/150 percent");
    }
    {
        App a;a.init();a.W=1280;a.H=720;a.worker.start(nullptr);
        REQUIRE(a.store.open(db,a.lib));a.restoreTheme();
        REQUIRE(family(a)==installed);
        auto& track=a.lib.songs[1];track.id=1;track.ms=180000;
        track.title=L"달의 노래 · Nocturne";track.album=L"밤";track.artist=L"여울";
        a.q.start({{1,1}},0);a.covers[1]={};a.state=App::Paused;a.go(Page::Now);
        capture(a,root+L"font-now.png",1);
        auto album=std::find_if(a.hits.begin(),a.hits.end(),[](const Hit& h){return h.label==L"앨범 열기";});
        REQUIRE(album!=a.hits.end()&&album->box.w<30&&a.backgroundAt(album->box.x+40,album->box.y+10));
        track.lyrics=root+L"song.lrc";a.words=parseLyrics(track.lyrics,0);a.q.pos=20000;
        a.words.lines[1].text=L"빛을 따라 바다가 열린다. 바람이 머문 자리마다 작은 물결이 번진다.";
        capture(a,root+L"font-lyrics.png",1);REQUIRE(!a.lyricHeights.empty());
        auto ready=[&]{a.worker.process();return !a.themeBusy;};
        a.go(Page::Themes);create(L"missing.soritheme",missing);
        a.previewThemeFile(root+L"missing.soritheme");waitFor(ready);
        REQUIRE(a.candidate&&a.candidate->fontMissing&&a.themeError.empty());
        capture(a,root+L"font-missing.png",1,780,405);
        REQUIRE(family(a)==installed);
        a.applySelection();
        REQUIRE(family(a)==defaultFont&&a.c.primary==0x00559A&&a.lyricHeights.empty()&&a.notice.empty());
        REQUIRE(a.store.themeData(L"Missing")==themeBytes(missing));
        a.restoreTheme();REQUIRE(a.skin->fontMissing&&family(a)==defaultFont);
        a.chooseTheme(2);waitFor(ready);a.applySelection();REQUIRE(family(a)==installed);
        a.previewThemeFile(sample(highEndName));waitFor(ready);a.applySelection();
        REQUIRE(family(a)==defaultFont&&a.skin->name==highEndName);
        a.theme(trimmed);a.theme(builtin(false));REQUIRE(family(a)==defaultFont);
        pass("T39 restart, text hits, lyric relayout, missing font keeps palette, legacy and built-in reset");
    }
}
void tempoTests() {
    struct Samples {
        vector<short> pcm;
        int channels;
        size_t cursor=0;
        bool refill() const {return cursor<pcm.size();}
        const short* consume(UINT32& n) {
            n=min({n,137u,UINT32((pcm.size()-cursor)/channels)});
            auto result=pcm.data()+cursor;
            cursor+=size_t(n)*channels;
            return result;
        }
    };
    constexpr int expected[]{50,75,100,125,150,200,250,300};
    static_assert(std::size(expected)==rateCount);
    for(int i=0;i<rateCount;++i) {
        const int pct=playbackRates[i].percent;
        REQUIRE(pct==expected[i]);
        for(int channels:{1,2}) {
            int sampleRate=channels==1?32000:44100;
            for(int length:{0,1,17,399,442,880,1320,2199,2641,sampleRate+123}) {
                Samples input{{},channels};
                for(int frame=0;frame<length;++frame) {
                    auto value=short(21000*sin(6.28318530718*443*frame/sampleRate));
                    input.pcm.push_back(value);
                    if(channels==2) input.pcm.push_back(-value);
                }
                TempoSource tempo(input,sampleRate,channels,pct);
                int frames=0,crossings=0;
                short previous=0;
                while(tempo.refill()) {
                    UINT32 count=213;
                    auto out=tempo.consume(count);
                    REQUIRE(count&&count<=213);
                    for(UINT32 f=0;f<count;f++) {
                        auto value=out[f*channels];
                        if(channels==2) REQUIRE(out[2*f+1]==-value);
                        if(pct==100) REQUIRE(value==input.pcm.at(size_t(frames)*channels));
                        if(previous<0&&value>=0) ++crossings;
                        previous=value;
                        ++frames;
                    }
                    REQUIRE(frames<3*sampleRate);
                }
                REQUIRE(frames==(length*100+pct-1)/pct);
                if(length>sampleRate) {
                    double hz=double(crossings)*sampleRate/frames;
                    std::cout<<"rate "<<pct<<"% channels "<<channels<<" pitch "<<hz<<" Hz\n";
                    REQUIRE(std::abs(hz-443)<8);
                }
            }
        }
    }
    pass("T56 exact tempo lengths, packet boundaries, tiny tails, stereo phase, 443 Hz pitch and bit-exact normal speed");
}
void speedTests() {
    App a;a.init();a.W=1280;a.H=720;a.worker.start(nullptr);
    REQUIRE(a.store.open(root+L"speed.db",a.lib));
    a.prefs.muted=true;
    auto t=inspect(root+L"a.mp3");t.id=1;t.title=L"봄밤의 산책";t.artist=L"Sori";t.album=L"Playlist";
    auto u=inspect(root+L"b.mp3");u.id=2;
    a.lib.songs[1]=t;a.lib.songs[2]=u;a.covers[1]={};a.covers[2]={};
    a.q.start({{1,1},{2,2}},0);a.q.pos=13000;a.state=App::Paused;
    a.go(Page::Now);
    auto control=[&](const Str& name) {
        for(auto& h:a.hits) if(h.label==name) return h.box;
        throw std::runtime_error("missing speed test button");
    };
    auto click=[&](Box b) {
        float x=b.x+b.w/2,y=b.y+b.h/2;
        a.mouse(WM_LBUTTONDOWN,x,y);a.mouse(WM_LBUTTONUP,x,y);
        a.mouseX=a.mouseY=-1;a.hoverSince=0;
    };
    auto pump=[&]{a.worker.process();a.tick();};
    capture(a,root+L"speed-ready.png",1);
    for(auto& h:a.hits) REQUIRE(h.label!=L"정지");
    REQUIRE(a.rateIndex==normalRate);
    click(control(L"재생 속도  1×"));
    capture(a,root+L"speed-menu.png",1);
    REQUIRE(a.hits.size()==rateCount+1);
    float end=0;
    for(auto rate:playbackRates) {
        Box b=control(rate.label);REQUIRE(b.x>=end&&b.y+b.h<=a.barY);end=b.x+b.w;
    }
    click(control(L"0.75×"));
    REQUIRE(a.rateIndex==1&&a.rateChoice==-1&&a.state==App::Paused&&a.q.pos==13000);
    for(int from=0;from<rateCount;++from) for(int to=0;to<rateCount;++to) {
        a.setRate(from);a.setRate(to);
        REQUIRE(a.rateIndex==to&&a.state==App::Paused&&a.q.pos==13000);
    }
    a.setRate(1);
    a.prefs.playback.showJumps=true;
    a.theme(parseTheme(readThemeFile(sample(highEndName))));
    capture(a,root+L"speed-tight.png",1,780,405);
    REQUIRE(control(L"재생 위치").w>90);
    click(control(L"재생 속도  0.75×"));
    capture(a,root+L"speed-tight-menu.png",1.5f,1170,608);
    a.key(VK_END,false,false);a.key(VK_RETURN,false,false);
    REQUIRE(a.rateIndex==7&&a.q.pos==13000);
    capture(a,root+L"speed-three.png",1.5f);
    click(a.rateButton);a.key(VK_HOME,false,false);a.key(VK_ESCAPE,false,false);
    REQUIRE(a.rateIndex==7&&a.rateChoice==-1);
    click(a.rateButton);capture(a,root+L"speed-themed.png",1);
    click({1,1,10,10});REQUIRE(a.rateChoice==-1&&a.state==App::Paused);
    pass("T57 eight speeds, button replacement, compact layout, keyboard, dismiss and paused selection");

    a.toggle();
    for(int index=0;index<rateCount;++index) {
        if(a.state==App::Playing) a.q.pos=a.player.position;
        auto start=a.q.pos;
        a.setRate(index);
        REQUIRE(a.sounding()&&a.rateIndex==index&&a.q.current()==1&&a.q.pos>=start);
        waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>start+40;});
        auto begin=a.q.pos;
        auto clock=GetTickCount64();
        Sleep(650);pump();
        auto elapsed=GetTickCount64()-clock;
        double factor=double(a.q.pos-begin)/elapsed;
        std::cout<<"WASAPI "<<playbackRates[index].percent<<"% measured "<<factor<<"\n";
        REQUIRE(a.player.gain==0&&std::abs(factor-playbackRates[index].percent/100.)<.24);
    }
    a.pause();a.seek(23000);a.markSegment();a.pause();a.seek(23200);a.markSegment();
    for(int index:{0,3,7}) {
        a.setRate(index);
        int wraps=0;Id last=23000;
        waitFor([&]{pump();REQUIRE(a.sounding()&&a.segment.contains(a.q.pos));
            if(a.q.pos<last) ++wraps;
            last=a.q.pos;return wraps>=2;});
    }
    a.advance();REQUIRE(a.q.current()==2&&a.rateIndex==7&&!a.segment.active());
    waitFor([&]{pump();return a.state==App::Stopped;},3500);
    REQUIRE(a.q.pos==0);
    pass("T58 muted WASAPI at eight rates, live switch, A-B at 0.5x/1.25x/3x, rate across next track and natural end");
}
void loopTests() {
    App a;a.init();a.W=1280;a.H=720;a.worker.start(nullptr);
    REQUIRE(a.store.open(root+L"loop.db",a.lib));
    auto pump=[&]{a.worker.process();a.tick();};
    auto control=[&](const Str& label) {
        for(const auto& h:a.hits) if(h.label==label) return h.box;
        throw std::runtime_error("Missing loop control");
    };
    auto click=[&](const Str& label) {
        Box b=control(label);
        float x=b.x+b.w/2,y=b.y+b.h/2;
        a.mouse(WM_LBUTTONDOWN,x,y);a.mouse(WM_LBUTTONUP,x,y);
        a.mouseX=a.mouseY=-1;a.hoverSince=0;
    };
    auto key=[&]{a.key('L',false,false);};
    auto wraps=[&](int count) {
        unsigned request=PlayerTest::request(a.player);
        Id last=a.q.pos;
        waitFor([&] {
            pump();
            REQUIRE(a.sounding()&&a.segment.contains(a.q.pos)&&a.player.gain==0);
            REQUIRE(request==PlayerTest::request(a.player));
            if(a.q.pos<last) --count;
            last=a.q.pos;
            return count<=0;
        });
    };
    a.prefs.muted=true;
    key();REQUIRE(a.segment.a<0&&!a.sounding());a.notice.clear();a.noticeEnd=0;
    auto t=inspect(root+L"a.mp3");t.id=1;t.title=L"별이 머무는 시간";t.artist=L"하늘";t.album=L"밤";
    a.lib.songs[1]=t;a.covers[1]={};
    auto u=inspect(root+L"b.mp3");u.id=2;a.lib.songs[2]=u;a.covers[2]={};
    a.q.start({{1,1},{2,2}},0);a.q.repeat=2;
    a.state=App::Paused;a.q.pos=12000;a.go(Page::Now);
    a.modal=true;key();a.modal=false;a.key('L',true,false);a.key('L',false,true);
    REQUIRE(a.segment.a<0&&!a.sounding());
    capture(a,root+L"loop-ready.png",1);
    click(L"구간 반복 시작 (L)");
    REQUIRE(a.segment.a==12000&&!a.segment.active()&&a.sounding());
    waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>=12200;});
    capture(a,root+L"loop-mark.png",1);
    key();
    REQUIRE(a.segment.active()&&a.segment.b>=12200&&a.q.pos==12000);
    wraps(3);
    REQUIRE(a.q.current()==1&&a.q.repeat==2&&a.notice.empty());
    Id end=a.segment.b;
    a.pause();a.seek(12100);REQUIRE(a.segment.active()&&a.state==App::Paused);
    a.toggle();wraps(2);
    key();REQUIRE(a.segment.a<0&&a.sounding());
    waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>end+100;});
    a.pause();
    pass("T33 A-B button and L, 3 live wraps, pause, resume inside, exit at cursor, repeat-one preserved");

    a.seek(0);key();a.pause();a.seek(0);key();
    REQUIRE(a.segment.a==0&&!a.segment.active()&&!a.notice.empty());
    a.key(VK_ESCAPE,false,false);REQUIRE(a.segment.a<0&&a.v.page==Page::Now);
    a.notice.clear();a.noticeEnd=0;
    key();a.pause();a.seek(40);key();
    REQUIRE(a.segment.a==0&&a.segment.b==40);
    wraps(4);
    a.seek(10000);REQUIRE(a.segment.a<0&&a.sounding());
    a.stop();REQUIRE(a.q.pos==0);
    pass("T34 40 ms loops from zero, equal points rejected, escape, outside seek and stop");

    a.seek(54250);key();a.pause();a.seek(72750);
    capture(a,root+L"loop-measure.png",1);
    click(L"끝점 B 지정 (L)");REQUIRE(a.segment.active()&&a.q.pos==54250&&a.sounding());
    waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>54300;});
    capture(a,root+L"loop-active.png",1);
    a.prefs.playback.showJumps=true;
    a.prefs.dark=false;a.theme();
    capture(a,root+L"loop-min.png",1,780,405);
    auto ab=control(L"구간 반복 해제 (L)"),rail=control(L"재생 위치");
    REQUIRE(rail.w>90&&ab.x+ab.w<=rail.x);
    click(L"구간 반복 해제 (L)");REQUIRE(!a.segment.active()&&a.sounding());
    a.pause();a.seek(1000);key();a.pause();a.seek(2000);key();
    a.advance();REQUIRE(a.q.current()==2&&a.segment.a<0);
    a.stop();key();a.pause();a.seek(130);key();
    wraps(2);
    a.stop();REQUIRE(a.segment.a<0&&a.q.pos==0&&a.q.repeat==2);
    pass("T35 A-B timeline, compact jump controls, button release, next track, VBR and stop");

    key();
    waitFor([&]{return a.player.position.load()>=40;}); // No UI tick since marking A.
    REQUIRE(a.state==App::Preparing&&a.q.pos==0);
    key();REQUIRE(a.segment.a==0&&a.segment.b>=40);
    a.theme(parseTheme(readThemeFile(sample(highEndName))));
    wraps(3);
    capture(a,root+L"loop-themed-150.png",1.5f);
    a.pause();a.key(VK_ESCAPE,false,false);
    REQUIRE(a.segment.a<0&&a.state==App::Paused&&a.q.current()==2);
    pass("T36 mark B before first UI tick, 150% theme and Escape while paused");

    // Pretend that the 5s VBR fixture reports a longer duration. Resume after
    // the real end but inside the nominal A-B interval, then observe two wraps.
    a.lib.songs.at(2).ms=5800;
    a.segment={4770,5600};a.q.pos=5150;a.toggle();
    waitFor([&]{pump();return a.state==App::Playing;});
    REQUIRE(a.q.pos>=4770&&a.q.pos<5100);
    wraps(2);a.stop();
    pass("T66 A-B resume inside the metadata-only tail recovers at A and wraps");
}
void uiTests() {
    App a; a.init(); a.W=1280; a.H=720;
    a.worker.start(nullptr);
    REQUIRE(a.store.open(root+L"ui.db",a.lib));
    a.prefs.muted=true;a.prefs.volume=35;
    auto devicesFound=devices(); REQUIRE(!devicesFound.empty()); a.prefs.device=devicesFound[0].id;
    auto pump=[&]{a.worker.process();a.tick();};
    a.import({root+L"a.mp3",root+L"b.mp3",root+L"c.mp3",root+L"a.mp3",root+L"bad.mp3"});
    waitFor([&]{pump();return !a.inFlight;});
    REQUIRE(a.lib.songs.size()==3&&a.notice.find(L"중복 1")!=Str::npos&&a.notice.find(L"읽기 실패 1")!=Str::npos);
    REQUIRE(!a.q.current()&&a.state==App::Stopped);
    pass("T01 shared import 3 new / 1 duplicate / 1 failed, no autoplay");
    a.startRow(1); auto old=PlayerTest::request(a.player); a.startRow(2);
    waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>180;});
    PlayerTest::inject(a.player,old); pump();
    REQUIRE(a.q.current()==2&&a.state==App::Playing);
    a.startRow(1);waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>170;});
    REQUIRE(a.q.current()==1);
    pass("T04 fast A/B switching on WASAPI, newest request wins");
    a.go(Page::Settings);a.go(Page::Themes);
    for(auto name:{contemporaryName,highEndName,modernName}) {
        a.previewThemeFile(sample(name));
        waitFor([&]{pump();return !a.themeBusy;});
        auto pos=a.q.pos;
        a.applySelection();
        waitFor([&]{pump();return a.q.pos>pos;});
        REQUIRE(a.state==App::Playing&&a.q.current()==1&&a.q.rows.size()==3&&a.skin->name==name);
    }
    a.chooseTheme(0);a.applySelection();a.go(Page::Music);
    pass("T20 theme selection preserves WASAPI playback, queue and position");
    auto start=a.q.pos;
    a.import({root+L"cover.mp3"});
    waitFor([&]{pump();return !a.inFlight&&a.q.pos>start;});
    REQUIRE(a.q.current()==1&&a.q.rows.size()==3&&a.lib.songs.size()==4&&a.state==App::Playing);
    pass("T02 same-title import during playback preserves queue and playback");
    a.pause();a.seek(19000);
    auto words=parseLyrics(root+L"song.lrc",0);
    REQUIRE(words.current(a.q.pos)==10000);
    a.seek(20000);pump();
    REQUIRE(words.current(a.q.pos)==20000&&a.state==App::Paused);
    a.seek(90000);Sleep(180);pump();
    REQUIRE(a.q.pos==90000&&a.state==App::Paused);
    a.prefs.muted=false;a.setGain();REQUIRE(a.player.gain==35);
    a.prefs.muted=true;a.setGain();a.toggle();
    waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>90100;});REQUIRE(a.q.pos<90500);
    a.stop();REQUIRE(a.q.pos==0&&a.state==App::Stopped);
    pass("T05 muted WASAPI position after 90s seek, pause, 35% retained, stop");
    a.seek(40000);a.toggle();waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>40100;});
    auto custom=a.prefs.playback;custom.left=7;custom.right=23;
    REQUIRE(a.setPlayback(custom)&&a.state==App::Playing&&a.q.current()==1);
    a.key(VK_RIGHT,false,false);a.key(VK_LEFT,false,false);
    auto target=a.q.pos;
    REQUIRE(target>=56100&&target<57000);
    waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>target+100;});
    REQUIRE(a.q.current()==1&&a.q.pos<target+600&&a.player.gain==0);
    a.stop();REQUIRE(a.setPlayback({}));
    pass("T28 changing seek intervals while playing, rapid opposite-key seeks on muted WASAPI");
    a.prefs.device=L"{invalid-device-for-test}";a.seek(6000);a.toggle();
    waitFor([&]{pump();return a.deviceLost;});
    REQUIRE(a.state==App::Paused&&a.q.pos==6000);
    a.prefs.device=devicesFound[0].id;a.deviceLost=false;
    pass("T06 invalid endpoint keeps paused position, no default fallback");
    a.startRow(3);a.q.repeat=0;
    waitFor([&]{pump();return a.q.current()==4&&a.state==App::Playing;});
    a.pause();a.v.page=Page::Queue;a.rebuild(true);
    a.select(a.q.rows[3].id);a.eraseRows();
    REQUIRE(a.state==App::Stopped&&!a.q.current());
    a.q.start({{1,1},{2,2},{3,3}},0);a.q.repeat=1;
    a.state=App::Paused; a.rebuild(true); a.select(a.q.rows[0].id); a.eraseRows();
    REQUIRE(a.state==App::Paused&&a.q.current()==2);
    a.q.start({{1,1},{2,2},{3,3}},0);
    for(auto& [_,t]:a.lib.songs) t.path+=L".gone.mp3";
    a.changed(true,true);
    waitFor([&]{pump();return a.state==App::Stopped;});
    REQUIRE(a.notice.find(L"3곡")!=Str::npos);
    pass("T08 natural end and repeat-all stops after all three missing");
    for(auto& [_,t]:a.lib.songs) t.path.resize(t.path.size()-9);
    a.missing.clear();a.notice.clear();a.noticeEnd=0;
    a.v={};a.rebuild(true);a.favorite(1);a.go(Page::Favorites);
    a.v.query=L"hori";a.rebuild(true);a.select(1);
    REQUIRE(a.visible.size()==1);a.albumPage(L"Still");
    REQUIRE(a.visible.size()==3&&a.visible.front().song==2&&a.v.query.empty());
    a.back(); REQUIRE(a.v.page==Page::Favorites&&a.v.query==L"hori"&&a.v.selected.contains(1));
    a.go(Page::Music);a.q.start(a.visible,0);a.state=App::Paused;a.q.pos=20000;
    a.lib.songs[1].title=L"녹색 수평선 너머로 아주 오래 이어지는 저녁의 노래";
    a.lib.songs[1].artist=L"여울";a.lib.songs[1].album=L"바다의 안쪽";
    a.lib.songs[2].title=L"열두 시의 별";a.lib.songs[2].artist=L"모래";a.lib.songs[2].album=L"한낮의 편지";
    a.lib.songs[3].title=L"조용한 항구";a.lib.songs[3].artist=L"여울";a.lib.songs[3].album=L"바다의 안쪽";
    for(int i=0;i<15;++i) {auto id=a.lib.newId();auto t=a.lib.songs.at(3);t.id=id;t.album=L"기억";a.lib.songs[id]=t;}
    a.rebuild(true); a.v.scroll=267;a.select(a.visible[6].id);
    a.albumPage(L"기억");a.back();
    REQUIRE(a.v.scroll==267&&a.v.selected.contains(a.visible[6].id));
    pass("T03 favorite search, album order and filter, row and scroll restore");
    a.v.scroll=0;a.select(1);
    a.covers[4]=cover(a.lib.songs.at(4),120);
    capture(a,root+L"library.png",1);
    capture(a,root+L"compact.png",1.5f);
    a.theme(parseTheme(readThemeFile(sample(highEndName))));
    capture(a,root+L"library-themed.png",1);
    a.theme();
    a.v.page=Page::Now;a.rebuild(true);a.lib.songs.at(1).lyrics=root+L"song.lrc";
    a.words=parseLyrics(root+L"song.lrc",0);
    a.words.lines[1].text=L"빛을 따라 바다가 열린다. 바람이 머문 자리마다 작은 물결이 번진다.";
    capture(a,root+L"lyrics.png",1);
    a.prefs.dark=false;a.theme();capture(a,root+L"compact-lyrics.png",1.5f);
    a.v.page=Page::Settings;a.rebuild(true);capture(a,root+L"settings.png",1.5f);
    a.v.page=Page::Lists;a.rebuild(true);
    auto box=a.editBox;
    a.modal=true;a.layout();REQUIRE(a.editBox.y==box.y&&a.editBox.x==box.x);
    a.modal=false;a.layout();REQUIRE(a.editBox.y==box.y&&a.editBox.x==box.x);
    pass("T10 Direct2D layout at 1280x720, 100% / 150%, themes, stable search box");
}
Bytes testBytes(const std::filesystem::path& file) {
    std::ifstream input(file,std::ios::binary);
    REQUIRE(input);
    return Bytes(std::istreambuf_iterator<char>(input),{});
}
void typographyTests() {
    const auto file=sample(modernName),db=root+L"type.db";
    auto parse=[](const std::string& props) {
        return parseTheme(themeBytes(R"({"version":1,"base":"dark","name":"Spacing",)"+props+"}"));
    };
    auto legacy=parse(R"("typography":{},"lyricsButtonStyle":"default")");
    REQUIRE(!legacy->primaryLyricsButton&&!legacy->typography.nowTitle.maxSize&&!legacy->typography.nowTitle.letterSpacing);
    auto partial=parse(R"("typography":{"nowAlbum":{"letterSpacing":1.25}})");
    REQUIRE(partial->typography.nowAlbumSpacing==1.25f&&!partial->typography.playerTitleSpacing&&!partial->primaryLyricsButton);
    for(auto bad:{R"("typography":null)",R"("typography":{"title":{}})",R"("typography":{"nowAlbum":1})",
        R"("typography":{"nowTitle":{"maxSize":17}})",R"("typography":{"nowTitle":{"maxSize":65}})",
        R"("typography":{"nowTitle":{"maxSize":22.5}})",R"("typography":{"nowTitle":{"weight":0}})",
        R"("typography":{"nowTitle":{"weight":1000}})",R"("typography":{"nowTitle":{"fontFamily":"bad/path"}})",
        R"("typography":{"nowTitle":{"letterSpacing":32.1}})",R"("typography":{"nowAlbum":{"letterSpacing":-1}})",
        R"("typography":{"playerTitle":{"letterSpacing":"4"}})",R"("typography":{"nowAlbum":{"maxSize":22}})",
        R"("lyricsButtonStyle":false)",R"("lyricsButtonStyle":"white")"})
        REQUIRE(rejects([&]{parse(bad);}));
    {
        Canvas canvas;canvas.init();
        canvas.skin=parse(R"("typography":{"nowTitle":{"maxSize":64,"fontFamily":"Arial","weight":550}})");
        auto& title=canvas.fitTitle(L"NOCTURNE",550,78);
        REQUIRE(title.layout->GetFontWeight()==550&&canvas.font(15,700,0)->GetFontWeight()==700);
        REQUIRE(Str(canvas.skin->textFamily())==defaultFont&&Str(canvas.skin->titleFamily())==L"Arial");
        canvas.skin=parse(R"("fontFamily":"Arial","typography":{"nowTitle":{"fontFamily":"Sori-unavailable-987","maxSize":18}})");
        REQUIRE(canvas.skin->typography.nowTitle.fontMissing&&Str(canvas.skin->titleFamily())==L"Arial");
        REQUIRE(canvas.fitTitle(L"NOCTURNE",550,78).layout->GetFontSize()==18);
    }
    pass("T49 optional typography, scoped family and numeric weight, fallback, bounds and malformed settings");
    {
        App a;a.init();a.W=1280;a.H=720;a.worker.start(nullptr);
        REQUIRE(a.store.open(db,a.lib));
        auto preview=[&] {
            a.go(Page::Themes);a.previewThemeFile(file);
            waitFor([&]{a.worker.process();return !a.themeBusy;});
            REQUIRE(a.candidate&&a.themeError.empty()&&a.candidate->primaryLyricsButton);
        };
        preview();
        capture(a,root+L"type-preview.png",1);
        REQUIRE(a.skin->builtin()&&!a.skin->typography.playerTitleSpacing);
        a.back();REQUIRE(!a.candidate&&a.skin->builtin());
        preview();a.applySelection();
        REQUIRE(a.skin->typography.nowTitle.maxSize==48&&a.skin->primaryLyricsButton);
        REQUIRE(a.store.themeData(a.skin->name)==readThemeFile(file));
    }
    App a;a.init();a.W=1280;a.H=720;
    REQUIRE(a.store.open(db,a.lib));a.restoreTheme();
    REQUIRE(a.skin->name==modernName&&a.skin->picture(Part::Cover)&&a.skin->picture(Part::Empty)&&a.skin->primaryLyricsButton);
    auto active=a.skin;
    REQUIRE(active->fontFamily==L"Noto Sans KR"&&active->typography.nowTitle.fontFamily==L"Century Gothic");
    auto& type=active->typography;
    REQUIRE(type.nowTitle.letterSpacing==23.75f&&type.playerTitleSpacing==4&&type.nowAlbumSpacing==3.6f);
    auto& track=a.lib.songs[1];track.id=1;track.ms=248000;track.title=L"NOCTURNE";
    track.album=L"Still Hours";track.artist=L"한여울";track.fav=true;
    a.covers[1]={};a.rebuild(true);a.q.start({{1,1}},0);a.state=App::Playing;a.q.pos=97000;
    auto action=[&](const Str& name) {
        for(int i=int(a.hits.size())-1;i>=0;--i) if(a.hits[i].label==name) return i;
        throw std::runtime_error("Missing typography test action");
    };
    auto metrics=[](IDWriteTextLayout* layout) {
        DWRITE_TEXT_METRICS m{};REQUIRE(SUCCEEDED(layout->GetMetrics(&m)));return m;
    };
    auto label=[&](const Str& text,int weight,float gap) {
        return a.layoutText(text,500,26,a.font(15,weight,0),gap);
    };
    auto lower=label(track.title,700,4),album=label(track.album,400,3.6f);
    auto lowerWidth=metrics(lower.Get()).width,albumWidth=metrics(album.Get()).width;
    REQUIRE(abs(lowerWidth-metrics(label(track.title,700,0).Get()).width-28)<.2f);
    REQUIRE(abs(albumWidth-metrics(label(track.album,400,0).Get()).width-36)<.2f);
    capture(a,root+L"type-library.png",1);
    auto bar=a.hits[action(track.title)].box;
    REQUIRE(bar.y>a.barY&&abs(bar.w-lowerWidth)<.2f&&a.which(bar.x+bar.w+4,bar.y+10)<0);
    a.go(Page::Now);capture(a,root+L"type-now.png",1);
    auto title=a.cachedTitle.layout;
    auto m=metrics(title.Get());
    auto original=a.layoutText(track.title,600,78,a.font(48,700,0,true,true));
    REQUIRE(title->GetFontSize()==48&&m.lineCount==1&&abs(m.width-metrics(original.Get()).width-7*23.75f)<.2f);
    auto ink=[](IDWriteTextLayout* layout) {
        DWRITE_OVERHANG_METRICS o{};REQUIRE(SUCCEEDED(layout->GetOverhangMetrics(&o)));
        return layout->GetMaxWidth()+o.left+o.right;
    };
    std::cout<<"Typography ink widths DIP (title / album / player): "<<ink(title.Get())<<" / "<<ink(album.Get())<<" / "<<ink(lower.Get())<<std::endl;
    auto link=a.hits[action(L"앨범 열기")].box;
    REQUIRE(abs(link.w-albumWidth)<.2f&&a.which(link.x+link.w-1,link.y+10)>=0);
    REQUIRE(a.backgroundAt(link.x+link.w+6,link.y+10));
    REQUIRE(!a.backgroundAt(link.x+m.width-2,297)&&a.backgroundAt(link.x+m.width+6,297));
    REQUIRE(track.title==L"NOCTURNE"&&track.album==L"Still Hours");
    pass("T50 preview cancel, apply, restart, exact seven-gap title, independent album and player click widths");
    int buttonIndex=action(L"가사 파일 연결");
    auto button=a.hits[buttonIndex].box;
    REQUIRE(button.w==160&&button.h==36&&active->border(Part::PrimaryButton).radius==3);
    a.mouseX=button.x+20;a.mouseY=button.y+12;
    capture(a,root+L"type-hover.png",1);
    a.mouseX=a.mouseY=-1;a.focus=buttonIndex;
    capture(a,root+L"type-focus.png",1);
    a.focus=-1;
    auto darkPixels=[&](Str name) {
        auto png=testBytes(root+name);
        auto img=decodeImage(png,1280);REQUIRE(img&&img->w==1280&&img->h==720);
        int dark=0;
        for(UINT y=UINT(button.y)+1;y<UINT(button.y+button.h)-1;y++)
            for(UINT x=UINT(button.x)+1;x<UINT(button.x+button.w)-1;x++)
                if(img->pixels[4*(y*img->w+x)]<128) ++dark;
        return dark;
    };
    int normal=darkPixels(L"type-now.png"),hover=darkPixels(L"type-hover.png"),focus=darkPixels(L"type-focus.png");
    REQUIRE(normal>100&&normal<1500&&hover>normal&&focus>hover);
    REQUIRE(a.c.primary==0xffffff&&a.c.onPrimary==0&&a.c.selected==0x303030&&a.c.accent==0xffffff);
    auto views=[&](const Str& name) {
        for(int i=0;i<3;i++) {
            capture(a,root+L"type-"+name+(i==0?L".png":i==1?L"-min.png":L"-150.png"),
                    i==2?1.5f:1.f,i==1?780:1280,i==1?405:720);
            auto layout=a.cachedTitle.layout.Get();
            auto bounds=metrics(layout);
            REQUIRE(bounds.height<=78&&bounds.width<=layout->GetMaxWidth()+.1f);
            REQUIRE(a.cachedTitle.source==track.title&&a.cachedTitle.length>0);
            REQUIRE(a.nowContent.size()>=4&&a.nowContent[2].y+a.nowContent[2].h<=a.nowContent[3].y+.1f);
            if(track.lyrics.empty()) REQUIRE(a.hits[action(L"가사 파일 연결")].box.y+36<=a.barY);
            else REQUIRE(action(L"가사 파일 변경")>=0&&action(L"연결 해제")>=0);
        }
    };
    views(L"english");
    auto narrow=a.fitTitle(track.title,320,78).layout;
    REQUIRE(narrow->GetFontSize()==48&&metrics(narrow.Get()).width<=320&&metrics(narrow.Get()).lineCount==1);
    REQUIRE(metrics(narrow.Get()).width>metrics(original.Get()).width);
    auto single=label(L"별",700,32),plain=label(L"별",700,0);
    REQUIRE(metrics(single.Get()).width==metrics(plain.Get()).width);
    auto trimmed=a.layoutText(track.album,42,26,a.font(15,400,0),32);
    auto compact=a.layoutText(track.album,42,26,a.font(15,400,0));
    REQUIRE(metrics(trimmed.Get()).width==metrics(compact.Get()).width);
    track.title=L"한밤의 별";views(L"korean");
    auto shortTitle=a.fitTitle(track.title,550,78).layout;
    auto natural=a.layoutText(track.title,550,78,a.font(48,700,0,true,true));
    float delta=metrics(shortTitle.Get()).width-metrics(natural.Get()).width;
    REQUIRE(delta>0&&delta<=4*48*.15f+.1f);
    track.title=L"한밤의 긴 노래 · NOCTURNE — Still Hours 2026 (Live) — 아주 긴 제목과 끝없는 풍경을 걸으며";
    views(L"mixed");
    track.lyrics=root+L"song.lrc";a.words=parseLyrics(track.lyrics,0);a.q.pos=20000;
    views(L"lyrics-mixed");REQUIRE(a.cachedTitle.length<track.title.size());
    track.title=L"별밤";views(L"lyrics-korean");
    track.title=L"NOCTURNE";views(L"lyrics-english");
    track.lyrics.clear();a.words={};
    a.theme(legacy);capture(a,root+L"type-reset.png",1);
    REQUIRE(a.cachedTitle.layout->GetFontSize()==32&&!a.skin->primaryLyricsButton);
    a.theme(active);capture(a,root+L"type-restored.png",1);
    REQUIRE(a.cachedTitle.layout->GetFontSize()==48&&a.skin->primaryLyricsButton);
    pass("T51 contrast and focus, English, Hangul, mixed long titles, lyrics states, minimum, 150 percent and reset");
}
void iconTests(HWND window) {
    for(int slot:{GCLP_HICON,GCLP_HICONSM}) {
        ICONINFO info{};BITMAP bitmap{};
        REQUIRE(GetIconInfo(reinterpret_cast<HICON>(GetClassLongPtrW(window,slot)),&info));
        GetObjectW(info.hbmColor,sizeof(bitmap),&bitmap);
        DeleteObject(info.hbmColor);DeleteObject(info.hbmMask);
        int side=GetSystemMetrics(slot==GCLP_HICON?SM_CXICON:SM_CXSMICON);
        REQUIRE(bitmap.bmWidth==side&&bitmap.bmHeight==side);
    }
    wchar_t path[MAX_PATH]{};
    auto length=GetModuleFileNameW(nullptr,path,MAX_PATH);
    REQUIRE(length&&length<MAX_PATH);
    auto exe=std::filesystem::path(path).parent_path()/L"Sori.exe";
    auto module=LoadLibraryExW(exe.c_str(),nullptr,LOAD_LIBRARY_AS_DATAFILE|LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    REQUIRE(module);
    auto resource=[&](WORD id,LPCWSTR type,size_t size) {
        auto res=FindResourceW(module,MAKEINTRESOURCEW(id),type);
        REQUIRE(res&&SizeofResource(module,res)==size);
        auto data=static_cast<const BYTE*>(LockResource(LoadResource(module,res)));
        REQUIRE(data);return data;
    };
    // ICO entries end in a file offset. A group icon directory uses a resource ID instead.
    auto ico=testBytes(L"src/MediaPlayer.ico");
    REQUIRE(ico.size()>=6);
    size_t count=ico[4]+256u*ico[5];
    REQUIRE(count==10&&ico.size()>=6+16*count);
    // Check the entire set, including unreferenced images and other languages.
    auto countImages=[&](LPCWSTR type) {
        size_t total=0;
        auto visit=[](HMODULE mod,LPCWSTR kind,LPWSTR name,LONG_PTR data)->BOOL {
            auto language=[](HMODULE,LPCWSTR,LPCWSTR,WORD,LONG_PTR value)->BOOL {
                ++*reinterpret_cast<size_t*>(value);
                return TRUE;
            };
            return EnumResourceLanguagesW(mod,kind,name,language,data);
        };
        REQUIRE(EnumResourceNamesW(module,type,visit,reinterpret_cast<LONG_PTR>(&total)));
        return total;
    };
    REQUIRE(countImages(RT_GROUP_ICON)==1);
    REQUIRE(countImages(RT_ICON)==count);
    auto group=resource(IDI_SORI,RT_GROUP_ICON,6+14*count);
    REQUIRE(!memcmp(group,ico.data(),6));
    for(size_t i=0;i<count;i++) {
        auto entry=ico.data()+6+16*i;
        auto item=group+6+14*i;
        REQUIRE(!memcmp(entry,item,12));
        DWORD bytes,offset;WORD id;
        memcpy(&bytes,entry+8,4);memcpy(&offset,entry+12,4);memcpy(&id,item+12,2);
        REQUIRE(size_t(offset)+bytes<=ico.size());
        REQUIRE(!memcmp(resource(id,RT_ICON,bytes),ico.data()+offset,bytes));
    }
    FreeLibrary(module);
    pass("T47 window icons, one Sori.exe icon group, all 10 frames equal the supplied ICO and no extra icons");
    auto verifyWindowIcons=[&](UINT dpi) {
        for(int slot:{ICON_BIG,ICON_SMALL}) {
            auto handle=HICON(SendMessageW(window,WM_GETICON,slot,dpi));
            ICONINFO info{};BITMAP bitmap{};
            REQUIRE(handle&&GetIconInfo(handle,&info));
            GetObjectW(info.hbmColor,sizeof(bitmap),&bitmap);
            DeleteObject(info.hbmColor);DeleteObject(info.hbmMask);
            int side=GetSystemMetricsForDpi(slot==ICON_BIG?SM_CXICON:SM_CXSMICON,dpi);
            REQUIRE(bitmap.bmWidth==side&&bitmap.bmHeight==side);
        }
    };
    auto actual=GetDpiForWindow(window);
    verifyWindowIcons(actual);
    for(auto dpi:{96u,144u,192u,actual}) {
        setWindowIcons(window,dpi);verifyWindowIcons(dpi);
    }
    ComPtr<IPropertyStore> props;
    REQUIRE(SUCCEEDED(SHGetPropertyStoreForWindow(window,IID_PPV_ARGS(&props))));
    auto property=[&](REFPROPERTYKEY key) {
        PROPVARIANT v{};
        REQUIRE(SUCCEEDED(props->GetValue(key,&v))&&v.vt==VT_LPWSTR);
        Str text=v.pwszVal;PropVariantClear(&v);return text;
    };
    REQUIRE(property(PKEY_AppUserModel_ID)==appUserModelId);
    REQUIRE(property(PKEY_AppUserModel_RelaunchCommand)==L"\""+Str(path)+L"\"");
    REQUIRE(property(PKEY_AppUserModel_RelaunchIconResource)==Str(path)+L",-"+to_wstring(IDI_SORI));
    wchar_t name[80]{};
    REQUIRE(SUCCEEDED(SHLoadIndirectString(property(PKEY_AppUserModel_RelaunchDisplayNameResource).c_str(),name,80,nullptr)));
    REQUIRE(Str(name)==L"Sori");
    HICON bigIcon=nullptr,miniIcon=nullptr;
    REQUIRE(ExtractIconExW(exe.c_str(),-IDI_SORI,&bigIcon,&miniIcon,1)>0&&bigIcon&&miniIcon);
    DestroyIcon(bigIcon);DestroyIcon(miniIcon);
    pass("T52 WM_GETICON at 100/150/200 percent, taskbar identity, relaunch name, command and resource ID");
}
void iconRenderTests() {
    auto check=[](const wchar_t* png,UINT x,UINT y,UINT radius) {
        auto data=testBytes(root+png);
        auto img=decodeImage(data,1920);
        REQUIRE(img&&x>=radius&&x<img->w&&y<img->h);
        auto pixel=[&](UINT column) {return img->pixels.data()+4*(y*img->w+column);};
        auto rim=pixel(x-radius+1),paper=pixel(x-radius/2),play=pixel(x);
        for(int i=0;i<3;i++) REQUIRE(rim[i]<32&&paper[i]>220&&play[i]<32);
    };
    check(L"library.png",49,32,15);
    check(L"library.png",483,244,10);
    check(L"loop-ready.png",271,186,26);
    check(L"font-preview.png",514,206,11);
    check(L"font-preview.png",64,673,17);
    check(L"afterglow-empty.png",49,32,15);
    check(L"afterglow-empty.png",640,354,16);
    pass("T48 SVG outline, white interior and play mark at five UI sites and both legacy theme sites");
}
void windowTests() {
    struct DpiScope {
        DPI_AWARENESS_CONTEXT old=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        ~DpiScope(){if(old) SetThreadDpiAwarenessContext(old);}
    } dpiScope;
    REQUIRE(dpiScope.old);
    const auto db=root+L"window.db";
    {
        Store s;Library lib;
        REQUIRE(s.open(db,lib)&&!lib.prefs.windowPosition);
        lib.prefs.windowPosition=WindowFrame{-1470,0};
        lib.prefs.volume=38;
        REQUIRE(!lib.prefs.resume&&s.save(lib,Store::Settings));
    }
    {
        Store s;Library lib;REQUIRE(s.open(db,lib));
        auto p=lib.prefs.windowPosition;
        REQUIRE(p&&p->x==-1470&&p->y==0&&lib.prefs.volume==38&&!lib.prefs.resume);
    }
    sqlite3* raw=nullptr;REQUIRE(sqlite3_open16(db.c_str(),&raw)==SQLITE_OK);
    int rc=sqlite3_exec(raw,"UPDATE window_position SET x=4294967296,y=-1",nullptr,nullptr,nullptr);
    REQUIRE(sqlite3_close(raw)==SQLITE_OK&&rc==SQLITE_OK);
    {
        Store s;Library lib;REQUIRE(s.open(db,lib));
        REQUIRE(!lib.prefs.windowPosition&&lib.prefs.volume==38);
    }
    pass("T40 signed coordinates including zero, resume off and corrupt position fallback");

    RECT work{-1920,-100,0,900};
    Displays single{{work,work,96,true}};
    auto regular=fitWindow(single,WindowFrame{-1590,7});
    REQUIRE(regular.left==-1590&&regular.top==7&&regular.right==-310&&regular.bottom==727);
    auto narrow=fitWindow(single,WindowFrame{-900,400});
    REQUIRE(narrow.left==-1280&&narrow.top==180&&narrow.right==0&&narrow.bottom==900);
    auto edge=fitWindow({{work,work,144,true}},WindowFrame{-50,880});
    REQUIRE(edge.right==0&&edge.bottom==900&&edge.left==-1920&&edge.top==-100);
    RECT wide{0,0,2560,1440},exactScreen{0,0,1280,720};
    auto scaled=fitWindow({{wide,wide,144,true}},{});
    REQUIRE(scaled.left==320&&scaled.top==180&&scaled.right==2240&&scaled.bottom==1260);
    auto full=fitWindow({{exactScreen,exactScreen,96,true}},{});
    REQUIRE(EqualRect(&full,&exactScreen));
    RECT tinyScreen{30,50,630,440};
    auto tiny=fitWindow({{tinyScreen,tinyScreen,192,true}},WindowFrame{560,290});
    REQUIRE(EqualRect(&tiny,&tinyScreen));
    auto screens=currentDisplays();
    for(auto& s:screens)
        std::cout<<"Display "<<s.area.left<<","<<s.area.top<<" .. "<<s.area.right<<","<<s.area.bottom
                 <<" at "<<s.dpi<<" DPI"<<std::endl;
    auto first=fitWindow(screens,{}),lost=fitWindow(screens,WindowFrame{-1000000,-1000000});
    REQUIRE(EqualRect(&first,&lost));
    pass("T41 negative monitor, edge clamping, DPI, small work area and disconnected screen");

    // Use the production window procedure and an isolated DB. Never show a test window.
    auto instance=GetModuleHandleW(nullptr);
    auto close=[](HWND window) {
        SendMessageW(window,WM_CLOSE,0,0);
        REQUIRE(!IsWindow(window));
        MSG msg{};PeekMessageW(&msg,nullptr,WM_QUIT,WM_QUIT,PM_REMOVE);
    };
    RECT workArea{};REQUIRE(SystemParametersInfoW(SPI_GETWORKAREA,0,&workArea,0));
    auto target=fitWindow(screens,WindowFrame{workArea.left+37,workArea.top+43});
    {
        App a;HWND h=createPlayerWindow(a,instance,db);
        REQUIRE(h&&!IsWindowVisible(h)&&a.store.writable()&&!a.prefs.resume);
        iconTests(h);
        RECT old{};REQUIRE(GetWindowRect(h,&old)&&EqualRect(&old,&first));
        REQUIRE(SetWindowPos(h,nullptr,target.left,target.top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE));
        SendMessageW(h,WM_EXITSIZEMOVE,0,0);
        Store s;Library lib;REQUIRE(s.open(db,lib));
        auto p=lib.prefs.windowPosition;
        REQUIRE(p&&p->x==target.left&&p->y==target.top);
        close(h);
    }
    for(auto mode:{WS_MINIMIZE,WS_MAXIMIZE,0L}) {
        App a;HWND h=createPlayerWindow(a,instance,db);
        RECT opened{};
        REQUIRE(h&&!IsWindowVisible(h)&&GetWindowRect(h,&opened));
        REQUIRE(opened.left==target.left&&opened.top==target.top);
        if(mode) {
            // Exercise the state guards without activating a GUI on the user's desktop.
            SetWindowLongPtrW(h,GWL_STYLE,GetWindowLongPtrW(h,GWL_STYLE)|mode);
            REQUIRE(mode==WS_MINIMIZE?IsIconic(h):IsZoomed(h));
            REQUIRE(SetWindowPos(h,nullptr,-32000,-32000,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE));
        }
        close(h);
    }
    pass("T42 hidden Sori move, save, close and reopen, minimized/maximized coordinates ignored");

    const Display left{{-1920,0,0,1080},{-1920,0,0,1032},96,false};
    const Display main{{0,0,1920,1080},{0,0,1920,1032},96,true};
    const Displays dual{left,main},one{main};
    REQUIRE(layoutKey(dual)==layoutKey({main,left})&&layoutKey(dual)!=layoutKey(one));
    auto legacy=fitWindow(dual,WindowFrame{-400,76});
    REQUIRE(legacy.left==-400&&legacy.right==880&&legacy.top==76&&legacy.bottom==796);
    RECT span{-417,57,874,843};
    auto frame=windowFrame(span,layoutKey(dual));
    auto exact=fitWindow(dual,frame);
    REQUIRE(EqualRect(&exact,&span));
    auto clipped=fitWindow(one,frame);
    REQUIRE(clipped.left==0&&clipped.top==57&&clipped.right==1291&&clipped.bottom==843);
    auto unplug=fitWindow(one,WindowFrame{-1760,54,1250,740});
    REQUIRE(unplug.left==335&&unplug.top==146&&unplug.right==1585&&unplug.bottom==886);
    auto huge=fitWindow(one,WindowFrame{-900,10,2300,980});
    REQUIRE(huge.left==0&&huge.right==1920&&huge.top==10&&huge.bottom==990);
    const Display upper{{0,-1080,1920,0},{0,-1080,1920,-48},96,false};
    auto stacked=fitWindow({upper,main},WindowFrame{140,-270,1160,710});
    REQUIRE(stacked.top==-270&&stacked.bottom==440);
    auto gap=fitWindow({upper,left},WindowFrame{200,40,900,620});
    REQUIRE(gap.top<0&&gap.bottom<=0);
    pass("T43 exact horizontal and vertical spans, legacy origin, gaps, unplug and minimum resizing");

    const Str layoutDb=root+L"display-layouts.db";
    {
        App a;HWND h=createPlayerWindow(a,instance,layoutDb);REQUIRE(h);
        a.prefs.windowPosition=frame;
        restoreDisplays(a,one);
        auto p=a.prefs.windowPosition;
        REQUIRE(p&&p->layout==layoutKey(one)&&p->x==0&&p->width==1291);
        a.prefs.windowPosition=WindowFrame{120,82,1160,710,layoutKey(one)};
        restoreDisplays(a,dual);
        p=a.prefs.windowPosition;
        REQUIRE(p&&p->layout==layoutKey(dual)&&p->x==-417&&p->width==1291);
        close(h);
    }
    {
        Store s;Library lib;REQUIRE(s.open(layoutDb,lib));
        auto alone=selectWindowFrame(s,lib.prefs,one);
        REQUIRE(alone.left==120&&alone.top==82&&alone.right==1280&&alone.bottom==792);
        auto together=selectWindowFrame(s,lib.prefs,dual);
        REQUIRE(EqualRect(&together,&span));
    }
    pass("T44 separate single/dual geometry across disconnect, reconnect and DB reopen");

    auto mainScreen=std::find_if(screens.begin(),screens.end(),[](const auto& s){return s.primary;});
    REQUIRE(mainScreen!=screens.end());
    const Str resetDb=root+L"reset-size.db";
    auto saved=fitWindow(screens,WindowFrame{workArea.left+32,workArea.top+28,1140,752});
    auto reset=fitWindow(screens,WindowFrame{saved.left,saved.top});
    {
        App a;HWND h=createPlayerWindow(a,instance,resetDb);
        RECT fresh{};REQUIRE(h&&GetWindowRect(h,&fresh)&&EqualRect(&fresh,&first));
        REQUIRE(SetWindowPos(h,nullptr,saved.left,saved.top,saved.right-saved.left,saved.bottom-saved.top,
                             SWP_NOZORDER|SWP_NOACTIVATE));
        close(h);
    }
    {
        App a;HWND h=createPlayerWindow(a,instance,resetDb);
        RECT before{},client{};
        REQUIRE(h&&!IsWindowVisible(h)&&GetWindowRect(h,&before)&&EqualRect(&before,&saved));
        a.go(Page::Settings);
        REQUIRE(GetClientRect(h,&client));
        capture(a,root+L"size-before.png",a.scale,client.right,client.bottom);
        auto it=std::find_if(a.hits.begin(),a.hits.end(),[](const Hit& hit){return hit.label==L"기본 해상도로 재조정";});
        REQUIRE(it!=a.hits.end());
        auto b=it->box;
        a.mouse(WM_LBUTTONDOWN,b.x+12,b.y+12);a.mouse(WM_LBUTTONUP,b.x+12,b.y+12);
        RECT after{};
        REQUIRE(GetWindowRect(h,&after)&&EqualRect(&after,&reset)&&a.v.page==Page::Settings&&a.notice.empty());
        Store s;Library lib;REQUIRE(s.open(resetDb,lib));
        auto savedReset=lib.prefs.windowPosition;
        REQUIRE(savedReset&&savedReset->width==after.right-after.left&&savedReset->height==after.bottom-after.top);
        REQUIRE(savedReset->x==after.left&&savedReset->y==after.top&&!lib.prefs.resume);
        a.mouseX=a.mouseY=-1;
        REQUIRE(GetClientRect(h,&client));
        capture(a,root+L"size-after.png",a.scale,client.right,client.bottom);
        a.focus=-1;
        for(size_t i=0;i<a.hits.size();++i) if(a.hits[i].label==L"기본 해상도로 재조정") a.focus=int(i);
        REQUIRE(a.focus>=0&&a.hits[a.focus].label==L"기본 해상도로 재조정");
        a.key(VK_RETURN,false,false);
        REQUIRE(GetWindowRect(h,&after)&&EqualRect(&after,&reset)&&!IsWindowVisible(h));
        close(h);
    }
    {
        App a;HWND h=createPlayerWindow(a,instance,resetDb);RECT again{};
        REQUIRE(h&&GetWindowRect(h,&again)&&EqualRect(&again,&reset));
        close(h);
    }
    pass("T53 first size, saved size, settings reset by mouse and keyboard, immediate persistence and restart");
    auto neighbor=std::find_if(screens.begin(),screens.end(),[&](const auto& s){
        return s.area.right==mainScreen->area.left&&s.dpi==mainScreen->dpi&&
               min(s.work.bottom,mainScreen->work.bottom)-max(s.work.top,mainScreen->work.top)>800;
    });
    if(neighbor!=screens.end()&&mainScreen->dpi==96) {
        const Str actual=root+L"display-actual.db";
        LONG top=max(neighbor->work.top,mainScreen->work.top)+32;
        RECT wanted{mainScreen->area.left-417,top,mainScreen->area.left+874,top+746};
        {
            App a;HWND h=createPlayerWindow(a,instance,actual);REQUIRE(h&&!IsWindowVisible(h));
            SendMessageW(h,WM_ENTERSIZEMOVE,0,0);
            REQUIRE(SetWindowPos(h,nullptr,wanted.left,top,1291,746,SWP_NOZORDER|SWP_NOACTIVATE));
            SendMessageW(h,WM_EXITSIZEMOVE,0,0);
            close(h);
        }
        {
            App a;HWND h=createPlayerWindow(a,instance,actual);RECT live{};
            REQUIRE(h&&GetWindowRect(h,&live)&&EqualRect(&live,&wanted));
            SendMessageW(h,WM_DISPLAYCHANGE,32,0);
            REQUIRE(a.displayChangeDue!=0);
            a.displayChangeDue=1;SendMessageW(h,WM_TIMER,1,0);
            REQUIRE(!a.displayChangeDue&&GetWindowRect(h,&live)&&EqualRect(&live,&wanted));
            restoreDisplays(a,{*mainScreen});
            REQUIRE(GetWindowRect(h,&live)&&live.left==mainScreen->work.left&&live.right-live.left==1291);
            restoreDisplays(a,screens);
            REQUIRE(GetWindowRect(h,&live)&&EqualRect(&live,&wanted));
            a.resetWindowSize();
            auto size=defaultWindowSize(*neighbor);
            REQUIRE(GetWindowRect(h,&live)&&live.left==wanted.left&&live.top==wanted.top);
            REQUIRE(live.right-live.left==size.cx&&live.bottom-live.top==size.cy);
            close(h);
        }
        pass("T45 two connected monitors, hidden real app moved across seam, exact restart and simulated hotplug");

        if(neighbor->work.right-neighbor->work.left>=1250&&mainScreen->work.right-mainScreen->work.left>=1250) {
            const Str secondaryDb=root+L"display-secondary.db";
            RECT previous{neighbor->work.left+40,top,neighbor->work.left+1240,top+702};
            {
                App a;HWND h=createPlayerWindow(a,instance,secondaryDb);REQUIRE(h&&!IsWindowVisible(h));
                REQUIRE(SetWindowPos(h,nullptr,previous.left,top,1200,702,SWP_NOZORDER|SWP_NOACTIVATE));
                SendMessageW(h,WM_EXITSIZEMOVE,0,0);
                restoreDisplays(a,{*mainScreen});
                RECT live{};REQUIRE(GetWindowRect(h,&live));
                const auto& primaryWork=mainScreen->work;
                REQUIRE(live.left==primaryWork.left+(primaryWork.right-primaryWork.left-1200)/2);
                REQUIRE(live.top==primaryWork.top+(primaryWork.bottom-primaryWork.top-702)/2);
                REQUIRE(live.right-live.left==1200&&live.bottom-live.top==702);
                close(h); // The single-screen placement must not overwrite the two-screen entry.
            }
            {
                App a;HWND h=createPlayerWindow(a,instance,secondaryDb);RECT live{};
                REQUIRE(h&&GetWindowRect(h,&live)&&EqualRect(&live,&previous));
                close(h);
            }
            pass("T46 full secondary window, simulated disconnect centers on primary, reopen on original display");
        }
    }
}
void settingsScrollTests() {
    App a;a.init();a.W=780;a.H=405;
    REQUIRE(a.store.open(root+L"settings-scroll.db",a.lib));
    a.go(Page::Settings);
    auto render=[&](Str name) {capture(a,root+L"scroll-"+name+L".png",1,780,405);};
    auto find=[&](const Str& name) {
        for(int i=0;i<int(a.hits.size());++i) if(a.hits[i].label==name) return i;
        throw std::runtime_error("Missing settings action");
    };
    auto box=[&](const Str& name) {return a.hits[find(name)].box;};
    auto click=[&](const Str& name) {
        auto b=box(name);REQUIRE(b.h>0);
        float x=b.x+b.w/2,y=b.y+b.h/2;
        REQUIRE(a.which(x,y)==find(name));
        a.mouse(WM_LBUTTONDOWN,x,y);a.mouse(WM_LBUTTONUP,x,y);
        a.mouseX=a.mouseY=-1;
    };
    auto fixed=[&](Str first,Str last) {
        auto read=[&](Str name) {
            auto bytes=testBytes(root+L"scroll-"+name+L".png");
            return decodeImage(bytes,1280);
        };
        auto before=read(first),after=read(last);
        REQUIRE(before&&after&&before->w==780&&before->h==405&&after->w==780&&after->h==405);
        for(UINT y=0;y<405;++y) if(y<a.listY||y>=a.settingsBottom()) {
            size_t pos=y*780*4;
            REQUIRE(!memcmp(before->pixels.data()+pos,after->pixels.data()+pos,780*4));
        }
    };
    render(L"top");
    REQUIRE(a.limit>0&&a.v.scroll==0&&box(L"다시 저장").h==0);
    auto reset=box(L"기본 해상도로 재조정");
    auto scroll=box(L"스크롤");
    float x=scroll.x+scroll.w/2;
    a.mouse(WM_LBUTTONDOWN,x,scroll.y+5);
    a.mouse(WM_MOUSEMOVE,x,scroll.y+scroll.h);
    a.mouse(WM_LBUTTONUP,x,scroll.y+scroll.h);
    a.mouseX=a.mouseY=-1;
    REQUIRE(!a.drag&&a.v.scroll==a.limit);
    render(L"end");fixed(L"top",L"end");
    REQUIRE(box(L"테마 관리").h==0&&box(L"다시 저장").h==36);
    REQUIRE(a.which(reset.x+6,reset.y+8)==find(L"기본 해상도로 재조정"));
    for(auto& hit:a.hits) if(hit.settingRow>=0) {
        REQUIRE(hit.box.y>=a.listY&&hit.box.y+hit.box.h<=a.settingsBottom()+.1f);
    }
    click(L"다시 저장");REQUIRE(!a.notice.empty());a.notice.clear();
    a.key(VK_HOME,false,false);REQUIRE(a.v.scroll==0);
    a.key(VK_NEXT,false,false);REQUIRE(a.v.scroll>0);
    a.key(VK_PRIOR,false,false);REQUIRE(a.v.scroll==0);
    a.wheel(64);render(L"part");
    REQUIRE(a.v.scroll==64&&box(L"테마").y==a.listY&&box(L"테마").h<20);
    click(L"동작 설정");REQUIRE(a.v.page==Page::Playback&&a.v.scroll==0);
    render(L"playback-top");
    REQUIRE(a.limit>0&&box(L"정지").h==0);
    a.key(VK_END,false,false);render(L"playback-end");fixed(L"playback-top",L"playback-end");
    REQUIRE(a.v.scroll==a.limit&&box(L"정지").h==36&&box(L"왼쪽 방향키 늘리기").h==0);
    click(L"정지");REQUIRE(a.prefs.playback.stopOnBlank);
    a.back();render(L"back");REQUIRE(a.v.page==Page::Settings&&a.v.scroll==64);
    a.key(VK_HOME,false,false);render(L"home");
    a.focus=find(L"장치 선택")-1;
    a.key(VK_TAB,false,false);REQUIRE(a.focus==find(L"장치 선택")&&a.v.scroll>0);
    a.key(VK_TAB,false,false);render(L"tab");
    REQUIRE(a.focus==find(L"다시 저장")&&box(L"다시 저장").h==36);
    for(int step=0;step<12&&a.focus!=find(L"동작 설정");++step) a.key(VK_TAB,true,false);
    render(L"reverse");REQUIRE(a.focus==find(L"동작 설정")&&box(L"동작 설정").h==36);
    a.key(VK_END,false,false);
    capture(a,root+L"scroll-wide.png",1);
    REQUIRE(a.limit>0&&a.v.scroll==a.limit&&box(L"다시 저장").h==36);
    capture(a,root+L"scroll-150.png",1.5f);
    REQUIRE(a.limit>0);
    a.key(VK_END,false,false);capture(a,root+L"scroll-end-150.png",1.5f);
    REQUIRE(a.v.scroll==a.limit&&box(L"다시 저장").h==36);
    pass("T54 scrollable settings and playback, clipped clicks, fixed header and player pixels, drag, Tab, return and resize");
}
#include "review_checks.h"
#include "feature_checks.h"
#include "repair_checks.h"
int wmain(int argc,wchar_t** argv) {
    if(argc<2) return 2;
    root=Str(argv[1])+L"\\";
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    if(FAILED(MFStartup(MF_VERSION)))return 3;
    int result=0;
    try {
        const Str mode=argc>2?argv[2]:L"all";
        if(mode==L"checkpoint") checkpoint();
        bool core=mode==L"core";
        REQUIRE(core||mode==L"all");
        repairPcmTests();repairMediaTests();repairQueueTests();repairStoreTests();
        mediaFormatTests();effectTests();lyricTagTests();
        tempoTests();database();queueTests();fileTests();themeTests(core);shellIconUpgradeTests();
        reviewStorageTests();reviewMediaTests();reviewInputTests();
        if(!core) {
            repairPlaybackTests();featureUiTests();formatPlaybackTests();speedTests();windowTests();reviewWindowTests();
            afterglowTests();barTests();playbackTests();clickTests();loopTests();fontTests();uiTests();
            iconRenderTests();typographyTests();settingsScrollTests();
        }
    } catch(Error& e) {
        char msg[1024]{};
        WideCharToMultiByte(CP_UTF8,0,e.why.c_str(),-1,msg,1024,nullptr,nullptr);
        std::cerr<<"FAILED "<<msg<<std::endl;result=1;
    } catch(std::exception& e) {std::cerr<<"FAILED "<<e.what()<<std::endl;result=1;}
    catch(...) {std::cerr<<"FAILED unexpected exception"<<std::endl;result=1;}
    MFShutdown();CoUninitialize();
    return result;
}
