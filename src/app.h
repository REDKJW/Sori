#pragma once
#include "canvas.h"
#include <shellapi.h>
#include <shobjidl.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <commctrl.h>
#include <mfapi.h>
#include <functional>

namespace sori {
using Fn=std::function<void()>;
inline COLORREF colorRef(Color c) {return RGB(c>>16,(c>>8)&255,c&255);}
constexpr UINT Ready=WM_APP+1;
struct Worker {
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Fn> tasks, results;
    std::deque<std::pair<Id,Fn>> artwork;
    std::atomic<bool> quit=false;
    HWND hwnd=nullptr;
    std::thread thread;
    void start(HWND w) {
        hwnd=w;
        thread=std::thread([this]{
            CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            while(true) {
                std::unique_lock lock(mutex);
                wake.wait(lock,[&]{return quit||!tasks.empty()||!artwork.empty();});
                if(quit) break;
                Fn task;
                if(!tasks.empty()) {task=move(tasks.front());tasks.pop_front();}
                else {task=move(artwork.front().second);artwork.pop_front();}
                lock.unlock();
                task();
            }
            CoUninitialize();
        });
    }
    void submit(Fn f,bool soon=false) {
        std::lock_guard lock(mutex);
        if(soon) tasks.push_front(move(f)); else tasks.push_back(move(f));
        wake.notify_one();
    }
    void submitArt(Id id,Fn f,bool current) {
        std::lock_guard lock(mutex);
        if(current) artwork.emplace_front(id,move(f)); else artwork.emplace_back(id,move(f));
        wake.notify_one();
    }
    void pruneArt(const Ids& visible,Ids& pending) {
        std::lock_guard lock(mutex);
        std::erase_if(artwork,[&](const auto& job) {
            if(visible.contains(job.first)) return false;
            pending.erase(job.first);
            return true;
        });
    }
    void done(Fn f) {
        std::lock_guard lock(mutex);
        if(!quit) {results.push_back(move(f)); PostMessageW(hwnd,Ready,0,0);}
    }
    void process() {
        std::deque<Fn> batch;
        {std::lock_guard lock(mutex); batch.swap(results);}
        for(auto& f:batch) f();
    }
    ~Worker() {
        { std::lock_guard lock(mutex); quit=true; wake.notify_one(); }
        if(thread.joinable()) thread.join();
    }
};
enum class Page { Music, Favorites, Albums, Album, Lists, List, Now, Queue, Settings, Themes, Playback };
struct NumberSetting {
    int PlaybackOptions::*field;
    int low,high;
    const wchar_t* title;
    const wchar_t* description;
    const wchar_t* zero;
    wchar_t icon;
};
struct View {
    Page page=Page::Music;
    Str album,query;
    Id list=0, anchor=0;
    int sort=0;
    Ids selected;
    float scroll=0;
    Id top=0;
    float offset=0;
    bool global=true;
};
struct Hit {
    Box box; Str label; Fn fn;
    Id row=0;
    int drag=0;
    bool tooltip=true;
    Id target=0;
    int settingRow=-1; // Retain tab order even when the row is outside the viewport.
};
struct RowDrag {
    float x=0,y=0;
    Id row=0,list=0,playing=0;
    bool active=false;
    int slot=-1;
    Ids selected;
    Rows original;
};
struct BackgroundPress {
    float x,y;
    Id song,row;
};
struct App : Canvas {
    HWND hwnd=nullptr,edit=nullptr;
    HFONT editFont=nullptr;
    HBRUSH editBg=nullptr;
    ComPtr<ID2D1HwndRenderTarget> target;
    Store store;
    Library lib;
    Queue& q=lib.queue;
    Prefs& prefs=lib.prefs;
    Player player;
    Segment segment;
    int rateIndex=normalRate,rateChoice=-1;
    Box rateButton;
    void setRate(int index);
    void ratePicker();
    enum State { Stopped,Preparing,Playing,Paused,Failure } state=Stopped;
    bool automatic=false, deviceLost=false;
    Ids failed,missing;
    Str problem;
    std::map<Id,Art> covers;
    Ids fetching,visibleArt;
    std::map<Id,ULONGLONG> retryArt;
    std::map<Id,ULONGLONG> lastArtUse;
    ULONGLONG artClock=0;
    std::map<Id,unsigned> revisions;
    Words words;
    Str lyricError;
    Id hiddenLyrics=0;
    unsigned lyricToken=0;
    bool follow=true;
    float lyricScroll=0,lyricMax=0,lastWidth=0;
    vector<float> lyricHeights;
    View v;
    vector<View> history;
    Rows visible;
    vector<Str> albums;
    vector<Id> lists;
    float scale=1,W=0,H=0,pad=0,barY=0,listY=0,rowH=0,limit=0,mouseX=-1,mouseY=-1;
    int focus=-1,drag=0,pressed=-1;
    Hit pressedHit;
    std::optional<RowDrag> rowDrag;
    void updateRowDrag(bool scroll=false);
    void dropRows(RowDrag moveRows);
    void cancelRowDrag();
    Page pressedPage=Page::Music;
    Id pressedSong=0;
    float scrollGrab=0;
    Id seekDraft=0;
    Box dragBox,editBox;
    Box nameBox() const {return {W/2-184,H/2-22,368,24};}
    bool editBusy=false;
    vector<Hit> hits;
    // Non-interactive content blocks the background click without adding tab stops.
    vector<Box> nowContent;
    Box nowBody;
    std::optional<BackgroundPress> backgroundPress;
    Str notice,details;
    ULONGLONG noticeEnd=0,lastSave=0,hoverSince=0;
    int inFlight=0, volumeBefore=0;
    bool sessionDirty=false,closePending=false;
    bool modal=false,closing=false,closeDeferred=false,readyDeferred=false;
    int dialogDepth=0;
    Str fatalError;
    struct NativeDialog {
        App& owner;
        explicit NativeDialog(App& a):owner(a) { ++owner.dialogDepth; }
        ~NativeDialog();
        NativeDialog(const NativeDialog&)=delete;
    };
    vector<Str> pickFiles(bool lyrics=false,bool multiple=true,bool theme=false);
    int message(const Str& content,const Str& title,UINT flags);
    ULONGLONG displayChangeDue=0;
    bool restoringWindow=false,interactiveMove=false;
    Str prompt;
    std::optional<NumberSetting> editingNumber;
    bool invalidNumber=false;
    std::function<void(Str)> onName;
    vector<Device> outputs;
    vector<Str> savedThemes;
    Style candidate;
    Bytes pendingTheme;
    Str themeError;
    unsigned themeToken=0;
    bool themeBusy=false;
    int themeFirst=0;
    Worker worker;

