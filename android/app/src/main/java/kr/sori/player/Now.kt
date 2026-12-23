package kr.sori.player

import android.animation.ValueAnimator
import android.content.res.ColorStateList
import android.view.*
import android.widget.*
import kotlin.math.*

fun MainActivity.jump(key: String) {
    val ms=prefs.getInt(key,5)*1000L
    player.seek(player.position()+if (key=="left" || key=="down") -ms else ms)
}
private fun MainActivity.slider(role: SliderRole,value: Int,limit: Int,desc: String,drag: (Int)->Unit,commit: (Int)->Unit): SeekBar {
    val bar=SeekBar(this)
    bar.max=limit
    bar.progress=value
    bar.contentDescription=desc
    bar.progressTintList=null
    bar.progressBackgroundTintList=null
    bar.thumbTintList=null
    bar.progressDrawable=TransportTrack(skin,resources.displayMetrics.density,false).apply {
        level=(value*10000L/limit.coerceAtLeast(1)).toInt()
    }
    bar.thumb=TransportTrack(skin,resources.displayMetrics.density,true)
    bar.splitTrack=false
    bar.background=null
    bar.setPadding(dp(12),0,dp(12),0)
    bar.setOnSeekBarChangeListener(object:SeekBar.OnSeekBarChangeListener {
        private var tracking=false
        override fun onProgressChanged(s: SeekBar,i: Int,user: Boolean) {
            if (user) { drag(i); if (!tracking) commit(i) }
        }
        override fun onStartTrackingTouch(s: SeekBar) { tracking=true; s.tag=true }
        override fun onStopTrackingTouch(s: SeekBar) { tracking=false; s.tag=null; commit(s.progress) }
    })
    bar.setOnKeyListener { _,code,event ->
        if (event.action!=KeyEvent.ACTION_DOWN || code !in 21..22) false
        else {
            if (role==SliderRole.VOLUME) {
                val step=prefs.getInt("step",5)
                bar.progress=(bar.progress+if(code==21) -step else step).coerceIn(0,100)
                drag(bar.progress)
            } else jump(if (code==21) "left" else "right")
            true
        }
    }
    return bar
}

