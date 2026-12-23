#include "app.h"

namespace sori {
void App::remember() {
    if(rowH<=0||!rowsPage()||visible.empty()) return;
    int i=clamp(int(v.scroll/rowH),0,int(visible.size())-1);
    v.top=visible[i].id; v.offset=v.scroll-rowH*i;
}
void App::rebuild(bool reset) {
    if(reset) {v.top=0; v.scroll=0; v.anchor=0; v.selected.clear();}
    else remember();
    visible.clear(); albums.clear(); lists.clear();
    auto term=lower(trim(v.query));
    if(v.page==Page::Albums) {
        std::set<Str> known;
        for(auto& [_,t]:lib.songs) if(t.matches(term)) known.insert(t.albumName());
        albums.assign(known.begin(),known.end());
    } else if(v.page==Page::Lists) {
        for(auto& [id,l]:lib.lists) if(lower(l.name).find(term)!=Str::npos) lists.push_back(id);
    } else if(rowsPage()) {
        if(v.page==Page::List||v.page==Page::Queue) {
            auto& rows=v.page==Page::Queue?q.rows:lib.lists.at(v.list).rows;
            for(auto& r:rows) if(lib.songs.at(r.song).matches(term)) visible.push_back(r);
        } else {
            for(auto& [id,t]:lib.songs) {
                if(v.page==Page::Favorites&&!t.fav) continue;
                if(v.page==Page::Album&&t.albumName()!=v.album) continue;
                if(t.matches(term)) visible.push_back({id,id});
            }
        }
        if(v.sort||v.page==Page::Album) {
            std::stable_sort(visible.begin(),visible.end(),[&](const Row& left,const Row& right){
                const auto& a=lib.songs.at(v.sort<0?right.song:left.song);
                const auto& b=lib.songs.at(v.sort<0?left.song:right.song);
                switch(abs(v.sort)) {
                case 1:return _wcsicmp(a.title.c_str(),b.title.c_str())<0;
                case 2:return _wcsicmp(a.artist.c_str(),b.artist.c_str())<0;
                case 3:return _wcsicmp(a.album.c_str(),b.album.c_str())<0;
                case 4:return a.ms<b.ms;
                default:return std::tie(a.disk,a.number)<std::tie(b.disk,b.number);
                }
            });
        }
        auto i=indexOf(visible,v.top);
        if(i>=0) v.scroll=i*rowH+v.offset;
        if(indexOf(visible,v.anchor)<0) {
            bool replace=v.anchor!=0;
            v.anchor=0; v.selected.clear();
            if(replace&&!visible.empty()) {
                v.anchor=visible[min(size_t(v.scroll/max(1.f,rowH)),visible.size()-1)].id;
                v.selected.insert(v.anchor);
            }
        }
    }
    layout(); refresh();
}
void App::go(Page page,Id id,Str album) {
    if(page==v.page&&page!=Page::Album&&page!=Page::List&&v.query.empty()) return;
    if(v.page==Page::Themes) leaveThemes();
    backgroundPress.reset();hoverSince=0;
    remember(); history.push_back(v);
    if(history.size()>60) history.erase(history.begin());
    v={}; v.page=page; v.list=id; v.album=move(album); v.global=page==Page::Music;
    if(page==Page::Settings) outputs=devices();
    if(page==Page::Themes) {candidate=skin; themeFirst=0;}
    focus=-1; SetFocus(hwnd);
    rebuild(true); updateEdit(true);
    if(page==Page::Queue&&q.current()) reveal(q.rows[q.at].id);
}
void App::back() {
    if(history.empty()) {go(Page::Music);return;}
    if(v.page==Page::Themes) leaveThemes();
    backgroundPress.reset();hoverSince=0;
    v=move(history.back()); history.pop_back();
    if(v.page==Page::Themes) {candidate=skin;themeFirst=0;}
    if(v.page==Page::List&&!lib.lists.contains(v.list)) {v={};v.page=Page::Lists;v.global=false;}
    auto row=v.top; auto offset=v.offset; auto scroll=v.scroll;
    visible.clear(); focus=-1; SetFocus(hwnd); rebuild();
    auto i=indexOf(visible,row);
    v.scroll=clamp(i>=0?i*rowH+offset:scroll,0.f,limit);
    updateEdit(true); refresh();
}
void App::albumPage(const Str& name) { go(Page::Album,0,name); }
void App::changeSort(int col) {
    if(v.page==Page::Queue) return;
    v.sort=v.sort==col?-col:v.sort==-col?0:col; rebuild(true);
}
void App::select(Id id,bool ctrl,bool shift) {
    if(shift&&v.anchor) {
        int a=indexOf(visible,v.anchor),b=indexOf(visible,id);
        if(a<0||b<0) return;
        if(!ctrl) v.selected.clear();
        for(int i=min(a,b);i<=max(a,b);++i) v.selected.insert(visible[i].id);
    } else {
        if(!ctrl) v.selected.clear();
        if(ctrl&&v.selected.contains(id)) v.selected.erase(id);
        else v.selected.insert(id);
        v.anchor=id;
    }
    refresh();
}
void App::reveal(Id id) {
    int i=indexOf(visible,id);
    if(i<0) return;
    float y=i*rowH;
    v.scroll=clamp(v.scroll,y-(barY-listY-rowH-5),y);
    v.scroll=clamp(v.scroll,0.f,limit); refresh();
}
void App::updateEdit(bool setText) {
    if(!edit) return;
    if(setText&&!modal) {
        editBusy=true; SetWindowTextW(edit,v.query.c_str()); editBusy=false;
    }
    bool show=modal||(v.page!=Page::Now&&v.page!=Page::Settings&&v.page!=Page::Themes&&v.page!=Page::Playback);
    if(show) {
        SendMessageW(edit,EM_SETLIMITTEXT,modal?80:200,0);
        auto b=modal?nameBox():editBox;
        MoveWindow(edit,int(roundf(b.x*scale)),int(roundf(b.y*scale)),int(roundf(b.w*scale)),int(roundf(b.h*scale)),TRUE);
    }
    ShowWindow(edit,show?SW_SHOWNOACTIVATE:SW_HIDE);
}
void App::layout() {
    pad=W>=960?36.f:22.f;
    barY=H-(H<535?76.f:94.f);
    rowH=H<535?49.f:60.f;
    listY=(H<535?153.f:181.f)+(rowsPage()?33.f:6.f);
    if(!store.writable()) listY+=24;
    size_t count=v.page==Page::Lists?lists.size():v.page==Page::Albums?albums.size():visible.size();
    limit=max(0.f,count*rowH-(barY-listY-6));
    if(v.page==Page::Settings) layoutSettings();
    if(v.page==Page::Playback) layoutPlayback();
    v.scroll=clamp(v.scroll,0.f,limit);
    if(settingsPage()) revealSetting(focus);
    float w=min(364.f,W*.346f),x=W-pad-147-w;
    editBox={x+38,(H<535?63.f:83.f)+8.f+(store.writable()?0:24),w-75,24};
    updateEdit(false);
}
void App::revealSetting(int index) {
    if(index<0||index>=int(hits.size())||hits[index].settingRow<0) return;
    float top=hits[index].settingRow*rowH;
    float bottom=top+rowH;
    if(top<v.scroll) v.scroll=top;
    else if(bottom>v.scroll+settingsBottom()-listY)
        v.scroll=clamp(bottom-(settingsBottom()-listY),0.f,limit);
}
void App::key(UINT vk,bool shift,bool ctrl) {
    if(rowDrag) {
        if(vk==VK_ESCAPE) {cancelRowDrag();return;}
        if(rowDrag->active) return;
    }
    if(rateChoice>=0&&!modal) {
        if(vk==VK_ESCAPE||vk==VK_BACK) {setRate(-1);return;}
        if(vk==VK_RETURN||vk==VK_SPACE) {setRate(rateChoice);return;}
        if(vk==VK_HOME) rateChoice=0;
        if(vk==VK_END) rateChoice=rateCount-1;
        if(vk==VK_LEFT||vk==VK_UP||(vk==VK_TAB&&shift)) rateChoice=(rateChoice+rateCount-1)%rateCount;
        if(vk==VK_RIGHT||vk==VK_DOWN||(vk==VK_TAB&&!shift)) rateChoice=(rateChoice+1)%rateCount;
        refresh();return;
    }
    if(vk==VK_TAB) {
        int n=int(hits.size());
        auto next=focus+(shift?-1:1);
        if(edit&&GetFocus()==edit) next=shift?n-1:0;
        if(next>=n||next<0) {
            focus=-1;
            if(IsWindowVisible(edit)) {SetFocus(edit);return;}
            next=shift?n-1:0;
        }
        SetFocus(hwnd); focus=next;
        if(settingsPage()) revealSetting(focus);
        hoverSince=0; refresh(); return;
    }
    if(modal) {
        if(vk==VK_ESCAPE) closeInput(false);
        if(vk==VK_RETURN||vk==VK_SPACE) {
            if(focus>=0&&focus<int(hits.size())) {auto fn=hits[focus].fn;if(fn)fn();}
            else closeInput(true);
        }
        return;
    }
    if(settingsPage()&&(vk==VK_UP||vk==VK_DOWN||vk==VK_HOME||vk==VK_END||vk==VK_PRIOR||vk==VK_NEXT)) {
        float page=max(rowH,settingsBottom()-listY-rowH);
        float delta=vk==VK_HOME?-limit:vk==VK_END?limit:vk==VK_PRIOR?-page:vk==VK_NEXT?page:vk==VK_UP?-rowH:rowH;
        wheel(delta);return;
    }
    if(v.page==Page::Themes && (vk==VK_UP||vk==VK_DOWN||vk==VK_HOME||vk==VK_END)) {
        const int last=int(savedThemes.size())+1;
        int current=0;
        if(candidate) {
            if(candidate->name==lightName) current=1;
            else if(!candidate->builtin()) current=int(std::find(savedThemes.begin(),savedThemes.end(),candidate->name)-savedThemes.begin())+2;
        }
        int index=vk==VK_HOME?0:vk==VK_END?last:clamp(current+(vk==VK_UP?-1:1),0,last);
        themeFirst=clamp(themeFirst,max(0,index-themeRows()+1),index);
        focus=-1;chooseTheme(index);return;
    }
    if(vk=='L'&&!ctrl&&!shift) {markSegment();return;}
    if(vk==VK_ESCAPE&&segment.a>=0&&v.query.empty()) {clearSegment();return;}
    if(ctrl&&vk=='O') {import(pickFiles());return;}
    if(ctrl&&vk=='F') {
        if(v.page!=Page::Music) go(Page::Music);
        SetFocus(edit);SendMessageW(edit,EM_SETSEL,0,-1);return;
    }
    if(vk==VK_ESCAPE||vk==VK_BACK) {
        if(!v.query.empty()) {v.query.clear();updateEdit(true);rebuild(true);}
        else back();
        return;
    }
    const auto& opts=prefs.playback;
    int seconds=vk==VK_LEFT?-opts.left:opts.right;
    if(focus>=0&&focus<int(hits.size())) {
        auto h=hits[focus];
        if(vk==VK_RETURN||vk==VK_SPACE) {
            if(h.row&&vk==VK_RETURN) startRow(h.row);
            else if(h.fn) h.fn();
            return;
        }
        if((vk==VK_LEFT||vk==VK_RIGHT)&&!h.row) {
            if(h.drag==1) jump(seconds);
            if(h.drag==2) {
                auto next=lib;
                next.prefs.volume=clamp(prefs.volume+(vk==VK_LEFT?-opts.volumeStep:opts.volumeStep),0,100);
                commit(move(next),Store::Settings);
            }
            return;
        }
    }
    if(v.page==Page::Now&&focus<0&&!shift&&!ctrl&&song()) {
        if(vk==VK_UP&&opts.up) {jump(opts.up);return;}
        if(vk==VK_DOWN&&opts.down) {jump(-opts.down);return;}
    }
    focus=-1;
    if(vk==VK_SPACE) toggle();
    if(vk==VK_LEFT||vk==VK_RIGHT) jump(seconds);
    if(vk==VK_DELETE) eraseRows();
    if(ctrl&&vk=='A') {for(auto& r:visible) v.selected.insert(r.id); refresh();}
    if(vk==VK_RETURN&&v.anchor) startRow(v.anchor);
    if((vk==VK_APPS||(shift&&vk==VK_F10))&&v.anchor) menu(v.anchor);
    if(vk==VK_UP||vk==VK_DOWN||vk==VK_HOME||vk==VK_END||vk==VK_PRIOR||vk==VK_NEXT) {
        if(visible.empty()) {wheel(vk==VK_UP||vk==VK_PRIOR?-100.f:100.f);return;}
        int i=indexOf(visible,v.anchor);
        if(ctrl&&(vk==VK_UP||vk==VK_DOWN)) {moveRows(vk==VK_UP?-1:1);return;}
        if(vk==VK_HOME) i=0;
        else if(vk==VK_END) i=int(visible.size())-1;
        else i+=(vk==VK_UP||vk==VK_PRIOR?-1:1)*(vk==VK_PRIOR||vk==VK_NEXT?int((barY-listY)/rowH):1);
        auto row=visible[clamp(i,0,int(visible.size())-1)].id; select(row,false,shift); reveal(row);
    }
}
int App::which(float x,float y) const {
    for(int i=int(hits.size())-1;i>=0;--i) if(hits[i].box.has(x,y)) return i;
    return -1;
}
bool App::backgroundAt(float x,float y) const {
    if(modal||v.page!=Page::Now||!q.current()||!nowBody.has(x,y)||which(x,y)>=0) return false;
    return std::none_of(nowContent.begin(),nowContent.end(),[&](Box b){return b.has(x,y);});
}
void App::slide(float x,float y,bool finish) {
    auto b=dragBox;
    float f=clamp((x-b.x)/max(1.f,b.w),0.f,1.f);
    if(drag==1&&song()) {
        seekDraft=Id(song()->ms*double(f));
        if(finish) seek(seekDraft);
    } else if(drag==2) {
        prefs.volume=int(roundf(f*100)); setGain();
        if(finish&&!save(Store::Settings)) {prefs.volume=volumeBefore;setGain();}
    } else if(drag==3||drag==4) {
        float& offset=drag==3?v.scroll:lyricScroll;
        float maximum=drag==3?limit:lyricMax;
        if(!(maximum>0)||!std::isfinite(maximum)||!std::isfinite(scrollGrab)) {
            offset=0;scrollGrab=0;return;
        }
        float thumb=max(24.f,b.h*b.h/(maximum+b.h));
        offset=maximum*clamp((y-b.y-scrollGrab)/max(1.f,b.h-thumb),0.f,1.f);
        if(drag==4) follow=false;
    }
    refresh();
}
void App::cancelRowDrag() {
    if(!rowDrag) return;
    rowDrag.reset(); pressed=-1; pressedHit={};
    if(hwnd&&GetCapture()==hwnd) ReleaseCapture();
    refresh();
}
void App::updateRowDrag(bool scroll) {
    if(!rowDrag) return;
    auto& d=*rowDrag;
    if(pressedPage!=v.page||d.list!=v.list||d.playing!=(q.current()?q.rows[q.at].id:0)||
       q.current()!=pressedSong||rowH<=0) {cancelRowDrag();return;}
    if(!d.active) {
        if(std::abs(mouseX-d.x)<5&&std::abs(mouseY-d.y)<5) return;
        if(v.sort||!v.query.empty()) {
            cancelRowDrag();note(L"원래 순서로 돌아가고 검색어를 지운 뒤 이동하세요.");return;
        }
        d.active=true;
        d.selected=v.selected.contains(d.row)?v.selected:Ids{d.row};
        d.original=visible;
    }
    d.slot=-1;
    if(mouseX>=pad&&mouseX<=W-pad&&mouseY>=listY&&mouseY<barY) {
        if(scroll) {
            float edge=min(36.f,(barY-listY)/3);
            int direction=mouseY<listY+edge?-1:mouseY>barY-edge?1:0;
            v.scroll=clamp(v.scroll+direction*rowH*.52f,0.f,limit);
        }
        d.slot=clamp(int((mouseY-listY+v.scroll)/rowH+.5f),0,int(visible.size()));
    }
    refresh();
}
void App::dropRows(RowDrag d) {
    if(d.slot<0||d.slot>int(d.original.size())||v.sort||!v.query.empty()||d.original!=visible) return;
    const bool queue=v.page==Page::Queue;
    if(!queue&&(v.page!=Page::List||!lib.lists.contains(v.list))) return;
    const Rows& rows=queue?q.rows:lib.lists.at(v.list).rows;
    if(rows!=d.original) return;
    Rows moving,rest;
    size_t dest=0;
    for(int i=0;i<int(rows.size());++i) {
        if(d.selected.contains(rows[i].id)) moving.push_back(rows[i]);
        else { rest.push_back(rows[i]); if(i<d.slot) ++dest; }
    }
    if(moving.empty()||moving.size()!=d.selected.size()) return;
    rest.insert(rest.begin()+dest,moving.begin(),moving.end());
    if(rest==rows) return;
    if(queue) {
        auto next=q;
        next.rows=move(rest);
        next.finishMove(d.playing);
        if(next.rows==q.rows||!commitQueue(move(next))) return;
    } else if(!commitPlaylist({v.list,lib.lists.at(v.list).name,move(rest)})) return;
    v.selected=move(d.selected);v.anchor=d.row;
    rebuild(); reveal(d.row);
}
void App::mouse(UINT msg,float x,float y) {
    if(mouseX!=x||mouseY!=y) {mouseX=x;mouseY=y;hoverSince=GetTickCount64();}
    int k=which(x,y);
    if(backgroundPress&&(std::abs(backgroundPress->x-x)>4||std::abs(backgroundPress->y-y)>4))
        backgroundPress.reset();
    if(rowDrag&&msg==WM_RBUTTONUP) {cancelRowDrag();return;}
    if(msg==WM_MOUSEMOVE) {
        if(rowDrag) {updateRowDrag();return;}
        if(drag) slide(x,y,false);
        else refresh();
        return;
    }
    hoverSince=0;
    if(msg==WM_LBUTTONUP) {
        if(rowDrag) {
            updateRowDrag();
            if(!rowDrag) return;
            auto d=move(*rowDrag); rowDrag.reset();
            if(d.active) {
                pressed=-1; pressedHit={};
                ReleaseCapture(); dropRows(move(d)); refresh(); return;
            }
        }
        int down=pressed; pressed=-1;
        auto press=backgroundPress; backgroundPress.reset();
        if(drag) {slide(x,y,true);drag=0;ReleaseCapture();return;}
        ReleaseCapture();
        k=which(x,y);
        if(press) {
            if(backgroundAt(x,y)&&q.current()==press->song&&q.rows[q.at].id==press->row) {
                if(sounding()&&prefs.playback.stopOnBlank) stop();
                else toggle();
            }
        } else if(k>=0&&down>=0&&pressedPage==v.page&&pressedSong==q.current()) {
            // Redraws can change the hit order between press and release.
            const auto& up=hits[k];
            if(up.label==pressedHit.label&&up.row==pressedHit.row&&up.target==pressedHit.target&&
               up.settingRow==pressedHit.settingRow&&up.fn.target_type()==pressedHit.fn.target_type()) {
                auto fn=up.fn;
                if(fn) fn();
            }
        }
        pressedHit={};
        return;
    }
    SetFocus(hwnd); focus=-1; refresh();
    backgroundPress.reset();
    if(k<0) {
        pressed=-1;
        if(msg==WM_LBUTTONDOWN&&backgroundAt(x,y)) {
            SetCapture(hwnd);
            backgroundPress=BackgroundPress{x,y,q.current(),q.rows[q.at].id};
        }
        return;
    }
    auto h=hits[k];
    if(msg==WM_RBUTTONUP&&h.row) {menu(h.row);return;}
    if(msg==WM_LBUTTONDBLCLK&&h.row) {startRow(h.row);return;}
    if(msg==WM_LBUTTONDOWN||msg==WM_LBUTTONDBLCLK) {
        SetCapture(hwnd);
        pressed=k; drag=h.drag; dragBox=h.box;
        pressedHit=h; pressedPage=v.page; pressedSong=q.current();
        if(h.row&&msg==WM_LBUTTONDOWN&&(v.page==Page::List||v.page==Page::Queue))
            rowDrag=RowDrag{x,y,h.row,v.list,q.current()?q.rows[q.at].id:0};
        if(drag==2) volumeBefore=prefs.volume;
        if(drag>=3) {
            float total=drag==3?limit:lyricMax;
            float pos=drag==3?v.scroll:lyricScroll;
            if(!(total>0)||!std::isfinite(total)||!std::isfinite(pos)) {
                (drag==3?v.scroll:lyricScroll)=0;
                drag=0; pressed=-1; scrollGrab=0; ReleaseCapture(); return;
            }
            float thumb=max(24.f,h.box.h*h.box.h/(total+h.box.h));
            scrollGrab=y-h.box.y-(h.box.h-thumb)*pos/total;
            if(scrollGrab<0||scrollGrab>thumb) scrollGrab=thumb/2;
        }
        if(drag) slide(x,y,false);
    }
}
void App::wheel(float amount) {
    backgroundPress.reset();
    if(modal||rateChoice>=0) return;
    if(settingsPage()) {pressed=-1;hoverSince=0;}
    if(v.page==Page::Themes) {
        themeFirst=clamp(themeFirst+(amount>0?1:-1),0,max(0,int(savedThemes.size())+2-themeRows()));
    } else if(v.page==Page::Now) {
        follow=false; lyricScroll=clamp(lyricScroll+amount,0.f,lyricMax);
    } else v.scroll=clamp(v.scroll+amount,0.f,limit);
    focus=-1; refresh();
}
}
