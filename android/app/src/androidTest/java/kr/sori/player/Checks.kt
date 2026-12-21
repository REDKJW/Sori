package kr.sori.player

import android.app.Activity
import android.app.Instrumentation
import android.content.Context
import android.os.Bundle
import java.nio.charset.Charset

class Checks : Instrumentation() {
    override fun onCreate(arguments: Bundle?) { super.onCreate(arguments); start() }
    override fun onStart() {
        val report=StringBuilder()
        var failures=0
        fun test(name: String, block: () -> Unit) {
            try { block(); report.appendLine("OK $name") }
            catch(t:Throwable) { failures++;report.appendLine("FAILED $name ${t.stackTraceToString().take(550)}") }
        }
        val source = listOf(Entry("A"),Entry("B"),Entry("A"))
        test("independent rows and FIFO reservations") {
            val q=Queue()
            q.start(source,0)
            q.reserve(listOf(Entry("C")))
            q.reserve(listOf(Entry("D")))
            q.shuffled=true; q.order()
            check(q.rows.take(3).map { it.song } == listOf("A","C","D"))
            q.remove(setOf(q.rows.last { it.song=="A" }.id))
            check(q.rows.map { it.song }==listOf("A","C","D","B"))
            check(source.size==3 && source.map { it.id }.distinct().size==3)
        }
        test("shuffle, repeat and previous") {
            val q=Queue()
            q.start((1..40).map { Entry(it.toString()) },2)
            val original=q.rows
            q.shuffled=true;q.order()
            check(q.rows.take(3)==original.take(3) && q.rows.toSet()==original.toSet())
            q.shuffled=false;q.order()
            check(q.rows==original)
            q.repeat=2
            check(q.next(true) && q.at==2 && q.next(false) && q.at==3)
            q.pos=3000;q.previous(3);check(q.at==3 && q.pos==0L)
            q.previous(3);check(q.at==2)
            q.select(39);q.repeat=1;check(q.next(true) && q.at==0)
        }
        test("move and remove current by identity") {
            val q=Queue()
            q.start(source,1)
            val id=q.current!!.id
            q.shift(setOf(id),-1)
            check(q.current!!.id==id && q.at==0)
            check(q.remove(setOf(id)) && q.current!!.song=="A")
            q.select(1)
            check(q.remove(setOf(q.current!!.id)) && q.current==null)
        }
        test("LRC timing, duplicates and plain text") {
            val bytes="[00:12.1][00:10.00]하나\n[00:12.100]둘".toByteArray()
            val w=Words.parse(bytes,true,false)
            check(w.current(9999)==-1L && w.current(10000)==10000L && w.current(12100)==12100L)
            check(w.lines.count { it.ms==12100L }==2)
            check(!Words.parse(bytes,false,false).timed)
            check(Words.parse("한글".toByteArray(Charsets.UTF_16),false,false).lines.single().text=="한글")
            check(runCatching { Words.parse(ByteArray(1048577),true,false) }.isFailure)
        }
        test("CP949 Hangul") {
            val bytes=byteArrayOf(0xc7.toByte(),0xd1.toByte(),0xb1.toByte(),0xdb.toByte())
            check(Words.parse(bytes,false,true).lines.single().text=="한글")
        }
        test("strict theme schema, image and font limits") {
            val base="""{"version":1,"name":"test","base":"dark","""
            listOf(""""foo":1""",""""fontFamily":"file:/abc"""",""""typography":{"nowTitle":{"weight":1000}}""",
                """"colors":{"text":"auto"}""",""""borders":{"play":{"width":6}}""",
                """"images":{"logo":"https://example.org/image.png"}""").forEach {
                check(runCatching { Skin.parse((base+it+"}").toByteArray()) }.isFailure)
            }
            val theme=Skin.parse((base+""""borders":{"play":{"width":3}}}""").toByteArray())
            check(theme.frame("pause").width==3f)
        }
        val vault=Vault(targetContext)
        test("built-in modes and three bundled themes") {
            val expected=setOf("테마 - 컨템포러리","테마 - 하이엔드","테마 - 모던 블랙")
            check(vault.catalog.keys().asSequence().toSet()==expected)
            check(vault.names.containsAll(expected+setOf(DARK,LIGHT)))
        }
        for (name in vault.names) test(name) {
            val t=vault.load(name)
            check(t.name==name)
            if ("하이엔드" in name) check(t.titleSize==44 && t.titleWeight==600 && t.oldRecord)
            if ("컨템포러리" in name) check(t.titleSize==42 && t.titleWeight==700 && t.primaryLyrics && t.albumSpacing==2.1f)
        }
        test("restore session and delete checkpoint") {
            check(targetContext.packageName.endsWith(".debug"))
            val song=Song("A","content://test/item","A","B","C",70000,1,1,1,1,true)
            vault.update(mapOf("A" to song),listOf(Playlist("Test",listOf(Entry("A"),Entry("A")))))
            vault.queue.start(vault.lists.first().rows,0)
            vault.queue.reserve(listOf(Entry("A")))
            vault.queue.pos=65000
            vault.settings.edit().putBoolean("resume",true).commit()
            vault.checkpoint()
            val saved=Vault(targetContext)
            check(saved.queue.pos==65000L && saved.queue.rows==vault.queue.rows && saved.songs==vault.songs && saved.lists==vault.lists)
            saved.settings.edit().putBoolean("resume",false).commit()
            saved.checkpoint()
            check(Vault(targetContext).queue.rows.isEmpty())
        }
        report.appendLine("Failures: $failures")
        finish(if(failures==0) Activity.RESULT_OK else Activity.RESULT_CANCELED,
            Bundle().apply { putString("stream","\n$report") })
    }
}
