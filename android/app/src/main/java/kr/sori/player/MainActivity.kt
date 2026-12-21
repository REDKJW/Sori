package kr.sori.player

import android.app.*
import android.content.*
import android.content.res.Configuration
import android.graphics.*
import android.graphics.drawable.ColorDrawable
import android.net.Uri
import android.os.*
import android.view.*
import android.view.inputmethod.InputMethodManager
import android.widget.*
import android.window.OnBackInvokedDispatcher
import java.util.concurrent.Executors

enum class Page { LIBRARY, NOW, QUEUE, LISTS, PLAYLIST, ALBUM, SETTINGS, BEHAVIOR, THEMES }
data class Scene(val page: Page, val key: String = "", var query: String = "", var sort: Int = 0,
                 var filter: Int = 0, var index: Int = 0, var offset: Int = 0, var search: Boolean = false,
                 var lyrics: Boolean = false, var follow: Boolean = true, val selection: MutableSet<String> = mutableSetOf())

class MainActivity : Activity(), ServiceConnection {
    val fonts by lazy { ThemeFonts { file -> android.graphics.fonts.Font.Builder(assets,"fonts/$file").build() } }
    var themeCovers: Map<String,Bitmap> = emptyMap()
    lateinit var player: Playback
    val vault get() = player.vault
    val prefs get() = player.prefs
    val q get() = player.q
    val song get() = player.song
    var skin = Skin(true)
    var preview: Skin? = null
    var imported: ByteArray? = null
    val jobs = Executors.newSingleThreadExecutor()
    val main = Handler(Looper.getMainLooper())
    val history = ArrayDeque<Scene>()
    var state = Scene(Page.LIBRARY)
    val page get() = state.page
    lateinit var navigation: NavigationLayout
    lateinit var screen: LinearLayout
    lateinit var content: FrameLayout
    lateinit var bottom: FrameLayout
    var ratePopup: PopupWindow?=null
    var list: ListView? = null
    var scroll: ScrollView? = null
    var visible = listOf<Entry>()
    var artKey: Song? = null
    var bitmap: Bitmap? = null
    var words: Words? = null
    var lyricsError = false
    var lyricsUpdate: ((Long) -> Unit)? = null
    var progress: ((Long) -> Unit)? = null
    var waiting = false
    var target = ""
    var ready = false
    private var deferred: (() -> Unit)? = null
    private val incoming=ArrayDeque<AudioRequest>()
    private var bound = false
    var topInset = 0
    private var resumed = false
    private var shownId: String? = null
    private var shownQueue: List<Entry>? = null
    fun saveRowOrder() {
        shownQueue=q.rows
        player.save()
    }
    val availableWidth get() = if (screen.width>0) ((screen.width-screen.paddingLeft-screen.paddingRight)/resources.displayMetrics.density).toInt() else resources.configuration.screenWidthDp
    val availableHeight get() = if (screen.height>0) ((screen.height-screen.paddingTop-screen.paddingBottom)/resources.displayMetrics.density).toInt() else resources.configuration.screenHeightDp
    val compact get() = availableHeight < 525

