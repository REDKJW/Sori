package kr.sori.player

import java.io.File
import java.io.FileOutputStream
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.util.concurrent.Executor
import java.util.concurrent.Executors

// One process-wide writer also orders cold reads after a previous service's final save.
object Storage {
    val io: Executor = Executors.newSingleThreadExecutor()
    // Serialise large file reads separately. Only the final link changes and
    // durable library replacement belong on io.
    val audio: Executor = Executors.newSingleThreadExecutor()
    val writing = java.util.concurrent.ConcurrentHashMap.newKeySet<File>()
}

// Same-directory atomic replacement. Propagate write, sync and rename failures
// so a failed save can never trigger retirement of the previous track or grant.
fun File.replaceBytes(data: ByteArray) {
    val stage=File(parentFile,"$name.writing")
    try {
        FileOutputStream(stage).use { out -> out.write(data); out.fd.sync() }
        Files.move(stage.toPath(),toPath(),StandardCopyOption.ATOMIC_MOVE,StandardCopyOption.REPLACE_EXISTING)
    } finally { stage.delete() }
}

// Both checks are needed: a request can expire in the queue, inside the
// synchronized tag reader, or while a provider is opening its descriptor.
internal fun <T:java.io.Closeable> readCurrentAudio(current:()->Boolean,
        tags:()->TrackGain,open:()->T):Pair<TrackGain,Result<T>>? {
    if (!current()) return null
    val gain=tags()
    if (!current()) return null
    val result=runCatching { open() }
    if (!current()) { result.getOrNull()?.close();return null }
    return gain to result
}

data class LibraryData(val songs: Map<String,Song>,val lists: List<Playlist>) {
    fun replace(song: Song): LibraryData {
        require(song.id in songs)
        return copy(songs=songs+(song.id to song))
    }
    fun changeList(id: String, transform: (Playlist)->Playlist): LibraryData {
        require(lists.any { it.id==id })
        return copy(lists=lists.map { if(it.id==id) transform(it) else it })
    }
    fun references() = songs.values.flatMap { listOf(it.uri,it.lyrics) }.filter { it.isNotEmpty() }.toSet()
}

data class QueueSnapshot(val rows: List<Entry>,val at: Int,val position: Long,val repeat: Int,val shuffled: Boolean) {
    fun sameOrder(other: QueueSnapshot?) = other!=null && rows===other.rows &&
        at==other.at && repeat==other.repeat && shuffled==other.shuffled
}

class LatestWrite<T>(private val executor: Executor, private val write: (T)->Unit) {
    private var version=0L
    @Synchronized fun submit(value:T) {
        val ticket=++version
        // A final write must already be queued before another Vault can open.
        executor.execute {
            if (synchronized(this) { ticket==version }) write(value)
        }
    }
}

// Android can evict an older grant when adding a new one above its limit.
// Count grants for the whole UID, including lyrics and grants with write access.
class GrantBudget(existing: Set<String>, private val limit: Int=512) {
    private val held=existing.toMutableSet()
    fun contains(ref:String)=ref in held
    fun take(ref:String, acquire:()->Unit):Boolean {
        if (ref in held) return true
        if (held.size>=limit) return false
        acquire()
        held.add(ref)
        return true
    }
}

fun managedAudio(name: String):Boolean {
    val id=name.substringBeforeLast('.')
    if (name.substringAfterLast('.') !in audioExtensions+setOf("part","lrc","txt")) return false
    return runCatching { java.util.UUID.fromString(id).toString()==id }.getOrDefault(false)
}

// Do not infer ownership from a filename extension alone. Only our own
// unfinished writes can be automatically removed, even in an empty library.
fun File.unlistedCopies(used:Set<String>):List<File> = listFiles().orEmpty().filter { file ->
    if (!file.isFile || file.name in used) return@filter false
    val name=file.name
    val writing=name.removeSuffix(".writing")
    when {
        writing!=name && managedAudio(writing) && writing.substringAfterLast('.') in listOf("txt","lrc") -> {
            file.delete();false
        }
        !managedAudio(name) -> false
        file.extension=="part" -> { if (file !in Storage.writing) file.delete();false }
        else -> true
    }
}

class LinkChanges(private val release:(String)->Unit) {
    private val acquired=mutableSetOf<String>()
    fun record(ref:String) { acquired.add(ref) }
    fun rollback() { acquired.forEach(release) }
    fun finish(before:LibraryData,after:LibraryData) {
        if (before.songs===after.songs && acquired.isEmpty()) return
        val used=after.references()
        (before.references()+acquired).filterNot { it in used }.forEach(release)
    }
}

data class ArtKey(val id:String,val uri:String,val size:Long,val modified:Long,val lyrics:String,val cp949:Boolean)
fun Song.artKey()=ArtKey(id,uri,size,modified,lyrics,cp949)

enum class SliderRole { POSITION, VOLUME }

fun Song.matchesSource(bytes:Long,hash:String)=if (digest.isNotEmpty()) digest==hash
    else size<0 || bytes<0 || bytes==size

fun audioTitle(name:String)=(if(name.substringAfterLast('.',"").lowercase() in audioExtensions) name.substringBeforeLast('.') else name)
    .trim().take(4096).ifBlank { "제목 없는 음원" }
