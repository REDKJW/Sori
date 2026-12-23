package kr.sori.player

import android.content.ContentResolver
import android.content.Intent
import android.graphics.Bitmap
import android.media.MediaExtractor
import android.media.MediaFormat
import android.media.MediaMetadataRetriever
import android.net.Uri
import android.provider.DocumentsContract.Document
import android.provider.OpenableColumns
import android.os.ParcelFileDescriptor
import java.io.*

class NeedsAudioCopy: IOException()
internal fun requireSeekable(fd:FileDescriptor) {
    try {
        android.system.Os.lseek(fd,0,android.system.OsConstants.SEEK_CUR)
    } catch (error:android.system.ErrnoException) {
        if (error.errno==android.system.OsConstants.ESPIPE) throw NeedsAudioCopy()
        throw error
    }
}
data class Info(val name: String, val size: Long, val stamp: Long)
class Documents(private val resolver: ContentResolver, private val shared: File) {
    private fun local(reference: String): File? {
        if (reference.startsWith("sori-text:")) {
            val name=reference.removePrefix("sori-text:")
            require(managedAudio(name) && name.substringAfterLast('.') in listOf("lrc","txt"))
            return File(shared,name)
        }
        if (!reference.startsWith("sori-copy:")) return null
        return File(shared,localAudioName(reference.removePrefix("sori-copy:")))
    }
    private fun validate(uri: Uri) {
        require(uri.scheme == ContentResolver.SCHEME_CONTENT && !uri.authority.isNullOrBlank())
    }
    fun info(uri: Uri): Info {
        validate(uri)
        return requireNotNull(resolver.query(uri,null,null,null,null)).use { c ->
            require(c.moveToFirst())
            fun number(key: String) = c.getColumnIndex(key).let { if (it < 0 || c.isNull(it)) -1L else c.getLong(it) }
            val name=c.getColumnIndex(OpenableColumns.DISPLAY_NAME).let { if (it<0) "" else c.getString(it).orEmpty() }
            Info(name,
                number(OpenableColumns.SIZE),number(Document.COLUMN_LAST_MODIFIED))
        }
    }
    fun bytes(uri: Uri, ext: Set<String>, limit: Int): ByteArray {
        val meta = info(uri)
        require(meta.name.substringAfterLast('.').lowercase() in ext) { "파일 형식을 확인하세요." }
        require(meta.size <= limit)
        return requireNotNull(resolver.openInputStream(uri)).use { input ->
            val output = ByteArrayOutputStream()
            val block = ByteArray(16384)
            while (true) {
                val size = input.read(block)
                if (size <= 0) break
                require(output.size()+size <= limit)
                output.write(block,0,size)
            }
            output.toByteArray()
        }
    }
    // A transaction runs exclusively on Storage.io. Never release a previously
    // held resource on failure, or an old link before its replacement is durable.
    inner class Links {
        private val grants by lazy { resolver.persistedUriPermissions }
        private val readable by lazy { grants.filter { it.isReadPermission }.mapTo(hashSetOf()) { it.uri.toString() } }
        private val budget by lazy { GrantBudget(grants.mapTo(hashSetOf()) { it.uri.toString() }) }
        private val changes=LinkChanges(::release)
        fun held(uri:Uri) = uri.toString() in readable
        fun keep(uri:Uri):Boolean {
            validate(uri)
            val ref=uri.toString()
            if (held(uri)) return true
            if (budget.contains(ref)) return false
            return try {
                budget.take(ref) {
                    resolver.takePersistableUriPermission(uri,Intent.FLAG_GRANT_READ_URI_PERMISSION)
                    readable.add(ref)
                    changes.record(ref)
                }
            } catch (_:SecurityException) { false }
        }
        fun adopt(stage:Staging,song:Song):Song {
            val part=stage.parts.getValue(song.uri)
            val target=requireNotNull(local(song.uri))
            check(!target.exists() && part.renameTo(target))
            changes.record(song.uri)
            return song
        }
        fun lyricsCopy(uri:Uri):String {
            val data=bytes(uri,setOf("lrc","txt"),MIB)
            val ext=if(info(uri).name.endsWith(".lrc",true)) "lrc" else "txt"
            val name="${uid()}.$ext"
            check(shared.isDirectory || shared.mkdirs())
            File(shared,name).replaceBytes(data)
            return "sori-text:$name".also { changes.record(it) }
        }
        fun rollback()=changes.rollback()
        fun finish(before:LibraryData,after:LibraryData)=changes.finish(before,after)
    }
    private fun release(ref:String) {
        runCatching {
            val file=local(ref)
            if (file!=null) file.delete()
            else resolver.releasePersistableUriPermission(Uri.parse(ref),Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
    }
    fun missingAndPrune(data:LibraryData): Int {
        val used=data.references()
        val held=resolver.persistedUriPermissions.filter { it.isReadPermission }
        for (grant in held) {
            val ref=grant.uri.toString()
            if (!grant.isWritePermission && ref !in used && !android.provider.DocumentsContract.isTreeUri(grant.uri)) release(ref)
        }
        val available=held.mapTo(hashSetOf()) { it.uri.toString() }
        return used.count { it.startsWith("content:") && it !in available }
    }
    // Only ever inspect our generated direct children. Retain unindexed complete
    // copies for explicit recovery or disposal, even after a process death.
    fun unlisted(data:LibraryData):List<File> {
        val used=data.references().mapNotNull { local(it)?.name }.toSet()
        return shared.unlistedCopies(used)
    }
    fun recover(name:String):Song {
        require(managedAudio(name))
        val file=File(shared,name)
        require(file.parentFile==shared && managedAudio(file.name) && file.extension in audioExtensions)
        return file.inputStream().use { inspect(it.fd,Info("복구한 음원.${file.extension}",file.length(),-1),
            "sori-copy:${file.name}") }.let { it.copy(digest=digest(it)) }
    }
    private fun audioInfo(uri:Uri):Info {
        validate(uri)
        return runCatching { info(uri) }.getOrDefault(Info("",-1,-1))
    }
    fun audio(song: Song): ParcelFileDescriptor {
        local(song.uri)?.let { file ->
            require(file.isFile && file.length()==song.size)
            return ParcelFileDescriptor.open(file,ParcelFileDescriptor.MODE_READ_ONLY)
        }
        val uri = Uri.parse(song.uri)
        val meta = audioInfo(uri)
        require((song.size < 0 || meta.size<0 || meta.size == song.size) &&
            (song.modified <= 0 || meta.stamp<=0 || song.modified == meta.stamp))
        return requireNotNull(resolver.openFileDescriptor(uri,"r"))
    }
    fun digest(song: Song): String =
        ParcelFileDescriptor.AutoCloseInputStream(audio(song)).use { fingerprint(it) }

    fun inspect(uri: Uri): Song {
        val meta = audioInfo(uri)
        return requireNotNull(resolver.openFileDescriptor(uri,"r")).use {
            requireSeekable(it.fileDescriptor)
            inspect(it.fileDescriptor,meta,uri.toString())
        }
    }

    // Shares can be unseekable pipes. Validate the bytes we will actually play,
    // and never use a provider-supplied filename as a local path.
    inner class Staging:Closeable {
        val parts=mutableMapOf<String,File>()
        fun copy(uri:Uri):Song {
            val key=uid()
            val file=File(shared,"$key.part")
            check(Storage.writing.add(file))
            try {
                return copyShare(uri,key,file).also { parts[it.uri]=file }
            } catch (error:Throwable) {
                file.delete()
                Storage.writing.remove(file)
                throw error
            }
        }
        override fun close() {
            for (file in parts.values) {
                file.delete()
                Storage.writing.remove(file)
            }
            parts.clear()
        }
    }
    private fun copyShare(uri: Uri,key:String,temporary:File): Song {
        validate(uri)
        val meta = runCatching { info(uri) }.getOrNull()
        val name=meta?.name.orEmpty().ifBlank { "공유 음원" }
        require(shared.isDirectory || shared.mkdirs())
        // Do not budget for reclaiming caches. Reserve room for the atomic library update.
        val budget=android.os.StatFs(shared.absolutePath).availableBytes-16L*MIB
        if (budget<=0 || (meta?.size ?: -1L)>budget) throw AudioProblem("사본을 저장할 공간이 부족합니다")
        val hash=requireNotNull(resolver.openInputStream(uri)).use { input ->
            temporary.outputStream().use { out -> fingerprint(input,out,budget).also { out.fd.sync() } }
        }
        val size=temporary.length()
        require(size>0 && (meta==null || meta.size<=0 || meta.size==size))
        return temporary.inputStream().use {
            inspect(it.fd,Info(name,size,-1L),"",key).copy(digest=hash)
        }
    }

    private fun inspect(fd:FileDescriptor,meta:Info,reference:String,copyId:String?=null):Song {
        val kind=ParcelFileDescriptor.AutoCloseInputStream(ParcelFileDescriptor.dup(fd)).use {
            AudioFile(it.channel).identify()
        }
        val uri=if (copyId==null) reference else "sori-copy:$copyId.${kind.ext}"
        val extractor = MediaExtractor()
        var trackDuration:Long?=null
        try {
            extractor.setDataSource(fd)
            val tracks=(0 until extractor.trackCount).map { extractor.getTrackFormat(it).getString(MediaFormat.KEY_MIME).orEmpty() }
            if (extractor.drmInitData!=null || tracks.any { it.startsWith("video/") })
                throw AudioProblem("보호된 파일 또는 동영상은 지원하지 않습니다")
            val track=tracks.indexOfFirst { it.startsWith("audio/") }
            if (track<0) throw AudioProblem("읽을 수 있는 오디오 트랙이 없습니다")
            kind.verify(meta.name,tracks[track])
            val format=extractor.getTrackFormat(track)
            if (format.containsKey(MediaFormat.KEY_DURATION)) {
                trackDuration=runCatching { format.getLong(MediaFormat.KEY_DURATION)/1000L }.getOrNull()
            }
            extractor.selectTrack(track)
            if (extractor.sampleSize<=0 || extractor.sampleFlags and MediaExtractor.SAMPLE_FLAG_ENCRYPTED!=0 || !extractor.advance())
                throw AudioProblem("재생 가능한 오디오 샘플이 없습니다")
        } finally { extractor.release() }
        return MediaMetadataRetriever().use { m ->
            m.setDataSource(fd)
            fun tag(key: Int) = m.extractMetadata(key).orEmpty().trim().take(4096)
            fun number(key: Int) = tag(key).substringBefore('/').toIntOrNull() ?: 0
            val duration=tag(MediaMetadataRetriever.METADATA_KEY_DURATION).toLongOrNull()?.takeIf { it>0 }
                ?: trackDuration ?: throw AudioProblem("재생 시간을 확인할 수 없습니다")
            if (duration !in 1..Int.MAX_VALUE.toLong()) throw AudioProblem("재생 시간이 지원 범위를 벗어납니다")
            Song(uid(),uri,tag(MediaMetadataRetriever.METADATA_KEY_TITLE).ifBlank { audioTitle(meta.name) },
                tag(MediaMetadataRetriever.METADATA_KEY_ARTIST),tag(MediaMetadataRetriever.METADATA_KEY_ALBUM),
                duration,number(MediaMetadataRetriever.METADATA_KEY_DISC_NUMBER),number(MediaMetadataRetriever.METADATA_KEY_CD_TRACK_NUMBER),
                meta.size,meta.stamp)
        }
    }
    private var tags:Pair<ArtKey,SongTags>?=null
    @Synchronized fun tags(song:Song,cancelled:()->Boolean={ false }):SongTags {
        if (cancelled()) return SongTags()
        val key=song.artKey()
        tags?.let { if (it.first==key) return it.second }
        return runCatching {
            ParcelFileDescriptor.AutoCloseInputStream(audio(song)).use {
                TagReader(AudioFile(it.channel,cancelled),song.length).parse()
            }.also { if (!cancelled()) tags=key to it }
        }.getOrDefault(SongTags())
    }
    fun cover(song: Song): Bitmap? = runCatching {
        audio(song).use { fd ->
            MediaMetadataRetriever().use { m ->
                m.setDataSource(fd.fileDescriptor)
                m.embeddedPicture?.let { decodeArt(it,960) }
            }
        }
    }.getOrNull()
    fun lyrics(uri: Uri, cp949: Boolean): Words {
        local(uri.toString())?.let {
            require(it.extension in listOf("txt","lrc") && it.length() in 1..MIB.toLong())
            return Words.parse(it.readBytes(),it.extension=="lrc",cp949)
        }
        return Words.parse(bytes(uri,setOf("txt","lrc"),MIB),info(uri).name.endsWith(".lrc",true),cp949)
    }
}
