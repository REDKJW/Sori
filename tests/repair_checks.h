#pragma once
#include "decoder.h"

void repairPcmTests() {
    auto open=[](const Str& name) {
        auto f=std::make_shared<File>(root+name);
        f->validateAudio();return f;
    };
    audio_detail::Decoder quiet(open(L"quiet.flac"),0);
    Id sum=0,count=0;
    while(quiet.refill()) {
        for(short x:quiet.data) {sum+=x;++count;}
        quiet.used=quiet.data.size();
    }
    REQUIRE(quiet.stride==3&&count==48000&&std::abs(double(sum)/count)<.01);
    audio_detail::Decoder baseline(open(L"clock.aac"),0);
    REQUIRE(baseline.format.nSamplesPerSec==48000&&baseline.format.nChannels==1);
    vector<short> pcm;pcm.reserve(48000*421);
    while(baseline.refill()) {
        pcm.insert(pcm.end(),baseline.data.begin()+baseline.used,baseline.data.end());
        baseline.used=baseline.data.size();
    }
    REQUIRE(pcm.size()/48==size_t(baseline.duration));
    for(Id ms:{10000,190000,360000}) {
        audio_detail::Decoder sample(open(L"clock.aac"),ms);
        for(int take=0;take<2;++take) {
            if(take) sample.seek(ms);
            size_t n=0;
            double xy=0,xx=0,yy=0;
            while(n<12000&&sample.refill()) {
                while(sample.used<sample.data.size()&&n<12000) {
                    double x=sample.data[sample.used++],y=pcm.at(size_t(ms)*48+n);
                    if(n>=4800) {xy+=x*y;xx+=x*x;yy+=y*y;}
                    ++n;
                }
            }
            REQUIRE(n==12000&&xy/std::sqrt(xx*yy)>.999);
        }
    }
    pass("T83 low-level 24-bit rounding and waveform alignment for initial/repeated ADTS seeks at 10/190/360s");
}
// Use only the existing isolated FFmpeg fixtures, never a user's files.
void repairMediaTests() {
    for(auto ext:{L".ogg",L".opus"}) {
        auto b=testBytes(root+L"tone"+ext);
        vector<size_t> pages;
        for(size_t pos=0;pos<b.size();) {
            REQUIRE(pos+27<=b.size()&&!memcmp(b.data()+pos,"OggS",4));
            pages.push_back(pos);
            int count=b[pos+26];
            size_t page=27+count;
            REQUIRE(pos+page<=b.size());
            for(int i=0;i<count;++i) page+=b[pos+27+i];
            pos+=page;
        }
        REQUIRE(pages.size()>=6);
        b.erase(b.begin()+pages[3],b.begin()+pages[4]);
        Str name=Str(L"gap")+ext;
        create(name,std::string(b.begin(),b.end()));
        auto t=inspect(root+name);
        File f(t.path);f.validateAudio();
        OggAudio reader(f);vector<short> data;
        Id frames=0,zeros=0;
        while(reader.read(data)) {
            REQUIRE(!data.empty()&&data.size()<=size_t(reader.channels)*4096);
            frames+=data.size()/reader.channels;
            if(std::all_of(data.begin(),data.end(),[](short n){return n==0;})) zeros+=data.size()/reader.channels;
            REQUIRE(frames<=reader.frames+reader.rate/10);
        }
        std::cout<<"Ogg expected "<<reader.frames<<" played "<<frames<<" silent "<<zeros<<std::endl;
        REQUIRE(std::abs(frames-reader.frames)<reader.rate/10&&zeros>reader.rate/2);
        reader.seek(3800);REQUIRE(reader.read(data));
    }
    pass("T76 Vorbis and Opus single-page gap, bounded silence and subsequent seek");
    const std::string id3("ID3\4\0\0\0\0\0\0",10);
    for(auto ext:{L".flac",L".aac"}) {
        auto bytes=testBytes(root+L"tone"+ext);
        auto name=Str(L"leading")+ext;
        create(name,id3+id3+std::string(128,'\0')+std::string(bytes.begin(),bytes.end()));
        auto t=inspect(root+name);
        REQUIRE(t.ms>=5000&&t.ms<5100);
        if(audioType(t.path)==Format::Flac) REQUIRE(t.title==L"Sori"&&embeddedWords(t).current(1200)==1200);
    }
    auto bytes=testBytes(root+L"tone.flac");
    std::string s(bytes.begin(),bytes.end());
    auto title=s.find("Sori");REQUIRE(title!=s.npos);
    s[title+3]=0;create(L"padded-title.flac",s);
    REQUIRE(inspect(root+L"padded-title.flac").title==L"Sor");
    auto artBytes=testBytes(root+L"art.flac");
    std::string dual(artBytes.begin(),artBytes.end());
    std::string url("\6\0\0\44\0\0\0\3\0\0\0\3-->",15);
    url+=std::string(20,0)+std::string("\0\0\0\1A",5);
    dual.insert(42,url);create(L"two-covers.flac",dual);
    REQUIRE(cover(inspect(root+L"two-covers.flac"),120));
    Track t;
    Metadata tags; tags.track=&t;tags.wantGain=tags.wantWords=true;
    std::string coverTag="METADATA_BLOCK_PICTURE=";coverTag.resize(8388608,'a');
    for(int i=0;i<2;++i) tags.comment(coverTag.data(),int(coverTag.size()));
    for(std::string kv:{"TITLE=after","LYRICS=[00:01]text","REPLAYGAIN_TRACK_GAIN=-4 dB"})
        tags.comment(kv.data(),int(kv.size()));
    REQUIRE(t.title==L"after"&&tags.words.current(1100)==1000&&tags.gain.db==-4);
    tags.field(L"title",Str(L"a\0b",3));REQUIRE(t.title==L"after");
    pass("T77 leading ID3/padding, FLAC title, trailing vs internal NUL, independent artwork budget");
    App a;a.worker.start(nullptr);
    auto art=inspect(root+L"cover.mp3");art.id=1;a.lib.songs[1]=art;
    HANDLE lock=CreateFileW(art.path.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);
    REQUIRE(lock!=INVALID_HANDLE_VALUE);
    a.loadArt(1);waitFor([&]{a.worker.process();return a.fetching.empty();});
    CloseHandle(lock);
    REQUIRE(!a.covers.contains(1)&&a.retryArt.contains(1));
    a.retryArt.at(1)=0;a.tick();
    waitFor([&]{a.worker.process();return a.fetching.empty();});
    REQUIRE(a.covers.at(1)&&a.retryArt.empty());
    pass("T78 transient cover lock retries and decodes after release");
}
void repairQueueTests() {
    App a;a.W=1280;a.H=720;a.v.page=Page::Queue;
    for(Id i=1;i<=7;++i){Track t;t.id=i;t.title=to_wstring(i);a.lib.songs[i]=t;}
    auto& q=a.q;
    q.start({{1,1},{2,2},{3,3},{4,4},{5,5}},0);q.shuffled=true;
    std::swap(q.rows[1],q.rows[4]);a.visible=q.rows;
    RowDrag d;d.original=a.visible;d.playing=1;d.row=3;d.selected={3};d.slot=4;d.active=true;
    a.dropRows(d);REQUIRE(q.rows[3].song==3);
    q.shuffled=false;q.order();
    for(int i=0;i<5;++i) REQUIRE(q.rows[i].song==i+1);
    q.start({{1,1},{2,2},{3,3}},0);
    q.reserve({{4,4},{5,5}});a.visible=q.rows;
    a.v.selected={2};a.v.anchor=2;a.moveRows(-1);
    q.reserve({{6,6}});
    REQUIRE(q.afterBookings()==4&&q.rows[1].song==4&&q.rows[2].song==5&&q.rows[3].song==6);
    q.select(1);q.previous();
    REQUIRE(q.at==0&&q.afterBookings()==3&&q.rows[1].song==5&&q.rows[2].song==6);
    q.start({{1,1},{2,2}},1);
    REQUIRE(q.erase({2})&&q.at==-1&&q.rows.size()==1);
    REQUIRE(!q.erase({1})&&q.rows.empty()&&q.at==-1);
    pass("T79 shuffle base order, contiguous next bookings and removal without a current row");
}
void repairStoreTests() {
    Str path=root+L"changes.db";
    {
        Library l;Store db;REQUIRE(db.open(path,l));
        auto a=inspect(root+L"a.mp3"),b=inspect(root+L"b.mp3"),c=inspect(root+L"c.mp3");
        a.id=1;b.id=2;c.id=3;l.songs={{1,a},{2,b}};l.prefs.resume=true;
        l.lists[4]={4,L"list",{{5,1},{6,2}}};
        l.queue.start({{1,1},{2,2}},0);REQUIRE(db.save(l,Store::All));
        fixtureSql(path,
            "CREATE TRIGGER keep_song BEFORE DELETE ON songs WHEN OLD.id=1 BEGIN SELECT RAISE(ABORT,'song');END;"
            "CREATE TRIGGER keep_list BEFORE DELETE ON lists BEGIN SELECT RAISE(ABORT,'list');END;"
            "CREATE TRIGGER keep_item BEFORE DELETE ON items WHEN OLD.song=1 BEGIN SELECT RAISE(ABORT,'item');END;"
            "CREATE TRIGGER keep_queue BEFORE DELETE ON queue WHEN OLD.id=1 BEGIN SELECT RAISE(ABORT,'queue');END;"
            "CREATE TRIGGER keep_same BEFORE UPDATE ON queue WHEN OLD.id=1 BEGIN SELECT RAISE(ABORT,'same');END;");
        REQUIRE(db.upsertSongs({{3,c}}));
        l.songs[3]=c;l.queue.select(1);l.queue.pos=900;
        REQUIRE(db.save(l,Store::Session));
        b.title=L"updated";REQUIRE(db.upsertSongs({{2,b}},2));
        REQUIRE(db.open(path,l)&&l.songs.at(2).title==L"updated"&&l.queue.pos==0);
        l.forget({2});REQUIRE(db.removeSongs({2},l));
        REQUIRE(db.open(path,l)&&l.songs.size()==2&&l.queue.rows.size()==1&&l.lists.at(4).rows.size()==1);
        auto before=l; l.forget({1});REQUIRE(!db.removeSongs({1},l));
        REQUIRE(db.open(path,l)&&l.queue.rows==before.queue.rows&&l.songs.contains(1));
    }
    sqlite3* other=nullptr;
    REQUIRE(sqlite3_open16(path.c_str(),&other)==SQLITE_OK);
    REQUIRE(sqlite3_exec(other,"BEGIN EXCLUSIVE",nullptr,nullptr,nullptr)==SQLITE_OK);
    App a;a.databasePath=path;
    bool opened=a.store.open(path,a.lib);
    sqlite3_exec(other,"ROLLBACK",nullptr,nullptr,nullptr);sqlite3_close(other);
    REQUIRE(!opened&&a.store.busy()&&!a.store.writable());
    a.W=1280;a.H=720;a.retryLibrary();
    REQUIRE(a.store.writable()&&!a.store.busy()&&a.lib.songs.size()==2&&a.lib.lists.size()==1);
    pass("T80 delta import, relink, session and removal, rollback, locked library reopen");
}

