#include "theme.h"
#include <winsqlite/winsqlite3.h>
#include <shlobj.h>

namespace sori {
namespace {
struct DbError {int code=SQLITE_ERROR;};
void ok(int rc) { if(rc!=SQLITE_OK) throw DbError{rc}; }
void execute(sqlite3* db,const char* sql) { ok(sqlite3_exec(db,sql,nullptr,nullptr,nullptr)); }
struct Statement {
    sqlite3_stmt* s=nullptr;
    Statement(sqlite3* db,const char* sql) { ok(sqlite3_prepare_v2(db,sql,-1,&s,nullptr)); }
    ~Statement(){ sqlite3_finalize(s); }
    bool read() {
        int rc=sqlite3_step(s);
        if(rc==SQLITE_ROW) return true;
        if(rc!=SQLITE_DONE) throw DbError{rc};
        return false;
    }
    Id number(int i) { return sqlite3_column_int64(s,i); }
    Str str(int i) {
        auto p=static_cast<const wchar_t*>(sqlite3_column_text16(s,i));
        if(!p) throw DbError{};
        return p;
    }
    void put(int i,const Bytes& b) { ok(sqlite3_bind_blob(s,i,b.data(),int(b.size()),SQLITE_TRANSIENT)); }
    void put(int i,Id n) { ok(sqlite3_bind_int64(s,i,n)); }
    void put(int i,const Str& t) { ok(sqlite3_bind_text16(s,i,t.c_str(),-1,SQLITE_TRANSIENT)); }
    template<class... T> void write(const T&... args) {
        int i=0;
        (put(++i,args),...);
        if(read()) throw DbError{};
        ok(sqlite3_reset(s));
    }
};
void writeSettings(sqlite3* c,const Prefs& p) {
    Statement(c,"INSERT OR REPLACE INTO prefs VALUES(1,?,?,?,?,?,?)").write(
        p.dark,p.muted,p.volume,p.resume,p.paragraph,p.device);
    // Keep the v1 prefs row compatible with earlier builds.
    execute(c,"CREATE TABLE IF NOT EXISTS playback_options(id INTEGER PRIMARY KEY, seek_left INTEGER, "
              "seek_right INTEGER, seek_up INTEGER, seek_down INTEGER, volume_step INTEGER, "
              "restart_after INTEGER, show_jumps INTEGER)");
    const auto& o=p.playback;
    Statement(c,"INSERT OR REPLACE INTO playback_options VALUES(1,?,?,?,?,?,?,?)").write(
        o.left,o.right,o.up,o.down,o.volumeStep,o.restartAfter,o.showJumps);
    // Older players insert a fixed number of columns into playback_options.
    execute(c,"CREATE TABLE IF NOT EXISTS playback_flags(name TEXT PRIMARY KEY,value INTEGER NOT NULL)");
    Statement(c,"INSERT OR REPLACE INTO playback_flags VALUES('stop_on_blank',?)").write(o.stopOnBlank);
    Statement(c,"INSERT OR REPLACE INTO playback_flags VALUES('normalize',?),('eq',?),('base_mode',?)")
        .write(p.normalize,p.eq,p.baseMode<0?int(!p.dark):p.baseMode);
    if(p.windowPosition) {
        execute(c,"CREATE TABLE IF NOT EXISTS window_position(id INTEGER PRIMARY KEY,x INTEGER,y INTEGER)");
        const auto& frame=*p.windowPosition;
        Statement(c,"INSERT OR REPLACE INTO window_position VALUES(1,?,?)").write(frame.x,frame.y);
        if(!frame.layout.empty()) {
            // Keep the 0.8 table intact. Each display arrangement has its own normal rectangle.
            execute(c,"CREATE TABLE IF NOT EXISTS window_frames(layout TEXT PRIMARY KEY,x INTEGER,y INTEGER,w INTEGER,h INTEGER)");
            Statement(c,"INSERT OR REPLACE INTO window_frames VALUES(?,?,?,?,?)").write(
                frame.layout,frame.x,frame.y,frame.width,frame.height);
        }
    }
}
std::optional<WindowFrame> readFrame(sqlite3* db,const Str& layout) {
    Statement exists(db,"SELECT 1 FROM sqlite_master WHERE type='table' AND name='window_frames'");
    if(!exists.read()) return {};
    Statement row(db,layout.empty()?"SELECT x,y,w,h,layout FROM window_frames ORDER BY rowid DESC LIMIT 1":
                                    "SELECT x,y,w,h,layout FROM window_frames WHERE layout=?");
    if(!layout.empty()) row.put(1,layout);
    if(!row.read()||sqlite3_column_type(row.s,4)!=SQLITE_TEXT) return {};
    for(int i=0;i<4;++i) {
        if(sqlite3_column_type(row.s,i)!=SQLITE_INTEGER||row.number(i)<LONG_MIN||row.number(i)>LONG_MAX) return {};
    }
    if(row.number(2)<=0||row.number(2)>65535||row.number(3)<=0||row.number(3)>65535) return {};
    return WindowFrame{LONG(row.number(0)),LONG(row.number(1)),LONG(row.number(2)),LONG(row.number(3)),row.str(4)};
}
std::optional<WindowFrame> loadWindowPosition(sqlite3* db) {
    Statement exists(db,"SELECT 1 FROM sqlite_master WHERE type='table' AND name='window_position'");
    if(!exists.read()) return {};
    Statement row(db,"SELECT x,y FROM window_position WHERE id=1");
    if(!row.read()) return {};
    for(int i=0;i<2;++i) {
        if(sqlite3_column_type(row.s,i)!=SQLITE_INTEGER||row.number(i)<LONG_MIN||row.number(i)>LONG_MAX) return {};
    }
    auto last=readFrame(db,{});
    if(last&&last->x==row.number(0)&&last->y==row.number(1)) return last;
    return WindowFrame{LONG(row.number(0)),LONG(row.number(1))};
}
void loadPlayback(sqlite3* db,Prefs& prefs) {
    auto& o=prefs.playback;
    Statement exists(db,"SELECT 1 FROM sqlite_master WHERE type='table' AND name='playback_options'");
    if(!exists.read()) return;
    Statement row(db,"SELECT seek_left,seek_right,seek_up,seek_down,volume_step,restart_after,show_jumps "
                     "FROM playback_options WHERE id=1");
    if(!row.read()) return;
    auto bounded=[&](int col,int low,int high,int fallback) {
        if(sqlite3_column_type(row.s,col)!=SQLITE_INTEGER) return fallback;
        Id n=row.number(col);
        return n>=low&&n<=high?int(n):fallback;
    };
    o.left=bounded(0,1,o.maxJump,o.left);
    o.right=bounded(1,1,o.maxJump,o.right);
    o.up=bounded(2,0,o.maxJump,o.up);
    o.down=bounded(3,0,o.maxJump,o.down);
    o.volumeStep=bounded(4,1,100,o.volumeStep);
    o.restartAfter=bounded(5,0,o.maxRestart,o.restartAfter);
    o.showJumps=bounded(6,0,1,o.showJumps)!=0;
    Statement flags(db,"SELECT 1 FROM sqlite_master WHERE type='table' AND name='playback_flags'");
    if(flags.read()) {
        Statement click(db,"SELECT value FROM playback_flags WHERE name='stop_on_blank'");
        if(click.read()&&sqlite3_column_type(click.s,0)==SQLITE_INTEGER) o.stopOnBlank=click.number(0)==1;
        Statement extra(db,"SELECT name,value FROM playback_flags WHERE name IN ('eq','normalize','base_mode')");
        while(extra.read()) {
            if(sqlite3_column_type(extra.s,1)!=SQLITE_INTEGER) continue;
            auto key=extra.str(0); Id value=extra.number(1);
            if(key==L"eq"&&value>=0&&value<Id(std::size(eqNames))) prefs.eq=int(value);
            if(key==L"normalize") prefs.normalize=value==1;
            if(key==L"base_mode"&&value>=0&&value<=2) prefs.baseMode=int(value);
        }
    }
}
const char schema[]=R"sql(
BEGIN IMMEDIATE;
CREATE TABLE songs(id INTEGER PRIMARY KEY,path TEXT,fileid TEXT UNIQUE,bytes INTEGER,stamp INTEGER,
 title TEXT,artist TEXT,album TEXT,disk INTEGER,track INTEGER,duration INTEGER,fav INTEGER,lyric TEXT,cp INTEGER);
CREATE TABLE lists(id INTEGER PRIMARY KEY,name TEXT);
CREATE TABLE items(id INTEGER PRIMARY KEY,listid INTEGER NOT NULL REFERENCES lists,song INTEGER NOT NULL REFERENCES songs,seq INTEGER);
CREATE TABLE prefs(id INTEGER PRIMARY KEY,dark INTEGER,muted INTEGER,volume INTEGER,resume INTEGER,paragraph INTEGER,device TEXT);
CREATE TABLE queue(id INTEGER PRIMARY KEY,song INTEGER NOT NULL REFERENCES songs,seq INTEGER,rank INTEGER,reserved INTEGER);
CREATE TABLE session(id INTEGER PRIMARY KEY,active INTEGER,position INTEGER,repeat INTEGER,shuffle INTEGER,saved INTEGER);
PRAGMA user_version=1;
COMMIT;
)sql";
void load(sqlite3* db,Library& lib) {
    Statement all(db,"SELECT * FROM songs");
    while(all.read()) {
        Track t{all.number(0),all.str(1),all.str(2),all.number(3),all.number(4),all.str(5),all.str(6),all.str(7),
                int(all.number(8)),int(all.number(9)),all.number(10),all.number(11)==1,all.str(12),int(all.number(13))};
        if(t.id<=0||t.ms<0||t.ms>LLONG_MAX/10000||t.path.empty()||t.fileId.empty()) throw DbError{};
        lib.serial=max(lib.serial,t.id); lib.songs.emplace(t.id,move(t));
    }
    Statement lists(db,"SELECT * FROM lists");
    while(lists.read()) {
        Id id=lists.number(0);
        if(id<=0) throw DbError{};
        lib.serial=max(lib.serial,id);
        lib.lists[id]={id,lists.str(1),{}};
    }
    Statement items(db,"SELECT * FROM items ORDER BY seq");
    while(items.read()) {
        Id id=items.number(0);
        Id list=items.number(1),song=items.number(2);
        if(id<=0||!lib.lists.contains(list)||!lib.songs.contains(song)) throw DbError{};
        lib.serial=max(lib.serial,id);
        lib.lists.at(list).rows.push_back({id,song});
    }
    Statement prefs(db,"SELECT * FROM prefs WHERE id=1");
    if(prefs.read()) {
        auto& p=lib.prefs;
        auto valid=[&](int i,int high,int fallback) {
            if(sqlite3_column_type(prefs.s,i)!=SQLITE_INTEGER) return fallback;
            auto v=prefs.number(i); return v>=0&&v<=high?int(v):fallback;
        };
        p.dark=valid(1,1,1)!=0; p.muted=valid(2,1,0)!=0; p.volume=valid(3,100,65);
        p.resume=valid(4,1,0)!=0; p.paragraph=valid(5,1,0)!=0;
        if(sqlite3_column_type(prefs.s,6)==SQLITE_TEXT) p.device=prefs.str(6);
    }
    loadPlayback(db,lib.prefs);
    lib.prefs.windowPosition=loadWindowPosition(db);
    Statement session(db,"SELECT * FROM session WHERE id=1");
    // Old schema versions allow NULL foreign keys, even with foreign_keys=ON.
    bool restore=lib.prefs.resume&&session.read();
    auto& q=lib.queue;
    Statement rows(db,"SELECT * FROM queue ORDER BY seq");
    while(rows.read()) {
        if(rows.number(0)<=0||!lib.songs.contains(rows.number(1))) throw DbError{};
        if(!restore) continue;
        q.rows.push_back({rows.number(0),rows.number(1),rows.number(3),rows.number(4)==1});
        q.serial=max(q.serial,rows.number(0));
    }
    if(!restore) return;
    q.at=indexOf(q.rows,session.number(1));
    if(q.current()) q.pos=clamp(session.number(2),0LL,lib.songs.at(q.current()).ms);
    q.repeat=int(clamp(session.number(3),0LL,2LL)); q.shuffled=session.number(4)==1;
}
}
Str dataPath() {
    PWSTR folder=nullptr;
    if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,KF_FLAG_DEFAULT,nullptr,&folder))) return {};
    Str root=Str(folder)+L"\\SoriPlayer"; CoTaskMemFree(folder);
    if(!CreateDirectoryW(root.c_str(),nullptr)&&GetLastError()!=ERROR_ALREADY_EXISTS) return {};
    if(GetFileAttributesW(root.c_str())&FILE_ATTRIBUTE_REPARSE_POINT) return {};
    return root+L"\\library.sqlite3";
}
struct Store::Impl {
    sqlite3* conn=nullptr;
    bool created=false,queueKnown=false;
    Rows savedQueue;
    ~Impl() { if(conn) sqlite3_close(conn); }
};
Store::Store()=default;
Store::~Store()=default;
void Store::limitPagesForTest() {
    execute(db->conn,"PRAGMA max_page_count=1");
}
bool Store::writable() const { return db!=nullptr; }
bool Store::busy() const {return locked;}
std::optional<WindowFrame> Store::windowFor(const Str& layout) {
    if(!db||layout.empty()) return {};
    try { return readFrame(db->conn,layout); }
    catch(const DbError&) { return {}; }
}
bool Store::open(const Str& path,Library& lib) {
    db.reset();locked=false;
    if(path.empty()) return false;
    DWORD attrs=GetFileAttributesW(path.c_str());
    bool create=path==L":memory:" || (attrs==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND);
    if(!create&&(attrs&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_READONLY))) return false;
    try {
        auto temp=std::make_unique<Impl>();
        ok(sqlite3_open16(path.c_str(),&temp->conn));
        auto c=temp->conn;
        sqlite3_busy_timeout(c,180);
        execute(c,"PRAGMA trusted_schema=OFF; PRAGMA foreign_keys=ON; PRAGMA temp_store=MEMORY;");
        if(create) execute(c,schema);
        temp->created=create;
        Statement version(c,"PRAGMA user_version"),quick(c,"PRAGMA quick_check"),fk(c,"PRAGMA foreign_key_check");
        if(!version.read()||version.number(0)!=1||!quick.read()||quick.str(0)!=L"ok"||fk.read()) throw DbError{};
        Library staged;
        load(c,staged);
        temp->savedQueue=staged.queue.rows;
        temp->queueKnown=create||!staged.queue.rows.empty();
        staged.queue.normalizeBookings();
        sqlite3_busy_timeout(c,750);
        lib=move(staged); db=move(temp);
        return true;
    } catch(const DbError& e) {
        locked=(e.code&255)==SQLITE_BUSY||(e.code&255)==SQLITE_LOCKED;
        return false;
    } catch(...) { return false; }
}
bool Store::updateShellIcon(const Str& fingerprint) {
    if(!db||fingerprint.empty()) return false;
    auto c=db->conn;
    try {
        // A missing row in a pre-existing library predates icon tracking.
        execute(c,"CREATE TABLE IF NOT EXISTS shell_icon(id INTEGER PRIMARY KEY,fingerprint TEXT NOT NULL)");
        {
            Statement current(c,"SELECT fingerprint FROM shell_icon WHERE id=1");
            if(current.read()&&current.str(0)==fingerprint) return false;
        }
        Statement(c,"INSERT OR REPLACE INTO shell_icon VALUES(1,?)").write(fingerprint);
        bool upgrade=!db->created;
        db->created=false;
        return upgrade;
    } catch(const DbError&) { return false; }
}
// The theme table stays optional until the first explicit theme selection.
vector<Str> Store::themeNames(Str& active) {
    vector<Str> names;
    active.clear();
    if(!db) return names;
    try {
        Statement exists(db->conn,"SELECT 1 FROM sqlite_master WHERE type='table' AND name='themes'");
        if(!exists.read()) return names;
        Statement rows(db->conn,"SELECT name,active FROM themes ORDER BY rowid");
        while(rows.read()) {
            auto name=rows.str(0);
            names.push_back(name);
            if(rows.number(1)==1) active=name;
        }
    } catch(const DbError&) {throw Error{L"저장한 테마 목록을 읽을 수 없습니다."};}
    return names;
}
Bytes Store::themeData(const Str& name) {
    if(!db) return {};
    try {
        Statement row(db->conn,"SELECT payload FROM themes WHERE name=? AND length(payload) BETWEEN 1 AND ?");
        row.put(1,name); row.put(2,Id(maxThemeSize));
        if(!row.read()) return {};
        auto p=static_cast<const BYTE*>(sqlite3_column_blob(row.s,0));
        if(p) return Bytes(p,p+sqlite3_column_bytes(row.s,0));
    } catch(const DbError&) {}
    return {};
}
bool Store::applyTheme(const Prefs& prefs,const Str& name,const Bytes& data) {
    if(!db||data.size()>maxThemeSize) return false;
    auto c=db->conn;
    try {
        execute(c,"BEGIN IMMEDIATE");
        execute(c,"CREATE TABLE IF NOT EXISTS themes(name TEXT PRIMARY KEY,payload BLOB NOT NULL,active INTEGER NOT NULL)");
        execute(c,"UPDATE themes SET active=0 WHERE active=1");
        if(!name.empty()) {
            if(!data.empty()) Statement(c,"INSERT OR REPLACE INTO themes(name,payload,active) VALUES(?,?,1)").write(name,data);
            else {
                Statement(c,"UPDATE themes SET active=1 WHERE name=?").write(name);
                if(sqlite3_changes(c)!=1) throw DbError{};
            }
        }
        writeSettings(c,prefs);
        execute(c,"COMMIT");
        return true;
    } catch(...) {
        sqlite3_exec(c,"ROLLBACK",nullptr,nullptr,nullptr);
        return false;
    }
}
bool Store::removeTheme(const Str& name) {
    if(!db) return false;
    try {
        Statement(db->conn,"DELETE FROM themes WHERE name=? AND active=0").write(name);
        return sqlite3_changes(db->conn)==1;
    } catch(...) {return false;}
}
bool Store::saveTrackPrefs(const Track& t) {
    if(!db) return false;
    try {
        Statement(db->conn,"UPDATE songs SET fav=?,lyric=?,cp=? WHERE id=? AND fileid=?")
            .write(t.fav,t.lyrics,t.cp,t.id,t.fileId);
        return sqlite3_changes(db->conn)==1;
    } catch(...) {return false;}
}
bool Store::savePlaylist(const Playlist& list,bool remove) {
    if(!db) return false;
    auto c=db->conn;
    try {
        execute(c,"BEGIN IMMEDIATE");
        Statement(c,"DELETE FROM items WHERE listid=?").write(list.id);
        if(remove) {
            Statement(c,"DELETE FROM lists WHERE id=?").write(list.id);
        } else {
            Statement(c,"INSERT INTO lists(id,name) VALUES(?,?) ON CONFLICT(id) DO UPDATE SET name=excluded.name")
                .write(list.id,list.name);
            Statement item(c,"INSERT INTO items VALUES(?,?,?,?)");
            int seq=0;
            for(auto& r:list.rows) item.write(r.id,list.id,r.song,seq++);
        }
        execute(c,"COMMIT");
        return true;
    } catch(...) {
        sqlite3_exec(c,"ROLLBACK",nullptr,nullptr,nullptr);
        return false;
    }
}
bool Store::upsertSongs(const std::map<Id,Track>& changes,Id reset) {
    if(!db) return false;
    auto c=db->conn;
    try {
        execute(c,"BEGIN IMMEDIATE");
        Statement song(c,"INSERT INTO songs VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(id) DO UPDATE SET "
            "path=excluded.path,fileid=excluded.fileid,bytes=excluded.bytes,stamp=excluded.stamp,"
            "title=excluded.title,artist=excluded.artist,album=excluded.album,disk=excluded.disk,"
            "track=excluded.track,duration=excluded.duration");
        for(const auto& [id,t]:changes)
            song.write(id,t.path,t.fileId,t.size,t.stamp,t.title,t.artist,t.album,t.disk,t.number,t.ms,t.fav,t.lyrics,t.cp);
        if(reset) Statement(c,"UPDATE session SET position=0 WHERE active IN (SELECT id FROM queue WHERE song=?)").write(reset);
        execute(c,"COMMIT");
        return true;
    } catch(...) {
        sqlite3_exec(c,"ROLLBACK",nullptr,nullptr,nullptr);
        return false;
    }
}
namespace {
// Compare against the last committed snapshot. No changes to the snapshot on rollback.
void syncQueue(sqlite3* c,const Rows& old,const Rows& rows,bool known) {
    if(!known||rows.empty()) execute(c,"DELETE FROM queue");
    if(rows.empty()) return;
    if(known) {
        bool sameIds=old.size()==rows.size()&&std::equal(old.begin(),old.end(),rows.begin(),
            [](auto& a,auto& b){return a.id==b.id;});
        if(!sameIds) {
            Ids keep;
            for(const auto& r:rows) keep.insert(r.id);
            Statement remove(c,"DELETE FROM queue WHERE id=?");
            for(const auto& r:old) if(!keep.contains(r.id)) remove.write(r.id);
        }
    }
    Statement row(c,"INSERT INTO queue VALUES(?,?,?,?,?) ON CONFLICT(id) DO UPDATE SET "
        "song=excluded.song,seq=excluded.seq,rank=excluded.rank,reserved=excluded.reserved");
    for(size_t i=0;i<rows.size();++i) {
        const auto& r=rows[i];
        if(known&&i<old.size()&&old[i]==r) continue;
        row.write(r.id,r.song,Id(i),r.rank,r.reserved);
    }
}
void writePosition(sqlite3* c,const Queue& q) {
    Statement(c,"INSERT OR REPLACE INTO session VALUES(1,?,?,?,?,strftime('%s','now'))").write(
        q.current()?q.rows[q.at].id:0,q.pos,q.repeat,q.shuffled);
}
}
bool Store::removeSongs(const Ids& ids,const Library& after) {
    if(!db) return false;
    auto c=db->conn;
    try {
        Rows next=after.prefs.resume?after.queue.rows:Rows{};
        execute(c,"BEGIN IMMEDIATE");
        execute(c,"CREATE TEMP TABLE IF NOT EXISTS removed(id INTEGER PRIMARY KEY); DELETE FROM removed;");
        Statement mark(c,"INSERT INTO removed VALUES(?)");
        for(Id id:ids) mark.write(id);
        syncQueue(c,db->savedQueue,next,db->queueKnown);
        if(after.prefs.resume) writePosition(c,after.queue);
        else execute(c,"DELETE FROM session");
        execute(c,"DELETE FROM items WHERE song IN (SELECT id FROM removed);"
                  "DELETE FROM songs WHERE id IN (SELECT id FROM removed); DELETE FROM removed;COMMIT");
        db->savedQueue=move(next);db->queueKnown=true;
        return true;
    } catch(...) {
        sqlite3_exec(c,"ROLLBACK",nullptr,nullptr,nullptr);
        return false;
    }
}
bool Store::save(const Library& lib,int parts) {
    if(!db) return false;
    auto c=db->conn;
    try {
        execute(c,"BEGIN IMMEDIATE");
        auto& p=lib.prefs;
        auto& q=lib.queue;
        // Only mutations of the library or playback order touch row tables.
        if(parts&Catalog) {
            execute(c,"DELETE FROM queue; DELETE FROM items; DELETE FROM lists; DELETE FROM songs;");
            Statement song(c,"INSERT INTO songs VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
            for(auto& [id,t]:lib.songs) song.write(id,t.path,t.fileId,t.size,t.stamp,t.title,t.artist,t.album,
                t.disk,t.number,t.ms,t.fav,t.lyrics,t.cp);
            Statement list(c,"INSERT INTO lists VALUES(?,?)"),item(c,"INSERT INTO items VALUES(?,?,?,?)");
            for(auto& [id,l]:lib.lists) {
                list.write(id,l.name);
                int seq=0;
                for(auto& r:l.rows) item.write(r.id,id,r.song,seq++);
            }
            parts|=Session;
        }
        if(parts&Settings) writeSettings(c,p);
        std::optional<Rows> update;
        if(parts&Session) {
            const Rows empty;
            const auto& desired=p.resume?q.rows:empty;
            bool known=db->queueKnown&&!(parts&Catalog);
            if(!known||desired!=db->savedQueue) {
                update=desired;
                syncQueue(c,db->savedQueue,*update,known);
            }
            if(!p.resume) execute(c,"DELETE FROM session");
        }
        if((parts&(Session|Position))&&p.resume) writePosition(c,q);
        execute(c,"COMMIT");
        if(update) {db->savedQueue=move(*update);db->queueKnown=true;}
        return true;
    } catch(...) {
        sqlite3_exec(c,"ROLLBACK",nullptr,nullptr,nullptr);
        return false;
    }
}
}
