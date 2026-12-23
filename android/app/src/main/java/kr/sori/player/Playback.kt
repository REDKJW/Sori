package kr.sori.player

import android.app.*
import android.content.*
import android.media.*
import android.media.session.MediaSession
import android.media.session.PlaybackState
import android.os.*
import android.widget.Toast
import java.util.concurrent.Executors

class Playback : Service() {
    inner class Local : Binder() { val service get() = this@Playback }
    override fun onBind(intent: Intent) = Local()
    lateinit var vault: Vault
    val hasVault get()=::vault.isInitialized
    private val initialCommands=ArrayDeque<String>()
    val docs get()=vault.docs
    private var destroyed=false
    private var opened=false
    private var whenOpen: ((Boolean)->Unit)?=null
    fun whenReady(listener: ((Boolean)->Unit)?) {
        whenOpen=listener
        if (opened) listener?.invoke(::vault.isInitialized)
    }
    val imports=AudioImports(this)
    private val tempo=SessionRate()
    val rate get()=tempo.selected
    val q get() = vault.queue
    val song get() = q.current?.let { vault.songs[it.song] }
    val prefs get() = vault.settings
    var change: (() -> Unit)? = null
    var error = ""
    var playing = false
        private set
    var loading = false
        private set
    var a = -1L
        private set
    var b = -1L
        private set
    private val jobs = Executors.newSingleThreadExecutor()
    private val main = Handler(Looper.getMainLooper())
    private val pauseTimeout = Runnable { if (!playing && !loading) finishAudio() }
    private var restartAfterSeek=false
    @Volatile private var generation = 0
    private var media: MediaPlayer? = null
    private var foreground = false
    private var seeking = false
    private var pending: Long? = null
    private val failed = mutableSetOf<String>()
    private lateinit var audio: AudioManager
    private lateinit var session: MediaSession
    private val attributes = AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
        .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build()
    private var focus:AudioFocusRequest?=null
    private val policy=FocusPolicy()
    private var focusVersion=0
    private var interruptedOutput:Int?=null
    private var lastRoute:Int?=null
    private var retryEq=false
    private val resumeRoute=ResumeRoute()
    private var routeDeadline=0L
    private val checkOutput=object:Runnable {
        override fun run() {
            if (!resumeRoute.checking) return
            media?.let { routed(it,SystemClock.uptimeMillis()>=routeDeadline) }
            if (resumeRoute.checking) main.postDelayed(this,50)
        }
    }
    private fun cancelRouteCheck() {
        main.removeCallbacks(checkOutput)
        resumeRoute.expect(null)
    }
    private fun routed(player:MediaPlayer,expired:Boolean=false) {
        if (player!==media || !playing || restartAfterSeek || loading) return
        val actual=player.routedDevice?.id
        if (resumeRoute.checking) {
            when (resumeRoute.check(actual,expired)) {
                RouteDecision.WAIT -> return
                RouteDecision.PAUSE -> { pause();return }
                RouteDecision.ALLOW -> { cancelRouteCheck();applyVolume() }
            }
        }
        if (actual==null) return
        val changed=lastRoute!=actual
        lastRoute=actual
        if ((changed || retryEq) && eqUnavailable && preset!=Preset.OFF) {
            retryEq=false
            applyEqualizer(player)
            applyVolume()
            change?.invoke()
        } else retryEq=false
    }
    private var trackGain=TrackGain()
    private var equalizer:android.media.audiofx.Equalizer?=null
    private var eqBoost=0
    var eqUnavailable=false
        private set
    val preset get()=Preset.entries.find { it.name==prefs.getString("eq",null) } ?: Preset.OFF
    val alertMode get()=AlertMode.entries.find { it.name==prefs.getString("alertMode",null) } ?: AlertMode.DUCK
    private fun abandon() {
        focusVersion++
        interruptedOutput=null
        policy.cancel()
        focus?.let { audio.abandonAudioFocusRequest(it) }
        focus=null
    }
    private fun requestFocus():Boolean {
        if (focus!=null && !policy.waiting) return true
        abandon()
        val ticket=focusVersion
        val request=AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
            .setAudioAttributes(attributes).setWillPauseWhenDucked(alertMode!=AlertMode.DUCK)
            .setOnAudioFocusChangeListener({ event ->
                if (ticket==focusVersion && focus!=null && !destroyed) focusChanged(event)
            },main).build()
        if (runCatching { audio.requestAudioFocus(request) }.getOrNull()!=AudioManager.AUDIOFOCUS_REQUEST_GRANTED)
            return false
        focus=request
        return true
    }
    private fun focusChanged(event:Int) {
        val action=when (event) {
            AudioManager.AUDIOFOCUS_GAIN -> policy.gain()
            AudioManager.AUDIOFOCUS_LOSS,AudioManager.AUDIOFOCUS_LOSS_TRANSIENT,
            AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK ->
                policy.loss(alertMode,event==AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK,
                    event==AudioManager.AUDIOFOCUS_LOSS,playing)
            else -> return
        }
        // System ducking normally sends no callback. Attenuate manually only
        // when a CAN_DUCK callback explicitly delegates that work to us.
        when (action) {
            FocusAction.LOWER,FocusAction.RESTORE -> applyVolume()
            FocusAction.PAUSE -> pause()
            FocusAction.SUSPEND -> pauseForFocus(true)
            FocusAction.PLAY -> {
                val previous=interruptedOutput
                interruptedOutput=null
                if (previous!=null && audio.getDevices(AudioManager.GET_DEVICES_OUTPUTS).none { it.id==previous })
                    pause()
                else {
                    resumeRoute.expect(previous)
                    play()
                    if (!playing && !loading) cancelRouteCheck()
                }
            }
            FocusAction.WAIT -> Unit
        }
    }
    fun setAlertMode(mode:AlertMode) {
        if (mode==alertMode) return
        prefs.edit().putString("alertMode",mode.name).apply()
        val active=playing || loading
        abandon()
        if (active && !requestFocus()) { pause();toast("다른 앱이 소리를 사용 중입니다.") }
        applyVolume()
    }
    fun setNormalization(enabled:Boolean) {
        prefs.edit().putBoolean("normalize",enabled).apply()
        applyVolume()
    }
    fun setPreset(next:Preset) {
        prefs.edit().putString("eq",next.name).apply()
        eqUnavailable=false
        if (!loading) media?.let { applyEqualizer(it);applyVolume() }
    }
    private fun closeEqualizer() {
        equalizer?.let { effect ->
            runCatching { effect.setEnabled(false) }
            runCatching { effect.release() }
        }
        equalizer=null
        eqBoost=0
    }
    private fun applyEqualizer(player:MediaPlayer) {
        closeEqualizer()
        val choice=preset
        if (choice==Preset.OFF) return
        try {
            require(player.audioSessionId>0)
            val eq=android.media.audiofx.Equalizer(0,player.audioSessionId)
            equalizer=eq
            val range=eq.bandLevelRange
            val bands=eq.numberOfBands.toInt()
            check(eq.hasControl() && bands in 1..128 && range.size>=2)
            for (band in 0 until bands) {
                val i=band.toShort()
                val level=choice.level(eq.getCenterFreq(i)/1000.0,range[0].toInt(),range[1].toInt())
                eq.setBandLevel(i,level.toShort())
                eqBoost=maxOf(eqBoost,eq.getBandLevel(i).toInt())
            }
            applyVolume()
            check(eq.setEnabled(true)==android.media.audiofx.AudioEffect.SUCCESS && eq.enabled)
            eqUnavailable=false
        } catch (_:RuntimeException) {
            closeEqualizer()
            if (!eqUnavailable) toast("현재 출력에서는 EQ를 적용할 수 없습니다. 재생을 계속합니다.")
            eqUnavailable=true
        }
    }
    private val unplugged = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) { pause() }
    }
    private var device: AudioDeviceInfo? = null
    private val devices = object : AudioDeviceCallback() {
        override fun onAudioDevicesRemoved(removed: Array<out AudioDeviceInfo>) {
            if (removed.any { it.id==interruptedOutput || it.id == device?.id || it.id == media?.routedDevice?.id }) {
                pause()
                device = null
                change?.invoke()
            }
        }
    }
    fun outputs() = audio.getDevices(AudioManager.GET_DEVICES_OUTPUTS).filter {
        it.type !in listOf(AudioDeviceInfo.TYPE_TELEPHONY, AudioDeviceInfo.TYPE_BUILTIN_EARPIECE)
    }
    fun deviceName(d: AudioDeviceInfo? = device): String = when {
        d==null -> "시스템 기본"
        d.type==AudioDeviceInfo.TYPE_BUILTIN_SPEAKER -> "휴대전화 스피커"
        else -> d.productName.toString() + " · " + d.id
    }
    fun output(d: AudioDeviceInfo?) {
        pause()
        if (media?.setPreferredDevice(d) == false) toast("이 출력은 선택할 수 없습니다.")
        else {
            device = d
            retryEq=eqUnavailable
        }
        change?.invoke()
    }

    override fun onCreate() {
        super.onCreate()
        Storage.io.execute {
            val result=runCatching { Vault(applicationContext) }
            main.post {
                if (destroyed) return@post
                opened=true
                result.onSuccess { store ->
                    vault=store
                    vault.saveError=::toast
                    vault.libraryChanged={ old,new ->
                        if (old.songs!==new.songs) {
                            val invalid=q.rows.filter { it.song !in new.songs }.mapTo(hashSetOf()) { it.id }
                            if (invalid.isNotEmpty()) remove(invalid)
                            val current=song
                            if (current!=null && old.songs[current.id]?.uri!=current.uri) stop()
                        }
                    }
                    publish()
                    main.postDelayed(checkpoint,5000)
                    if (initialCommands.isNotEmpty()) {
                        while (initialCommands.isNotEmpty()) runCommand(initialCommands.removeFirst())
                        if (!foreground) stopSelf()
                    }
                }.onFailure {
                    initialCommands.clear()
                    stopSelf()
                    toast("보관함을 열 수 없습니다. 파일을 보존했습니다.")
                }
                whenOpen?.invoke(result.isSuccess)
            }
        }
        audio = getSystemService(AudioManager::class.java)
        val filter = IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY)
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(unplugged,filter,RECEIVER_EXPORTED)
        else @Suppress("UnspecifiedRegisterReceiverFlag") registerReceiver(unplugged,filter)
        audio.registerAudioDeviceCallback(devices,main)
        getSystemService(NotificationManager::class.java).createNotificationChannel(
            NotificationChannel("music","음악 재생",NotificationManager.IMPORTANCE_LOW))
        session = MediaSession(this,"Sori").apply {
            setCallback(object : MediaSession.Callback() {
                override fun onPlay() = play()
                override fun onPause() = pause()
                override fun onStop() = stop()
                override fun onSkipToNext() = next()
                override fun onSkipToPrevious() = previous()
                override fun onSeekTo(pos: Long) = seek(pos)
                override fun onSetPlaybackSpeed(speed: Float) {
                    PlaybackRate.entries.firstOrNull { it.factor==speed }?.let(::chooseRate)
                }
                override fun onSetRating(rating: Rating) {}
            })
            setSessionActivity(openApp())
        }
    }

    private fun openApp() = PendingIntent.getActivity(this,0,
        Intent(this,MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP or Intent.FLAG_ACTIVITY_CLEAR_TOP),
        PendingIntent.FLAG_IMMUTABLE)
    private fun notification(): Notification {
        val n = Notification.Builder(this,"music").setSmallIcon(R.drawable.note)
            .setContentTitle(song?.title ?: "Sori").setContentText(song?.singer)
            .setContentIntent(openApp()).setOnlyAlertOnce(true).setVisibility(Notification.VISIBILITY_PUBLIC)
            .setStyle(Notification.MediaStyle().setMediaSession(session.sessionToken).setShowActionsInCompactView(0,1,2))
        fun action(icon: Int, label: String, command: String) {
            val intent = Intent(this,Playback::class.java).setAction(command)
            val pi = PendingIntent.getService(this,0,intent,PendingIntent.FLAG_IMMUTABLE)
            n.addAction(Notification.Action.Builder(android.graphics.drawable.Icon.createWithResource(this,icon),label,pi).build())
        }
        action(android.R.drawable.ic_media_previous,"이전","previous")
        action(if (playing) android.R.drawable.ic_media_pause else android.R.drawable.ic_media_play,
            if (playing) "일시정지" else "재생","toggle")
        action(android.R.drawable.ic_media_next,"다음","next")
        return n.build()
    }
    override fun onStartCommand(intent: Intent?,flags: Int,id: Int): Int {
        val action=intent?.action
        if (action=="previous" || action=="next" || action=="toggle") {
            if (hasVault) runCommand(action)
            else if (!opened) initialCommands.addLast(action)
            else stopSelfResult(id)
        } else if (!hasVault) stopSelfResult(id)
        return START_NOT_STICKY
    }
    private fun runCommand(action:String) {
        if (song==null) return
        when (action) {
            "previous" -> previous()
            "next" -> next()
            "toggle" -> toggle()
        }
    }
    private fun publish() {
        val item = song
        session.isActive = item != null && (foreground || media != null)
        session.setMetadata(item?.let {
            MediaMetadata.Builder().putString(MediaMetadata.METADATA_KEY_TITLE,it.title)
                .putString(MediaMetadata.METADATA_KEY_ARTIST,it.singer)
                .putString(MediaMetadata.METADATA_KEY_ALBUM,it.record)
                .putLong(MediaMetadata.METADATA_KEY_DURATION,it.length).build()
        })
        publishState()
        if (foreground) getSystemService(NotificationManager::class.java).notify(7,notification())
    }
    private fun publishState() {
        val state = when {
            loading -> PlaybackState.STATE_BUFFERING
            playing -> PlaybackState.STATE_PLAYING
            song != null -> PlaybackState.STATE_PAUSED
            else -> PlaybackState.STATE_STOPPED
        }
        val speedAction=if (Build.VERSION.SDK_INT>=31) PlaybackState.ACTION_SET_PLAYBACK_SPEED else 0L
        session.setPlaybackState(PlaybackState.Builder().setActions(
            PlaybackState.ACTION_PLAY or PlaybackState.ACTION_PAUSE or PlaybackState.ACTION_PLAY_PAUSE or
                PlaybackState.ACTION_STOP or PlaybackState.ACTION_SKIP_TO_NEXT or
                PlaybackState.ACTION_SKIP_TO_PREVIOUS or PlaybackState.ACTION_SEEK_TO or speedAction)
            .setState(state,q.pos,tempo.reported(playing)).build())
    }
    private fun begin(): Boolean {
        main.removeCallbacks(pauseTimeout)
        if (!foreground) {
            try {
                checkNotNull(startForegroundService(Intent(this,Playback::class.java)))
            } catch (e:RuntimeException) {
                android.util.Log.w("Sori","Playback start denied",e)
                error="재생 서비스를 시작할 수 없습니다. 앱에서 재생을 다시 눌러 주세요."
                return false
            }
            try {
                startForeground(7,notification())
                foreground=true
            } catch (e:RuntimeException) {
                android.util.Log.w("Sori","Foreground promotion failed",e)
                stopSelf()
                error="백그라운드 재생을 시작할 수 없습니다. 앱에서 다시 시도하세요."
                return false
            }
        }
        if (!requestFocus()) {
            android.util.Log.i("Sori","Audio focus unavailable")
            error="다른 앱이 소리를 사용 중입니다. 잠시 후 다시 재생하세요."
            main.postDelayed(pauseTimeout,10*60*1000L)
            return false
        }
        return true
    }
    private fun finishAudio() {
        main.removeCallbacks(pauseTimeout)
        abandon()
        if (foreground) stopForeground(STOP_FOREGROUND_REMOVE)
        foreground = false
        getSystemService(NotificationManager::class.java).cancel(7)
        stopSelf()
    }

    private val checkpoint = object : Runnable {
        override fun run() {
            if (playing && prefs.getBoolean("resume",false)) { position(); save() }
            main.postDelayed(this,5000)
        }
    }
    private val loop = object : Runnable {
        override fun run() {
            if (!playing || b < 0 || seeking) return
            val left = b-position()
            if (left <= 0) seek(a,false)
            else main.postDelayed(this,rate.loopDelay(left))
        }
    }
    private fun scheduleLoop() {
        main.removeCallbacks(loop)
        if (playing && b>=0 && !seeking) main.post(loop)
    }
    private fun applyRate(next: PlaybackRate): Boolean {
        val p=media ?: return false
        return try {
            p.playbackParams=next.parameters()
            true
        } catch (_: IllegalArgumentException) { false }
          catch (_: IllegalStateException) { false }
    }
    private fun unsupported(requested: PlaybackRate) {
        toast("${requested.label} 재생을 지원하지 않아 ${rate.label}로 유지합니다.")
    }
    fun chooseRate(next: PlaybackRate) {
        if (next==rate) return
        position()
        if (!tempo.choose(next,playing && !restartAfterSeek,::applyRate)) unsupported(next)
        scheduleLoop()
        publishState()
        change?.invoke()
    }
    fun toast(message: String) = Toast.makeText(this,message,Toast.LENGTH_SHORT).show()
    fun position(): Long {
        if (playing && !seeking && !loading) media?.let { q.pos = it.currentPosition.toLong().coerceAtLeast(0) }
        return q.pos
    }
    fun save() {
        try { vault.checkpoint() } catch (_: Exception) { toast("이어 듣기 정보를 저장하지 못했습니다.") }
    }
    fun changed() { save(); publish(); change?.invoke() }
    private fun release() {
        generation++
        cancelRouteCheck()
        lastRoute=null
        retryEq=false
        main.removeCallbacks(loop)
        closeEqualizer()
        trackGain=TrackGain()
        media?.release()
        media = null
        tempo.newTrack()
        seeking = false
        restartAfterSeek=false
        pending = null
        playing = false
        loading = false
    }
    fun cancelAB() {
        a = -1
        b = -1
        main.removeCallbacks(loop)
    }
    fun mark() {
        if (song == null || loading) return
        val now = position()
        when {
            a < 0 -> { a = now; if (!playing) play() }
            b >= 0 -> cancelAB()
            now <= a -> toast("시작보다 뒤에서 끝점을 지정하세요.")
            else -> {
                b = now
                seek(a,false)
                if (!playing) play() else main.post(loop)
            }
        }
        change?.invoke()
    }
    fun seek(ms: Long, store: Boolean = true) {
        val duration = song?.length ?: return
        val target = ms.coerceIn(0,duration)
        if (a >= 0 && (target < a || b >= 0 && target > b)) cancelAB()
        q.pos = target
        media?.let { player ->
            if (loading && seeking) pending=target
            else if (!loading) {
                if (seeking) pending = target
                else {
                    seeking = true
                    player.seekTo(target,MediaPlayer.SEEK_CLOSEST)
                }
            }
        }
        if (store) changed() else publishState()
    }
    fun volume(value: Int, muted: Boolean) {
        prefs.edit().putInt("volume",value.coerceIn(0,100)).putBoolean("muted",muted).apply()
        applyVolume()
    }
    private fun applyVolume() {
        val v=if (resumeRoute.checking) 0f else trackGain.scale(prefs.getInt("volume",65),prefs.getBoolean("muted",false),
            prefs.getBoolean("normalize",false),eqBoost,policy.ducked)
        media?.setVolume(v,v)
    }
    fun toggle() { if (playing || loading) pause() else play() }
    fun play() {
        if (!::vault.isInitialized || loading || playing || song == null) return
        error = ""
        if (media == null) { load(true); return }
        if (begin()) {
            if (seeking) { playing=true;restartAfterSeek=true } else startReady()
        }
        changed()
    }
    private fun startReady() {
        val p = media ?: return
        runCatching {
            applyVolume()
            val requested=rate
            if (!tempo.start(::applyRate)) unsupported(requested)
            p.start()
            playing = true
            if (resumeRoute.checking) {
                routeDeadline=SystemClock.uptimeMillis()+1000
                main.postDelayed(checkOutput,50)
            }
            routed(p)
            if (!playing) return
            scheduleLoop()
        }.onFailure { fail(false) }
    }
    fun pause()=pauseForFocus(false)
    private fun pauseForFocus(transient:Boolean) {
        if (!::vault.isInitialized) return
        // A paused MediaPlayer may no longer report its old route. Remember
        // the output so a disconnected headset never resumes on the speaker.
        cancelRouteCheck()
        if (transient) interruptedOutput=media?.routedDevice?.id ?: lastRoute ?: device?.id
        if (loading) release()
        else if (playing) {
            if (!restartAfterSeek) media?.pause()
            restartAfterSeek=false
            position()
            playing = false
        }
        if (!transient) abandon()
        // Only an automatic resume waits for focus. A user pause cancels it.
        if (foreground) {
            main.removeCallbacks(pauseTimeout)
            main.postDelayed(pauseTimeout,10*60*1000L)
        }
        changed()
    }
    fun stop() {
        release()
        cancelAB()
        q.pos = 0
        error = ""
        finishAudio()
        changed()
    }
    fun start(rows: List<Entry>, index: Int, fromQueue: Boolean) {
        if (fromQueue) q.select(q.rows.indexOfFirst { it.id == rows[index].id }) else q.start(rows,index)
        cancelAB()
        load(true)
    }
    fun remove(ids: Set<String>) {
        val resume = playing || loading
        if (!q.remove(ids)) { changed(); return }
        cancelAB()
        if (q.current == null) stop() else load(resume)
    }
    fun previous() {
        if (song == null) return
        position()
        q.previous(prefs.getInt("restart",3))
        cancelAB()
        load(true)
    }
    fun next(natural: Boolean = false) {
        cancelAB()
        if (q.next(natural)) load(true,natural) else stop()
    }
    private fun fail(automatic: Boolean) {
        release()
        q.current?.let { failed.add(it.id) }
        if (automatic && q.next(false) && q.current?.id !in failed) {
            load(true,true)
            return
        }
        cancelAB()
        finishAudio()
        error = "재생 실패 ${failed.size}곡 · 음원을 다시 연결하세요."
        toast(error)
        changed()
    }
    private fun load(autoPlay: Boolean, automatic: Boolean = false) {
        if (policy.waiting) abandon()
        release()
        val item = song ?: return stop()
        if (!automatic) failed.clear()
        error = ""
        if (!autoPlay) { finishAudio(); changed(); return }
        if (!begin()) { changed(); return }
        loading = true
        val ticket = generation
        changed()
        jobs.execute {
            val (gain,result)=readCurrentAudio({ ticket==generation },
                { docs.tags(item) { ticket!=generation }.gain },{ docs.audio(item) }) ?: return@execute
            main.post {
                val fd = result.getOrNull()
                if (ticket != generation) { fd?.close(); return@post }
                try {
                    trackGain=gain
                    val p = MediaPlayer()
                    media = p
                    p.addOnRoutingChangedListener(AudioRouting.OnRoutingChangedListener { routed(p) },main)
                    p.setAudioAttributes(attributes)
                    p.setWakeMode(this,PowerManager.PARTIAL_WAKE_LOCK)
                    device?.let { p.preferredDevice = it }
                    p.setOnErrorListener { _,_,_ -> if (ticket == generation) fail(automatic); true }
                    p.setOnSeekCompleteListener {
                        if (ticket == generation) {
                            seeking = false
                            val target = pending
                            pending = null
                            if (target != null) {
                                seeking = true
                                p.seekTo(target,MediaPlayer.SEEK_CLOSEST)
                            } else if (loading) { loading = false; startReady(); changed() }
                            else if (playing && restartAfterSeek) {
                                restartAfterSeek=false
                                startReady()
                                publishState()
                            } else if (playing) { position(); scheduleLoop(); publishState() }
                        }
                    }
                    p.setOnPreparedListener {
                        if (ticket != generation) return@setOnPreparedListener
                        failed.clear()
                        applyEqualizer(p)
                        if (q.pos > 0) {
                            seeking = true
                            p.seekTo(q.pos,MediaPlayer.SEEK_CLOSEST)
                        } else { loading = false; startReady(); changed() }
                    }
                    p.setOnCompletionListener {
                        if (ticket == generation && playing) {
                            if (seeking || b >= 0) {
                                restartAfterSeek=true
                                if (!seeking) seek(a,false)
                            } else next(true)
                        }
                    }
                    requireNotNull(fd).use { p.setDataSource(it.fileDescriptor) }
                    p.prepareAsync()
                } catch (_: Exception) { fd?.close(); fail(automatic) }
            }
        }
    }
    override fun onTaskRemoved(rootIntent: Intent?) {
        if (!playing && !loading) stopSelf()
    }
    override fun onDestroy() {
        imports.close()
        destroyed=true
        whenOpen=null
        if (::vault.isInitialized) {
            vault.close()
            vault.saveError=null
            vault.libraryChanged=null
            position()
            save()
        }
        release()
        finishAudio()
        // Pending file hand-offs must still run to close their descriptors.
        main.removeCallbacks(checkpoint)
        jobs.shutdown()
        session.release()
        audio.unregisterAudioDeviceCallback(devices)
        unregisterReceiver(unplugged)
        getSystemService(NotificationManager::class.java).cancel(7)
        super.onDestroy()
    }
}
