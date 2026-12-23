package kr.sori.player

import java.nio.ByteBuffer
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class TagReaderTest {
    @get:Rule val folder=TemporaryFolder()
    private fun int(n:Int)=ByteBuffer.allocate(4).putInt(n).array()
    private fun frame(id:String,data:ByteArray)=id.toByteArray()+int(data.size)+byteArrayOf(0,0)+data
    private fun id3(frames:ByteArray):ByteArray {
        val n=frames.size
        val size=(3 downTo 0).map { ((n shr (it*7)) and 127).toByte() }.toByteArray()
        return "ID3".toByteArray()+byteArrayOf(3,0,0)+size+frames+byteArrayOf(-1,-5,-112,0)+ByteArray(32)
    }
    private fun read(data:ByteArray)=folder.newFile().apply { writeBytes(data) }.inputStream().use {
        TagReader(AudioFile(it.channel),60000).parse()
    }
    private fun utf8(s:String)=s.toByteArray()
    private fun uslt(s:String,lang:String="kor")=frame("USLT",byteArrayOf(3)+utf8(lang+"\u0000"+s))
    private fun sylt(unit:Int,time:Int)=frame("SYLT",byteArrayOf(3)+utf8("kor")+byteArrayOf(unit.toByte(),1,0)+
        utf8("첫 줄\u0000")+int(time)+utf8("두 번째\u0000")+int(time*2))
    @Test fun koreanUsltAndInlineLrc() {
        val words=read(id3(uslt("hello","eng")+uslt("[00:01.10]겨울\n[00:02]서울"))).lyrics!!
        assertEquals("겨울",words.lines.first().text)
        assertEquals(1100L,words.current(1500))
        assertEquals(2000L,words.current(2300))
    }
    @Test fun autoLyricsRespectBackRecreationAndExternalOnlyTracks() {
        assertTrue(showLyricPage(null,true,false,false))
        assertFalse(showLyricPage(false,true,true,true))
        assertTrue(showLyricPage(null,null,true,false))
        assertFalse(showLyricPage(null,false,true,true))
        assertTrue(showLyricPage(true,false,false,true))
        assertFalse(showLyricPage(true,false,true,false))
    }
    @Test fun utf16KoreanDescriptionAndLyrics() {
        val frame=frame("USLT",byteArrayOf(1)+utf8("kor")+"설명".toByteArray(Charsets.UTF_16)+byteArrayOf(0,0)+
            "노랫말".toByteArray(Charsets.UTF_16))
        assertEquals("노랫말",read(id3(frame)).lyrics!!.lines.single().text)
    }
    @Test fun synchronizedFramesWinOverPlainText() {
        val tags=read(id3(uslt("일반 가사")+sylt(2,1000)))
        assertEquals("두 번째",tags.lyrics!!.lines[1].text)
        assertEquals(2000L,tags.lyrics.current(2400))
        assertEquals(2612L,read(id3(sylt(1,100))).lyrics!!.lines.first().ms)
    }
    @Test fun damagedTimesPreserveWords() {
        for (data in listOf(sylt(2,98000),sylt(3,10),uslt("[99:59.000]본문"))) {
            val w=read(id3(data)).lyrics!!
            assertFalse(w.timed)
            assertTrue(w.lines.all { it.ms<0 && it.text.isNotBlank() })
        }
    }
    @Test fun malformedAndOversizedFieldsCannotPreventPlayback() {
        val frame=frame("USLT",ByteArray(MIB+1))
        assertEquals("다음",read(id3(frame+uslt("다음"))).lyrics!!.lines.single().text)
        for (n in 0 until 100) read(id3(sylt(2,100)).copyOf(n))
        val broken=byteArrayOf(73,68,51,4,0,0,127,127,127,127)
        assertEquals(SongTags(),read(broken))
    }
    @Test fun trackOnlyAndNoR128OrAlbumFallback() {
        fun tag(k:String,v:String)=frame("TXXX",byteArrayOf(3)+utf8(k+"\u0000"+v))
        assertEquals(TrackGain(),read(id3(tag("R128_TRACK_GAIN","13")+tag("REPLAYGAIN_ALBUM_GAIN","-3 dB"))).gain)
        assertEquals(TrackGain(-3.0,.7),read(id3(tag("replaygain_track_gain","-3 dB")+tag("REPLAYGAIN_TRACK_PEAK","0.70"))).gain)
    }
    @Test fun m4aFreeformAndLyricsAfterMediaData() {
        fun atom(key:String,data:ByteArray)=int(data.size+8)+key.toByteArray(Charsets.ISO_8859_1)+data
        fun value(s:String)=atom("data",int(1)+int(0)+utf8(s))
        val gain=atom("----",atom("mean",int(0)+utf8("com.apple.iTunes"))+
            atom("name",int(0)+utf8("REPLAYGAIN_TRACK_GAIN"))+value("-2.7 dB"))
        val lyrics=atom("©lyr",value("한국어 가사"))
        val tags=read(atom("ftyp",utf8("M4A "))+atom("mdat",ByteArray(3000))+
            atom("moov",atom("udta",atom("meta",int(0)+atom("ilst",gain+lyrics)))))
        assertEquals(-2.7,tags.gain.db,0.0)
        assertEquals("한국어 가사",tags.lyrics!!.lines.single().text)
    }
    @Test fun privateCopyExtensionAndLegacyPaths() {
        val id=uid()
        assertEquals("$id.mp3",localAudioName(id))
        for (kind in AudioKind.entries) {
            assertEquals("$id.${kind.ext}",localAudioName("$id.${kind.ext}"))
            kind.verify("2026.12.22",kind.mime)
            kind.verify("",kind.mime)
            assertThrows(AudioProblem::class.java) { kind.verify("","audio/other") }
        }
        assertThrows(AudioProblem::class.java) { AudioKind.FLAC.verify("test.mp3","audio/flac") }
        assertThrows(IllegalArgumentException::class.java) { localAudioName("../$id.mp3") }
        assertThrows(IllegalArgumentException::class.java) { localAudioName("$id.lrc") }
    }
}
