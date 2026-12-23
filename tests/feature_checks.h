#pragma once
#include "effects.h"
const wchar_t* const audioFixtures[]={L"tone.flac",L"mono.flac",L"high.flac",L"tone.wav",L"tone.m4a",L"tone.aac",L"tone.ogg",L"tone.opus",L"opus.ogg",L"gain.mp3"};
void mediaFormatTests() {
    Store db;Library lib;Str path=root+L"media.db";
    REQUIRE(db.open(path,lib));
    for(auto name:audioFixtures) {
        std::wcout<<L"probe "<<name<<std::endl;
        auto t=inspect(root+name);t.id=lib.newId();
        std::cout<<"duration: "<<t.ms<<std::endl;
        REQUIRE(t.ms>4600&&t.ms<5450);
        auto kind=audioType(t.path);
        if(kind!=Format::Wav&&kind!=Format::Aac) {
            REQUIRE(t.title==L"Sori");
            {
                auto w=embeddedWords(t);
                REQUIRE(w.lines.size()==1&&w.lines.front().text==L"가사"&&w.current(1200)==1200);
            }
            if(kind!=Format::M4a) {
                File f(t.path);f.validateAudio();auto info=trackGain(f);
                REQUIRE(info.db==-4.5&&info.peak==.83);
            }
        }
        lib.songs[t.id]=t;
    }
    REQUIRE(db.save(lib,Store::All)&&db.open(path,lib));
    REQUIRE(lib.songs.size()==std::size(audioFixtures));
    for(auto& [_,t]:lib.songs) REQUIRE(File(t.path).same(t));
    for(auto name:{L"float.wav",L"24bit.wav",L"other.m4a",L"fake.flac",L"fake.opus"}) {
        std::wcout<<L"reject "<<name<<std::endl;
        REQUIRE(rejects([&]{inspect(root+name);}));
    }
    for(auto name:{L"art.flac",L"art.m4a"}) {
        std::wcout<<L"cover "<<name<<std::endl;
        REQUIRE(cover(inspect(root+name),120));
    }
    pass("T69 formats, tags, lyrics, gain, covers, SQLite reopen and negative fixtures");
}