    override fun onCreate(saved: Bundle?) {
        super.onCreate(saved)
        window.setDecorFitsSystemWindows(false)
        screen = column()
        navigation = NavigationLayout(this)
        setContentView(navigation)
        navigation.applyMode()
        target = saved?.getString("target").orEmpty()
        if (saved != null) state = Scene(Page.valueOf(saved.getString("page")!!),saved.getString("key").orEmpty(),
            saved.getString("query").orEmpty(), saved.getInt("sort"),saved.getInt("filter"),saved.getInt("index"),
            saved.getInt("offset"),saved.getBoolean("search"),saved.getBoolean("lyrics"))
        if (Build.VERSION.SDK_INT >= 33) onBackInvokedDispatcher.registerOnBackInvokedCallback(
            OnBackInvokedDispatcher.PRIORITY_DEFAULT) { back() }
        if (saved==null) receive(intent)
        else {
            setIntent(Intent(this,MainActivity::class.java))
            for (i in 0 until saved.getInt("incoming")) {
                val items=saved.getStringArrayList("share$i").orEmpty().map(Uri::parse)
                incoming.addLast(AudioRequest(items,true,saved.getBoolean("persist$i")))
            }
        }
        bound = bindService(Intent(this,Playback::class.java),this,BIND_AUTO_CREATE)
    }
    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        receive(intent)
    }
    private fun receive(source: Intent) {
        setIntent(Intent(this,MainActivity::class.java))
        val request=sharedRequest(source) { uri ->
            checkUriPermission(uri,Process.myPid(),Process.myUid(),Intent.FLAG_GRANT_READ_URI_PERMISSION)==
                android.content.pm.PackageManager.PERMISSION_GRANTED
        } ?: return
        incoming.addLast(request)
        dispatchFiles()
    }
    private fun dispatchFiles() {
        if (!ready || !resumed) return
        val action=deferred
        deferred=null
        action?.invoke()
        while (incoming.isNotEmpty()) player.imports.offer(incoming.removeFirst())
    }
    private fun importedAudio(result: AudioResult) {
        if (!ready || !resumed || isFinishing || isDestroyed) { player.toast(result.summary);return }
        if (result.shared && result.added.isNotEmpty()) {
            hideKeyboard()
            preview=null
            imported=null
            if (page!=Page.LIBRARY) {
                remember()
                if (history.size>=40) history.removeFirst()
                history.addLast(state)
            }
            state=Scene(Page.LIBRARY,index=vault.songs.size-result.added.size)
            render(false)
        } else if (result.added.isNotEmpty()) render()
        if (result.failed.isEmpty()) player.toast(result.summary)
        else prompt(result.summary,result.failed.take(12).joinToString("\n")) {}
    }
    override fun onSaveInstanceState(out: Bundle) {
        remember()
        out.putInt("incoming",incoming.size)
        incoming.forEachIndexed { i,request ->
            out.putStringArrayList("share$i",ArrayList(request.uris.map { it.toString() }))
            out.putBoolean("persist$i",request.persistable)
        }
        out.putString("target",target)
        out.putString("page",page.name)
        out.putString("key",state.key)
        out.putString("query",state.query)
        out.putInt("sort",state.sort)
        out.putInt("filter",state.filter)
        out.putInt("index",state.index)
        out.putInt("offset",state.offset)
        out.putBoolean("search",state.search)
        out.putBoolean("lyrics",state.lyrics)
        super.onSaveInstanceState(out)
    }
    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        screen.post { render() }
    }
    override fun onServiceConnected(name: ComponentName, binder: IBinder) {
        player = (binder as Playback.Local).service
        if (vault.warning.isNotEmpty()) player.toast(vault.warning)
        val nameOfTheme = vault.active
        jobs.execute {
            val loaded = runCatching { vault.load(nameOfTheme) }.getOrNull()
            val thumbs=vault.catalog.keys().asSequence().mapNotNull { key ->
                val filename=vault.catalog.getString(key)+".png"
                runCatching { assets.open(filename).use { BitmapFactory.decodeStream(it) } }.getOrNull()?.let { key to it }
            }.toMap()
            ui {
                themeCovers=thumbs
                skin = loaded ?: Skin(true)
                if (loaded == null) player.toast("테마를 읽지 못해 기본 화면으로 열었습니다.")
                ready = true
                player.change = ::onPlayback
                player.imports.completed=::importedAudio
                render(false)
                dispatchFiles()
            }
        }
    }
    override fun onServiceDisconnected(name: ComponentName) { ready = false }
    override fun onStart() {
        super.onStart()
        resumed = true
        dispatchFiles()
        if (ready && page==Page.LIBRARY && visible.size!=vault.songs.size && state.filter==0 && !state.search) render()
        main.post(tick)
    }
    override fun onStop() {
        ratePopup?.dismiss()
        resumed = false
        main.removeCallbacks(tick)
        if (ready) { player.position(); player.save() }
        super.onStop()
    }
    override fun onDestroy() {
        if (::player.isInitialized) {
            player.change = null
            player.imports.completed=null
        }
        main.removeCallbacksAndMessages(null)
        if (bound) unbindService(this)
        jobs.shutdown()
        super.onDestroy()
    }
    private val tick = object : Runnable {
        override fun run() {
            if (ready) {
                val position = player.position()
                progress?.invoke(position)
                lyricsUpdate?.invoke(position)
            }
            if (resumed) main.postDelayed(this,if (ready && player.playing) player.rate.updateDelay else 150L)
        }
    }
    fun ui(block: () -> Unit) { main.post { if (!isDestroyed && !isFinishing) block() } }
    fun safe(block: () -> Unit) {
        try { block() } catch (_: Exception) { player.toast("저장하지 못했습니다. 저장 공간과 파일 접근 권한을 확인하세요.") }
    }
    override fun onActivityResult(code: Int,result: Int,data: Intent?) {
        super.onActivityResult(code,result,data)
        if (result != RESULT_OK || data == null) return
        val uris = mutableListOf<Uri>()
        data.clipData?.let { c -> for (i in 0 until c.itemCount) c.getItemAt(i).uri?.let(uris::add) }
        if (uris.isEmpty()) data.data?.let(uris::add)
        val action = { handleFiles(code,uris) }
        if (ready && resumed) action() else deferred = action
    }
    private fun onPlayback() {
        if (!ready) return
        val changed = shownId != q.current?.id
        if (changed && page==Page.NOW) {
            state.index=0; state.offset=0; state.follow=true
            render(false)
            return
        }
        if (changed || page == Page.QUEUE && shownQueue !== q.rows) render()
        else {
            if (page == Page.NOW && !state.lyrics && !player.loading) loadArt()
            footer()
        }
    }
    fun loadArt() {
        val current = song
        if (current == artKey || current!=null && current.copy(favorite=!current.favorite)==artKey) return
        artKey = current
        bitmap = null
        words = null
        lyricsError = false
        if (current == null) return
        jobs.execute {
            val art = player.docs.cover(current)
            val parsed = if (current.lyrics.isBlank()) null else runCatching {
                player.docs.lyrics(Uri.parse(current.lyrics),current.cp949)
            }.getOrNull()
            ui {
                if (artKey == current) {
                    bitmap = art
                    words = parsed
                    lyricsError = parsed == null && current.lyrics.isNotEmpty()
                    if (page == Page.NOW) render() else footer()
                }
            }
        }
    }
    fun remember() {
        list?.let {
            if (it.childCount>0) { state.index=it.firstVisiblePosition; state.offset=it.getChildAt(0).top-it.paddingTop }
        }
        scroll?.let { state.offset=it.scrollY }
    }
    fun go(next: Page,key: String = "",search: Boolean = false) {
        remember()
        hideKeyboard()
        if (page != next || key != state.key || search) {
            if (history.size>=40) history.removeFirst()
            history.addLast(state)
            state=Scene(next,key,search=search)
        }
        render(false)
    }
    fun hideKeyboard() {
        getSystemService(InputMethodManager::class.java).hideSoftInputFromWindow(screen.windowToken,0)
    }
    @Deprecated("Android 11 and 12") override fun onBackPressed() = back()
    fun back() {
        hideKeyboard()
        when {
            !ready -> finish()
            preview != null -> { preview=null; imported=null; render(false) }
            state.selection.isNotEmpty() -> { state.selection.clear(); render() }
            state.search -> { state.search=false; state.query=""; render(false) }
            page == Page.NOW && state.lyrics -> { state.lyrics=false; state.offset=0; render(false) }
            history.isNotEmpty() -> { state=history.removeLast(); render(false) }
            page!=Page.LIBRARY -> { state=Scene(Page.LIBRARY); render(false) }
            else -> finish()
        }
    }

    fun render(preserve: Boolean = true) {
        if (!ready || isDestroyed) return
        ratePopup?.dismiss()
        if (preserve) remember()
        shownId = q.current?.id
        shownQueue = q.rows
        loadArt()
        screen.removeAllViews()
        list=null; scroll=null; lyricsUpdate=null; progress=null
        val lightBar = if (Color.luminance(skin["header"])>.179)
            WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS else 0
        val lightNav = if (Color.luminance(navigation.style(skin))>.179)
            WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS else 0
        window.insetsController?.setSystemBarsAppearance(lightBar or lightNav,
            WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS or WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS)
        screen.surface(skin,"background",skin["background"],image=skin.art["background"])
        screen.put(header())
        content = FrameLayout(this)
        bottom = FrameLayout(this)
        screen.put(content,MATCH,0,1f)
        screen.put(bottom)
        val pageBody = when (page) {
            Page.NOW -> now()
            Page.SETTINGS,Page.BEHAVIOR,Page.THEMES -> settingsPage()
            Page.LISTS -> playlists()
            else -> tracks()
        }
        content.addView(pageBody,FrameLayout.LayoutParams(MATCH,MATCH))
        footer()
    }
    fun scrolling(body: View, container: ScrollView = ScrollView(this)): ScrollView = container.also { sc ->
        scroll=sc
        sc.isFillViewport=true
        sc.addView(body,FrameLayout.LayoutParams(MATCH,WRAP))
        val y = state.offset.coerceAtLeast(0)
        sc.addOnLayoutChangeListener(object: View.OnLayoutChangeListener {
            override fun onLayoutChange(v: View,l: Int,t: Int,r: Int,b: Int,ol: Int,ot: Int,or: Int,ob: Int) {
                sc.removeOnLayoutChangeListener(this)
                sc.scrollTo(0,y)
            }
        })
    }
    fun menu(title: String, options: List<Pair<String,() -> Unit>>) {
        val body=column()
        body.pad(16)
        body.put(label(title,19,skin["text"],700,lines=3).apply { pad(10,12) })
        val dialog=dialog(body)
        for ((name,action) in options) {
            val item = label(name,16,if (name.contains("제거")||name.contains("삭제")) skin["danger"] else skin["text"],500,lines=3)
            item.pad(12,12)
            item.minHeight=dp(52)
            item.surface(skin,"row",radius=12,ripple=true)
            item.click { dialog.dismiss(); action() }
            body.put(item)
        }
        dialog.show()
    }
    fun dialog(body: LinearLayout): Dialog {
        val dialog=Dialog(this)
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE)
        val holder=ScrollView(this)
        holder.surface(skin,"dialog",skin["hover"],24)
        holder.addView(body,FrameLayout.LayoutParams(MATCH,WRAP))
        dialog.setContentView(holder)
        dialog.window?.apply {
            setBackgroundDrawable(ColorDrawable(Color.TRANSPARENT))
            setLayout(minOf(dp(440),dp(availableWidth-28)),WRAP)
            setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE)
        }
        return dialog
    }
    fun prompt(title: String, explanation: String, ok: String = "확인", initial: String? = null,
               numeric: Boolean = false, confirm: (String) -> Unit) {
        val body = column()
        body.pad(22)
        body.put(label(title,20,skin["text"],700,lines=3))
        if (explanation.isNotBlank()) body.put(label(explanation,15,skin["sub"],lines=20).apply { setLineSpacing(dp(3).toFloat(),1f) },gap=14)
        val input = initial?.let { field(it,"",numeric) }
        if (input!=null) body.put(input,gap=16)
        val d=dialog(body)
        val actions=row()
        actions.put(button("취소") { d.dismiss() },0,WRAP,1f)
        val accept = { d.dismiss(); confirm(input?.text?.toString()?.trim().orEmpty()) }
        actions.put(button(ok,true,action=accept),0,WRAP,1f,12)
        body.put(actions,gap=22)
        input?.setOnEditorActionListener { _,_,_ -> accept(); true }
        d.show()
        input?.apply { requestFocus(); selectAll() }
    }
    fun field(value: String,hintText: String,numeric: Boolean=false) = EditText(this).apply {
        setSingleLine()
        if (numeric) inputType=android.text.InputType.TYPE_CLASS_NUMBER
        hint=hintText
        setText(value)
        textSize=16f
        setTextColor(skin["text"])
        setHintTextColor(skin["faint"])
        typeface=fonts.face(skin,400)
        surface(skin,"search",skin["field"],16)
        pad(16,10)
        minHeight=dp(48)
        setSelection(text.length)
    }
    override fun onKeyDown(code: Int,event: KeyEvent): Boolean {
        if (!ready || currentFocus is EditText) return super.onKeyDown(code,event)
        when {
            event.isCtrlPressed && code==KeyEvent.KEYCODE_O -> pick(ADD)
            event.isCtrlPressed && code==KeyEvent.KEYCODE_F -> go(Page.LIBRARY,search=true)
            event.isCtrlPressed && code in listOf(19,20) -> moveRows(if(code==19) -1 else 1)
            code==KeyEvent.KEYCODE_ESCAPE -> if (player.a>=0 && !state.search) { player.cancelAB(); footer() } else back()
            code==KeyEvent.KEYCODE_SPACE -> player.toggle()
            code==KeyEvent.KEYCODE_L && event.repeatCount==0 -> player.mark()
            code==KeyEvent.KEYCODE_DPAD_LEFT -> jump("left")
            code==KeyEvent.KEYCODE_DPAD_RIGHT -> jump("right")
            page==Page.NOW && code in listOf(19,20) -> {
                val key = if (code==19) "up" else "down"
                if (prefs.getInt(key,0)>0) jump(key)
                else list?.smoothScrollBy(dp(if(code==19) -76 else 76),130)
            }
            else -> return super.onKeyDown(code,event)
        }
        return true
    }
}

