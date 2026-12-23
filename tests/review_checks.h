#pragma once
// Reuses checks.cpp's isolated fixture directory. Never open a user library.
void fixtureSql(const Str& path,const char* sql) {
    sqlite3* db=nullptr;
    REQUIRE(sqlite3_open16(path.c_str(),&db)==SQLITE_OK);
    auto code=sqlite3_exec(db,sql,nullptr,nullptr,nullptr);
    sqlite3_close(db);
    REQUIRE(code==SQLITE_OK);
}
void reviewStorageTests() {
    const auto path=root+L"edits.db";
    {
        App a;
        REQUIRE(a.store.open(path,a.lib));
        auto song=inspect(root+L"a.mp3");song.id=a.lib.newId();
        a.lib.songs[song.id]=song;
        a.q.start({{1,1}},0);a.prefs.resume=true;a.q.pos=1234;
        REQUIRE(a.store.save(a.lib,Store::All));
        fixtureSql(path,"CREATE TRIGGER keep_songs BEFORE DELETE ON songs BEGIN SELECT RAISE(ABORT,'rewritten'); END;"
                        "CREATE TRIGGER keep_queue BEFORE DELETE ON queue BEGIN SELECT RAISE(ABORT,'rewritten'); END;");
        a.favorite(1);
        REQUIRE(a.lib.songs.at(1).fav);
        auto next=a.lib.songs.at(1);next.lyrics=L"test.lrc";next.cp=949;
        REQUIRE(a.commitTrackPrefs(next));
        REQUIRE(a.commitPlaylist({2,L"list",{{3,1},{4,1}}}));
        REQUIRE(a.commitPlaylist({5,L"keep",{}}));
        REQUIRE(a.commitPlaylist({2,L"renamed",{{4,1},{3,1}}}));
        REQUIRE(a.lib.serial==5);
        REQUIRE(!a.commitPlaylist({2,L"invalid",{{4,99}}}));
        REQUIRE(a.lib.lists.at(2).name==L"renamed");
        fixtureSql(path,"CREATE TRIGGER no_edits BEFORE UPDATE ON songs BEGIN SELECT RAISE(ABORT,'read only'); END;");
        a.favorite(1);
        REQUIRE(a.lib.songs.at(1).fav);
    }
    {
        Store db;Library lib;REQUIRE(db.open(path,lib));
        REQUIRE(lib.songs.at(1).fav&&lib.songs.at(1).lyrics==L"test.lrc"&&lib.songs.at(1).cp==949);
        REQUIRE(lib.queue.pos==1234&&lib.lists.size()==2&&lib.lists.at(2).rows.at(0).id==4);
        REQUIRE(db.savePlaylist(lib.lists.at(2),true));
        REQUIRE(db.open(path,lib)&&lib.lists.size()==1&&lib.lists.contains(5));
    }
    pass("T59 incremental favorites, lyrics and playlists, rollback and independent queue");
    for(bool queue:{false,true}) {
        const auto old=root+(queue?L"null-queue.db":L"null-item.db");
        {Store db;Library lib;REQUIRE(db.open(old,lib));}
        fixtureSql(old,queue?
            "DROP TABLE queue;CREATE TABLE queue(id INTEGER PRIMARY KEY,song INTEGER REFERENCES songs,seq INTEGER,rank INTEGER,reserved INTEGER);"
            "INSERT INTO queue VALUES(1,NULL,0,1,0);":
            "DROP TABLE items;CREATE TABLE items(id INTEGER PRIMARY KEY,listid INTEGER REFERENCES lists,song INTEGER REFERENCES songs,seq INTEGER);"
            "INSERT INTO lists VALUES(1,'old');INSERT INTO items VALUES(2,1,NULL,0);");
        auto before=testBytes(old);
        Store db;Library staged;staged.serial=37;
        REQUIRE(!db.open(old,staged)&&!db.writable()&&staged.serial==37);
        REQUIRE(before==testBytes(old));
    }
    pass("T60 invalid legacy references rejected without changing database or memory");
}
void reviewMediaTests() {
    auto source=testBytes(root+L"c.mp3");
    REQUIRE(source.size()>10);
    size_t skip=10;
    for(int i=0;i<4;++i) skip+=size_t(source[6+i]&127)<<(7*(3-i));
    REQUIRE(skip<source.size());
    std::string audioFrames(source.begin()+skip,source.end());
    auto length=[](size_t n,bool sync=true) {
        std::string result;
        for(int i=3;i>=0;--i) result+=char((n>>((sync?7:8)*i))&(sync?127:255));
        return result;
    };
    auto tag=[&](std::string data,unsigned flags=0,int ver=4) {
        std::string frame="TIT2"+length(data.size(),ver==4)+std::string(1,0)+char(flags)+data;
        return std::string("ID3")+char(ver)+std::string(2,0)+length(frame.size())+frame;
    };
    std::string text(1,3);
    for(int i=0;i<1366;++i) text+="한";
    create(L"long-title.mp3",tag(text)+audioFrames);
    REQUIRE(inspect(root+L"long-title.mp3").title==Str(1366,L'한'));
    create(L"odd-padding.mp3",tag(std::string("\x01\xff\xfeX\0\0",6),0,3)+audioFrames);
    REQUIRE(inspect(root+L"odd-padding.mp3").title==L"X");
    auto wide=std::string("\x01\xff\xfeY\0",5);
    auto stuffed=std::string("\x01\xff\0\xfeY\0",6);
    create(L"indicator.mp3",tag(length(wide.size())+stuffed,3)+audioFrames);
    REQUIRE(inspect(root+L"indicator.mp3").title==L"Y");
    auto v3=tag(wide,0,3);
    v3[5]='\x80';v3.insert(22,1,'\0');v3.replace(6,4,length(v3.size()-10));
    create(L"unsync.mp3",v3+audioFrames);
    REQUIRE(inspect(root+L"unsync.mp3").title==L"Y");
    pass("T61 long UTF-8, UTF-16 padding, v2.3 unsynchronisation and v2.4 length indicator");
    auto padding=std::string(70000,0);
    create(L"padded.mp3",padding+audioFrames);
    File(root+L"padded.mp3").validateMp3();
    create(L"two-tags.mp3",tag(text)+std::string("ID3\4\0\0",6)+length(padding.size())+padding+audioFrames);
    File(root+L"two-tags.mp3").validateMp3();
    auto file=root+L"rename-a.mp3",renamed=root+L"rename-b.mp3";
    create(L"rename-a.mp3",audioFrames);
    File opened(file);
    std::filesystem::rename(file,renamed);
    REQUIRE(File(renamed).key==opened.key&&opened.read(0,64)==File(renamed).read(0,64));
    pass("T62 bounded padding and multiple tags, external rename with same open audio handle");
}
void reviewInputTests() {
    App a;int called=0;
    auto row=[&](Id target){a.hit({0,0,80,40},L"favorite",[&]{++called;}).target=target;};
    row(1);
    a.mouse(WM_LBUTTONDOWN,5,5);a.hits.clear();row(2);a.mouse(WM_LBUTTONUP,5,5);
    REQUIRE(called==0);
    a.mouse(WM_LBUTTONDOWN,5,5);a.hits.clear();a.hit({100,0,30,30},L"other",{});row(2);
    a.mouse(WM_LBUTTONUP,5,5);REQUIRE(called==1);
    for(int kind:{3,4}) {
        a.hits.clear();a.hit({0,0,20,100},L"scroll",{},0,kind);
        a.limit=a.lyricMax=0;
        a.mouse(WM_LBUTTONDOWN,5,5);
        REQUIRE(!a.drag&&std::isfinite(a.scrollGrab)&&a.v.scroll==0&&a.lyricScroll==0);
    }
    pass("T63 stable click identity through redraws, zero-range scroll guards");
    auto imageSong=inspect(root+L"cover.mp3");
    for(Id i=1;i<=120;++i) {imageSong.id=i;a.lib.songs[i]=imageSong;a.loadArt(i);}
    a.worker.pruneArt({119,120},a.fetching);
    REQUIRE(a.fetching.size()==2&&a.worker.artwork.size()==2);
    a.visibleArt={119,120};
    for(Id i=1;i<=80;++i) {a.covers[i]={};a.lastArtUse[i]=i;}
    a.artClock=80;a.loadArt(1);
    a.worker.start(nullptr);
    waitFor([&]{a.worker.process();return a.fetching.empty();});
    REQUIRE(a.covers.size()==80&&a.covers.contains(1)&&a.covers.contains(120)&&!a.covers.contains(2));
    pass("T64 pending cover work pruned, visible and recently used covers retained");
}
void reviewWindowTests() {
    auto instance=GetModuleHandleW(nullptr);
    for(bool fatal:{false,true}) {
        App a;HWND h=createPlayerWindow(a,instance,root+(fatal?L"fatal.db":L"nested.db"));
        const auto edit=a.edit;
        REQUIRE(h&&IsWindow(edit));
        MSG msg{};
        if(fatal) {
            REQUIRE(SetPropW(h,L"Sori.Test.FailPaint",HANDLE(1)));
            SendMessageW(h,WM_PAINT,0,0);
            REQUIRE(!a.fatalError.empty());
        } else {
            bool ran=false;
            {
                App::NativeDialog guard(a);
                a.worker.done([&]{ran=true;});
                SendMessageW(h,Ready,0,0);
                REQUIRE(!ran&&a.readyDeferred);
            }
            REQUIRE(PeekMessageW(&msg,h,Ready,Ready,PM_REMOVE));
            DispatchMessageW(&msg);REQUIRE(ran);
            {
                App::NativeDialog guard(a);
                SendMessageW(h,WM_CLOSE,0,0);
                REQUIRE(a.closeDeferred&&IsWindow(h));
            }
            REQUIRE(PeekMessageW(&msg,h,WM_CLOSE,WM_CLOSE,PM_REMOVE));
            DispatchMessageW(&msg);
        }
        REQUIRE(!a.hwnd&&!a.edit&&!IsWindow(h)&&!IsWindow(edit));
        REQUIRE(PeekMessageW(&msg,nullptr,WM_QUIT,WM_QUIT,PM_REMOVE));
        REQUIRE(msg.wParam==(fatal?1:0));
    }
    pass("T65 hidden windows, deferred work and close, paint failure cleanup and exit status");
}
