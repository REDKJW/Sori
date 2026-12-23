package kr.sori.player

import java.io.ByteArrayOutputStream
import java.nio.ByteBuffer
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class ReviewRegressionTest {
    @get:Rule val folder=TemporaryFolder()
    private fun bytes(s:String)=s.toByteArray(Charsets.ISO_8859_1)
    private fun int(n:Int)=ByteBuffer.allocate(4).putInt(n).array()
    private fun le(n:Int)=int(n).reversedArray()
    private fun <T> audio(data:ByteArray,block:(AudioFile)->T)=
        folder.newFile().apply { writeBytes(data) }.inputStream().use { block(AudioFile(it.channel)) }
    private fun tags(data:ByteArray)=audio(data) { TagReader(it,5000).parse() }
    private val emptyId3=bytes("ID3")+byteArrayOf(3,0,0,0,0,0,0)
    private val mp3=byteArrayOf(-1,-5,-112,0)+ByteArray(413)
    private val adts=byteArrayOf(-1,-15,80,-128,1,31,-4,0)
    @Test fun zeroPaddingRequiresConsistentMpegOrAdtsFrames() {
        for ((frame,kind) in listOf(mp3 to AudioKind.MP3,adts to AudioKind.ADTS)) {
            val start=emptyId3+ByteArray(16)
            audio(start+frame+frame) {
                assertEquals(26L,it.start)
                assertEquals(kind,it.identify())
            }
            audio(emptyId3+byteArrayOf(1,2,3)+frame+frame) { assertEquals(kind,it.identify()) }
            for (bad in listOf(start+frame, start+frame+ByteArray(frame.size),
                start+ByteArray(8192)+frame+frame,start+frame+frame.copyOf(frame.size-1))) {
                assertThrows(AudioProblem::class.java) { audio(bad) { it.identify() } }
            }
        }
    }
    @Test fun damagedWaveHasAFormatError() {
        for (length in 0..15) {
            val fmt=byteArrayOf(1).copyOf(length)
            val data=bytes("RIFF")+le(length+12)+bytes("WAVEfmt ")+le(length)+fmt
            assertThrows(AudioProblem::class.java) { audio(data) { it.identify() } }
        }
    }
    @Test fun pictureIsSkippedEvenAcrossManyPages() {
        val picture=bytes("METADATA_BLOCK_PICTURE=")+ByteArray(4*MIB+100)
        val lyrics=bytes("LYRICS=testVerse")
        val gain=bytes("REPLAYGAIN_TRACK_GAIN=-4.50 dB")
        val packet=bytes("OpusTags")+le(0)+le(3)+le(picture.size)+picture+le(lyrics.size)+lyrics+le(gain.size)+gain
        val pages=ByteArrayOutputStream()
        fun page(data:ByteArray,finished:Boolean) {
            val table=ByteArray(data.size/255){ -1 }+if (finished) byteArrayOf((data.size%255).toByte()) else byteArrayOf()
            pages.write(bytes("OggS")+ByteArray(22)+table.size.toByte()+table+data)
        }
        page(bytes("OpusHead"),true)
        var at=0
        while (at<packet.size) {
            val next=minOf(at+16*255,packet.size)
            page(packet.copyOfRange(at,next),next==packet.size)
            at=next
        }
        val tagged=tags(pages.toByteArray())
        assertEquals("testVerse",tagged.lyrics!!.lines.single().text)
        assertEquals(-4.5,tagged.gain.db,0.0)
        assertEquals(SongTags(),tags(pages.toByteArray().copyOf(pages.size()-20)))
    }
    @Test fun nulTerminatedKeyAndNonTextDataAreDistinct() {
        fun atom(key:String,data:ByteArray)=int(data.size+8)+bytes(key)+data
        fun track(type:Int):SongTags {
            val gain=atom("----",atom("name",int(0)+bytes("REPLAYGAIN_TRACK_GAIN\u0000"))+
                atom("data",int(type)+int(0)+bytes("-4.5 dB")))
            return tags(atom("ftyp",bytes("M4A "))+atom("moov",atom("meta",int(0)+atom("ilst",gain))))
        }
        assertEquals(-4.5,track(1).gain.db,0.0)
        assertEquals(TrackGain(),track(13).gain)
    }
    @Test fun oddUtf16PaddingDoesNotCorruptLyrics() {
        val raw=byteArrayOf(1)+bytes("kor")+byteArrayOf(-1,-2,0,0)+"가사".toByteArray(Charsets.UTF_16LE)+byteArrayOf(0)
        val frame=bytes("USLT")+int(raw.size)+byteArrayOf(0,0)+raw
        val head=emptyId3.copyOf().apply { this[9]=frame.size.toByte() }
        assertEquals("가사",tags(head+frame+mp3).lyrics!!.lines.single().text)
    }
    @Test fun storageKeepsSavingWhenAudioIsWaiting() {
        val started=CountDownLatch(1)
        val finish=CountDownLatch(1)
        val saved=CountDownLatch(1)
        val file=folder.newFile()
        try {
            Storage.audio.execute {
                fingerprint(object:java.io.InputStream() {
                    override fun read():Int { started.countDown();finish.await(10,TimeUnit.SECONDS);return -1 }
                })
            }
            assertTrue(started.await(2,TimeUnit.SECONDS))
            Storage.io.execute { file.replaceBytes(bytes("new"));saved.countDown() }
            assertTrue(saved.await(2,TimeUnit.SECONDS))
            assertEquals("new",file.readText())
        } finally { finish.countDown() }
    }
    @Test fun cleanupKeepsAnActiveCopyAndReclaimsAnAbandonedOne() {
        val part=folder.newFile("${uid()}.part")
        Storage.writing.add(part)
        try {
            assertTrue(folder.root.unlistedCopies(emptySet()).isEmpty())
            assertTrue(part.exists())
        } finally { Storage.writing.remove(part) }
        folder.root.unlistedCopies(emptySet())
        assertFalse(part.exists())
    }
    @Test fun delayedMeasurementCannotUndoAnotherEdit() {
        val old=Song("a","uri","title","","",1,1,1,12,20)
        val index=AudioIndex(listOf(old)) { "measured" }
        assertTrue(index.duplicate(12,"measured"))
        val edited=old.copy(favorite=true,lyrics="new")
        assertEquals(edited.copy(digest="measured"),index.merge(mapOf("a" to edited),emptyList())["a"])
        val relinked=edited.copy(uri="other")
        assertEquals(relinked,index.merge(mapOf("a" to relinked),emptyList())["a"])
        assertTrue(index.merge(emptyMap(),emptyList()).isEmpty())
    }
    @Test fun obsoleteLoadsDoNotOpenFilesOrLeakDescriptors() {
        var current=false
        var tags=0
        var opens=0
        var closes=0
        fun read(cancelAfterTags:Boolean=false,cancelAfterOpen:Boolean=false)=readCurrentAudio(
            { current },
            { tags++;if (cancelAfterTags) current=false;TrackGain() },
            { opens++;if (cancelAfterOpen) current=false;java.io.Closeable { closes++ } })
        assertNull(read())
        assertEquals(0,tags)
        current=true
        assertNull(read(cancelAfterTags=true))
        assertEquals(0,opens)
        current=true
        assertNull(read(cancelAfterOpen=true))
        assertEquals(1,closes)
        current=true
        val latest=read()!!
        assertEquals(1,closes)
        latest.second.getOrThrow().close()
        assertEquals(2,closes)
    }
    @Test fun automaticResumeWaitsForTheInterruptedDevice() {
        val route=ResumeRoute()
        route.expect(42)
        assertEquals(RouteDecision.WAIT,route.check(null,false))
        assertEquals(RouteDecision.PAUSE,route.check(null,true))
        assertEquals(RouteDecision.PAUSE,route.check(3,false))
        assertEquals(RouteDecision.ALLOW,route.check(42,true))
        route.expect(null)
        assertEquals(RouteDecision.ALLOW,route.check(3,false))
    }
}
