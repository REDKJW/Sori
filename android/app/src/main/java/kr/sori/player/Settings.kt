package kr.sori.player

import android.graphics.Color
import android.graphics.drawable.ColorDrawable
import android.view.*
import android.widget.*

fun Skin.disabledSettingMask()=ColorDrawable(this["hover"].alpha(.42f))
fun modeDetail(switchable:Boolean,mode:BaseMode)=if (switchable) mode.title else "이 테마에서는 전환할 수 없습니다"

fun MainActivity.setting(title: String,detail: String="",checked: Boolean?=null,grouped: Boolean=false,
                         thumb: String?=null,enabled: Boolean=true,action: () -> Unit): View {
    val r=row()
    r.pad(15,if(thumb==null) 14 else 11)
    if (thumb!=null && thumb !in vault.custom && vault.catalog.has(thumb)) {
        val image=themeCovers[thumb]
        if (image!=null) {
            val cover=View(this)
            cover.surface(skin,"",skin["field"],2,image)
            r.put(cover,48,48)
            r.space(14)
        }
    }
    val labels=column()
    labels.put(label(title,16,skin["text"],600,lines=3))
    if (detail.isNotEmpty()) labels.put(label(detail,14,skin["sub"],lines=4),gap=5)
    r.put(labels,0,WRAP,1f)
    if (thumb!=null && thumb==vault.active)
        r.put(Glyph(this,"check",skin["accent"],extent=22f,style=skin.style),26,28,gap=8)
    else if (checked==null) r.put(Glyph(this,"chevron",skin["faint"],extent=18f,style=skin.style),26,28,gap=8)
    else {
        val toggle=row()
        val corner=minOf(skin.style.corner,14)
        toggle.surface(skin,"toggle",skin[if (checked) "primary" else "rule"],corner)
        toggle.gravity=Gravity.CENTER_VERTICAL or if(checked) Gravity.END else Gravity.START
        toggle.pad(3)
        val thumb=View(this)
        thumb.surface(skin,"",if(checked) skin["onPrimary"] else Color.WHITE,(corner-2).coerceAtLeast(1))
        toggle.put(thumb,20,20)
        toggle.contentDescription=if(checked) "켜짐" else "꺼짐"
        r.put(toggle,46,26,gap=10)
    }
    r.minimumHeight=dp(56)
    if (grouped) r.surface(skin,"",if(thumb==vault.active) skin["selected"] else 0,0,ripple=enabled)
    else r.surface(skin,"card",skin["hover"].alpha(.94f),skin.style.corner,ripple=enabled)
    if (enabled) r.click(action) else {
        r.isEnabled=false
        r.isClickable=false
        r.isFocusable=false
        r.foreground=skin.disabledSettingMask()
        r.foregroundGravity=Gravity.FILL
        r.descendantFocusability=ViewGroup.FOCUS_BLOCK_DESCENDANTS
        r.importantForAccessibility=View.IMPORTANT_FOR_ACCESSIBILITY_YES
        r.contentDescription=listOf(title,detail).filter { it.isNotBlank() }.joinToString(", ")
        for (i in 0 until r.childCount) {
            r.getChildAt(i).importantForAccessibility=View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS
        }
    }
    return r
}
fun MainActivity.settingsPage(): View {
    if (preview!=null) return themePreview()
    val body=column()
    body.pad(16,8)
    lateinit var group: LinearLayout
    fun section(name: String) {
        val heading=label(name,14,skin["accent"],650)
        heading.pad(4,3)
        heading.letterSpacing=skin.style.tracking
        body.put(heading,gap=18)
        group=column()
        group.surface(skin,"card",skin["hover"].alpha(.90f),skin.style.corner)
        group.pad(2)
        body.put(group,gap=9)
    }
    fun entry(item: View) {
        if(group.childCount>0) group.put(View(this).apply { setBackgroundColor(skin["rule"].alpha(.42f)) },MATCH,1,side=14)
        group.put(item)
    }
    fun option(name: String,desc: String="",flag: Boolean?=null,theme: String?=null,enabled: Boolean=true,act: () -> Unit) {
        entry(setting(name,desc,flag,true,theme,enabled,act))
    }
    fun toggle(key: String,name: String,detail: String="") {
        val value=prefs.getBoolean(key,false)
        option(name,detail,value) {
            prefs.edit().putBoolean(key,!value).apply()
            if (key=="resume") { player.position(); player.save() }
            render()
        }
    }
    when (page) {
        Page.SETTINGS -> {
            section("화면")
            option("테마 관리",skin.name) { go(Page.THEMES) }
            val displayed=skin
            val switchable=displayed.modeTarget(vault.active)!=null
            option("화면 모드",modeDetail(switchable,vault.baseMode),enabled=switchable) {
                if (skin!==displayed) return@option
                val selected=vault.baseMode
                menu("기본 테마 화면 모드",BaseMode.entries.map { mode ->
                    (if (selected==mode) "✓  ${mode.title}" else mode.title) to {
                        if (skin===displayed && displayed.modeTarget(vault.active)!=null)
                            saveTheme({ applyTheme(displayed.name,null,mode) }) {
                                skin=Skin(vault.baseName==DARK);render()
                            }
                    }
                })
            }
            val hidden=prefs.getBoolean("hideNavigation",false)
            option("하단 탐색 바",if(hidden) "기본 숨김 · 아래에서 쓸어 올려 잠시 표시" else "자동 · 시스템 기본 여백 사용") {
                val options=listOf("자동 · 시스템 기본 여백","기본 숨김 · 쓸어 올려 잠시 표시")
                menu("하단 탐색 바",options.mapIndexed { i, label ->
                    val hide = i==1
                    (if (hidden==hide) "✓  $label" else label) to {
                        prefs.edit().putBoolean("hideNavigation",hide).apply()
                        navigation.applyMode(hide)
                        render()
                    }
                })
            }
            section("재생")
            toggle("resume","이어 듣기","다시 열 때 대기열과 위치를 일시정지 상태로 복원")
            option("재생 동작","시간 이동, 이전 곡, 음량과 여백 탭") { go(Page.BEHAVIOR) }
            option("출력 장치",player.deviceName()) {
                val choices=listOf(null)+player.outputs()
                menu("출력 장치",choices.map { dev -> player.deviceName(dev) to { player.output(dev);render() } })
            }
            option("알림음 재생 시 동작",player.alertMode.title) {
                menu("알림음 재생 시 동작",AlertMode.entries.map { mode ->
                    (if (mode==player.alertMode) "✓  ${mode.title}" else mode.title) to {
                        player.setAlertMode(mode);render()
                    }
                })
            }
            section("음향")
            val normalize=prefs.getBoolean("normalize",false)
            option("음량 평준화","음량 정보가 있는 곡에만 적용됩니다",normalize) {
                player.setNormalization(!normalize);render()
            }
            option("이퀄라이저",player.preset.title+if(player.eqUnavailable) " · 현재 출력에서 사용 불가" else "") {
                menu("이퀄라이저",Preset.entries.map { preset ->
                    (if (preset==player.preset) "✓  ${preset.title}" else preset.title) to {
                        player.setPreset(preset);render()
                    }
                })
            }
            section("가사")
            toggle("paragraph","현재 문단만 보기","시각이 있는 가사에 적용")
            val pending=vault.recoverable
            if (pending.isNotEmpty() && !vault.temporary) {
                section("보관함")
                option("미등록 사본 ${pending.size}개","앱에 저장됐지만 보관함에 연결되지 않은 파일") {
                    menu("미등록 사본",listOf(
                        "읽을 수 있는 음원 복구" to { handleCopies(pending,false) },
                        "미등록 사본 삭제" to {
                            prompt("미등록 사본 삭제","Sori 안의 미등록 사본 ${pending.size}개를 삭제합니다. 복구하지 않은 음원과 가사 사본도 포함됩니다. 외부 원본은 유지됩니다.","삭제") {
                                handleCopies(pending,true)
                            }
                        }
                    ))
                }
            }
            body.put(label("Sori  1.4.1   ·   Android",13,skin["faint"],500,true),gap=26)
            body.space(16)
        }
        Page.BEHAVIOR -> {
            section("시간 이동")
            fun numeric(key: String,name: String,initial: Int,range: IntRange,unit: String="초",zero: String="가사 스크롤") {
                val amount=prefs.getInt(key,initial).coerceIn(range)
                val r=row()
                r.pad(12,6)
                r.put(label(name,15,weight=600,lines=3),0,WRAP,1f)
                fun update(n: Int) {
                    if (n !in range) { player.toast("${range.first}~${range.last}$unit 범위로 입력하세요."); return }
                    prefs.edit().putInt(key,n).apply()
                    render()
                }
                fun adjust(text: String,action: () -> Unit) = label(text,20,skin["accent"],600,true).apply {
                    surface(skin,"button",radius=12,ripple=true);click(action)
                }
                r.put(adjust("−") { update((amount-1).coerceIn(range)) },48,48)
                val value=label(if (amount==0) zero else "$amount$unit",14,skin["text"],600,true,2)
                value.surface(skin,"button",skin["field"],12,ripple=true)
                value.click {
                    prompt(name,"${range.first}~${range.last}$unit"+if(range.first==0) "   ·   0은 $zero" else "","저장",amount.toString(),true) {
                        update(it.toIntOrNull() ?: -1)
                    }
                }
                r.put(value,85,WRAP)
                value.minHeight=dp(48)
                r.put(adjust("＋") { update((amount+1).coerceIn(range)) },48,48)
                entry(r)
            }
            numeric("left","뒤로",5,1..600)
            numeric("right","앞으로",5,1..600)
            numeric("up","↑ 위쪽 키",0,0..600)
            numeric("down","↓ 아래쪽 키",0,0..600)
            toggle("jumps","시간 이동 버튼 표시")
            section("조작")
            numeric("step","음량 간격",5,1..100,"%p")
            numeric("restart","이전 곡 기준",3,0..60,zero="직전 곡")
            option("재생 화면 여백 탭",if(prefs.getBoolean("blankStop",false)) "정지" else "일시정지") {
                menu("여백을 누르면",listOf("일시정지","정지").mapIndexed { i,name ->
                    name to { prefs.edit().putBoolean("blankStop",i==1).apply();render() }
                })
            }
            body.put(button("기본값 복원") {
                val edit=prefs.edit()
                listOf("left","right","up","down","step","restart","jumps","blankStop").forEach { edit.remove(it) }
                edit.apply();render()
            },gap=16)
        }
        Page.THEMES -> {
            body.put(button("＋  테마 불러오기",true) { pick(THEME) },gap=10)
            val names=vault.names
            val recommended=listOf("테마 - 컨템포러리","테마 - 하이엔드","테마 - 모던 블랙")
            val sorted=(recommended+names).distinct().filter { it in names && it!=DARK && it!=LIGHT }
            section("기본")
            option("기본 테마",vault.baseMode.title,theme=vault.baseName) { prepareTheme(vault.baseName) }
            section("테마")
            for (name in sorted) {
                val desc=when {
                    name in vault.custom -> "가져온 테마"
                    else -> ""
                }
                option(name.removePrefix("테마 - "),desc,theme=name) { prepareTheme(name) }
            }
        }
        else -> Unit
    }
    body.space(16)
    return scrolling(body)
}