fun MainActivity.footer() {
    bottom.removeAllViews()
    progress=null
    val s=song ?: return
    if (preview!=null || (currentFocus is EditText && page!=Page.NOW)) return
    val full = page==Page.NOW
    val bar=column()
    val text=skin.bar("player","text")
    val sub=skin.bar("player","sub")
    val accent=skin.bar("player","accent")
    val primary=skin.bar("player","primary")
    bar.surface(skin,"player",skin["player"],image=skin.art["player"])
    bar.put(View(this).apply { setBackgroundColor(skin.bar("player","rule")) },MATCH,1)
    val playing=player.playing || player.loading
    fun playButton(size: Int) = icon(if (playing) "pause" else "play",if (playing) "일시정지" else "재생",
        skin.bar("player","onPrimary"),size=size) { player.toggle() }
    val position = player.position()
    val duration=s.length.toInt()
    if (!full) {
        val r=row()
        r.pad(14,9)
        val showCover=availableWidth>=360
        if (showCover) {
            val thumbnail=art("cover",bitmap,s.id.hashCode())
            thumbnail.click { go(Page.NOW) }
            r.put(thumbnail,48,48)
        }
        val info=column()
        info.put(label(s.title,16,text,650,extra=skin.barSpacing))
        info.put(label(player.error.ifBlank { s.singer },13,if (player.error.isBlank()) sub else skin.bar("player","danger")),gap=4)
        info.click { go(Page.NOW) }
        r.put(info,0,52,1f,if(showCover) 12 else 0)
        r.put(playButton(24),48,48,gap=8)
        r.put(icon("next","다음 곡",sub) { player.next() },48,48)
        r.put(rateButton(),56,48)
        bar.put(r)
        val line=ProgressBar(this,null,android.R.attr.progressBarStyleHorizontal).apply {
            max=duration
            progressTintList=ColorStateList.valueOf(accent)
            progressBackgroundTintList=ColorStateList.valueOf(sub.alpha(.28f))
        }
        progress={ line.progress=it.toInt() }
        line.progress=position.toInt()
        bar.put(line,MATCH,4)
    } else {
        val group=column()
        group.pad(14,if (compact) 0 else 7)
        if (player.error.isNotBlank()) {
            val errorView=label(player.error,14,skin.bar("player","danger"),600,true,2)
            errorView.click { pick(RELINK,s.id) }
            group.put(errorView,MATCH,48)
        }
        if (player.a>=0) {
            val end=if (player.b<0) "측정 중" else "B  "+clock(player.b,true)
            val markers=label("A  ${clock(player.a,true)}     —     $end     ×",14,accent,650,true,2)
            markers.click { player.cancelAB(); footer() }
            group.put(markers,MATCH,42)
        }
        val time=row()
        val elapsed=label(clock(position),13,text,600,true)
        val seek=slider(SliderRole.POSITION,position.toInt(),duration,"재생 위치",{ elapsed.text=clock(it.toLong()) },{player.seek(it.toLong())})
        val wide=if (duration>5999999 || resources.configuration.fontScale>1.25) 64 else 46
        time.put(elapsed,wide,48)
        time.put(seek,0,48,1f)
        time.put(label(clock(s.length),13,sub,500,true),wide,48)
        group.put(time)
        progress={ ms ->
            if (seek.tag==null) { seek.progress=ms.toInt(); elapsed.text=clock(ms) }
        }
        val controls=row()
        controls.gravity=Gravity.CENTER
        val jump=prefs.getBoolean("jumps",false)
        fun shuffle() = icon("shuffle","셔플",if (q.shuffled) primary else sub,q.shuffled,23) {
            q.shuffled=!q.shuffled; q.order(); player.changed()
            player.toast(if(q.shuffled) "셔플 켜짐" else "셔플 꺼짐")
        }
        fun repeatIcon() = icon("repeat","반복",if (q.repeat>0) primary else sub,q.repeat==2,23) {
            q.repeat=(q.repeat+1)%3;player.changed()
            player.toast(listOf("반복 꺼짐","전체 반복","한 곡 반복")[q.repeat])
        }
        fun jumpView(key: String) = label((if(key=="left") "−" else "+")+prefs.getInt(key,5)+"초",14,sub,600,true).apply {
            surface(skin,"icon",radius=14,ripple=true); click { jump(key) }
        }
        controls.put(if(jump) jumpView("left") else shuffle(),0,52,1f)
        controls.put(icon("previous","이전 곡",text,size=28) { player.previous() },0,56,1f)
        val mainSize = if (compact || availableWidth<340) 54 else 62
        controls.put(playButton(29),mainSize,mainSize)
        controls.put(icon("next","다음 곡",text,size=28) { player.next() },0,56,1f)
        controls.put(if(jump) jumpView("right") else repeatIcon(),0,52,1f)
        group.put(controls)
        val extras=row()
        if (jump) { extras.put(shuffle(),48,48);extras.put(repeatIcon(),48,48) }
        extras.put(rateButton(),56,48)
        val ab=label(if (player.a>=0 && player.b<0) "A ···" else "A–B",14,if(player.a>=0) primary else sub,700,true)
        ab.letterSpacing=skin.style.tracking
        ab.surface(skin,"icon",if (player.a>=0) accent.alpha(.15f) else 0,skin.style.corner,ripple=true)
        ab.click { player.mark() }
        ab.setOnLongClickListener { player.cancelAB();footer();true }
        extras.put(ab,48,48)
        var muted=prefs.getBoolean("muted",false)
        var volume=prefs.getInt("volume",65)
        val amount=label("$volume%",13,text,500,true)
        val vol=slider(SliderRole.VOLUME,volume,100,"앱 음량",{
            volume=it; amount.text=getString(R.string.volume,volume); player.volume(it,muted)
        },{})
        if (jump && availableWidth<400) {
            val switches=row()
            switches.gravity=Gravity.CENTER
            while (extras.childCount>0) {
                val v=extras.getChildAt(0);extras.removeView(v);switches.put(v,0,48,1f)
            }
            group.put(switches)
        }
        extras.put(icon("mute",if(muted)"음소거 해제" else "음소거",if(muted) primary else sub,muted,22) {
            muted=!muted; player.volume(volume,muted); footer()
        },48,48)
        extras.put(vol,0,48,1f)
        extras.put(amount,46,48)
        group.put(extras,gap=if(compact)0 else 5)
        bar.put(group)
    }
    bottom.addView(bar,FrameLayout.LayoutParams(MATCH,WRAP))
}

