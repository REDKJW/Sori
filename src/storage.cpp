#include "theme.h"
#include <winsqlite/winsqlite3.h>
#include <shlobj.h>

namespace sori {
namespace {
struct DbError {};
void ok(int rc) { if(rc!=SQLITE_OK) throw DbError{}; }
void execute(sqlite3* db,const char* sql) { ok(sqlite3_exec(db,sql,nullptr,nullptr,nullptr)); }
struct Statement {
    sqlite3_stmt* s=nullptr;
    Statement(sqlite3* db,const char* sql) { ok(sqlite3_prepare_v2(db,sql,-1,&s,nullptr)); }
    ~Statement(){ sqlite3_finalize(s); }
    bool read() {
        int rc=sqlite3_step(s);
        if(rc==SQLITE_ROW) return true;
        if(rc!=SQLITE_DONE) throw DbError{};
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
void loadPlayback(sqlite3* db,PlaybackOptions& o) {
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
    }
}
const char schema[]=R"sql(
BEGIN IMMEDIATE;
CREATE TABLE songs(id INTEGER PRIMARY KEY,path TEXT,fileid TEXT UNIQUE,bytes INTEGER,stamp INTEGER,
 title TEXT,artist TEXT,album TEXT,disk INTEGER,track INTEGER,duration INTEGER,fav INTEGER,lyric TEXT,cp INTEGER);
CREATE TABLE lists(id INTEGER PRIMARY KEY,name TEXT);
CREATE TABLE items(id INTEGER PRIMARY KEY,listid INTEGER REFERENCES lists,song INTEGER REFERENCES songs,seq INTEGER);
CREATE TABLE prefs(id INTEGER PRIMARY KEY,dark INTEGER,muted INTEGER,volume INTEGER,resume INTEGER,paragraph INTEGER,device TEXT);
CREATE TABLE queue(id INTEGER PRIMARY KEY,song INTEGER REFERENCES songs,seq INTEGER,rank INTEGER,reserved INTEGER);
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
        lib.serial=max(lib.serial,id);
        lib.lists[id]={id,lists.str(1),{}};
    }
    Statement items(db,"SELECT * FROM items ORDER BY seq");
    while(items.read()) {
        Id id=items.number(0);
        lib.serial=max(lib.serial,id);
        lib.lists.at(items.number(1)).rows.push_back({id,items.number(2)});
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
    loadPlayback(db,lib.prefs.playback);
    lib.prefs.windowPosition=loadWindowPosition(db);
    Statement session(db,"SELECT * FROM session WHERE id=1");
    if(!lib.prefs.resume||!session.read()) return;
    auto& q=lib.queue;
    Statement rows(db,"SELECT * FROM queue ORDER BY seq");
    while(rows.read()) {
        q.rows.push_back({rows.number(0),rows.number(1),rows.number(3),rows.number(4)==1});
        q.serial=max(q.serial,rows.number(0));
    }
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
    bool created=false;
    ~Impl() { if(conn) sqlite3_close(conn); }
};
Store::Store()=default;
Store::~Store()=default;
void Store::limitPagesForTest() {
    execute(db->conn,"PRAGMA max_page_count=1");
}
bool Store::writable() const { return db!=nullptr; }
std::optional<WindowFrame> Store::windowFor(const Str& layout) {
    if(!db||layout.empty()) return {};
    try { return readFrame(db->conn,layout); }
    catch(const DbError&) { return {}; }
}
bool Store::open(const Str& path,Library& lib) {
    db.reset();
    if(path.empty()) return false;
    DWORD attrs=GetFileAttributesW(path.c_str());
    bool create=attrs==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND;
    if(!create&&(attrs&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_READONLY))) return false;
    try {
        auto temp=std::make_unique<Impl>();
        ok(sqlite3_open16(path.c_str(),&temp->conn));
        auto c=temp->conn;
        sqlite3_busy_timeout(c,750);
        execute(c,"PRAGMA trusted_schema=OFF; PRAGMA foreign_keys=ON; PRAGMA temp_store=MEMORY;");
        if(create) execute(c,schema);
        temp->created=create;
        Statement version(c,"PRAGMA user_version"),quick(c,"PRAGMA quick_check"),fk(c,"PRAGMA foreign_key_check");
        if(!version.read()||version.number(0)!=1||!quick.read()||quick.str(0)!=L"ok"||fk.read()) throw DbError{};
        Library staged;
        load(c,staged);
        lib=move(staged); db=move(temp);
        return true;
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
        if(parts&Session) {
            execute(c,"DELETE FROM session; DELETE FROM queue");
            if(p.resume) {
                Statement row(c,"INSERT INTO queue VALUES(?,?,?,?,?)");
                int seq=0;
                for(auto& r:q.rows) row.write(r.id,r.song,seq++,r.rank,r.reserved);
            }
        }
        if((parts&(Session|Position))&&p.resume) {
            Statement(c,"INSERT OR REPLACE INTO session VALUES(1,?,?,?,?,strftime('%s','now'))").write(
                q.current()?q.rows[q.at].id:0,q.pos,q.repeat,q.shuffled);
        }
        execute(c,"COMMIT"); return true;
    } catch(...) {
        sqlite3_exec(c,"ROLLBACK",nullptr,nullptr,nullptr);
        return false;
    }
}
}
