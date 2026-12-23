package kr.sori.player

import java.nio.ByteBuffer
import java.nio.channels.FileChannel

class AudioProblem(val reason:String):Exception(reason)
enum class AudioKind(val ext:String,val mime:String) {
    MP3("mp3","audio/mpeg"), FLAC("flac","audio/flac"), M4A("m4a","audio/mp4a-latm"),
    ADTS("aac","audio/mp4a-latm"), WAV("wav","audio/raw"), VORBIS("ogg","audio/vorbis"), OPUS("opus","audio/opus");

    fun verify(name:String,track:String) {
        val suffix=name.substringAfterLast('.',"").lowercase()
        if (suffix in audioExtensions && !accepts(suffix)) throw AudioProblem("확장자와 실제 형식이 다릅니다 ($ext)")
        if (track!=mime) throw AudioProblem("지원하지 않는 오디오 코덱")
    }
    private fun accepts(suffix:String)=suffix==ext || when(this) {
        M4A -> suffix=="mp4"
        WAV -> suffix=="wave"
        VORBIS,OPUS -> suffix=="ogg" || suffix=="oga"
        else -> false
    }
}
val audioExtensions=AudioKind.entries.map { it.ext }.toSet()+setOf("mp4","wave","oga")
fun localAudioName(key:String):String {
    val name=if ('.' in key) key else "$key.mp3"
    require(managedAudio(name) && name.substringAfterLast('.') in audioExtensions)
    return name
}

internal fun ByteArray.u(i:Int)=get(i).toInt() and 255
internal fun ByteArray.code(i:Int,n:Int)=String(this,i,n,Charsets.ISO_8859_1)
internal fun ByteArray.be(i:Int,n:Int=4):Long {
    var result=0L
    for (p in i until i+n) result=(result shl 8)+u(p)
    return result
}
internal fun ByteArray.le(i:Int,n:Int=4):Long {
    var result=0L
    for (p in i+n-1 downTo i) result=(result shl 8)+u(p)
    return result
}
internal fun ByteArray.sync(i:Int):Int {
    var result=0
    for (p in i until i+4) { require(u(p)<128);result=(result shl 7)+u(p) }
    return result
}

private fun framePair(bytes:ByteArray,first:Int):Boolean {
    if (first+7>bytes.size) return false
    val kind=bytes.u(first+1)
    val adts=kind and 0xf6==0xf0
    val version=(kind shr 3) and 3
    if (!adts && (kind and 0xe6!=0xe2 || version==1)) return false
    var p=first
    repeat(2) {
        if (p+7>bytes.size || bytes.u(p)!=255 || bytes.u(p+1) and 0xfe!=kind and 0xfe) return false
        val flags=bytes.u(p+2)
        val length=if (adts) {
            if (flags!=bytes.u(first+2) || (flags shr 2) and 15>12 ||
                bytes.u(p+3) and 0xc0!=bytes.u(first+3) and 0xc0) return false
            val n=(bytes.u(p+3) and 3)*2048+bytes.u(p+4)*8+(bytes.u(p+5) shr 5)
            if (n<=if (bytes.u(p+1) and 1==1) 7 else 9) return false
            n
        } else {
            if (flags and 12!=bytes.u(first+2) and 12) return false
            val rateIndex=(flags shr 2) and 3
            val bitrate=flags shr 4
            if (rateIndex==3 || bitrate !in 1..14) return false
            val hz=intArrayOf(44100,48000,32000)[rateIndex]/when(version) { 3->1;2->2;else->4 }
            val kbps=if (version==3) intArrayOf(0,32,40,48,56,64,80,96,112,128,160,192,224,256,320)
                else intArrayOf(0,8,16,24,32,40,48,56,64,80,96,112,128,144,160)
            (if (version==3) 144000 else 72000)*kbps[bitrate]/hz+((flags shr 1) and 1)
        }
        p+=length
        if (p>bytes.size) return false
    }
    return true
}

