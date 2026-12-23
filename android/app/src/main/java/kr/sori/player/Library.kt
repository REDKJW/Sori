package kr.sori.player

import android.graphics.Color
import android.text.Editable
import android.text.TextWatcher
import android.view.*
import android.view.inputmethod.InputMethodManager
import android.widget.*
import kotlin.math.abs

class Rows(val size: () -> Int, val make: (Int,View?) -> View) : BaseAdapter() {
    override fun getCount() = size()
    override fun getItem(position: Int) = position
    override fun getItemId(position: Int) = position.toLong()
    override fun getView(position: Int,convertView: View?,parent: ViewGroup) = make(position,convertView)
}
fun MainActivity.rows(adapter: Rows, container: ListView=ListView(this)) = container.also { v ->
    list=v
    v.divider=null
    v.isVerticalScrollBarEnabled=true
    v.setPadding(dp(10),dp(6),dp(10),dp(12))
    v.clipToPadding=false
    v.adapter=adapter
    if (adapter.count>0) v.setSelectionFromTop(state.index.coerceIn(0,adapter.count-1),state.offset)
}
fun MainActivity.empty(title: String,detail: String,action: String="",run: () -> Unit = {}): View {
    val body=column()
    body.gravity=Gravity.CENTER
    body.pad(22,20)
    val size = (availableHeight*.24f).toInt().coerceIn(92,204)
    body.put(art("empty"),size,size)
    body.put(label(title,23,skin["text"],700,true,3),gap=24)
    body.put(label(detail,15,skin["sub"],400,true,4).apply { setLineSpacing(dp(4).toFloat(),1f) },gap=10)
    if (action.isNotBlank()) {
        val cta=row()
        cta.gravity=Gravity.CENTER
        cta.pad(20,10)
        cta.minimumHeight=dp(50)
        val ink=skin["onPrimary"]
        if (action.startsWith("＋")) cta.put(Glyph(this,"add",ink,extent=20f,style=skin.style),24,24)
        val title=label(action.removePrefix("＋").trim(),15,ink,600,true,2)
        title.letterSpacing=skin.style.tracking
        cta.put(title,WRAP,WRAP,gap=if(cta.childCount>0) 9 else 0)
        cta.surface(skin,"primaryButton",skin["primary"],skin.style.corner,ripple=true)
        cta.click(run)
        body.put(cta,WRAP,WRAP,gap=25)
    }
    return scrolling(body)
}
private fun MainActivity.filterRows(query: String=state.query): List<Entry> {
    val source = when (page) {
        Page.PLAYLIST -> vault.lists.find { it.id == state.key }?.rows.orEmpty()
        Page.QUEUE -> q.rows
        else -> vault.songs.values.filter { s -> when {
            page==Page.ALBUM -> s.record==state.key
            state.filter==1 -> s.favorite
            else -> true
        }}.map { Entry(it.id,it.id) }
    }
    val result = source.filter { vault.songs[it.song]?.matches(query.trim()) == true }
    if (state.sort == 0 && page != Page.ALBUM) return result
    val c = Comparator<Entry> { one,two ->
        val x = vault.songs.getValue(one.song)
        val y = vault.songs.getValue(two.song)
        when(abs(state.sort)) {
            1 -> x.title.compareTo(y.title,true)
            2 -> x.artist.compareTo(y.artist,true)
            3 -> x.album.compareTo(y.album,true)
            4 -> x.length.compareTo(y.length)
            else -> compareValuesBy(x,y,{ if (it.albumRank<0) Int.MAX_VALUE else it.albumRank },Song::disc,Song::number)
        }
    }
    return result.sortedWith(if (state.sort < 0) c.reversed() else c)
}

