package kr.sori.player

import android.content.Context
import android.util.AtomicFile
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import android.os.Handler
import android.os.Looper

private fun JSONArray.objects() = (0 until length()).map { getJSONObject(it) }
private fun List<Entry>.pack() = JSONArray(map {
    JSONObject().put("song",it.song).put("id",it.id).put("rank",it.rank).put("booked",it.booked)
})
private fun JSONObject.entries() = getJSONArray("rows").objects().map {
    Entry(it.getString("song"),it.getString("id"),it.getLong("rank"),it.getBoolean("booked"))
}
private fun AtomicFile.exists() = baseFile.exists() || File(baseFile.path+".bak").exists()
private fun AtomicFile.read() = if (exists()) JSONObject(String(readFully(), Charsets.UTF_8)) else null

fun encodeSongs(songs: Collection<Song>) = JSONArray(songs.map { s ->
    JSONObject().put("id",s.id).put("uri",s.uri).put("title",s.title).put("artist",s.artist)
        .put("album",s.album).put("length",s.length).put("disc",s.disc).put("number",s.number)
        .put("size",s.size).put("modified",s.modified).put("favorite",s.favorite)
        .put("lyrics",s.lyrics).put("cp949",s.cp949).put("digest",s.digest).put("albumRank",s.albumRank)
})
fun decodeSongs(array: JSONArray) = array.objects().map { o ->
    Song(o.getString("id"),o.getString("uri"),o.getString("title"),o.getString("artist"),
        o.getString("album"),o.getLong("length"),o.getInt("disc"),o.getInt("number"),
        o.getLong("size"),o.getLong("modified"),o.getBoolean("favorite"),o.getString("lyrics"),o.getBoolean("cp949"),
        o.optString("digest",""),o.optInt("albumRank",-1))
}

fun QueueSnapshot.encodeSession(key:String)=JSONObject().put("rows",rows.pack()).put("at",at)
    .put("pos",position).put("repeat",repeat).put("shuffle",shuffled).put("token",key)
fun encodePosition(key:String,position:Long)=JSONObject().put("token",key).put("pos",position)

fun Queue.restoreSession(data:JSONObject,cursor:JSONObject?,songs:Map<String,Song>) {
    val items=data.entries()
    val saved=items.getOrNull(data.getInt("at"))
    val token=data.optString("token","")
    val position=if (token.isNotBlank() && cursor!=null && cursor.optString("token","")==token)
        cursor.optLong("pos",data.getLong("pos")) else data.getLong("pos")
    val mode=data.getInt("repeat")
    val shuffle=data.getBoolean("shuffle")
    rows=items.filter { it.song in songs }
    at=rows.indexOfFirst { it.id==saved?.id }
    pos=position.coerceIn(0,current?.let { songs[it.song]?.length } ?: 0L)
    repeat=mode.takeIf { it in 0..2 } ?: 0
    shuffled=shuffle
}

typealias LibraryEdit = (LibraryData,Documents.Links)->LibraryData
typealias AudioPreparation = (Map<String,Song>,Documents.Staging)->LibraryEdit

// Separate atomic files keep the five-second checkpoint independent of the library.
class Vault(private val context: Context, private val reconcileGrants:Boolean=true) {
    private fun file(name: String) = AtomicFile(File(context.filesDir,name))
    private val library = file("library.json")
    private val session = file("session.json")
    private val cursor = file("position.json")
    private val main=Handler(Looper.getMainLooper())
    val docs=Documents(context.contentResolver,File(context.filesDir,"shared"))
    private var committed=LibraryData(emptyMap(),emptyList())
    @Volatile var recoverable=emptySet<String>()
        private set
    var libraryChanged: ((LibraryData,LibraryData)->Unit)?=null
    var saveError: ((String)->Unit)?=null
    val settings = context.getSharedPreferences("preferences", Context.MODE_PRIVATE)
    var temporary = false
        private set
    var warning = ""
    var songs = mapOf<String,Song>()
        private set
    var lists = listOf<Playlist>()
        private set
    val queue = Queue()
    val catalog = JSONObject(context.assets.open("catalog.json").bufferedReader().use { it.readText() })
    val custom get() = settings.getStringSet("custom",emptySet()).orEmpty()
    val names get() = listOf(DARK,LIGHT) + (catalog.keys().asSequence().toSet()+custom).sorted()
    @Volatile private var selected = settings.getString("theme",DARK) ?: DARK
    val baseMode get()=BaseMode.stored(settings.getString("baseMode",null),selected)
    @Volatile var screenNight:Boolean?=null
    val baseName get()=baseMode.theme(screenNight ?: (context.resources.configuration.uiMode and
        android.content.res.Configuration.UI_MODE_NIGHT_MASK==android.content.res.Configuration.UI_MODE_NIGHT_YES))
    val active get()=if (selected==DARK || selected==LIGHT) baseName else selected

