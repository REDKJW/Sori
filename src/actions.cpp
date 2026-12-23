#include "app.h"

namespace sori {
App::~App() {
    if(hwnd) DestroyWindow(hwnd);
    if(editBg) DeleteObject(editBg);
    if(editFont) DeleteObject(editFont);
}
void App::updateEditFont() {
    if(!edit) return;
    auto next=CreateFontW(-int(15*scale),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,skin->editFamily.c_str());
    if(!next) return;
    auto old=editFont;
    editFont=next;
    SendMessageW(edit,WM_SETFONT,WPARAM(editFont),TRUE);
    if(old) DeleteObject(old);
}
void App::theme(Style style) {
    auto next=style?style:builtin(prefs.dark);
    bool changedFont=wcscmp(skin->textFamily(),next->textFamily())!=0;
    skin=next;
    c=skin->colors;
    pictures.clear();
    fonts.clear();
    if(changedFont) {
        lyricHeights.clear();
        updateEditFont();
    }
    if(!hwnd) return;
    BOOL dark=prefs.dark;
    DwmSetWindowAttribute(hwnd,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    if(editBg) DeleteObject(editBg);
    editBg=CreateSolidBrush(colorRef(c.field));
    InvalidateRect(edit,nullptr,TRUE);refresh();
}
vector<Str> chooseFiles(HWND hwnd,bool lyrics,bool multiple,bool theme) {
    vector<Str> result;
    ComPtr<IFileOpenDialog> dlg;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dlg)))) return result;
    DWORD flags=0;
    dlg->GetOptions(&flags);
    dlg->SetOptions(flags|FOS_FORCEFILESYSTEM|FOS_FILEMUSTEXIST|FOS_NOCHANGEDIR|FOS_DONTADDTORECENT|
        FOS_NODEREFERENCELINKS|(multiple?FOS_ALLOWMULTISELECT:0));
    COMDLG_FILTERSPEC spec=theme?COMDLG_FILTERSPEC{L"Sori 테마 (*.soritheme)",L"*.soritheme"}:
        lyrics?COMDLG_FILTERSPEC{L"로컬 가사 (LRC, TXT)",L"*.lrc;*.txt"}:
        COMDLG_FILTERSPEC{L"음원 파일",L"*.mp3;*.flac;*.wav;*.m4a;*.aac;*.ogg;*.opus"};
    dlg->SetFileTypes(1,&spec);
    dlg->SetTitle(theme?L"테마 불러오기":lyrics?L"가사 파일 연결":multiple?L"음원 파일 추가":L"음원 다시 연결");
    if(FAILED(dlg->Show(hwnd))) return result;
    ComPtr<IShellItemArray> items;
    if(FAILED(dlg->GetResults(&items))) return result;
    DWORD n=0; items->GetCount(&n);
    for(DWORD i=0;i<n;++i) {
        ComPtr<IShellItem> item; PWSTR path=nullptr;
        if(SUCCEEDED(items->GetItemAt(i,&item))&&SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&path))) {
            result.emplace_back(path); CoTaskMemFree(path);
        }
    }
    return result;
}
void App::note(Str message,Str detail,int ms) {
    notice=move(message); details=move(detail);
    noticeEnd=GetTickCount64()+ms; refresh();
}
App::NativeDialog::~NativeDialog() {
    if(--owner.dialogDepth||!owner.hwnd) return;
    if(owner.closeDeferred) {
        owner.closeDeferred=false;
        PostMessageW(owner.hwnd,WM_CLOSE,0,0);
    }
    if(owner.readyDeferred) {
        owner.readyDeferred=false;
        PostMessageW(owner.hwnd,Ready,0,0);
    }
}
vector<Str> App::pickFiles(bool lyrics,bool multiple,bool theme) {
    if(closePending) return {};
    NativeDialog dialog(*this);
    auto paths=chooseFiles(hwnd,lyrics,multiple,theme);
    return closePending?vector<Str>{}:move(paths);
}
int App::message(const Str& content,const Str& title,UINT flags) {
    if(closePending) return IDCANCEL;
    NativeDialog dialog(*this);
    auto result=MessageBoxW(hwnd,content.c_str(),title.c_str(),flags);
    return closePending?IDCANCEL:result;
}
void App::show(const Str& content,UINT flags) {
    message(content,L"Sori  ·  로컬 오디오 플레이어",flags|MB_OK);
}
bool App::confirm(const Str& msg,const Str& title) {
    return message(msg,title,MB_ICONQUESTION|MB_OKCANCEL|MB_DEFBUTTON2)==IDOK;
}
bool App::save(int parts,bool silent) {
    if(!store.writable()) return true; // explicit temporary mode
    if(!(parts&(Store::Catalog|Store::Settings))&&!prefs.resume) return true;
    if(sessionDirty) parts|=Store::Session;
    if(store.save(lib,parts)) {
        sessionDirty=false;
        if(parts&(Store::Session|Store::Position)) lastSave=GetTickCount64();
        return true;
    }
    if(parts&Store::Session) sessionDirty=true;
    if(!silent) note(L"저장하지 못했습니다. 설정에서 다시 저장하세요.",{},10000);
    return false;
}
bool App::commit(Library&& next,int parts) {
    if(sessionDirty) parts|=Store::Session;
    if(store.writable()&&!store.save(next,parts)) {
        note(L"저장하지 못했습니다. 변경 전 상태를 유지합니다. 다시 시도하세요.",{},9000); return false;
    }
    sessionDirty=false;
    lib=move(next); setGain(); refresh(); return true;
}
bool App::commitTrackPrefs(Track next) {
    if(store.writable()&&!store.saveTrackPrefs(next)) {
        note(L"곡 설정을 저장하지 못했습니다. 변경 전 상태를 유지합니다.",{},9000);
        return false;
    }
    lib.songs.at(next.id)=move(next);
    refresh();
    return true;
}
bool App::commitPlaylist(Playlist next,bool remove) {
    if(store.writable()&&!store.savePlaylist(next,remove)) {
        note(L"플레이리스트를 저장하지 못했습니다. 변경 전 상태를 유지합니다.",{},9000);
        return false;
    }
    if(remove) lib.lists.erase(next.id);
    else {
        lib.serial=max(lib.serial,next.id);
        for(auto& row:next.rows) lib.serial=max(lib.serial,row.id);
        lib.lists[next.id]=move(next);
    }
    refresh();
    return true;
}
void App::loadArt(Id id) {
    if(!id) return;
    visibleArt.insert(id);
    if(covers.contains(id)) {lastArtUse[id]=++artClock;return;}
    if(fetching.contains(id)) return;
    if(auto it=retryArt.find(id);it!=retryArt.end()) {
        if(GetTickCount64()<it->second) return;
        retryArt.erase(it);
    }
    auto t=lib.songs.at(id); fetching.insert(id);
    worker.submitArt(id,[this,t,rev=revisions[id]]{
        Art a;
        bool failedRead=false;
        try { a=cover(t,480); } catch(...) {failedRead=true;}
        worker.done([this,id=t.id,rev,a,failedRead]{
            if(rev!=revisions[id]) return;
            fetching.erase(id);
            if(!lib.songs.contains(id)) return;
            if(failedRead) {
                retryArt[id]=GetTickCount64()+2500;
                return;
            }
            // Evict one old cover, preserving the current track and visible rows.
            while(covers.size()>=80) {
                Id victim=0;
                for(auto& [key,image]:covers)
                    if(key!=q.current()&&!visibleArt.contains(key)&&
                       (!victim||lastArtUse[key]<lastArtUse[victim])) victim=key;
                if(!victim) break;
                covers.erase(victim); bitmaps.erase(victim); lastArtUse.erase(victim);
            }
            covers[id]=a; lastArtUse[id]=++artClock;
            refresh();
        });
    },id==q.current());
}
void App::loadLyrics() {
    ++lyricToken; words={}; lyricError.clear(); lyricHeights.clear(); follow=true; lyricScroll=0;
    if(hiddenLyrics!=q.current()) hiddenLyrics=0;
    if(!song()) return;
    worker.submit([this,t=*song(),token=lyricToken]{
        Words w; Str error;
        if(!t.lyrics.empty()) {
            try { w=parseLyrics(t.lyrics,t.cp); } catch(Error& e) { error=e.why; }
        }
        if(w.lines.empty()) {
            try { w=embeddedWords(t); } catch(const Error&) {}
        }
        worker.done([this,token,w=move(w),error]() mutable {
            if(token!=lyricToken) return;
            words=move(w); lyricError=error; refresh();
        });
    },true);
}
void App::attachLyrics() {
    auto id=q.current();
    if(!id) return;
    auto paths=pickFiles(true,false);
    if(paths.empty()) return;
    int cp=0;
    while(true) {
        Str error,preview;
        try {
            auto w=parseLyrics(paths[0],cp);
            for(auto& l:w.lines) {
                if(l.ms>=0) preview+=L"["+clockText(l.ms)+L"]  ";
                preview+=l.text.substr(0,75)+L"\r\n";
                if(preview.size()>300 || std::count(preview.begin(),preview.end(),L'\n')>=7) break;
            }
        } catch(Error& e) {error=e.why;}
        Str encoding=cp==949?L"한국어 CP949":L"자동 감지 (UTF-8 / UTF-16)";
        Str msg=encoding+L"\n\n"+(error.empty()?preview:error)+L"\n\n";
        if(!error.empty()) {
            if(cp==949) {show(error,MB_ICONWARNING); return;}
            if(!confirm(msg+L"CP949로 다시 읽으시겠습니까?",L"가사 미리보기")) return;
            cp=949; continue;
        }
        int result=message((msg+L"예  ·  이 가사 연결\n아니요  ·  "+
            (cp?L"자동 감지":L"CP949")+L"로 미리보기\n취소  ·  기존 연결 유지").c_str(),L"가사 미리보기",MB_YESNOCANCEL);
        if(result!=IDYES&&result!=IDNO) return;
        if(result==IDNO) {cp=cp?0:949; continue;}
        if(!lib.songs.contains(id)) return;
        auto t=lib.songs.at(id); t.lyrics=paths[0]; t.cp=cp;
        if(commitTrackPrefs(move(t))&&q.current()==id) {hiddenLyrics=0;loadLyrics();}
        return;
    }
}
void App::import(vector<Str> files) {
    if(files.empty()) return;
    ++inFlight; refresh();
    worker.submit([this,files=move(files)] {
        vector<Track> batch;
        vector<Str> errors;
        for(auto& path:files) {
            if(worker.quit) return;
            try { batch.push_back(inspect(path)); }
            catch(Error& e) {errors.push_back(nameOf(path)+L"  ·  "+e.why);}
            catch(...) {errors.push_back(nameOf(path));}
        }
        worker.done([this,batch=move(batch),errors=move(errors)]() mutable {
            --inFlight;
            Id serial=lib.serial;
            std::map<Id,Track> additions;
            int duplicate=0,added=0;
            std::map<Str,Id> ids,paths;
            for(auto& [id,s]:lib.songs) {ids[s.fileId]=id; paths[lower(s.path)]=id;}
            for(auto& t:batch) {
                if(auto it=ids.find(t.fileId);it!=ids.end()) {
                    auto& old=lib.songs.contains(it->second)?lib.songs.at(it->second):additions.at(it->second);
                    if(t.stamp!=old.stamp||t.size!=old.size) errors.push_back(nameOf(t.path)+L"  ·  변경된 파일입니다. 다시 연결하세요.");
                    else ++duplicate;
                    continue;
                }
                if(paths.contains(lower(t.path))) {errors.push_back(nameOf(t.path)+L"  ·  다른 파일로 교체되었습니다. 다시 연결하세요."); continue;}
                t.id=++serial; ids[t.fileId]=t.id; paths[lower(t.path)]=t.id;
                additions.emplace(t.id,move(t)); ++added;
            }
            if(added&&store.writable()&&!store.upsertSongs(additions)) {
                note(L"추가한 곡을 저장하지 못했습니다. 기존 보관함을 유지합니다.",{},9000);return;
            }
            lib.songs.merge(additions);lib.serial=serial;
            Str summary=to_wstring(added)+L"곡 추가  ·  중복 "+to_wstring(duplicate)+L"  ·  읽기 실패 "+to_wstring(errors.size());
            Str detail;
            for(auto& s:errors) detail+=s+L"\r\n";
            if(!errors.empty()) summary+=L"    "+errors.front().substr(0,40);
            note(summary,detail,errors.empty()?4000:15000);
            rebuild();
        });
    });
}
void App::relink(Id id) {
    auto path=pickFiles(false,false);
    if(path.empty()||!lib.songs.contains(id)) return;
    try {
        auto t=inspect(path.front());
        for(auto& [k,s]:lib.songs) if(k!=id&&(s.fileId==t.fileId||lower(s.path)==lower(t.path))) {
            show(L"이미 보관함의 다른 곡에 연결된 파일입니다."); return;
        }
        auto old=lib.songs.at(id);
        bool different=old.fileId!=t.fileId||old.size!=t.size||old.stamp!=t.stamp;
        Str msg=L"기존   "+old.title+L"  ·  "+clockText(old.ms)+L"\n"+old.path+
            L"\n\n선택   "+t.title+L"  ·  "+clockText(t.ms)+L"\n"+t.path+L"\n\n"+
            (different?L"다른 파일이거나 내용이 바뀌었습니다. 재생 위치가 초기화됩니다.":L"동일한 파일입니다.")+L"\n이 파일을 연결할까요?";
        if(!confirm(msg,L"음원 다시 연결")) return;
        t.id=id; t.fav=old.fav; t.lyrics=old.lyrics; t.cp=old.cp;
        if(store.writable()&&!store.upsertSongs({{id,t}},different?id:0)) {
            note(L"음원 변경을 저장하지 못했습니다. 기존 연결을 유지합니다.",{},9000);return;
        }
        lib.songs.at(id)=move(t);
        if(id==q.current()&&different) q.pos=0;
        missing.erase(id); retryArt.erase(id); ++revisions[id]; lastArtUse.erase(id); covers.erase(id); bitmaps.erase(id); fetching.erase(id);
        if(id==q.current()) changed(false,false,true);
        rebuild(); note(L"음원 연결을 변경했습니다.");
    } catch(Error& e) { show(e.why,MB_ICONWARNING); }
}
void App::prepare(bool autoNext) {
    if(!song()) return;
    if(prefs.device.empty()||deviceLost) {
        outputs=devices();
        if(deviceLost||outputs.empty()) {
            state=Paused; problem=L"설정에서 출력 장치를 선택하세요."; note(problem); return;
        }
        prefs.device=outputs.front().id;
        save(Store::Settings);
    }
    automatic=autoNext; state=Preparing; problem.clear();
    if(segment.active()&&!segment.contains(q.pos)) q.pos=segment.a;
    setGain(); player.play(*song(),prefs.device,q.pos,segment,rateIndex);
    refresh();
}
void App::changed(bool play,bool autoNext,bool paused) {
    segment={};
    backgroundPress.reset();
    if(drag==1) {drag=0; pressed=-1; ReleaseCapture();}
    player.stop(); state=paused&&song()?Paused:Stopped; problem.clear();
    if(!autoNext) failed.clear();
    loadLyrics(); loadArt(q.current());
    save(Store::Session);
    if(v.page==Page::Queue) rebuild();
    if(play) prepare(autoNext);
    refresh();
}
void App::setRate(int index) {
    rateChoice=-1;
    focus=-1;
    pressed=-1;
    if(index>=0&&index<rateCount&&index!=rateIndex) {
        rateIndex=index;
        if(sounding()&&song()) {
            q.pos=player.position.load();
            prepare(automatic);
        }
    }
    refresh();
}
void App::pause() {
    if(!sounding()) return;
    if(state==Playing) q.pos=player.position;
    player.stop(); state=Paused; save(Store::Position); refresh();
}
void App::stop() {
    segment={};
    player.stop(); state=Stopped; q.pos=0; failed.clear(); problem.clear();
    save(Store::Position); refresh();
}
void App::toggle() {
    if(sounding()) {pause();return;}
    if(!song()) {
        if(!visible.empty()) startRow(v.anchor&&indexOf(visible,v.anchor)>=0?v.anchor:visible.front().id);
        else if(!q.rows.empty()) {q.select(0); changed(true);}
        else if(lib.songs.empty()) import(pickFiles());
        else go(Page::Music);
        return;
    }
    if(song()->ms&&q.pos>=song()->ms) q.pos=0;
    failed.clear(); prepare();
}
void App::clearSegment() {
    bool resume=segment.active()&&sounding();
    segment={};
    if(resume) {
        q.pos=player.position;
        prepare();
    }
    refresh();
}
void App::markSegment() {
    if(drag==1) return;
    if(!song()) {note(L"구간을 반복할 곡을 먼저 선택하세요.");return;}
    if(segment.active()) {clearSegment();return;}
    // Audio can already be moving before the next UI tick consumes Started.
    Id pos=sounding()?player.position.load():q.pos;
    if(song()->ms) pos=min(pos,song()->ms);
    if(segment.a<0) {
        segment.a=song()->ms&&pos>=song()->ms?0:pos;
        if(!sounding()) toggle();
    } else {
        if(pos<=segment.a) {
            note(L"시작점 A보다 뒤에서 끝점 B를 지정하세요.  ·  Esc로 취소");
            return;
        }
        segment.b=pos;
        q.pos=segment.a;
        failed.clear(); follow=true;
        prepare();
        save(Store::Position);
    }
    refresh();
}
void App::seek(Id pos) {
    if(!song()||!song()->ms) return;
    q.pos=clamp(pos,0LL,song()->ms);
    if(segment.active()&&!segment.contains(q.pos)) segment={};
    if(sounding()) prepare();
    else if(state==Stopped) state=Paused;
    follow=true; save(Store::Position); refresh();
}
void App::jump(int seconds) {
    if(!song()||!song()->ms||!seconds||drag==1) return;
    // During rapid repeats the active request may still be preparing.
    const Id from=state==Playing?player.position.load():q.pos;
    seek(from+seconds*1000LL);
}
void App::advance(bool natural,bool skip) {
    if(!q.current()) return;
    if(!skip) failed.clear();
    if(skip&&failed.size()>=q.rows.size()&&
       std::all_of(q.rows.begin(),q.rows.end(),[&](const Row& r){return failed.contains(r.id);})) {
        auto count=q.rows.size(); stop();
        note(L"재생을 멈췄습니다. 누락 또는 손상 "+to_wstring(count)+L"곡",{},9000); return;
    }
    // A failed automatic request must not re-open a failed row in repeat mode.
    for(size_t i=0;i<=q.rows.size();++i) {
        if(!q.next(natural&&!skip)) break;
        if(!failed.contains(q.rows[q.at].id)) {changed(true,true); return;}
    }
    auto count=failed.size(); stop();
    if(count) note(L"누락 또는 손상 "+to_wstring(count)+L"곡을 재생할 수 없습니다.",{},9000);
}
void App::previous() {
    if(state==Playing) q.pos=player.position;
    if(q.previous(prefs.playback.restartAfter)) changed(true);
}
void App::startRow(Id row) {
    int i=indexOf(visible,row);
    if(i<0) return;
    if(v.page==Page::Queue) q.select(indexOf(q.rows,row)); else q.start(visible,i);
    changed(true);
}
void App::processPlayback() {
    while(auto event=player.pop()) {
        if(!song()) continue;
        if(event->kind==Event::Started) {
            // First-buffer success cannot clear the previous automatic failures.
            // A normal end or an explicit retry resets them.
            state=Playing; missing.erase(q.current());
        } else if(event->kind==Event::Ended) advance(true);
        else if(event->kind==Event::Detached) {
            q.pos=player.position; state=Paused; deviceLost=true;
            problem=event->message; note(problem,{},10000); save(Store::Position);
        } else {
            segment={};
            missing.insert(q.current());
            if(automatic) {
                failed.insert(q.rows[q.at].id);
                advance(false,true);
            } else {
                state=Failure; problem=event->message;
                note(problem+L"  ·  재생 버튼으로 재시도",{},10000);
            }
        }
        refresh();
    }
}
void App::tick() {
    processPlayback();
    if(rowDrag&&rowDrag->active) updateRowDrag(true);
    auto now=GetTickCount64();
    for(auto it=retryArt.begin();it!=retryArt.end();) {
        if(now<it->second) {++it;continue;}
        Id id=it->first;
        it=retryArt.erase(it);
        if(lib.songs.contains(id)&&(visibleArt.contains(id)||q.current()==id)) loadArt(id);
    }
    if(state==Playing&&song()) {
        q.pos=player.position;
        if(song()->ms) q.pos=min(song()->ms,q.pos);
        if(prefs.resume && now-lastSave>=5000) {lastSave=now; save(Store::Position);}
        refresh();
    }
    if(noticeEnd&&now>=noticeEnd) {noticeEnd=0;notice.clear();details.clear();refresh();}
    if(hoverSince&&now-hoverSince>600&&now-hoverSince<800) refresh();
}
void App::favorite(Id id) {
    if(!lib.songs.contains(id)) return;
    auto t=lib.songs.at(id); t.fav=!t.fav;
    if(commitTrackPrefs(move(t))&&v.page==Page::Favorites) rebuild();
}
Rows App::selection() const {
    Rows result;
    for(auto& r:visible) if(v.selected.contains(r.id)) result.push_back(r);
    return result;
}
bool App::commitQueue(Queue next) {
    std::swap(next,q);
    if(!save(Store::Session)) {
        std::swap(next,q);
        return false;
    }
    refresh();return true;
}
void App::reserve() {
    auto sel=selection(); if(sel.empty()) return;
    bool first=!q.current();
    auto next=q; next.reserve(sel);
    if(!commitQueue(move(next))) return;
    if(first) changed(false);
    if(v.page==Page::Queue) rebuild();
    note(to_wstring(sel.size())+L"곡을 다음에 재생하도록 예약했습니다.");
}
void App::eraseRows() {
    auto selected=selection();
    if(selected.empty()) return;
    bool playing=sounding(),paused=state==Paused;
    bool changedRow=false;
    if(v.page!=Page::Queue&&v.page!=Page::List) {
        Ids songs; for(auto& r:selected) songs.insert(r.song);
        if(!confirm(to_wstring(songs.size())+L"곡을 보관함에서 뺄까요?\n플레이리스트 "+to_wstring(lib.affected(songs))+
            L"개와 대기열에서도 제외됩니다. 원본 파일은 유지됩니다.",L"보관함에서 제거")) return;
        playing=sounding(); paused=state==Paused;
    }
    if(v.page==Page::List) {
        auto list=lib.lists.at(v.list);
        std::erase_if(list.rows,[&](auto& r){return v.selected.contains(r.id);});
        if(commitPlaylist(move(list))) {v.selected.clear(); v.anchor=0; rebuild();}
        return;
    }
    if(v.page==Page::Queue) {
        auto next=q;
        changedRow=next.erase(v.selected);
        if(!commitQueue(move(next))) return;
    } else {
        Ids ids; for(auto& r:selected) ids.insert(r.song);
        Library after;after.queue=q;after.prefs=prefs;
        changedRow=after.forget(ids);
        if(store.writable()&&!store.removeSongs(ids,after)) {
            note(L"보관함에서 곡을 제거하지 못했습니다. 기존 목록을 유지합니다.",{},9000);return;
        }
        lib.forget(ids);
        sessionDirty=false;
        refresh();
    }
    if(changedRow) changed(playing&&q.current(),false,paused);
    v.selected.clear(); v.anchor=0; rebuild();
}
void App::moveRows(int dir) {
    if(v.sort||!v.query.empty()||v.selected.empty()) {note(L"원래 순서로 돌아가고 검색어를 지운 뒤 이동하세요."); return;}
    if(v.page==Page::List) {
        auto list=lib.lists.at(v.list);
        shiftRows(list.rows,v.selected,dir);
        if(commitPlaylist(move(list))) {rebuild();reveal(v.anchor);}
        return;
    }
    if(v.page!=Page::Queue) return;
    auto next=q;
    shiftRows(next.rows,v.selected,dir);
    next.finishMove(q.current()?q.rows[q.at].id:0);
    if(next.rows!=q.rows&&commitQueue(move(next))) {rebuild();reveal(v.anchor);}
}
void App::addTo(Id list,Rows selected) {
    if(!list) {listName(0,move(selected));return;}
    auto p=lib.lists.at(list);
    Id serial=lib.serial;
    for(auto& r:selected) p.rows.push_back({++serial,r.song});
    if(commitPlaylist(move(p))) {
        rebuild(); note(L"‘"+lib.lists.at(list).name+L"’에 "+to_wstring(selected.size())+L"곡을 추가했습니다.");
    }
}
void App::listName(Id id,Rows selected) {
    prompt=id?L"플레이리스트 이름 변경":L"새 플레이리스트";
    onName=[this,id,selected](Str name){
        Id serial=lib.serial;
        auto key=id?id:++serial;
        auto l=id?lib.lists.at(id):Playlist{};
        l.id=key; l.name=name;
        for(auto& r:selected) if(lib.songs.contains(r.song)) l.rows.push_back({++serial,r.song});
        if(commitPlaylist(move(l))) {
            rebuild();
            if(!id&&selected.empty()) go(Page::List,key);
            else note(L"‘"+name+L"’을 저장했습니다.");
        }
    };
    openInput(id?lib.lists.at(id).name:L"");
}
void App::openInput(Str initial) {
    modal=true; focus=-1; invalidNumber=false;
    editBusy=true;
    SetWindowTextW(edit,initial.c_str());
    editBusy=false; layout(); SetFocus(edit); SendMessageW(edit,EM_SETSEL,0,-1); refresh();
}
void App::closeInput(bool apply) {
    wchar_t input[256]{}; GetWindowTextW(edit,input,256);
    auto value=trim(input);
    if(apply&&editingNumber) {
        const auto& option=*editingNumber;
        long n=value.empty()||value.find_first_not_of(L"0123456789")!=Str::npos?-1:wcstol(value.c_str(),nullptr,10);
        if(n<option.low||n>option.high) {
            invalidNumber=true; SetFocus(edit); SendMessageW(edit,EM_SETSEL,0,-1); refresh();return;
        }
        auto next=prefs.playback;
        next.*option.field=int(n);
        setPlayback(next);
    } else if(apply&&value.empty()) return;
    editingNumber.reset(); invalidNumber=false;
    modal=false; focus=-1; SetFocus(hwnd); updateEdit(true);
    auto fn=move(onName); onName={};
    if(apply&&fn) fn(value);
    refresh();
}
namespace {
UINT popup(App& app,HMENU menu) {
    App::NativeDialog dialog(app);
    HWND hwnd=app.hwnd;
    POINT point; GetCursorPos(&point);
    auto result=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,point.x,point.y,0,hwnd,nullptr);
    DestroyMenu(menu);
    return app.closePending?0:result;
}
Str escapeMenu(const Str& s) {
    Str out; for(auto ch:s) { out+=ch; if(ch==L'&') out+=ch; }
    return out;
}
}
void App::menu(Id row,bool listOnly) {
    auto id=songId(row); if(!id) return;
    if(!v.selected.contains(row)) select(row);
    auto songCopy=lib.songs.at(id);
    HMENU menu=CreatePopupMenu(),listsMenu=CreatePopupMenu();
    vector<Id> keys;
    AppendMenuW(menu,MF_STRING,1,L"지금 재생\tEnter");
    AppendMenuW(menu,MF_STRING,2,L"다음에 재생");
    AppendMenuW(listsMenu,MF_STRING,9,L"＋ 새 플레이리스트");
    for(auto& [k,p]:lib.lists) {
        AppendMenuW(listsMenu,MF_STRING,10+keys.size(),escapeMenu(p.name).c_str()); keys.push_back(k);
    }
    if(listOnly) {
        DestroyMenu(menu);
        auto choice=popup(*this,listsMenu);
        if(choice==9) addTo(0,selection());
        else if(choice>=10&&choice-10<keys.size()) addTo(keys[choice-10],selection());
        return;
    }
    AppendMenuW(menu,MF_POPUP,UINT_PTR(listsMenu),L"플레이리스트에 추가");
    AppendMenuW(menu,MF_STRING,3,songCopy.fav?L"즐겨찾기 해제":L"즐겨찾기 추가");
    AppendMenuW(menu,MF_STRING,4,L"앨범 열기");
    AppendMenuW(menu,MF_STRING,5,L"곡 정보");
    AppendMenuW(menu,MF_STRING,6,L"음원 다시 연결…");
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING,7,v.page==Page::Queue?L"대기열에서 제거\tDel":v.page==Page::List?
        L"플레이리스트에서 제거\tDel":L"보관함에서 제거…\tDel");
    UINT action=popup(*this,menu);
    if(!lib.songs.contains(id)) return;
    switch(action) {
    case 1: startRow(row);break;
    case 2: reserve();break;
    case 3: favorite(id);break;
    case 4: albumPage(songCopy.albumName());break;
    case 5: show(songCopy.title+L"\n"+songCopy.artistName()+L"  ·  "+songCopy.albumName()+L"\n\n"+audioLabel(songCopy.path)+L"    "+
        clockText(songCopy.ms)+L"    "+to_wstring(songCopy.size/1024)+L" KiB\n"+songCopy.path);break;
    case 6: relink(id);break;
    case 7: eraseRows();break;
    case 9: addTo(0,selection());break;
    default: if(action>=10&&action-10<keys.size()) addTo(keys[action-10],selection());
    }
}
void App::setEffects(int eq,bool normalize) {
    if(eq<0||eq>=int(std::size(eqNames))) return;
    auto before=prefs;
    prefs.eq=eq; prefs.normalize=normalize;
    if(!save(Store::Settings)) prefs=move(before);
    setGain(); refresh();
}
void App::pickEq() {
    HMENU m=CreatePopupMenu();
    if(!m) return;
    for(int i=0;i<int(std::size(eqNames));++i)
        AppendMenuW(m,MF_STRING|(i==prefs.eq?MF_CHECKED:0),i+1,eqNames[i]);
    auto choice=popup(*this,m);
    if(choice&&choice<=std::size(eqNames)) setEffects(int(choice)-1,prefs.normalize);
}
void App::pickDevice() {
    outputs=devices();
    if(outputs.empty()) {note(L"사용할 수 있는 출력 장치가 없습니다."); return;}
    HMENU m=CreatePopupMenu();
    for(size_t i=0;i<outputs.size();i++) AppendMenuW(m,MF_STRING|(prefs.device==outputs[i].id?MF_CHECKED:0),
        i+1,escapeMenu(outputs[i].name).c_str());
    auto choice=popup(*this,m);
    if(!choice||choice>outputs.size()) return;
    pause(); auto next=lib; next.prefs.device=outputs[choice-1].id;
    if(commit(move(next),Store::Settings)) {
        deviceLost=false; problem.clear(); note(L"출력 장치를 선택했습니다. 재생 버튼으로 시작하세요.");
    }
}
}