fun MainActivity.header(): View {
    val bar=column()
    val fg=skin.bar("header","text")
    val sub=skin.bar("header","sub")
    val accent=skin.bar("header","accent")
    bar.surface(skin,"header",skin.colors["header"] ?: 0,image=skin.art["header"])
    val top=row()
    top.setPadding(dp(10),topInset+dp(3),dp(10),dp(3))
    val title=when(page) {
        Page.PLAYLIST -> vault.lists.find { it.id==state.key }?.name ?: "플레이리스트"
        Page.ALBUM -> state.key
        Page.SETTINGS -> "설정"
        Page.BEHAVIOR -> "재생 동작"
        Page.THEMES -> if (preview!=null) "미리보기" else "테마 관리"
        else -> ""
    }
    if (title.isNotBlank()) {
        top.put(icon("back","뒤로",fg) { back() },48,48)
        top.put(label(title,20,fg,700),0,WRAP,1f,4)
    } else {
        val brand = ImageView(this)
        if (skin.art["logo"]==null) brand.setImageResource(R.drawable.brand) else brand.setImageBitmap(skin.art["logo"])
        brand.surface(skin,"logo",radius=6)
        top.put(brand,32,32,gap=10)
        top.put(label("Sori",25,fg,750),0,WRAP,1f,10)
    }
    if (page !in listOf(Page.SETTINGS,Page.BEHAVIOR,Page.THEMES)) {
        top.put(icon("search","전체 검색",sub,part="icon") { go(Page.LIBRARY,search=true) },48,48)
        top.put(icon("add","MP3 파일 추가",sub,part="icon") { pick(ADD) },48,48)
        top.put(icon("settings","설정",sub) { go(Page.SETTINGS) },48,48)
    }
    bar.put(top)
    if (title.isBlank() && !compact) {
        val tabs=row()
        tabs.pad(12,0)
        listOf(Page.LIBRARY to "보관함", Page.NOW to "재생 중",Page.QUEUE to "대기열",Page.LISTS to "목록").forEach { (dest,text) ->
            val current = page==dest
            val tab=column()
            tab.surface(skin,"tab",radius=9,ripple=true)
            tab.isSelected=current
            val caption=label(text,15,if(current) fg else sub,if(current) 700 else 500,true)
            caption.letterSpacing=skin.style.tracking
            val thickness=2
            tab.put(caption,MATCH,48-thickness)
            tab.put(View(this).apply { setBackgroundColor(if (current) accent else 0) },40,thickness)
            tab.click { if (!current) go(dest) }
            tabs.put(tab,0,48,1f)
        }
        bar.put(tabs)
    } else if (title.isBlank()) top.getChildAt(1).click {
        menu("Sori",listOf("보관함" to { go(Page.LIBRARY) },"재생 중" to { go(Page.NOW) },
            "대기열" to { go(Page.QUEUE) },"플레이리스트" to { go(Page.LISTS) }))
    }
    bar.put(View(this).apply { setBackgroundColor(skin.bar("header","rule")) },MATCH,1)
    return bar
}