// Measure the metadata first. The cover takes the remaining space, so a
// long title, A–B markers or a large font never pushes the buttons offscreen.
private class AlbumScroll(context: android.content.Context) : ScrollView(context) {
    lateinit var cover: View
    override fun onMeasure(widthMeasureSpec: Int,heightMeasureSpec: Int) {
        val available=MeasureSpec.getSize(heightMeasureSpec)
        val w=MeasureSpec.getSize(widthMeasureSpec)
        val layout=cover.layoutParams
        val minimum=context.dp(120)
        layout.width=minimum
        layout.height=minimum
        getChildAt(0).measure(widthMeasureSpec,MeasureSpec.makeMeasureSpec(0,MeasureSpec.UNSPECIFIED))
        val rest=available-getChildAt(0).measuredHeight+minimum
        val edge=minOf(rest,w-context.dp(80),context.dp(382)).coerceAtLeast(minimum)
        layout.width=edge
        layout.height=edge
        cover.forceLayout()
        getChildAt(0).forceLayout()
        super.onMeasure(widthMeasureSpec,heightMeasureSpec)
    }
}

fun MainActivity.now(): View {
    val s=song ?: return empty("재생할 곡을 선택하세요","보관함에서 곡을 누르면 재생이 시작됩니다.","보관함 열기") { go(Page.LIBRARY) }
    if (state.lyrics) return lyricPage(s)
    val body=column()
    body.gravity=Gravity.CENTER
    body.pad(20,if(compact) 10 else 20)
    body.click { if (prefs.getBoolean("blankStop",false)) player.stop() else player.toggle() }
    val cover=art("cover",bitmap,s.id.hashCode())
    cover.isClickable=true
    cover.contentDescription="${s.title} 표지"
    body.put(cover,120,120)
    body.put(trackDetails(s.title,s.singer,s.record,s),gap=if(compact) 12 else 22)
    return scrolling(body,AlbumScroll(this).also { it.cover=cover })
}