private class SongView(context: android.content.Context) : LinearLayout(context) {
    private val a=context as MainActivity
    private val current = a.label("",12,a.skin["accent"],700,true)
    private val marker = FrameLayout(a)
    private val title = a.label("",16,weight=600)
    private val info = a.label("",13,a.skin["sub"])
    private val length = a.label("",12,a.skin["faint"],500,true)
    private var row = Entry("")
    private val fav = FrameLayout(a)
    init {
        gravity=Gravity.CENTER_VERTICAL
        val details=a.column()
        details.pad(0,13)
        details.put(title)
        details.put(info,gap=5)
        put(marker,30,48)
        put(details,0,WRAP,1f,4)
        put(length,43,48,gap=4)
        put(fav,48,48)
        put(a.icon("more","곡 메뉴",part="icon") { a.actions(listOf(row)) },48,48)
    }
    fun bind(item: Entry,position: Int): View {
        row=item
        val s = a.vault.songs.getValue(item.song)
        val selected = item.id in a.state.selection
        val active = if (a.page==Page.QUEUE) a.q.current?.id == item.id else a.song?.id == s.id
        marker.removeAllViews()
        val movable=selected && a.state.selection.size==1 && a.canInsert()
        marker.contentDescription=if (movable) "위아래로 끌어 순서 변경" else null
        if (selected || active) marker.addView(Glyph(a,if(movable) "grip" else if(selected)"check" else "equalizer",
            a.skin["accent"],extent=20f,style=a.skin.style))
        else {
            current.text=if(item.booked) "예약" else (position+1).toString()
            current.setTextColor(a.skin[if(item.booked)"accent" else "faint"])
            marker.addView(current)
        }
        title.text=s.title
        title.setTextColor(a.skin[if (active) "accent" else "text"])
        info.text=context.getString(R.string.track_meta,s.singer,s.record)
        length.text=clock(s.length)
        fav.removeAllViews()
        fav.addView(a.icon("favorite",if(s.favorite) "즐겨찾기 해제" else "즐겨찾기 추가",
            a.skin[if (s.favorite) "accent" else "faint"],s.favorite,21) { a.favorite(s) })
        surface(a.skin,if(selected || active) "selectedRow" else "row",
            if (selected || active) a.skin["selected"] else 0,a.skin.style.corner,ripple=true)
        click {
            if (a.state.selection.isNotEmpty()) a.select(item.id)
            else a.playRow(item)
        }
        setOnLongClickListener {
            if ((a.list as? TrackList)?.hold(this,item)==true) bind(item,position)
            else a.select(item.id)
            true
        }
        return this
    }
}
private fun MainActivity.select(id: String) {
    if (!state.selection.add(id)) state.selection.remove(id)
    render()
}
fun MainActivity.editLibrary(change:(LibraryData,Documents.Links)->LibraryData,rescan:Boolean=false,
                             onFailure:((Throwable)->Unit)?=null, after:()->Unit={ render() }) {
    val source=state
    val service=player
    vault.edit(change,rescan) { result ->
        if (isDestroyed || isFinishing || !ready || service!==player) return@edit
        result.onSuccess {
            if (state===source) after() else render()
        }.onFailure {
            if (onFailure!=null && state===source) onFailure(it)
            else player.toast("보관함을 저장하지 못했습니다. 기존 파일을 유지합니다.")
        }
    }
}
fun MainActivity.favorite(song: Song) {
    editLibrary({ data,_ ->
        val current=data.songs.getValue(song.id)
        data.replace(current.copy(favorite=!current.favorite))
    }) {
        if (page==Page.NOW || state.filter==1) render() else (list?.adapter as? Rows)?.notifyDataSetChanged()
    }
}
private fun MainActivity.playRow(item: Entry) {
    val index = visible.indexOfFirst { it.id == item.id }
    if (index < 0) return
    state.selection.clear()
    player.start(visible,index,page==Page.QUEUE)
    go(Page.NOW)
}
private fun MainActivity.sortRows() {
    val labels=listOf("원래 순서","제목","아티스트","앨범","길이")
    val choices = listOf(0,1,-1,2,-2,3,-3,4,-4)
    menu("정렬",choices.map { key ->
        val name = labels[abs(key)] + when { key<0 -> " ↓"; key>0 -> " ↑"; else -> "" }
        (if (state.sort==key) "✓  $name" else name) to {
            state.sort=key
            state.index=0;state.offset=0
            render(false)
        }
    })
}
fun MainActivity.tracks(): View {
    if (vault.songs.isEmpty() && page==Page.LIBRARY && !state.search)
        return empty("첫 곡을 추가하세요","MP3 · FLAC · M4A · AAC\nWAV · Ogg Vorbis · Opus","＋  음원 파일 추가") { pick(ADD) }
    if (page==Page.QUEUE && q.rows.isEmpty())
        return empty("대기열이 비어 있습니다","곡을 재생하거나 ‘다음에 재생’으로 예약하세요.","보관함 열기") { go(Page.LIBRARY) }
    visible=filterRows()
    val body=column()
    val tools=row()
    tools.pad(14,6)
    val selection=state.selection
    val adapter = Rows({visible.size}) { i, old -> ((old as? SongView) ?: SongView(this)).bind(visible[i],i) }
    val trackList=TrackList(this)
    val results=rows(adapter,trackList)
    val hint=label("일치하는 곡이 없습니다",16,skin["sub"],500,true,3)
    results.emptyView=hint
    val frame=FrameLayout(this)
    frame.addView(hint)
    frame.addView(results)
    trackList.showSelection = {
        if (state.search) hideKeyboard()
        tools.removeAllViews()
        tools.put(icon("close","선택 해제") { selection.clear(); render() },48,48)
        val caption=when {
            selection.size==1 && canInsert() -> "1곡 · 끌어 이동"
            selection.size==1 && state.sort!=0 -> "1곡 · 정렬 중"
            else -> "${selection.size}곡"
        }
        tools.put(label(caption,14,skin["accent"],700,lines=2),0,WRAP,1f)
        tools.put(button("전체 선택") { selection.addAll(visible.map { it.id }); render() },WRAP)
        tools.put(button("편집",true) { actions(visible.filter { it.id in selection }) },WRAP,gap=10)
    }
    if (selection.isNotEmpty()) trackList.showSelection() else if (state.search) {
        val search=field(state.query,if (page==Page.LIBRARY && state.filter==0) "제목, 아티스트, 앨범 검색" else "이 목록에서 찾기")
        search.addTextChangedListener(object:TextWatcher {
            override fun onTextChanged(text: CharSequence?,start: Int,before: Int,count: Int) {
                state.query=text.toString()
                visible=filterRows()
                adapter.notifyDataSetChanged()
                results.setSelection(0)
            }
            override fun afterTextChanged(text: Editable?) {}
            override fun beforeTextChanged(text: CharSequence?,start: Int,count: Int,after: Int) {}
        })
        tools.put(search,0,WRAP,1f)
        tools.put(icon("close","검색 종료") { back() },48,48)
        if (state.query.isEmpty()) search.post {
            if (search.isAttachedToWindow) {
                search.requestFocus()
                getSystemService(InputMethodManager::class.java).showSoftInput(search,InputMethodManager.SHOW_IMPLICIT)
            }
        }
    } else {
        if (page==Page.LIBRARY) {
            val names = listOf("전체 곡","즐겨찾기","앨범")
            val filter=row()
            filter.put(label(names[state.filter],18,skin["text"],700),WRAP)
            filter.put(Glyph(this,"down",skin["accent"],extent=16f,style=skin.style),21,24,gap=6)
            filter.pad(5,0)
            filter.click { menu("보관함",names.mapIndexed { i,s ->
                s to {
                    state.filter=i
                    state.index=0;state.offset=0
                    render(false)
                }
            }) }
            tools.put(filter,WRAP,48)
        }
        tools.put(label(if (state.filter==2) "" else "${visible.size}곡",14,skin["sub"],500),0,WRAP,1f,8)
        if (state.filter!=2) {
            if (page!=Page.LIBRARY || state.filter==1)
                tools.put(icon("search","이 목록에서 찾기",size=21,part="icon") { state.search=true; render() },48,48)
            if (page!=Page.QUEUE) tools.put(icon("sort","정렬",skin[if(state.sort!=0)"accent" else "sub"]) { sortRows() },48,48)
            if (page==Page.PLAYLIST) tools.put(icon("more","목록 편집") {
                vault.lists.find { it.id==state.key }?.let { editList(it) }
            },48,48)
        }
    }
    body.put(tools)
    if (state.filter==2) {
        val albums=vault.songs.values.groupingBy { it.record }.eachCount().toSortedMap().entries.toList()
        body.put(rows(Rows({albums.size}) { i,_ ->
            val album=albums[i]
            setting(album.key,"${album.value}곡") { go(Page.ALBUM,album.key) }
        }),MATCH,0,1f)
    } else if (visible.isEmpty() && !state.search) {
        list=null
        val playlist=page==Page.PLAYLIST
        body.put(empty(if (playlist) "아직 곡이 없습니다" else "즐겨찾기가 비어 있습니다",
            if (playlist) "보관함에서 곡을 길게 눌러 이 목록에 추가하세요." else "곡 옆의 별표를 눌러 추가하세요.","보관함 열기") {
            if (page==Page.LIBRARY) { state.filter=0; render(false) } else go(Page.LIBRARY)
        },MATCH,0,1f)
    } else body.put(frame,MATCH,0,1f)
    return body
}
private fun MainActivity.nameList(old: Playlist?,items: List<Entry> = emptyList()) {
    prompt(if (old==null) "새 플레이리스트" else "이름 변경","","저장",old?.name ?: "") { name ->
        if (name.isBlank() || name.length>100) player.toast("이름은 1~100자로 입력하세요.")
        else editLibrary({ data,_ ->
            if (old==null) data.copy(lists=data.lists+Playlist(name,items.map { Entry(it.song) }))
            else data.changeList(old.id) { it.copy(name=name) }
        }) {
            state.selection.clear()
            render()
            player.toast("$name 저장됨")
        }
    }
}
private fun MainActivity.editList(item: Playlist) {
    menu(item.name,listOf("이름 변경" to { nameList(item) },"목록 삭제" to {
        prompt("목록 삭제","‘${item.name}’ 목록만 삭제합니다. 보관함의 곡과 원본 파일은 남습니다.","삭제") {
            editLibrary({ data,_ -> data.copy(lists=data.lists.filterNot { it.id==item.id }) }) {
                if (page==Page.PLAYLIST) back() else render()
            }
        }
    }))
}
fun MainActivity.playlists(): View {
    if (vault.lists.isEmpty()) return empty("나만의 플레이리스트","자주 듣는 곡을 원하는 순서로 모아 두세요.","＋  새 플레이리스트") { nameList(null) }
    val body=column()
    body.put(button("＋  새 플레이리스트") { nameList(null) },gap=14,side=16)
    body.put(rows(Rows({vault.lists.size}) { i,_ ->
        val pl=vault.lists[i]
        val r=row()
        r.put(setting(pl.name,"${pl.rows.size}곡") { go(Page.PLAYLIST,pl.id) },0,WRAP,1f)
        r.put(icon("more","목록 편집") { editList(pl) },48,48)
        r
    }),MATCH,0,1f,12)
    return body
}
fun MainActivity.canInsert() = state.sort==0 && visible.size>1 &&
    page in listOf(Page.LIBRARY,Page.PLAYLIST,Page.ALBUM,Page.QUEUE)