void formatPlaybackTests() {
    App a;a.init();a.W=1280;a.H=720;a.worker.start(nullptr);
    REQUIRE(a.store.open(root+L"media.db",a.lib));
    a.prefs.muted=true;
    Rows rows;
    for(auto& [id,t]:a.lib.songs) {rows.push_back({id,id});a.covers[id]={};}
    a.q.start(rows,0);
    a.setRate(3);
    auto pump=[&] {
        a.worker.process();a.tick();
        REQUIRE(a.state!=App::Failure&&a.sounding()&&a.player.gain==0&&a.rateIndex==3);
    };
    a.toggle();
    for(auto& r:rows) {
        std::cout<<"WASAPI format "<<r.song<<std::endl;
        waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>60;});
        REQUIRE(a.q.current()==r.song);
        a.setEffects(int(r.song%6),r.song%2==1);
        a.seek(1850);
        waitFor([&]{pump();return a.state==App::Playing&&a.q.pos>1910;});
        a.pause();a.seek(2250);a.markSegment();a.pause();a.seek(2480);a.markSegment();
        Id last=2250;int wraps=0;
        waitFor([&]{
            pump(); REQUIRE(a.segment.contains(a.q.pos));
            if(a.q.pos<last) ++wraps;
            last=a.q.pos;return wraps>=2;
        });
        if(r.song!=rows.back().song) a.advance();
        REQUIRE(a.q.current()==min(rows.back().song,r.song+1));
    }
    a.stop();
    pass("T70 reopened ten formats, muted WASAPI seek, 1.25x, effects, short A-B wraps and advance");
}
void effectTests() {
    Metadata m;m.wantGain=true;
    for(auto tag:{L"NaN",L"inf",L"huge",L"20.3x",L"++1",L"+-2",L"-250 dB"}) {
        m.field(L"REPLAYGAIN_TRACK_GAIN",tag);REQUIRE(!m.gain.db);
    }
    m.field(L"REPLAYGAIN_ALBUM_GAIN",L"-4");
    m.field(L"R128_TRACK_GAIN",L"3");
    REQUIRE(m.gain.db==0);
    m.field(L"REPLAYGAIN_TRACK_GAIN",L"+6.0 dB");
    m.field(L"REPLAYGAIN_TRACK_PEAK",L"0.8");
    REQUIRE(m.gain.db==6&&m.gain.peak==.8);
    auto level=[](GainInfo tag,int mode,int volume=100) {
        Effects effect(44100,1,tag);
        short x=10000,y=0;effect.process(&x,&y,1,volume,mode);return y;
    };
    REQUIRE(level(m.gain,8)==12500&&level(m.gain,0)==10000&&level(m.gain,8,0)==0);
    REQUIRE(level({-6,0},8)==5012&&level({},8)==10000&&level({10,0},8)==10000&&level({10,.25},8)==19953);
    for(int eq=0;eq<=5;++eq) for(int flag:{0,8}) {
        Effects fx(48000,2,{-6,0});vector<short> input(9600),out(9600);
        for(int i=0;i<4800;++i) input[2*i]=short(28000*sin(i*6.283185*1300/48000));
        fx.process(input.data(),out.data(),4800,100,flag|eq);
        for(int i=0;i<4800;++i) REQUIRE(out[i*2+1]==0);
        REQUIRE((out==input)==(!eq&&!flag));
        fx.process(input.data(),out.data(),4800,100,0);
        REQUIRE(std::equal(input.begin()+500,input.end(),out.begin()+500));
        fx.reset();
        fx.process(input.data(),out.data(),4800,0,flag|eq);
        REQUIRE(std::all_of(out.begin(),out.end(),[](short x){return x==0;}));
    }
    pass("T71 gain bounds, malformed tags, peak, mute, independent EQ presets, no channel bleed and bypass");
}