fun MainActivity.trackDetails(title: String,artist: String,record: String,source: Song?): View {
    val sample=source==null
    val stack=column()
    val head=label(title,skin.titleSize,skin["text"],skin.titleWeight,true,2,skin.titleSpacing,true)
    head.isClickable=!sample
    head.breakStrategy=android.graphics.text.LineBreaker.BREAK_STRATEGY_SIMPLE
    head.hyphenationFrequency=android.text.Layout.HYPHENATION_FREQUENCY_NONE
    stack.put(head)
    val singer=label(artist,17,skin["accent"],600,true,2)
    singer.isClickable=!sample
    stack.put(singer,WRAP,gap=8)
    val album=label(record,15,skin["sub"],400,true,2,skin.albumSpacing)
    if (!sample) album.click { go(Page.ALBUM,record) }
    album.minHeight=dp(if(sample) 34 else 48)
    stack.put(album)
    val actions=row()
    actions.gravity=Gravity.CENTER
    fun action(v: View, width: Int = 48) {
        if (sample) { v.isClickable=false; v.isFocusable=false }
        actions.put(v,width,WRAP,gap=if(actions.childCount==0) 0 else 8)
    }
    val fav=source?.favorite ?: false
    action(icon("favorite",if(fav)"즐겨찾기 해제" else "즐겨찾기 추가",skin[if(fav)"accent" else "sub"],fav,23) {
        source?.let { favorite(it) }
    })
    val linked=source!=null && (source.lyrics.isNotBlank() || words!=null)
    val primary=!linked && skin.primaryLyrics
    val lyrics=button(if (linked) "가사 보기" else "가사 파일 연결",primary,if(primary)"primaryButton" else "chip") {
        if (linked) { selectLyrics(true);render(false) }
        else if (source!=null) pick(LYRICS,source.id)
    }
    lyrics.pad(10,10)
    action(lyrics,min(158,availableWidth-(if(linked) 216 else 166)).coerceAtLeast(90))
    if (linked) action(icon("lyrics","가사 관리") { lyricsMenu(requireNotNull(source)) })
    action(icon("more","곡 메뉴") { q.current?.let { actions(listOf(it)) } })
    stack.put(actions,gap=if(sample) 4 else 7)
    return stack
}
private fun MainActivity.lyricsMenu(s: Song) {
    if (s.lyrics.isEmpty()) {
        menu("내장 가사",listOf("가사 파일 연결" to { pick(LYRICS,s.id) }))
        return
    }
    menu("가사",listOf(
        (if (lyricsError) "가사 파일 다시 연결" else "가사 파일 변경") to { pick(LYRICS,s.id) },
        "연결 해제" to {
            editLibrary({ data,_ ->
                val current=data.songs.getValue(s.id)
                require(current.lyrics==s.lyrics)
                data.replace(current.copy(lyrics="",cp949=false))
            }) {
                selectLyrics(false);render(false)
            }
        }
    ))
}
private fun MainActivity.lyricPage(s: Song): View {
    val body=column()
    val head=row()
    head.pad(12,4)
    head.put(icon("back","표지로") { back() },48,48)
    head.put(label(s.title,17,weight=650,center=true),0,WRAP,1f)
    head.put(icon("more","가사 관리") { lyricsMenu(s) },48,48)
    body.put(head)
    val source=words
    if (source!=null && lyricsError) {
        body.put(button("내장 가사 표시 중 · 외부 가사 다시 연결") { pick(LYRICS,s.id) },gap=6,side=16)
    }
    if (source==null) {
        body.put(label(if(lyricsError) "가사 파일을 다시 연결하세요." else "가사를 읽는 중입니다.",16,skin["sub"],500,true),MATCH,0,1f)
        return body
    }
    val paragraph=prefs.getBoolean("paragraph",false) && source.timed
    var active=Long.MIN_VALUE
    var display=source.lines
    val adapter=Rows({display.size}) { i,_ ->
        val line=display[i]
        val on=line.ms>=0 && line.ms==active
        val item=label(line.text,19,skin[if (on) "accent" else "sub"],if (on) 750 else 450,true,Int.MAX_VALUE)
        item.pad(12,12)
        item.minHeight=dp(48)
        item.setLineSpacing(dp(4).toFloat(),1f)
        item.surface(skin,if(on)"currentLyric" else "lyric",if(on) skin["selected"] else 0,14,ripple=line.ms>=0)
        if(line.ms>=0) item.click { player.seek(line.ms) }
        item
    }
    val view=rows(adapter)
    body.put(view,MATCH,0,1f)
    val actions=row()
    actions.pad(16,6)
    val follow=button("현재 가사로",part="chip") {
        state.follow=true;active=Long.MIN_VALUE; lyricsUpdate?.invoke(player.position())
    }
    view.setOnScrollListener(object: AbsListView.OnScrollListener {
        override fun onScroll(v:AbsListView,a:Int,b:Int,c:Int) {}
        override fun onScrollStateChanged(v:AbsListView,status:Int) {
            if (status==AbsListView.OnScrollListener.SCROLL_STATE_TOUCH_SCROLL && !paragraph) {
                state.follow=false
                follow.visibility=View.VISIBLE
            }
        }
    })
    if (source.timed) {
        actions.put(button(if(paragraph) "전체 가사" else "현재 문단") {
            prefs.edit().putBoolean("paragraph",!paragraph).apply()
            state.follow=true;state.offset=0;state.index=0;render(false)
        },0,WRAP,1f)
        follow.visibility=if(state.follow) View.GONE else View.VISIBLE
        actions.put(follow,0,WRAP,1f,12)
        body.put(actions)
    }
    lyricsUpdate={ ms ->
        val current=source.current(ms)
        if (current!=active) {
            val initial=active==Long.MIN_VALUE
            active=current
            if (paragraph) display=if(current<0) listOf(source.lines.first()) else source.lines.filter { it.ms==current }
            adapter.notifyDataSetChanged()
            if (state.follow && !paragraph && active>=0) {
                follow.visibility=View.GONE
                val index=display.indexOfFirst { it.ms==active }
                if (initial || !ValueAnimator.areAnimatorsEnabled()) view.setSelectionFromTop(index,view.height/3)
                else view.smoothScrollToPositionFromTop(index,view.height/3,230)
            }
        }
    }
    return body
}
