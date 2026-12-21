package kr.sori.player

import android.content.Context
import android.util.AtomicFile
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

private fun JSONArray.objects() = (0 until length()).map { getJSONObject(it) }
private fun List<Entry>.pack() = JSONArray(map {
    JSONObject().put("song",it.song).put("id",it.id).put("rank",it.rank).put("booked",it.booked)
})
private fun JSONObject.entries() = getJSONArray("rows").objects().map {
    Entry(it.getString("song"),it.getString("id"),it.getLong("rank"),it.getBoolean("booked"))
}
private fun AtomicFile.store(bytes: ByteArray) {
    val stream = startWrite()
    try { stream.write(bytes); finishWrite(stream) }
    catch (e: Exception) { failWrite(stream); throw e }
}
private fun AtomicFile.read() = if (baseFile.exists()) JSONObject(String(readFully(), Charsets.UTF_8)) else null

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

// Separate atomic files keep the five-second checkpoint independent of the library.
class Vault(private val context: Context) {
    private fun file(name: String) = AtomicFile(File(context.filesDir,name))
    private val library = file("library.json")
    private val session = file("session.json")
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
    var active = settings.getString("theme",DARK) ?: DARK
        private set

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
        if (settings.getBoolean("resume",false) && !temporary) try {
            session.read()?.let { data ->
                val rows = data.entries()
                val saved = rows.getOrNull(data.getInt("at"))
                val position = data.getLong("pos")
                val repeatMode = data.getInt("repeat")
                val shuffle = data.getBoolean("shuffle")
                with(queue) {
                    this.rows = rows.filter { it.song in songs }
                    at = this.rows.indexOfFirst { it.id == saved?.id }
                    pos = position.coerceIn(0, songs[current?.song]?.length ?: 0L)
                    repeat = repeatMode.takeIf { it in 0..2 } ?: 0
                    shuffled = shuffle
                }
            }
        } catch (_: Exception) { warning = "이어 듣기 정보를 읽지 못했습니다." }
    }
    fun update(newSongs: Map<String,Song> = songs, newLists: List<Playlist> = lists) {
        if (!temporary) {
            val playlists = newLists.map { JSONObject().put("name",it.name).put("id",it.id).put("rows",it.rows.pack()) }
            library.store(JSONObject().put("version",1).put("songs",encodeSongs(newSongs.values))
                .put("lists",JSONArray(playlists)).toString().toByteArray())
        }
        songs = newSongs
        lists = newLists
    }
    fun replace(song: Song) = update(songs + (song.id to song))
    fun replace(list: Playlist) = update(newLists=if (lists.any { it.id == list.id })
        lists.map { if (it.id == list.id) list else it } else lists + list)
    fun checkpoint() {
        if (temporary) return
        if (!settings.getBoolean("resume",false)) { if (session.baseFile.exists()) session.delete(); return }
        with(queue) {
            session.store(JSONObject().put("rows",rows.pack()).put("at",at).put("pos",pos)
                .put("repeat",repeat).put("shuffle",shuffled).toString().toByteArray())
        }
    }
    private fun themeFile(name: String) = file("theme-" + java.util.UUID.nameUUIDFromBytes(name.toByteArray()))
    fun themeData(name: String): ByteArray? = when {
        name in custom -> themeFile(name).readFully()
        catalog.has(name) -> context.assets.open(catalog.getString(name)).use { it.readBytes() }
        else -> null
    }
    fun load(name: String) = themeData(name)?.let { Skin.parse(it) } ?: Skin(name != LIGHT)
    fun applyTheme(name: String, data: ByteArray?) {
        val editor = settings.edit()
        if (data != null) {
            themeFile(name).store(data)
            editor.putStringSet("custom",custom + name)
        }
        check(editor.putString("theme",name).commit())
        active = name
    }
    fun deleteTheme(name: String) {
        require(name != active && name in custom)
        check(settings.edit().putStringSet("custom",custom - name).commit())
        themeFile(name).delete()
    }
}