fun MainActivity.prepareTheme(name: String, uri: android.net.Uri? = null) {
    if (waiting) return
    waiting=true
    val from=state
    val store=vault
    jobs.execute {
        val result=runCatching {
            val raw=uri?.let { store.docs.bytes(it,setOf("soritheme"),12*MIB) }
            val parsed=if (raw==null) store.load(name) else Skin.parse(raw)
            val save=if (raw!=null && !raw.contentEquals(store.themeData(parsed.name))) raw else null
            parsed to save
        }
        ui {
            if (!ready || store!==vault) return@ui
            waiting=false
            if (state!==from) return@ui
            result.onSuccess { (theme,data) ->
                remember()
                preview=theme;imported=data;render(false)
            }.onFailure { player.toast("테마를 열 수 없습니다. 버전, 속성, 파일 크기를 확인하세요.") }
        }
    }
}

private fun MainActivity.themePreview(): View {
    val theme=preview!!
    val replace=imported!=null && theme.name in vault.names
    val outside=column()
    outside.pad(16,8)
    outside.put(label(theme.name,18,weight=700,lines=3),gap=4)
    outside.put(label(fonts.describe(theme),13,skin["sub"],lines=4),gap=6)
    if (replace) outside.put(label("같은 이름으로 저장된 테마를 교체합니다.",14,skin["accent"],600,lines=3),gap=8)
    val old=skin
    val sample=column()
    try {
        skin=theme
        sample.surface(skin,"background",skin["background"],16,skin.art["background"])
        val top=row()
        top.pad(16,10)
        top.surface(skin,"header",skin.colors["header"] ?: 0,image=skin.art["header"])
        val logo=ImageView(this)
        if (skin.art["logo"]!=null) logo.setImageBitmap(skin.art["logo"]) else logo.setImageResource(R.drawable.brand)
        logo.surface(skin,"logo",radius=5)
        top.put(logo,28,28)
        top.put(label("Sori",20,skin.bar("header","text"),700),0,WRAP,1f,10)
        top.put(label("재생 중",14,skin.bar("header","sub"),600),WRAP)
        sample.put(top)
        val cover=(availableHeight*.19).toInt().coerceIn(102,186)
        sample.put(art("cover"),cover,cover,gap=20)
        val title=song?.title ?: when (skin.style) {
            PlayerStyle.MONO -> "NOCTURNE"
            else -> "빛이 머문 자리"
        }
        sample.put(trackDetails(title,song?.singer ?: "한여울",song?.record ?: "Still Hours",null),gap=16,side=6)
        val mini=row()
        mini.pad(16,10)
        mini.surface(skin,"player",skin["player"],image=skin.art["player"])
        mini.put(label(title,15,skin.bar("player","text"),600,extra=skin.barSpacing),0,WRAP,1f)
        for (kind in listOf("previous","play","next")) {
            val c=skin.bar("player",if(kind=="play") "onPrimary" else "sub")
            mini.put(icon(kind,"재생 조작 예시",c) {}.apply {
                isClickable=false;isFocusable=false
            },48,48)
        }
        sample.put(mini,gap=18)
    } finally { skin=old }
    outside.put(sample,gap=14)
    val actions=row()
    actions.put(button("취소") { back() },0,WRAP,1f)
    actions.put(button(if(replace)"교체 적용" else "테마 적용",true) {
        val data=imported
        saveTheme({ applyTheme(theme.name,data) }) {
            skin=if (theme.name==DARK || theme.name==LIGHT) Skin(vault.baseName==DARK) else theme
            if (preview===theme) { preview=null;imported=null }
            render()
            player.toast("${skin.name} 적용됨")
        }
    },0,WRAP,1.45f,12)
    outside.put(actions,gap=14)
    if (theme.name in vault.custom && theme.name!=vault.active && imported==null)
        outside.put(button("가져온 테마 제거") {
            prompt("테마 제거","가져온 사본만 제거합니다.","제거") {
                saveTheme({ deleteTheme(theme.name) }) { if (preview===theme) back() else render() }
            }
        },gap=12)
    outside.space(10)
    return ScrollView(this).apply { addView(outside) }
}