fun MainActivity.insertRow(id: String,gap: Int) {
    if (!canInsert() || state.selection.singleOrNull()!=id || filterRows()!=visible) return
    val moved=visible.insertAtGap(id,gap)
    if (moved===visible) return
    val original=visible
    val scene=state
    val sourceKey=scene.key
    val album=if (page==Page.ALBUM) filterRows("") else emptyList()
    fun refresh() {
        remember()
        visible=filterRows()
        (list?.adapter as? Rows)?.notifyDataSetChanged()
        list?.setSelectionFromTop(state.index,state.offset)
    }
    if (page==Page.QUEUE) {
        q.reorder(q.rows.replaceVisible(original,moved))
        saveRowOrder()
        refresh()
        return
    }
    editLibrary({ data,_ ->
        when (scene.page) {
            Page.PLAYLIST -> data.changeList(sourceKey) { it.copy(rows=it.rows.replaceVisible(original,moved)) }
            Page.ALBUM -> {
                val order=album.replaceVisible(original,moved)
                val ranks=order.mapIndexed { i,r -> r.song to i }.toMap()
                data.copy(songs=data.songs.mapValues { (key,song) ->
                    ranks[key]?.let { song.copy(albumRank=it) } ?: song
                })
            }
            Page.LIBRARY -> {
                val all=data.songs.keys.map { Entry(it,it) }
                val order=all.replaceVisible(original,moved)
                data.copy(songs=order.associate { it.song to data.songs.getValue(it.song) })
            }
            else -> error("Unexpected list")
        }
    },after=::refresh)
}
fun MainActivity.moveRows(direction: Int, ids: Set<String> = state.selection) {
    if (ids.isEmpty()) return
    if (state.sort!=0 || state.query.isNotBlank()) { player.toast("검색을 끝내고 원래 순서로 돌아가세요."); return }
    safe {
        if (page==Page.QUEUE) { q.shift(ids,direction); player.save() }
        else if (page==Page.PLAYLIST) {
            val key=state.key
            val stableIds=ids.toSet()
            editLibrary({ data,_ -> data.changeList(key) { it.copy(rows=it.rows.shift(stableIds,direction)) } })
            return@safe
        }
        render()
    }
}
private fun MainActivity.removeSongs(items: List<Entry>) {
    val ids=items.map { it.id }.toSet()
    val songs=items.map { it.song }.toSet()
    val count=vault.lists.count { l -> l.rows.any { it.song in songs } }
    val warning=when(page) {
        Page.QUEUE -> "대기열에서만 ${items.size}곡을 뺍니다."
        Page.PLAYLIST -> "이 목록에서만 ${items.size}곡을 뺍니다."
        else -> "보관함과 플레이리스트 ${count}개, 대기열에서 ${songs.size}곡을 뺍니다."
    }
    val copies=page!=Page.PLAYLIST && page!=Page.QUEUE && songs.any { vault.songs[it]?.uri?.startsWith("sori-copy:")==true }
    val detail=if (copies) " Sori에 저장된 공유 사본도 삭제됩니다." else ""
    prompt("곡 제거","$warning$detail 원본 파일은 그대로 남습니다.","제거") {
        val key=state.key
        val playlist=page==Page.PLAYLIST
        if (page==Page.QUEUE) {
            player.remove(ids)
            state.selection.clear()
            render()
        } else editLibrary({ data,_ ->
            if (playlist) data.changeList(key) { l -> l.copy(rows=l.rows.filterNot { it.id in ids }) }
            else LibraryData(data.songs-songs,data.lists.map { l -> l.copy(rows=l.rows.filterNot { it.song in songs }) })
        }) {
            state.selection.clear()
            render()
        }
    }
}
fun MainActivity.actions(items: List<Entry>) {
    if (items.isEmpty()) return
    val choices=mutableListOf<Pair<String,() -> Unit>>()
    val item=items.singleOrNull()
    val track=item?.let { vault.songs[it.song] }
    if (item!=null && page!=Page.NOW) choices += "재생" to { playRow(item) }
    choices += "다음에 재생" to {
        q.reserve(items); state.selection.clear(); player.changed(); render()
        player.toast("${items.size}곡 예약됨")
    }
    choices += "플레이리스트에 추가" to {
        val lists = mutableListOf<Pair<String,() -> Unit>>("＋  새 플레이리스트" to { nameList(null,items) })
        vault.lists.forEach { pl ->
            lists += pl.name to {
                editLibrary({ data,_ ->
                    data.changeList(pl.id) { it.copy(rows=it.rows+items.map { item -> Entry(item.song) }) }
                }) {
                    state.selection.clear(); render(); player.toast("${pl.name}에 ${items.size}곡 추가")
                }
            }
        }
        menu("추가할 목록",lists)
    }
    if (items.size>1 && (page==Page.QUEUE || page==Page.PLAYLIST)) {
        val ids=items.map { it.id }.toSet()
        choices += "위로 이동" to { moveRows(-1,ids) }
        choices += "아래로 이동" to { moveRows(1,ids) }
    }
    if (track!=null) {
        choices += "앨범 열기" to { go(Page.ALBUM,track.record) }
        choices += "곡 정보" to {
            val size=if(track.size>0) "   ·   ${track.size/1024} KiB" else ""
            prompt(track.title,"${track.singer}\n${track.record}\n\n${clock(track.length)}$size\n${UriText(track.uri)}") {}
        }
        choices += "음원 다시 연결" to { pick(RELINK,track.id) }
    }
    choices += (if (page==Page.PLAYLIST || page==Page.QUEUE) "이 목록에서 제거" else "보관함에서 제거") to { removeSongs(items) }
    menu(track?.title ?: "${items.size}곡 선택",choices)
}
private fun UriText(uri: String) = if (uri.startsWith("sori-copy:")) "Sori 내부 사본" else android.net.Uri.decode(uri)