void featureUiTests() {
    App a;a.init();a.W=1280;a.H=720;a.worker.start(nullptr);
    const Str path=root+L"ui13.db";
    REQUIRE(a.store.open(path,a.lib));
    a.restoreTheme();
    REQUIRE(a.prefs.dark&&!a.prefs.normalize&&!a.prefs.eq&&a.prefs.baseMode==0);
    a.setMode(1); REQUIRE(!a.prefs.dark);
    a.setMode(2);
    a.prefs.muted=true;a.prefs.volume=47;
    a.setEffects(3,true);
    a.go(Page::Settings);
    a.syncSystemTheme(true);REQUIRE(a.prefs.dark);
    capture(a,root+L"mode-and-audio.png",1);
    a.v.scroll=35;
    a.syncSystemTheme(false);REQUIRE(!a.prefs.dark&&a.v.scroll==35&&a.player.effects==11&&a.player.gain==0);
    a.go(Page::Themes);a.chooseTheme(0);
    auto preview=a.candidate;a.syncSystemTheme(true);REQUIRE(a.candidate==preview);
    a.pendingTheme=readThemeFile(sample(highEndName));a.candidate=parseTheme(a.pendingTheme);
    a.applySelection();
    REQUIRE(!a.skin->builtin()&&a.prefs.baseMode==2);
    bool dark=a.skin->dark;a.syncSystemTheme(!dark);REQUIRE(a.prefs.dark==dark);
    {
        App b;b.init();REQUIRE(b.store.open(path,b.lib));b.restoreTheme();
        REQUIRE(!b.skin->builtin()&&b.prefs.baseMode==2&&b.prefs.eq==3&&b.prefs.normalize&&b.prefs.muted);
    }
    a.back();a.setMode(a.prefs.baseMode);
    REQUIRE(a.skin->builtin()&&a.prefs.baseMode==2);
    a.setMode(0);
    pass("T72 system light/dark, isolated custom theme and preview, settings persistence, return to built-in");
    auto t=inspect(root+L"tone.flac");t.id=a.lib.newId();a.lib.songs[t.id]=t;a.covers[t.id]={};
    a.q.start({{1,1}},0);a.q.pos=1300;
    auto lyrics=[&](Str external) {
        a.lib.songs.at(1).lyrics=move(external);a.loadLyrics();
        waitFor([&]{a.worker.process();return !a.words.lines.empty();});
    };
    lyrics(L"");
    REQUIRE(a.words.current(1300)==1200&&a.v.page==Page::Settings);
    a.go(Page::Now);capture(a,root+L"embedded.png",1);
    auto click=[&](Str label){
        for(auto& h:a.hits) if(h.label==label) {
            auto b=h.box;float x=b.x+b.w/2,y=b.y+b.h/2;
            a.mouse(WM_LBUTTONDOWN,x,y);a.mouse(WM_LBUTTONUP,x,y);return;
        }
        throw std::runtime_error("missing lyric control");
    };
    click(L"표지 보기");lyrics(L"");REQUIRE(a.hiddenLyrics==1);
    capture(a,root+L"hidden.png",1);click(L"가사 보기");REQUIRE(!a.hiddenLyrics);
    lyrics(root+L"song.lrc");REQUIRE(a.words.current(10000)==10000&&a.lyricError.empty());
    lyrics(root+L"missing.lrc");REQUIRE(a.words.current(1300)==1200&&!a.lyricError.empty());
    capture(a,root+L"disconnected.png",1,780,405);
    pass("T73 external priority, missing-file fallback, cover preference on refresh, automatic embedded lyrics");
    a.lib.songs.at(1).lyrics.clear(); a.prefs.resume=true;
    a.q.start({{1,1},{2,1},{3,1},{4,1},{5,1}},1);a.q.pos=1700;a.q.rows[2].reserved=true;a.q.shuffled=true;
    a.lib.lists[2]={2,L"List",{{3,1},{4,1},{5,1},{6,1}}};a.lib.serial=6;
    REQUIRE(a.store.save(a.lib,Store::All));
    a.go(Page::Queue);
    capture(a,root+L"drag-before.png",1);
    float x=a.pad+82;
    auto y=[&](float at){return a.listY+at*a.rowH;};
    auto begin=[&](float from,float to) {
        a.mouse(WM_LBUTTONDOWN,x,y(from));a.mouse(WM_MOUSEMOVE,x,y(to));
        REQUIRE(a.rowDrag&&a.rowDrag->active);
    };
    auto drop=[&](float at){a.mouse(WM_LBUTTONUP,x,y(at));};
    a.select(2,false,false);a.select(4,true,false);
    auto before=a.q.rows;
    begin(1.5f,4.95f);a.key(VK_ESCAPE,false,false);drop(4.95f);
    REQUIRE(a.q.rows==before&&!a.rowDrag);
    begin(1.5f,4.95f);a.cancelRowDrag();drop(4.95f);REQUIRE(a.q.rows==before);
    begin(1.5f,4.95f);a.mouse(WM_LBUTTONUP,0,0);REQUIRE(a.q.rows==before);
    begin(1.5f,4.95f);
    capture(a,root+L"drag-line.png",1);drop(4.95f);
    REQUIRE(a.q.at==3&&a.q.rows[3].id==2&&a.q.rows[4].id==4&&a.q.pos==1700&&a.q.shuffled);
    REQUIRE(a.q.rows[1].id==3&&!a.q.rows[1].reserved&&a.lib.lists.at(2).rows.front().id==3);
    auto after=a.q.rows;
    a.go(Page::List,2);capture(a,root+L"drag-list.png",1);
    begin(3.5f,.1f);drop(.1f);
    REQUIRE(a.lib.lists.at(2).rows.front().id==6&&a.q.rows==after);
    a.changeSort(1);capture(a,root+L"drag-sorted.png",1);
    a.mouse(WM_LBUTTONDOWN,x,y(.5f));a.mouse(WM_MOUSEMOVE,x,y(2));drop(2);
    REQUIRE(!a.rowDrag&&!a.notice.empty()&&a.lib.lists.at(2).rows.front().id==6);
    a.go(Page::Queue);capture(a,root+L"drag-after.png",1);
    fixtureSql(path,"CREATE TRIGGER no_move BEFORE UPDATE ON queue BEGIN SELECT RAISE(ABORT,'blocked'); END;");
    begin(.5f,2);drop(2);
    REQUIRE(a.q.rows==after&&a.q.at==3&&a.q.pos==1700);
    Store db;Library lib;REQUIRE(db.open(path,lib)&&lib.queue.rows==after&&lib.lists.at(2).rows.front().id==6);
    for(int i=0;i<55;++i) a.q.rows.push_back({++a.q.serial,1});
    a.rebuild(true);capture(a,root+L"drag-long.png",1);
    begin(.5f,2);a.mouse(WM_MOUSEMOVE,x,a.barY-2);a.updateRowDrag(true);REQUIRE(a.v.scroll>0);
    a.q.select(2);a.updateRowDrag();REQUIRE(!a.rowDrag);
    pass("T74 group drag, duplicate IDs, shuffled/reserved rows, playlist, rollback, sorting, edge scroll and cancellation");
}

