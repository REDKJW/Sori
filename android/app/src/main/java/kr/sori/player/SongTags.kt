package kr.sori.player

import java.io.ByteArrayOutputStream
import java.nio.ByteBuffer
import java.nio.charset.Charset

data class SongTags(val lyrics:Words?=null,val gain:TrackGain=TrackGain())

// Only the small text and timing fields are retained. Pictures and audio
// payloads are skipped, including an mdat ahead of the MP4 metadata.
internal class TagReader(private val file:AudioFile,private val duration:Long) {
    private var words:Words?=null
    private var best=-1
    private var gain:String?=null
    private var peak:String?=null
    private var budget=4*MIB
    private var blocks=4096
    fun parse():SongTags {
        runCatching { if (file.start>0) id3(0,file.start) }
        runCatching {
            when (file.identify()) {
                AudioKind.FLAC -> flac()
                AudioKind.VORBIS,AudioKind.OPUS -> ogg()
                AudioKind.M4A -> atoms(file.start,file.size,"")
                AudioKind.WAV -> file.waveChunk("id3 ")?.let { id3(it.first,it.second) }
                else -> Unit
            }
        }
        return SongTags(words,TrackGain.parse(gain,peak))
    }
    private fun spend(size:Int) {
        require(size in 0..budget)
        budget-=size
    }
    private fun offer(value:Words,korean:Boolean=false,sylt:Boolean=false) {
        val lines=value.lines.map { if (it.ms>=duration) Line(-1,it.text) else it }
        if (lines.none { it.text.isNotBlank() }) return
        val score=(if (lines.any { it.ms>=0 }) 4 else 0)+(if (korean) 2 else 0)+(if (sylt) 1 else 0)
        if (score>best) { words=Words(lines);best=score }
    }
    private fun field(key:String,raw:String,korean:Boolean=false) {
        val value=raw.trim('\u0000',' ','\n','\r','\t')
        if (value.isEmpty()) return
        when (key.trim { it.isWhitespace() || it=='\u0000' }.uppercase().replace(' ','_')) {
            "REPLAYGAIN_TRACK_GAIN" -> gain=value.takeIf { it.length<=48 }
            "REPLAYGAIN_TRACK_PEAK" -> peak=value.takeIf { it.length<=48 }
            "LYRICS","USLT","UNSYNCEDLYRICS","UNSYNCED_LYRICS","SYNCEDLYRICS","SYNCED_LYRICS","LYR","©LYR" ->
                runCatching { offer(Words.parse(value.toByteArray(),true,false),korean) }
        }
    }
    private fun id3(at:Long,limit:Long) {
        val h=file.header(at,10)
        val v=h.u(3)
        if (h.code(0,3)!="ID3" || v !in 2..4) return
        val end=minOf(at+limit,at+10+h.sync(6),file.size)
        var p=at+10
        if (h.u(5) and 64!=0) {
            val ext=file.read(p,4)
            p+=if (v==4) ext.sync(0).toLong() else 4+ext.be(0)
        }
        val header=if (v==2) 6 else 10
        while (p+header<=end && blocks-->0) {
            val f=file.header(p,header)
            val id=f.code(0,if (v==2) 3 else 4)
            val size=when(v) { 2->f.be(3,3); 3->f.be(4); else->f.sync(4).toLong() }
            p+=header
            if (size<=0 || size>end-p) return
            val off=p
            p+=size
            if (size>MIB || id !in setOf("USLT","ULT","SYLT","SLT","TXXX","TXX")) continue
            val flags=if (v==2) 0 else f.u(9)
            if ((v==3 && flags and 224!=0) || (v==4 && flags and 76!=0)) continue
            spend(size.toInt())
            runCatching {
                var data=file.read(off,size.toInt())
                if (h.u(5) and 128!=0 || v==4 && flags and 2!=0) {
                    val out=ByteArrayOutputStream()
                    for (i in data.indices) if (i==0 || data.u(i)!=0 || data.u(i-1)!=255) out.write(data.u(i))
                    data=out.toByteArray()
                }
                if (v==4 && flags and 1!=0) data=data.copyOfRange(4,data.size)
                id3Text(id,data)
            }
        }
    }
    private fun id3Text(id:String,b:ByteArray) {
        val encoding=b.u(0)
        val width=if (encoding==1 || encoding==2) 2 else 1
        var codec=when(encoding) {
            0 -> Charsets.ISO_8859_1
            1 -> Charsets.UTF_16LE
            2 -> Charsets.UTF_16BE
            3 -> Charsets.UTF_8
            else -> return
        }
        var at=1
        fun text(rest:Boolean=false):String {
            var start=at
            if (encoding==1 && at+1<b.size) {
                when(b.be(at,2).toInt()) {
                    0xfeff -> { codec=Charsets.UTF_16BE;start+=2 }
                    0xfffe -> { codec=Charsets.UTF_16LE;start+=2 }
                }
            }
            var end=start
            if (rest) end=b.size-(b.size-start)%width else while (end+width<=b.size && b.be(end,width)!=0L) end+=width
            at=end+width
            require(end>=start && end<=b.size)
            if (encoding==0 && (start until end).any { b.u(it)>127 }) {
                for (candidate in listOf("UTF-8","x-windows-949")) {
                    val decoded=runCatching { Charset.forName(candidate).newDecoder().decode(ByteBuffer.wrap(b,start,end-start)).toString() }.getOrNull()
                    if (decoded!=null && (candidate=="UTF-8" || decoded.any { it in '가'..'힣' })) return decoded
                }
            }
            return String(b,start,end-start,codec).trimEnd('\u0000')
        }
        if (id=="TXXX" || id=="TXX") { field(text(),text(true));return }
        val korean=b.code(1,3).equals("kor",true)
        val sync=id=="SYLT" || id=="SLT"
        at=if (sync) 6 else 4
        text() // descriptor
        if (!sync) { field("LYRICS",text(true),korean);return }
        if (b.u(5) !in 0..2) return
        val unit=when(b.u(4)) {
            2 -> 1.0
            1 -> frameMillis()
            else -> null
        }
        val lines=mutableListOf<Line>()
        while (at<b.size && lines.size<50000) {
            val label=text().trim()
            val time=if (at+4<=b.size && unit!=null) (b.be(at)*unit).toLong() else -1L
            at+=4
            if (label.isNotEmpty()) lines.add(Line(time,label))
        }
        if (lines.isNotEmpty()) offer(Words(lines),korean,true)
    }
    private fun frameMillis():Double? {
        val h=file.read(file.start,4)
        val version=(h.u(1) shr 3) and 3
        val base=listOf(44100,48000,32000).getOrNull((h.u(2) shr 2) and 3) ?: return null
        val hz=base/when(version) { 3 -> 1;2 -> 2;0 -> 4;else -> return null }
        return (if (version==3) 1152000.0 else 576000.0)/hz
    }
    // Packet fragments reference file offsets. Never assemble a base64 picture
    // just to reach the next field. Bound both the scan and retained text.
    private inner class Comments {
        private val spans=ArrayList<Pair<Long,Int>>()
        private var index=0
        private var offset=0
        private var remaining=0
        fun append(at:Long,n:Int) {
            require(n in 0..(32*MIB-remaining) && at<=file.size-n)
            if (n>0) spans.add(at to n)
            remaining+=n
        }
        private fun advance(n:Int,dest:ByteArray?=null) {
            require(n in 0..remaining)
            var copied=0
            while (copied<n) {
                val (at,size)=spans[index]
                val length=minOf(size-offset,n-copied)
                if (dest!=null) {
                    val bytes=if (length<=64) file.header(at+offset,length) else file.read(at+offset,length)
                    bytes.copyInto(dest,copied)
                }
                copied+=length
                offset+=length
                if (offset==size) { index++;offset=0 }
            }
            remaining-=n
        }
        private fun take(n:Int)=ByteArray(n).also { advance(n,it) }
        private fun number():Int=take(4).le(0).toInt().also { require(it>=0) }
        fun parse(packet:Boolean) {
            if (packet) {
                val first=take(1).u(0)
                if (first==3) require(take(6).code(0,6)=="vorbis")
                else require(first==79 && take(7).code(0,7)=="pusTags")
            }
            advance(number()) // vendor
            repeat(number().coerceAtMost(4096)) {
                val n=number()
                if (n !in 1..MIB) { advance(n);return@repeat }
                val prefix=take(minOf(n,64))
                val sep=prefix.indexOf('='.code.toByte())
                val key=if (sep>0) prefix.code(0,sep) else ""
                if (sep<=0 || key.equals("METADATA_BLOCK_PICTURE",true) || key.equals("COVERART",true)) {
                    advance(n-prefix.size)
                    return@repeat
                }
                spend(n)
                val data=if (prefix.size==n) prefix else prefix+take(n-prefix.size)
                field(key,String(data,sep+1,n-sep-1,Charsets.UTF_8))
            }
        }
    }
    private fun flac() {
        var p=file.start+4
        while (p+4<=file.size && blocks-->0) {
            val head=file.header(p,4)
            val n=head.be(1,3).toInt()
            if (head.u(0) and 127==4) { Comments().apply { append(p+4,n);parse(false) };return }
            if (head.u(0) and 128!=0) return
            p+=4+n
        }
    }
    private fun ogg() {
        var at=file.start
        var serial:Long?=null
        var packet=0
        val comments=Comments()
        repeat(2048) {
            if (at-file.start>32L*MIB) return
            val head=file.header(at,27)
            if (head.code(0,4)!="OggS" || head.u(4)!=0) return
            if (serial==null) serial=head.le(14)
            val table=file.header(at+27,head.u(26))
            at+=27+table.size
            if (head.le(14)!=serial) {
                at+=table.sumOf { it.toInt() and 255 }
                return@repeat
            }
            var from=at
            for (i in table.indices) {
                val bytes=table.u(i)
                at+=bytes
                if (bytes<255) {
                    if (packet==1) {
                        comments.append(from,(at-from).toInt())
                        comments.parse(true)
                        return
                    }
                    packet++
                    from=at
                }
            }
            if (packet==1) comments.append(from,(at-from).toInt())
        }
    }
    private fun atoms(from:Long,end:Long,parent:String) {
        var p=from
        var key=parent
        var value:String?=null
        while (p+8<=end && blocks-->0) {
            val head=file.header(p,8)
            val id=head.code(4,4)
            val bytes=head.be(0)
            val base=p+if (bytes==1L) 16 else 8
            val n=when (bytes) { 0L -> end-p;1L -> file.read(p+8,8).be(0,8);else -> bytes }
            if (n<base-p || n>end-p) break
            p+=n
            when {
                parent=="" && id=="moov" || parent=="moov" && id=="udta" || parent=="meta" && id=="ilst" ||
                    parent=="ilst" && id in setOf("©lyr","----") -> atoms(base,p,id)
                parent in listOf("moov","udta") && id=="meta" -> atoms(base+4,p,id)
                parent=="----" && id=="name" && p-base in 5..100 -> key=file.read(base+4,(p-base-4).toInt()).toString(Charsets.UTF_8)
                parent in listOf("©lyr","----") && id=="data" && p-base in 9L..MIB.toLong()+8 -> {
                    val codec=when(file.header(base,4).be(0)) {
                        1L -> Charsets.UTF_8
                        2L -> Charsets.UTF_16BE
                        else -> continue
                    }
                    val length=(p-base-8).toInt()
                    if (codec==Charsets.UTF_16BE && length%2!=0) continue
                    spend(length)
                    value=file.read(base+8,length).toString(codec)
                }
            }
        }
        value?.let { field(key,it) }
    }
}