private fun MainActivity.saveTheme(operation:Vault.()->Unit,done:()->Unit) {
    if (waiting) return
    waiting=true
    val store=vault
    Storage.io.execute {
        val saved=runCatching { store.operation() }
        ui {
            if (!ready || store!==vault) return@ui
            waiting=false
            saved.onSuccess { done() }.onFailure { player.toast("테마를 저장하지 못했습니다.") }
        }
    }
}

private fun MainActivity.handleCopies(pending:Set<String>,delete:Boolean) {
    val docs=player.docs
    if (waiting) return
    val service=player
    var count=0
    if (delete) {
        editLibrary({ data,_ ->
            for (file in docs.unlisted(data)) if (file.name in pending && file.delete()) count++
            data
        },rescan=true) {
            render()
            player.toast("사본 ${count}개 삭제")
        }
        return
    }
    waiting=true
    vault.prepareAudio({ songs,_ ->
        val index=AudioIndex(songs.values,docs::digest)
        val candidates=pending.mapNotNull { name ->
            if (name.substringAfterLast('.') !in audioExtensions) return@mapNotNull null
            runCatching { docs.recover(name) }.getOrNull()?.also { index.duplicate(it.size,it.digest) }
        }
        val commit:LibraryEdit={ data,_ ->
            val unlisted=docs.unlisted(data).associateBy { it.name }
            val current=index.merge(data.songs,emptyList())
            val known=current.values.mapTo(hashSetOf()) { it.digest }
            val restored=candidates.filter { song ->
                unlisted[song.uri.removePrefix("sori-copy:")]?.length()==song.size && known.add(song.digest)
            }
            count=restored.size
            if (restored.isEmpty()) data else data.copy(songs=index.merge(data.songs,restored))
        }
        commit
    },rescan=true) { result ->
        if (isDestroyed || isFinishing || !ready || player!==service) return@prepareAudio
        waiting=false
        render()
        player.toast(if (result.isSuccess) "${count}곡 복구 · 중복 및 읽을 수 없는 파일은 유지합니다."
            else "복구하지 못했습니다. 기존 파일을 유지합니다.")
    }
}