void lyricTagTests() {
    auto b=testBytes(root+L"b.mp3");
    size_t start=10;
    for(int i=0;i<4;++i) start+=size_t(b[6+i]&127)<<(7*(3-i));
    REQUIRE(start<b.size());
    std::string frames(b.begin()+start,b.end());
    auto length=[](size_t n,int bits=8) {
        std::string s;
        for(int i=3;i>=0;--i) s+=char(n>>(bits*i)&((1<<bits)-1));
        return s;
    };
    auto frame=[&](std::string name,std::string data) {
        return name+length(data.size())+std::string(2,0)+data;
    };
    auto write=[&](Str file,std::string tags) {
        create(file,std::string("ID3\3\0\0",6)+length(tags.size(),7)+tags+frames);
        return inspect(root+file);
    };
    auto plain=frame("USLT",std::string("\3kor\0",5)+"첫 줄\n다음 줄");
    auto lrc=frame("USLT",std::string("\3kor\0",5)+"[00:01.10]한글\n[00:82.0]잘못된 시각");
    auto timed=[&](char type) {
        return frame("SYLT",std::string("\3kor",4)+type+std::string("\1\0",2)+"start"+char(0)+length(16)
            +"second"+char(0)+length(48)+"truncated"+char(0));
    };
    auto w=embeddedWords(write(L"plain.mp3",plain));
    REQUIRE(w.times.empty()&&w.lines.size()==2&&w.lines[1].text==L"다음 줄");
    w=embeddedWords(write(L"timed.mp3",plain+timed(2)));
    REQUIRE(w.current(25)==16&&w.current(49)==48&&w.lines.back().ms==-1);
    w=embeddedWords(write(L"frames.mp3",timed(1)));
    REQUIRE(w.current(400)==384&&w.current(1200)==1152);
    w=embeddedWords(write(L"mixed.mp3",plain+lrc));
    REQUIRE(w.current(1200)==1100&&w.lines.back().ms==-1);
    w=embeddedWords(write(L"broken-time.mp3",timed(7)));
    REQUIRE(w.times.empty()&&w.lines.size()==3);
    w=embeddedWords(write(L"oversize.mp3",frame("USLT",std::string(1048577,'x'))+plain));
    REQUIRE(w.lines.size()==2);
    pass("T75 USLT, LRC, MPEG-frame and millisecond SYLT, truncated timing, Korean and oversized tags");
}
