#pragma once
#include <windows.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace sori {
using Microsoft::WRL::ComPtr;
using Str = std::wstring;
using Id = long long;
using Bytes = std::vector<BYTE>;
using std::vector, std::move, std::to_wstring, std::min, std::max, std::clamp;
struct Error { Str why; };
inline void check(HRESULT hr, const wchar_t* msg) { if (FAILED(hr)) throw Error{msg}; }
inline Str nameOf(const Str& p) { return p.substr(p.find_last_of(L"\\/")+1); }
inline Str clockText(Id ms) {
    wchar_t b[40]; swprintf_s(b,L"%lld:%02lld",ms/60000,ms/1000%60); return b;
}
inline Str lower(Str s) { if(!s.empty()) CharLowerBuffW(s.data(),DWORD(s.size())); return s; }
inline Str trim(Str s) {
    const auto a=s.find_first_not_of(L" \r\n\t");
    return a==Str::npos ? L"" : s.substr(a,s.find_last_not_of(L" \r\n\t")-a+1);
}
struct Image {
    UINT w=0,h=0;
    Bytes pixels; // premultiplied BGRA
};
using Art=std::shared_ptr<Image>;
struct Track {
    Id id=0;
    Str path, fileId;
    Id size=0, stamp=0;
    Str title, artist, album;
    int disk=0, number=0;
    Id ms=0;
    bool fav=false;
    Str lyrics;
    int cp=0;
    Str albumName() const { return album.empty()?L"알 수 없는 앨범":album; }
    Str artistName() const { return artist.empty()?L"알 수 없는 아티스트":artist; }
    bool matches(const Str& word) const {
        return word.empty() || lower(title+L" "+artist+L" "+album).find(word)!=Str::npos;
    }
};
enum class Format { Mp3,Flac,Wav,M4a,Aac,Ogg,Opus,Unknown };
Format audioType(const Str& path);
Str audioLabel(const Str& path);
enum class FileKind { Audio, Lyrics, Theme };
struct File {
    HANDLE h=INVALID_HANDLE_VALUE;
    Str key;
    Format format=Format::Unknown;
    bool opus=false;
    Id audioStart=0;
    std::mutex streamGuard;
    int frameSamples=0,frameRate=0;
    void validateAudio();
    Id size=0, stamp=0;
    File(const Str& path,FileKind kind=FileKind::Audio);
    ~File() { if(h!=INVALID_HANDLE_VALUE) CloseHandle(h); }
    File(const File&)=delete;
    bool same(const Track& t) const { return t.fileId==key && t.size==size && t.stamp==stamp; }
    Bytes read(Id at, size_t count);
    void validateMp3();
};
struct Line { Id ms; Str text; };
struct Words {
    vector<Line> lines;
    vector<Id> times;
    Id current(Id ms) const {
        auto it=std::upper_bound(times.begin(),times.end(),ms);
        return it==times.begin()?-1:*std::prev(it);
    }
};
Words embeddedWords(const Track&);
Words parseLyrics(const Str& path, int cp);
Track inspect(const Str& path);
Art cover(const Track& t, UINT size);
Art decodeImage(Bytes& data,UINT longestSide);
Id probe(const std::shared_ptr<File>& file);
struct Row {
    Id id=0, song=0, rank=0;
    bool reserved=false;
    bool operator==(const Row&) const=default;
};
using Rows=vector<Row>;
using Ids=std::set<Id>;
struct Playlist { Id id=0; Str name; Rows rows; };
inline int indexOf(const Rows& rows,Id id) {
    auto it=std::find_if(rows.begin(),rows.end(),[=](auto& r){return r.id==id;});
    return it==rows.end()?-1:int(it-rows.begin());
}
inline void shiftRows(Rows& r,const Ids& sel,int dir) {
    if(dir<0) {
        for(size_t i=1;i<r.size();i++) if(sel.contains(r[i].id)&&!sel.contains(r[i-1].id)) std::swap(r[i-1],r[i]);
    } else {
        for(int i=int(r.size())-2;i>=0;--i) if(sel.contains(r[i].id)&&!sel.contains(r[i+1].id)) std::swap(r[i],r[i+1]);
    }
}
struct PlaybackOptions {
    static constexpr int maxJump=600,maxRestart=60;
    int left=5,right=5,up=0,down=0;
    int volumeStep=5,restartAfter=3;
    bool showJumps=false,stopOnBlank=false;
    bool operator==(const PlaybackOptions&) const=default;
};
struct Queue {
    Rows rows;
    int at=-1, repeat=0;
    bool shuffled=false;
    Id pos=0, serial=0;
    Id current() const { return at>=0 && at<int(rows.size())?rows[at].song:0; }
    int afterBookings() const {
        int k=at+1;
        while(k<int(rows.size())&&rows[k].reserved) ++k;
        return k;
    }
    // Booking labels and the insertion point must describe the same contiguous block.
    void normalizeBookings() {
        if(!current()) {
            for(auto& r:rows) r.reserved=false;
            return;
        }
        for(int i=0;i<=at;++i) rows[i].reserved=false;
        auto first=rows.begin()+at+1;
        auto booked=[](const Row& r){return r.reserved;};
        if(!std::is_partitioned(first,rows.end(),booked)) std::stable_partition(first,rows.end(),booked);
    }
    void finishMove(Id playing) {
        at=indexOf(rows,playing);
        normalizeBookings();
        // While shuffled, an edit belongs to this play order only.
        if(!shuffled) {
            Id rank=0;
            for(auto& r:rows) r.rank=++rank;
        }
    }
    void order() {
        auto start=rows.begin()+afterBookings();
        if(shuffled) {
            static thread_local std::mt19937 rng{std::random_device{}()};
            std::shuffle(start,rows.end(),rng);
        } else std::stable_sort(start,rows.end(),[](auto& a,auto& b){return a.rank<b.rank;});
    }
    void start(const Rows& view,int startAt) {
        rows.clear(); serial=pos=0; at=startAt;
        for(auto& r:view) rows.push_back({++serial,r.song,serial,false});
        if(shuffled) order();
    }
    void reserve(const Rows& extra) {
        int k=afterBookings();
        for(auto& r:extra) {
            rows.insert(rows.begin()+k++,Row{++serial,r.song,serial,true});
        }
        if(at<0&&!rows.empty()) { at=0; rows[0].reserved=false; }
    }
    void select(int i) {
        bool backward=i<at;
        at=i; pos=0;
        if(backward) normalizeBookings();
        else for(int j=0;j<=at;++j) rows[j].reserved=false;
    }
    bool next(bool natural) {
        pos=0;
        if(!current()) return false;
        if(natural && repeat==2) return true;
        if(at+1<int(rows.size())) select(at+1);
        else if(repeat==1) {
            if(shuffled) {
                at=-1; order();
            }
            select(0);
        } else return false;
        return true;
    }
    bool previous(int restartAfter=PlaybackOptions{}.restartAfter) {
        if(!current()) return false;
        if(at>0&&(!restartAfter||pos<restartAfter*1000LL)) select(at-1);
        pos=0; return true;
    }
    // Keep the current row by identity unless it was explicitly removed.
    bool erase(const Ids& removed) {
        const bool active=current()!=0;
        const bool changed=active&&removed.contains(rows[at].id);
        int n=0;
        for(int i=0;i<at;i++) if(!removed.contains(rows[i].id)) ++n;
        std::erase_if(rows,[&](const Row& r){return removed.contains(r.id);});
        at=active&&n<int(rows.size())?n:-1;
        if(changed) { pos=0; if(at>=0) rows[at].reserved=false; }
        return changed;
    }
};
struct WindowFrame {
    LONG x,y,width=0,height=0;
    Str layout;
};
inline constexpr const wchar_t* eqNames[]{L"꺼짐",L"저음 강조",L"보컬 강조",L"음성 선명하게",L"고음 강조",L"부드럽게"};
struct Prefs {
    bool dark=true, muted=false, resume=false, paragraph=false;
    int volume=65, baseMode=-1, eq=0;
    bool normalize=false;
    Str device;
    PlaybackOptions playback;
    std::optional<WindowFrame> windowPosition;
};
struct Library {
    std::map<Id,Track> songs;
    std::map<Id,Playlist> lists;
    Queue queue;
    Prefs prefs;
    Id serial=0;
    Id newId() { return ++serial; }
    Id known(const Track& t) const {
        for(auto& [id,s]:songs) if(s.fileId==t.fileId || !_wcsicmp(s.path.c_str(),t.path.c_str())) return id;
        return 0;
    }
    int affected(const Ids& ids) const {
        int n=0;
        for(auto& [_,l]:lists) if(std::any_of(l.rows.begin(),l.rows.end(),[&](auto& r){return ids.contains(r.song);})) ++n;
        return n;
    }
    bool forget(const Ids& ids) {
        for(auto id:ids) songs.erase(id);
        for(auto& [_,l]:lists) std::erase_if(l.rows,[&](auto& r){return ids.contains(r.song);});
        Ids remove;
        for(auto& r:queue.rows) if(ids.contains(r.song)) remove.insert(r.id);
        return queue.erase(remove);
    }
};
struct Device { Str id,name; };
vector<Device> devices();
struct Event {
    enum Kind { Started,Ended,Failed,Detached } kind;
    unsigned generation;
    Str message;
};
struct Segment {
    Id a=-1,b=-1; // Track-relative milliseconds. B is exclusive.
    bool active() const {return a>=0&&b>a;}
    bool contains(Id pos) const {return active()&&a<=pos&&pos<b;}
};
struct PlaybackRate { int percent; const wchar_t* label; };
inline constexpr PlaybackRate playbackRates[]{
    {50,L"0.5×"},{75,L"0.75×"},{100,L"1×"},{125,L"1.25×"},{150,L"1.5×"},{200,L"2×"},{250,L"2.5×"},{300,L"3×"}
};
inline constexpr int rateCount=int(std::size(playbackRates));
inline constexpr int normalRate=2;
class Player {
    friend struct PlayerTest;
    struct Request { unsigned gen; Track song; Str device; Id from; Segment segment; int percent; };
    std::thread thread;
    std::mutex mutex;
    std::condition_variable wake;
    std::optional<Request> pending;
    std::deque<Event> events;
    bool quitting=false;
    std::atomic<unsigned> epoch=0;
    void run();
    void render(const Request&);
    void post(Event e);
public:
    std::atomic<int> gain=65,effects=0;
    std::atomic<Id> position=0;
    Player();
    ~Player();
    void play(const Track&,const Str&,Id,Segment segment,int rateIndex);
    void stop();
    std::optional<Event> pop();
};
class Store {
    struct Impl;
    std::unique_ptr<Impl> db;
public:
    Store();
    ~Store();
    bool open(const Str& path,Library&);
    bool writable() const;
    bool busy() const;
    bool upsertSongs(const std::map<Id,Track>& changes,Id reset=0);
    bool removeSongs(const Ids& ids,const Library& after);
    bool updateShellIcon(const Str& fingerprint);
    enum Part { Catalog=1, Settings=2, Session=4, Position=8, All=7 };
    bool save(const Library&,int parts);
    bool saveTrackPrefs(const Track&);
    bool savePlaylist(const Playlist&,bool remove);
    std::optional<WindowFrame> windowFor(const Str& layout);
    vector<Str> themeNames(Str& active);
    Bytes themeData(const Str& name);
    bool applyTheme(const Prefs&,const Str& custom,const Bytes& data);
    bool removeTheme(const Str& name);
    friend struct StoreTest;
private:
    void limitPagesForTest();
    bool locked=false;
};
Str dataPath();
}
