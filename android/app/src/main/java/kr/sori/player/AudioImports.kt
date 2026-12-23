package kr.sori.player

import android.content.Intent
import android.net.Uri
import android.os.Build
import java.io.InputStream
import java.io.OutputStream
import java.security.MessageDigest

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

data class AudioRequest(val uris: List<Uri>,val shared: Boolean,val persistable: Boolean,val allowCopies:Boolean=shared)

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

class AudioResult(val shared: Boolean) {
    val added=mutableListOf<Song>()
    val failed=mutableListOf<String>()
    val needCopy=mutableListOf<Uri>()
    var duplicate=0
    val repaired=mutableSetOf<String>()
    val restored get()=repaired.size
    var saveFailed=false
    val summary get()="${added.size}곡 추가 · 중복 $duplicate" +
        (if (restored>0) " · 연결 복구 $restored" else "") +
        (if (failed.isNotEmpty()) " · 읽기 실패 ${failed.size}" else "") +
        (if (saveFailed) " · 저장 실패로 중단" else "") +
        (if (needCopy.isNotEmpty()) " · 사본 필요 ${needCopy.size}" else "")
}

private data class Incoming(val uri:Uri,val item:Song,val staged:Boolean,val previous:Song?)

// Prepare slow reads ahead of the serial commit. Recheck URI and digest after
// other edits have had a chance to change the library.
class AudioImports(private val owner: Playback) {
    private val vault get()=owner.vault
    private val docs get()=owner.docs
    private val requests=ArrayDeque<AudioRequest>()
    var completed: ((AudioResult)->Unit)?=null
    val busy get()=requests.isNotEmpty()
    @Volatile private var closed=false
    fun close() { completed=null;closed=true;requests.clear() }
    fun offer(request: AudioRequest) {
        if (request.uris.isEmpty()) { owner.toast("공유 파일을 읽을 수 없습니다.");return }
        if (vault.temporary) { owner.toast("임시 보관함에는 파일을 저장할 수 없습니다.");return }
        requests.addLast(request.copy(uris=request.uris.distinct()))
        if (requests.size==1) start()
    }
    private fun start() {
        val request=requests.first()
        if (request.uris.size>8) owner.toast("음원 ${request.uris.size}개를 확인하고 있습니다.")
        batch(request,0,AudioResult(request.shared))
    }
    private fun batch(request:AudioRequest,offset:Int,total:AudioResult,copies:List<Uri>?=null) {
        val end=minOf(offset+12,request.uris.size)
        val part=AudioResult(request.shared)
        val retry=mutableListOf<Uri>()
        val documents=docs
        vault.prepareAudio({ snapshot,stage ->
            val index=AudioIndex(snapshot.values,documents::digest)
            val existing=snapshot.values.associateBy { it.uri }
            val prepared=mutableListOf<Incoming>()
            val permissions=documents.Links()
            for (uri in copies ?: request.uris.subList(offset,end)) {
                if (closed) break
                try {
                    val old=existing[uri.toString()]
                    if (old!=null && permissions.held(uri)) { part.duplicate++;continue }
                    val direct=if (copies==null && request.persistable) try {
                        documents.inspect(uri).let { it.copy(digest=documents.digest(it)) }
                    } catch (_:NeedsAudioCopy) {
                        if (!request.allowCopies) { part.needCopy.add(uri);continue }
                        null
                    } catch (failure:Exception) {
                        // Some share providers only support openInputStream.
                        if (!request.allowCopies || failure is AudioProblem) throw failure
                        null
                    } else null
                    val item=direct ?: if (request.allowCopies) stage.copy(uri) else throw NeedsAudioCopy()
                    if (old==null) {
                        // Measure old, digest-less candidates here. The final
                        // duplicate decision uses the then-current library.
                        index.duplicate(item.size,item.digest)
                    } else require(old.matchesSource(item.size,item.digest) &&
                        (old.digest.isNotBlank() || old.length==item.length))
                    prepared.add(Incoming(uri,item,direct==null,old))
                } catch (e:Exception) {
                    val name=runCatching { documents.info(uri).name }.getOrNull().orEmpty().ifBlank { "이름 없는 음원" }
                    part.failed.add("$name · "+((e as? AudioProblem)?.reason ?: "파일을 읽지 못했습니다"))
                }
            }
            val commit:LibraryEdit={ data,links ->
                val current=index.merge(data.songs,emptyList())
                val byUri=current.values.associateBy { it.uri }
                val hashes=current.values.mapTo(hashSetOf()) { it.digest }
                val updates=mutableListOf<Song>()
                for ((uri,item,staged,previous) in prepared) {
                    val old=byUri[uri.toString()]
                    when {
                        old!=null && links.held(uri) -> { part.duplicate++;continue }
                        previous?.id!=old?.id || old!=null && (!old.matchesSource(item.size,item.digest) ||
                            old.digest.isBlank() && old.length!=item.length) -> {
                            part.failed.add("${item.title} · 기존 연결이 변경됐습니다")
                            continue
                        }
                        old==null && item.digest in hashes -> { part.duplicate++;continue }
                    }
                    if (staged) links.adopt(stage,item)
                    else if (!links.keep(uri)) {
                        if (request.allowCopies) retry.add(uri) else part.needCopy.add(uri)
                        continue
                    }
                    hashes.add(item.digest)
                    if (old==null) part.added.add(item)
                    else {
                        updates.add(old.copy(uri=item.uri,size=item.size,modified=item.modified,digest=item.digest))
                        part.repaired.add(old.id)
                    }
                }
                val records=index.merge(data.songs,part.added+updates)
                if (records===data.songs) data else data.copy(songs=records)
            }
            commit
        }) { saved ->
            if (closed) return@prepareAudio
            if (saved.isSuccess) {
                total.added+=part.added;total.failed+=part.failed;total.needCopy+=part.needCopy
                total.duplicate+=part.duplicate;total.repaired+=part.repaired
                if (owner.song?.let { it.id in part.repaired }==true) owner.error=""
                if (retry.isNotEmpty()) {
                    batch(request,offset,total,retry)
                    return@prepareAudio
                }
                if (end<request.uris.size) {
                    batch(request,end,total)
                    return@prepareAudio
                }
            } else total.saveFailed=true
            requests.removeFirst()
            completed?.invoke(total) ?: owner.toast(total.summary)
            if (busy) start()
        }
    }
}
