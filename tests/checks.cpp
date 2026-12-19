#include "render.h"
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
    return (std::filesystem::current_path()/L"output"/L"windows"/L"themes"/(name+L".soritheme")).wstring();
}
constexpr wchar_t contemporaryName[]=L"테마 - 컨템포러리";
void themeTests() {
    const auto darkPath=root+L"fixture-dark.soritheme",lightPath=root+L"fixture-light.soritheme";
    auto dark=readThemeFile(darkPath),light=readThemeFile(lightPath);
    auto d=parseTheme(dark),l=parseTheme(light);
    REQUIRE(d->dark&&!l->dark&&d->name==L"fixture-dark"&&l->name==L"fixture-light");
    REQUIRE(d->picture(Part::Background)&&d->picture(Part::Cover)&&l->picture(Part::Play));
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
    for(auto part:{Part::Background,Part::Header,Part::Logo,Part::Empty,Part::Player,Part::Cover,Part::Play,Part::Pause})
        REQUIRE(a.skin->picture(part));
    REQUIRE(a.skin->picture(Part::Play)->pixels!=a.skin->picture(Part::Pause)->pixels);
    afterglowContrast(*a.skin);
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
    a.go(Page::Settings);
    capture(a,root+L"contemporary-settings.png",1,1098,714);
    a.go(Page::Playback);
    capture(a,root+L"contemporary-playback.png",1);
    a.back();a.back();
    REQUIRE(a.v.page==Page::Now&&a.q.pos==97000);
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
    for(auto name:{contemporaryName,highEndName,contemporaryName}) {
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
int wmain(int argc,wchar_t** argv) {
    if(argc<2) return 2;
    root=Str(argv[1])+L"\\";
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    if(FAILED(MFStartup(MF_VERSION)))return 3;
    int result=0;
    try {
        if(argc>2) checkpoint();
        database();queueTests();fileTests();themeTests();afterglowTests();barTests();playbackTests();clickTests();uiTests();
    } catch(Error& e) {
        char msg[1024]{};
        WideCharToMultiByte(CP_UTF8,0,e.why.c_str(),-1,msg,1024,nullptr,nullptr);
        std::cerr<<"FAILED "<<msg<<std::endl;result=1;
    } catch(std::exception& e) {std::cerr<<"FAILED "<<e.what()<<std::endl;result=1;}
    catch(...) {std::cerr<<"FAILED unexpected exception"<<std::endl;result=1;}
    MFShutdown();CoUninitialize();
    return result;
}
