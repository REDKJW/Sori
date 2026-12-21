package kr.sori.player

import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Handler
import android.os.Looper
import java.io.InputStream
import java.io.OutputStream
import java.security.MessageDigest
import java.util.concurrent.Executors

fun fingerprint(input: InputStream, output: OutputStream?=null, limit: Long=Long.MAX_VALUE): String {
    val hash=MessageDigest.getInstance("SHA-256")
    val buffer=ByteArray(65536)
    var left=limit
    while (true) {
        val count=input.read(buffer)
        if (count<0) break
        require(count>0 && count<=left)
        left-=count
        hash.update(buffer,0,count)
        output?.write(buffer,0,count)
    }
    return hash.digest().joinToString("") { (it.toInt() and 255).toString(16).padStart(2,'0') }
}

// Entries from 1.1 have no digest. Only open candidates of compatible size,
// and preserve any favourite, lyric or ordering edits made while we read.
class AudioIndex(songs: Collection<Song>, private val read: (Song)->String) {
    private val hashes=songs.mapNotNullTo(mutableSetOf()) { it.digest.ifEmpty { null } }
    private val pending=songs.filter { it.digest.isEmpty() }.groupBy { it.size }.toMutableMap()
    private val measured=mutableMapOf<String,Pair<Song,String>>()
    fun duplicate(size: Long, hash: String): Boolean {
        if (hash in hashes) return true
        val sizes=if (size<0) pending.keys.toList() else listOf(-1L,size)
        for (key in sizes) for (song in pending.remove(key).orEmpty()) {
            val known=try { read(song) } catch (_: Exception) { continue }
            measured[song.id]=song to known
            hashes.add(known)
        }
        return hash in hashes
    }
    fun add(song: Song) { hashes.add(song.digest) }
    fun merge(current: Map<String,Song>, added: List<Song>): Map<String,Song> {
        if (added.isEmpty() && measured.isEmpty()) return current
        val result=current.mapValuesTo(linkedMapOf()) { (id,song) ->
            val (old,digest)=measured[id] ?: return@mapValuesTo song
            if (old.uri==song.uri && old.size==song.size && old.modified==song.modified && song.digest.isEmpty())
                song.copy(digest=digest) else song
        }
        for (song in added) result[song.id]=song
        return result
    }
}

data class AudioRequest(val uris: List<Uri>,val shared: Boolean,val persistable: Boolean)

@Suppress("DEPRECATION")
fun sharedRequest(intent: Intent, readable: (Uri)->Boolean): AudioRequest? {
    if (intent.action!=Intent.ACTION_SEND && intent.action!=Intent.ACTION_SEND_MULTIPLE) return null
    if (intent.flags and Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY != 0) return null
    val uris=linkedSetOf<Uri>()
    fun add(uri: Uri?) {
        if (uri?.scheme=="content" && !uri.authority.isNullOrBlank()) uris.add(uri)
    }
    // Choosers frequently put the same file in both EXTRA_STREAM and ClipData.
    runCatching {
        if (intent.action==Intent.ACTION_SEND_MULTIPLE) {
            val items=if (Build.VERSION.SDK_INT>=33) intent.getParcelableArrayListExtra(Intent.EXTRA_STREAM,Uri::class.java)
                else intent.getParcelableArrayListExtra<Uri>(Intent.EXTRA_STREAM)
            items?.forEach(::add)
        } else add(if (Build.VERSION.SDK_INT>=33) intent.getParcelableExtra(Intent.EXTRA_STREAM,Uri::class.java)
            else intent.getParcelableExtra<Uri>(Intent.EXTRA_STREAM))
    }
    runCatching {
        intent.clipData?.let { clip -> for (i in 0 until clip.itemCount) add(clip.getItemAt(i).uri) }
        add(intent.data)
    }
    val granted=intent.flags and Intent.FLAG_GRANT_READ_URI_PERMISSION != 0
    return AudioRequest(uris.filter { granted && runCatching { readable(it) }.getOrDefault(false) },
        true,intent.flags and Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION != 0)
}

data class AudioResult(val added: List<Song>,val duplicate: Int,val failed: List<String>,val shared: Boolean) {
    val summary get()="${added.size}곡 추가 · 중복 $duplicate · 읽기 실패 ${failed.size}"
}

// One serial import queue across cold start, warm shares and document picker.
// Only the main thread commits to the service's current Vault.
class AudioImports(private val owner: Playback) {
    private val vault get()=owner.vault
    private val docs get()=owner.docs
    private val worker=Executors.newSingleThreadExecutor()
    private val main=Handler(Looper.getMainLooper())
    private val requests=ArrayDeque<AudioRequest>()
    var completed: ((AudioResult)->Unit)?=null
    val busy get()=requests.isNotEmpty()
    fun close() {
        completed=null
        worker.shutdown()
    }
    fun offer(request: AudioRequest) {
        if (request.uris.isEmpty()) { owner.toast("공유 파일을 읽을 수 없습니다.");return }
        if (vault.temporary && request.shared) { owner.toast("임시 보관함에는 공유 파일을 저장할 수 없습니다.");return }
        requests.addLast(request)
        if (requests.size==1) start()
    }
    private fun start() {
        val request=requests.first()
        val before=vault.songs.values
        val temporary=vault.temporary
        if (request.uris.size>8) owner.toast("MP3 ${request.uris.size}개를 확인하고 있습니다.")
        worker.execute {
            val index=AudioIndex(before,docs::digest)
            val existing=before.mapTo(mutableSetOf()) { it.uri }
            val added=mutableListOf<Song>()
            val failed=mutableListOf<String>()
            var duplicate=0
            for (uri in request.uris) {
                if (worker.isShutdown) break
                if (uri.toString() in existing) { duplicate++;continue }
                try {
                    val track=if (request.shared && !request.persistable) docs.copyShare(uri,index::duplicate)
                    else {
                        val source=runCatching { docs.inspect(uri).let { it.copy(digest=docs.digest(it)) } }
                        val song=source.getOrNull()
                        when {
                            song!=null && index.duplicate(song.size,song.digest) -> null
                            song!=null && (temporary || runCatching { docs.keep(uri) }.isSuccess) -> song
                            request.shared -> docs.copyShare(uri,index::duplicate)
                            else -> error("Cannot keep audio reference")
                        }
                    }
                    existing.add(uri.toString())
                    if (track==null) duplicate++ else { index.add(track);added.add(track) }
                } catch (_: Exception) {
                    failed.add(runCatching { docs.info(uri).name }.getOrDefault("읽을 수 없는 파일"))
                }
            }
            main.post {
                if (worker.isShutdown) {
                    docs.releaseUnused(added.map { it.uri },vault.songs.values)
                    return@post
                }
                val saved=runCatching {
                    val records=index.merge(vault.songs,added)
                    if (records!==vault.songs) vault.update(records)
                }.isSuccess
                if (!saved) {
                    docs.releaseUnused(added.map { it.uri },vault.songs.values)
                    owner.toast("보관함을 저장하지 못했습니다.")
                } else {
                    val result=AudioResult(added,duplicate,failed,request.shared)
                    completed?.invoke(result) ?: owner.toast(result.summary)
                }
                requests.removeFirst()
                if (busy) start()
            }
        }
    }
}
