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

data class Info(val name: String, val size: Long, val stamp: Long)
class Documents(private val resolver: ContentResolver, private val shared: File) {
    private fun local(reference: String): File? {
        if (!reference.startsWith("sori-copy:")) return null
        val key=reference.removePrefix("sori-copy:")
        require(java.util.UUID.fromString(key).toString()==key)
        return File(shared,"$key.mp3")
    }
    private fun validate(uri: Uri) {
        require(uri.scheme == ContentResolver.SCHEME_CONTENT && !uri.authority.isNullOrBlank())
    }
    fun info(uri: Uri): Info {
        validate(uri)
        return requireNotNull(resolver.query(uri,null,null,null,null)).use { c ->
            require(c.moveToFirst())
            fun number(key: String) = c.getColumnIndex(key).let { if (it < 0 || c.isNull(it)) -1L else c.getLong(it) }
            Info(c.getString(c.getColumnIndexOrThrow(OpenableColumns.DISPLAY_NAME)) ?: "",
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
    fun keep(uri: Uri) {
        validate(uri)
        resolver.takePersistableUriPermission(uri,Intent.FLAG_GRANT_READ_URI_PERMISSION)
    }
    fun releaseUnused(uris: Collection<String>, songs: Collection<Song>) {
        val used = songs.flatMap { listOf(it.uri,it.lyrics) }.toSet()
        for (uri in uris.distinct()) if (uri.isNotEmpty() && uri !in used) runCatching {
            val copy=local(uri)
            if (copy!=null) copy.delete()
            else resolver.releasePersistableUriPermission(Uri.parse(uri),Intent.FLAG_GRANT_READ_URI_PERMISSION)
        }
    }
    fun audio(song: Song): ParcelFileDescriptor {
        local(song.uri)?.let { file ->
            require(file.isFile && file.length()==song.size)
            return ParcelFileDescriptor.open(file,ParcelFileDescriptor.MODE_READ_ONLY)
        }
        val uri = Uri.parse(song.uri)
        val meta = info(uri)
        require((song.size < 0 || meta.size == song.size) && (song.modified <= 0 || song.modified == meta.stamp))
        return requireNotNull(resolver.openFileDescriptor(uri,"r"))
    }
    fun digest(song: Song): String =
        ParcelFileDescriptor.AutoCloseInputStream(audio(song)).use { fingerprint(it) }

    fun inspect(uri: Uri): Song {
        val meta = info(uri)
        require(meta.name.endsWith(".mp3",true))
        return requireNotNull(resolver.openFileDescriptor(uri,"r")).use {
            inspect(it.fileDescriptor,meta,uri.toString())
        }
    }

    // Shares can be unseekable pipes. Validate the bytes we will actually play,
    // and never use a provider-supplied filename as a local path.
    fun copyShare(uri: Uri, duplicate: (Long,String)->Boolean): Song? {
        validate(uri)
        val meta = runCatching { info(uri) }.getOrNull()
        val name=meta?.name.orEmpty().ifBlank { "공유 음원.mp3" }
        require(name.endsWith(".mp3",true) || '.' !in name)
        require(shared.isDirectory || shared.mkdirs())
        val key=uid()
        val reference="sori-copy:$key"
        val temporary=File(shared,"$key.part")
        // Do not budget for reclaiming caches. Reserve room for the atomic library update.
        val budget=android.os.StatFs(shared.absolutePath).availableBytes-16L*MIB
        require((meta?.size ?: -1L)<=budget)
        try {
            val hash=requireNotNull(resolver.openInputStream(uri)).use { input ->
                temporary.outputStream().use { out -> fingerprint(input,out,budget) }
            }
            val size=temporary.length()
            require(size>0 && (meta==null || meta.size<=0 || meta.size==size))
            if (duplicate(size,hash)) return null
            val track=temporary.inputStream().use {
                inspect(it.fd,Info(name,size,-1L),reference).copy(digest=hash)
            }
            check(temporary.renameTo(requireNotNull(local(reference))))
            return track
        } finally { temporary.delete() }
    }

    private fun inspect(fd: FileDescriptor, meta: Info, reference: String): Song {
        val extractor = MediaExtractor()
        try {
            extractor.setDataSource(fd)
            val track = (0 until extractor.trackCount).first {
                extractor.getTrackFormat(it).getString(MediaFormat.KEY_MIME) == MediaFormat.MIMETYPE_AUDIO_MPEG
            }
            extractor.selectTrack(track)
            require(extractor.sampleSize > 0 && extractor.advance())
        } finally { extractor.release() }
        return MediaMetadataRetriever().use { m ->
            m.setDataSource(fd)
            fun tag(key: Int) = m.extractMetadata(key).orEmpty().trim().take(4096)
            fun number(key: Int) = tag(key).substringBefore('/').toIntOrNull() ?: 0
            val duration = tag(MediaMetadataRetriever.METADATA_KEY_DURATION).toLong()
            require(duration in 1..Int.MAX_VALUE.toLong())
            Song(uid(),reference,tag(MediaMetadataRetriever.METADATA_KEY_TITLE).ifBlank { meta.name.substringBeforeLast('.') },
                tag(MediaMetadataRetriever.METADATA_KEY_ARTIST),tag(MediaMetadataRetriever.METADATA_KEY_ALBUM),
                duration,number(MediaMetadataRetriever.METADATA_KEY_DISC_NUMBER),number(MediaMetadataRetriever.METADATA_KEY_CD_TRACK_NUMBER),
                meta.size,meta.stamp)
        }
    }
    fun cover(song: Song): Bitmap? = runCatching {
        audio(song).use { fd ->
            MediaMetadataRetriever().use { m ->
                m.setDataSource(fd.fileDescriptor)
                m.embeddedPicture?.let { decodeArt(it,960) }
            }
        }
    }.getOrNull()
    fun lyrics(uri: Uri, cp949: Boolean): Words = Words.parse(
        bytes(uri,setOf("txt","lrc"),MIB),info(uri).name.endsWith(".lrc",true),cp949)
}