// Positional reads never load the entire song. Check each requested range
// against the real size, including file-provided block and packet lengths.
internal class AudioFile @JvmOverloads constructor(private val channel:FileChannel,
        private val cancelled:()->Boolean={ false }) {
    val size=channel.size()
    fun read(start:Long,count:Int):ByteArray {
        require(count in 0..(8*MIB) && start>=0 && start<=size-count)
        val buffer=ByteBuffer.allocate(count)
        while (buffer.hasRemaining()) {
            if (cancelled()) throw java.util.concurrent.CancellationException()
            require(channel.read(buffer,start+buffer.position())>0)
        }
        return buffer.array()
    }
    // A single small window covers adjacent atom/page headers without caching audio payloads.
    private var window=ByteArray(0)
    private var windowAt=-1L
    fun header(at:Long,n:Int):ByteArray {
        require(n in 0..4096 && at>=0 && at<=size-n)
        if (windowAt<0 || at<windowAt || at+n>windowAt+window.size) {
            window=read(at,minOf(4096L,size-at).toInt())
            windowAt=at
        }
        val offset=(at-windowAt).toInt()
        return window.copyOfRange(offset,offset+n)
    }
    val start:Long by lazy {
        var at=0L
        for (i in 0..3) {
            if (at+10>size) break
            val head=header(at,10)
            if (head.code(0,3)!="ID3") break
            at+=10L+head.sync(6)+if (head.u(3)==4 && head.u(5) and 16!=0) 10 else 0
        }
        // An ID3 writer may leave short padding or a few stray bytes after
        // the declared tag. Don't scan inside another recognised container.
        if (size-at>=12) {
            val head=header(at,12)
            val container=head.code(4,4)=="ftyp" || head.code(0,4) in listOf("RIFF","fLaC","OggS","ID3")
            if (!container && (at>0 || head.u(0)==0) && head.u(0)!=255) {
                val buffer=read(at,minOf(size-at,8192L+2*8192).toInt())
                for (offset in 1..minOf(8192,buffer.size-7)) {
                    if (buffer.u(offset)==255 && framePair(buffer,offset)) { at+=offset;break }
                    if (at==0L && buffer.u(offset)!=0) break
                }
            }
        }
        at
    }
    fun identify():AudioKind {
        if (size-start<12) throw AudioProblem("음원 헤더를 읽을 수 없습니다")
        val head=header(start,12)
        return when {
            head.code(0,4)=="fLaC" -> AudioKind.FLAC
            head.code(4,4)=="ftyp" -> AudioKind.M4A
            head.code(0,4)=="OggS" -> {
                val table=read(start+26,1).u(0)
                val packet=read(start+27+table,8)
                when {
                    packet.code(0,8)=="OpusHead" -> AudioKind.OPUS
                    packet.u(0)==1 && packet.code(1,6)=="vorbis" -> AudioKind.VORBIS
                    else -> throw AudioProblem("지원하지 않는 Ogg 오디오")
                }
            }
            head.code(0,4)=="RIFF" && head.code(8,4)=="WAVE" -> {
                val fmt=waveChunk("fmt ") ?: throw AudioProblem("WAV 형식 정보 없음")
                if (fmt.second<16 || fmt.second>size-fmt.first) throw AudioProblem("WAV 형식 정보가 손상됐습니다")
                val data=read(fmt.first,minOf(fmt.second,40L).toInt())
                val encoding=data.le(0,2).toInt()
                if (encoding==65534 && data.size<40) throw AudioProblem("WAV 확장 형식 정보가 손상됐습니다")
                val linear=encoding==1 || (encoding==65534 && data.le(24)==1L)
                if (!linear || data.le(14,2)!=16L) throw AudioProblem("16비트 PCM WAV만 지원합니다")
                AudioKind.WAV
            }
            head.u(0)==255 && head.u(1) and 0xf6==0xf0 -> AudioKind.ADTS
            head.u(0)==255 && head.u(1) and 0xe6==0xe2 -> AudioKind.MP3
            else -> throw AudioProblem("지원하지 않거나 손상된 음원")
        }
    }
    fun waveChunk(type:String):Pair<Long,Long>? {
        var at=start+12
        repeat(256) {
            if (at+8>size) return null
            val header=header(at,8)
            val bytes=header.le(4)
            if (header.code(0,4).equals(type,true)) return (at+8) to bytes
            at+=8+bytes+bytes%2
        }
        return null
    }
}