void repairPlaybackTests() {
    App a;auto instance=GetModuleHandleW(nullptr);
    HWND h=createPlayerWindow(a,instance,root+L"dialog-progress.db");
    REQUIRE(h);
    a.prefs.muted=true;
    auto song=inspect(root+L"a.mp3");song.id=1;a.lib.songs[1]=song;
    a.q.start({{1,1},{2,1}},0);a.q.repeat=1;
    a.automatic=true;a.state=App::Preparing;
    auto emit=[&](Event::Kind kind){PlayerTest::emit(a.player,kind);SendMessageW(h,WM_TIMER,1,0);};
    emit(Event::Started);emit(Event::Failed);REQUIRE(a.q.at==1&&a.failed.contains(1));
    a.player.stop();emit(Event::Started);emit(Event::Failed);
    REQUIRE(a.state==App::Stopped&&a.notice.find(L"2곡")!=Str::npos);
    pass("T81 late failures on two duplicate rows stop repeat-all despite first-buffer success");
    a.q.select(0);a.state=App::Playing;
    {
        App::NativeDialog dialog(a);
        emit(Event::Ended);
        REQUIRE(a.q.at==1&&a.sounding());
        SendMessageW(h,WM_CLOSE,0,0);
        REQUIRE(a.closePending&&a.closeDeferred);
    }
    REQUIRE(a.message(L"must not open",L"test",MB_OK)==IDCANCEL);
    MSG msg{};
    REQUIRE(PeekMessageW(&msg,h,WM_CLOSE,WM_CLOSE,PM_REMOVE));DispatchMessageW(&msg);
    REQUIRE(!a.hwnd&&PeekMessageW(&msg,nullptr,WM_QUIT,WM_QUIT,PM_REMOVE));
    pass("T82 playback advances within a native dialog and pending close cancels follow-up prompts");
}