    init {
        try {
            library.read()?.let { data ->
                require(data.getInt("version")==1)
                val loaded=decodeSongs(data.getJSONArray("songs"))
                val playlists = data.getJSONArray("lists").objects().map {
                    Playlist(it.getString("name"),it.entries(),it.getString("id"))
                }
                val index = loaded.associateBy { it.id }
                require(index.size == loaded.size && playlists.all { p -> p.rows.all { it.song in index } })
                lists = playlists
                songs = index
            }
        } catch (_: Exception) {
            temporary = true
            warning = "보관함을 읽지 못해 임시 모드로 열었습니다. 기존 파일은 보존됩니다."
        }
        committed=LibraryData(songs,lists)
        if (!temporary) {
            recoverable=runCatching { docs.unlisted(committed).map { it.name }.toSet() }.getOrDefault(emptySet())
            if (reconcileGrants && library.exists()) runCatching {
                val missing=docs.missingAndPrune(committed)
                if (missing>0) warning="파일 ${missing}개의 읽기 권한이 없습니다. 음원은 ＋에서 다시 선택하고 가사는 다시 연결하세요."
            }
        }
        if (settings.getBoolean("resume",false) && !temporary) try {
            session.read()?.let { data ->
                queue.restoreSession(data,runCatching { cursor.read() }.getOrNull(),songs)
            }
        } catch (_: Exception) { warning = "이어 듣기 정보를 읽지 못했습니다." }
    }
    @Volatile private var closed=false
    fun close() { closed=true }
    // Start from immutable UI state. Only a live owner can enqueue a commit,
    // which is rebased on the latest library and ordered before the next Vault.
    fun prepareAudio(prepare:AudioPreparation,rescan:Boolean=false,done:(Result<LibraryData>)->Unit) {
        val snapshot=songs
        Storage.audio.execute {
            if (closed) return@execute
            val stage=docs.Staging()
            val result=runCatching { check(!temporary);prepare(snapshot,stage) }
            main.post {
                if (closed || result.isFailure) {
                    Storage.io.execute { stage.close() }
                    if (!closed) done(Result.failure(requireNotNull(result.exceptionOrNull())))
                } else {
                    edit({ data,links -> stage.use { result.getOrThrow()(data,links) } },rescan,done)
                }
            }
        }
    }

    // Transform the last durable state, even when several taps precede the first save.
    fun edit(change: LibraryEdit, rescan:Boolean=false, done:(Result<LibraryData>)->Unit) {
        Storage.io.execute {
            val before=committed
            val links=docs.Links()
            val result=runCatching {
                check(!temporary)
                val next=change(before,links)
                if (next!==before) {
                    require(next.lists.all { list -> list.rows.all { it.song in next.songs } })
                    val playlists=next.lists.map { JSONObject().put("name",it.name).put("id",it.id).put("rows",it.rows.pack()) }
                    library.baseFile.replaceBytes(JSONObject().put("version",1).put("songs",encodeSongs(next.songs.values))
                        .put("lists",JSONArray(playlists)).toString().toByteArray())
                }
                next
            }
            result.onSuccess { next ->
                committed=next
                links.finish(before,next)
            }.onFailure { links.rollback() }
            val pending=if (temporary || !rescan && result.isSuccess) null else runCatching {
                docs.unlisted(committed).map { it.name }.toSet()
            }.getOrDefault(recoverable)
            main.post {
                result.onSuccess {
                    songs=it.songs;lists=it.lists
                    if (before!==it) libraryChanged?.invoke(before,it)
                }
                if (pending!=null) recoverable=pending
                done(result)
            }
        }
    }

    private var last:QueueSnapshot?=null
    private var token=""
    private val saves=LatestWrite<QueueSnapshot?>(Storage.io) { next ->
        try {
            if (next==null) {
                if (session.exists()) session.delete()
                if (cursor.exists()) cursor.delete()
            } else if (!next.sameOrder(last)) {
                val key=uid()
                session.baseFile.replaceBytes(next.encodeSession(key).toString().toByteArray())
                token=key
            } else if (next.position!=last?.position) {
                cursor.baseFile.replaceBytes(encodePosition(token,next.position).toString().toByteArray())
            }
            last=next
        } catch (_:Exception) { main.post { saveError?.invoke("이어 듣기 위치를 저장하지 못했습니다.") } }
    }
    fun checkpoint() {
        if (temporary) return
        saves.submit(if (settings.getBoolean("resume",false)) with(queue) {
            QueueSnapshot(rows,at,pos,repeat,shuffled)
        } else null)
    }

    private fun themeFile(name: String) = file("theme-" + java.util.UUID.nameUUIDFromBytes(name.toByteArray()))
    fun themeData(name: String): ByteArray? = when {
        name in custom -> themeFile(name).readFully()
        catalog.has(name) -> context.assets.open(catalog.getString(name)).use { it.readBytes() }
        else -> null
    }
    fun load(name: String) = themeData(name)?.let { Skin.parse(it) } ?: Skin(name != LIGHT)
    fun applyTheme(name: String, data: ByteArray?,mode:BaseMode=baseMode) {
        val editor = settings.edit().putString("baseMode",mode.name)
        if (data != null) {
            themeFile(name).baseFile.replaceBytes(data)
            editor.putStringSet("custom",custom + name)
        }
        check(editor.putString("theme",name).commit())
        selected = name
    }
    fun deleteTheme(name: String) {
        require(name != active && name in custom)
        check(settings.edit().putStringSet("custom",custom - name).commit())
        themeFile(name).delete()
    }
}