    ~App();
    Str databasePath;
    void open(HWND window);
    void loadLibraryState();
    void retryLibrary();
    void updateEditFont();
    void theme(Style style={});
    void restoreTheme();
    void setMode(int mode);
    void syncSystemTheme(bool dark);
    void syncSystemTheme();
    void pickEq();
    void setEffects(int eq,bool normalize);
    void chooseTheme(int index);
    void previewThemeFile(const Str& path);
    void requestTheme(const Str& path,const Str& stored);
    void leaveThemes();
    void applySelection();
    void themePage();
    void themePreview(Box b);
    int themeRows() const;
    void drawPlay(Box b,bool pause,bool hover,const Theme& palette);
    void refresh(){if(hwnd) InvalidateRect(hwnd,nullptr,FALSE);}
    void note(Str message,Str detail={},int ms=4800);
    void show(const Str& message,UINT flags=MB_ICONINFORMATION);
    bool confirm(const Str& message,const Str& title);
    void processPlayback();
    void tick();
    bool commitQueue(Queue next);
    void loadArt(Id id);
    void loadLyrics();
    void attachLyrics();
    void import(vector<Str> paths);
    void relink(Id id);
    bool save(int parts,bool silent=false);
    bool commit(Library&& next,int parts);
    bool commitTrackPrefs(Track next);
    bool commitPlaylist(Playlist next,bool remove=false);
    void setGain(){player.effects=prefs.eq|(prefs.normalize?8:0);player.gain=prefs.muted?0:prefs.volume;}
    bool sounding() const {return state==Preparing||state==Playing;}
    Track* song(){return q.current()?&lib.songs.at(q.current()):nullptr;}
    void prepare(bool automatic=false);
    void changed(bool play,bool autoNext=false,bool paused=false);
    void pause();
    void stop();
    void toggle();
    void markSegment();
    void clearSegment();
    void seek(Id pos);
    void jump(int seconds);
    void advance(bool natural=false,bool skip=false);
    void previous();
    void startRow(Id row);
    void eraseRows();
    void reserve();
    void moveRows(int dir);
    void favorite(Id id);
    void addTo(Id list,Rows selected);
    void listName(Id id,Rows selected={});
    void openInput(Str initial);
    void closeInput(bool apply);
    bool setPlayback(PlaybackOptions next);
    void editNumber(const NumberSetting& setting);
    void playbackPage();
    void menu(Id row,bool listOnly=false);
    void albumPage(const Str& name);
    void pickDevice();
    void rebuild(bool reset=false);
    void remember();
    void go(Page page,Id id=0,Str album={});
    void back();
    void changeSort(int col);
    void select(Id id,bool ctrl=false,bool shift=false);
    Rows selection() const;
    void reveal(Id row);
    void updateEdit(bool setText);
    void key(UINT vk,bool shift,bool ctrl);
    bool rowsPage() const {
        return v.page==Page::Music||v.page==Page::Favorites||v.page==Page::Album||v.page==Page::List||v.page==Page::Queue;
    }
    Id songId(Id row) const {
        int i=indexOf(visible,row);
        return i<0?0:visible[i].song;
    }
    void layout();
    void draw();
    void paint();
    void header();
    void browser();
    void lines();
    void now();
    bool settingsPage() const {return v.page==Page::Settings||v.page==Page::Playback;}
    float settingsTop() const {return (H<535?56.f:83.f)+(store.writable()?0:24);}
    float settingsBottom() const {return barY-8;}
    void layoutSettings();
    void layoutPlayback();
    void finishSettingsList(size_t first);
    void revealSetting(int index);
    void settings();
    void resetWindowSize();
    void switchMark(float x,float y,bool on);
    void controls();
    void empty(Str title,Str subtitle,Str action,Fn fn);
    void inputLayer();
    void lyricsPanel(Box b);
    Hit& hit(Box b,Str tip,Fn fn,Id row=0,int slider=0);
    bool backgroundAt(float x,float y) const;
    int which(float x,float y) const;
    void button(Box b,Str label,Fn fn,int mode=0,wchar_t glyph=0);
    void glyph(Box b,wchar_t code,Str tip,Fn fn,bool active=false,int size=18,Part part=Part::Icon,
               const BarPaint* bar=nullptr);
    void slider(Box b,float fraction,int type,Str tip,const Theme& palette);
    void scrollBar(float top,float bottom,float offset,float maximum,int kind);
    void mouse(UINT msg,float x,float y);
    void wheel(float amount);
    void slide(float x,float y,bool finish);
};
struct Display;
void restoreDisplays(App& app,const vector<Display>& screens);
HWND createPlayerWindow(App& app,HINSTANCE instance,const Str& database);
vector<Str> chooseFiles(HWND hwnd,bool lyrics=false,bool multiple=true,bool theme=false);
}
