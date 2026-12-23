package kr.sori.player

import java.io.File
import java.util.concurrent.Executor
import org.junit.Assert.*
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class StorageTest {
    @get:Rule val folder=TemporaryFolder()
    private val song=Song("id","content://test/audio","제목","","",100,1,1,10,20)
    @Test fun atomicSaveReplacesOldContents() {
        val target=folder.newFile("library.json")
        target.writeText("old")
        target.replaceBytes("new".toByteArray())
        assertEquals("new",target.readText())
        assertEquals(listOf(target),folder.root.listFiles()!!.toList())
    }
    @Test fun failedWriteKeepsOldContents() {
        val target=folder.newFile("library.json").apply { writeText("before") }
        folder.newFolder("library.json.writing").resolve("block").writeText("x")
        assertThrows(java.io.IOException::class.java) { target.replaceBytes("after".toByteArray()) }
        assertEquals("before",target.readText())
    }
    @Test fun failedRenameIsReportedAndStageRemoved() {
        val target=folder.newFolder("library.json")
        val child=File(target,"keep").apply { writeText("old") }
        assertThrows(java.io.IOException::class.java) { target.replaceBytes("new".toByteArray()) }
        assertEquals("old",child.readText())
        assertFalse(File(folder.root,"library.json.writing").exists())
    }
    @Test fun existingGrantsAreNeverRetakenOrDisplaced() {
        val budget=GrantBudget((1..511).map { it.toString() }.toSet())
        assertTrue(budget.take("1") { fail() })
        assertTrue(budget.take("lyrics") {})
        assertFalse(budget.take("513") { fail() })
        assertTrue(budget.take("lyrics") { fail() })
    }
    @Test fun refusedGrantConsumesNoSpace() {
        val budget=GrantBudget(emptySet(),1)
        assertThrows(SecurityException::class.java) { budget.take("file") { throw SecurityException() } }
        assertFalse(budget.contains("file"))
        assertTrue(budget.take("next") {})
    }
    @Test fun sameUriWithChangedContentIsNotRestored() {
        val source=song.copy(digest="known")
        assertFalse(source.matchesSource(10,"other"))
        assertTrue(source.matchesSource(10,"known"))
        assertFalse(song.matchesSource(11,"other"))
    }
    @Test fun sharedLyricsRemainReferencedAfterRemoval() {
        val first=song.copy(lyrics="content://test/text")
        val second=first.copy(id="other",uri="content://test/other")
        val data=LibraryData(listOf(first,second).associateBy { it.id },emptyList())
        val after=data.copy(songs=data.songs-first.id)
        assertEquals(setOf(first.uri),data.references()-after.references())
        assertThrows(IllegalArgumentException::class.java) { after.replace(first) }
    }
    @Test fun failedRelinkRetainsAllPreviouslyHeldResources() {
        val released=mutableListOf<String>()
        val links=LinkChanges { released.add(it) }
        links.record("content://test/new")
        links.record("sori-copy:new")
        links.rollback()
        assertEquals(listOf("content://test/new","sori-copy:new"),released)
    }
    @Test fun successfulRelinkReleasesOnlyObsoleteReferences() {
        val first=song.copy(lyrics="content://test/text")
        val second=first.copy(id="second",uri="content://test/other")
        val before=LibraryData(listOf(first,second).associateBy { it.id },emptyList())
        val after=before.replace(first.copy(uri="new",lyrics="words"))
        val released=mutableListOf<String>()
        val links=LinkChanges { released.add(it) }
        links.record("new");links.record("words");links.record("unused")
        links.finish(before,after)
        assertEquals(setOf(first.uri,"unused"),released.toSet())
    }
    @Test fun scanKeepsOriginalsAndUnlistedCompletedCopies() {
        val registered=folder.newFile(uid()+".mp3")
        val original=folder.newFile("unknown.part")
        val orphan=folder.newFile(uid()+".mp3")
        val words=folder.newFile(uid()+".lrc")
        val temp=folder.newFile(uid()+".part")
        val writing=folder.newFile(uid()+".txt.writing")
        val pending=folder.root.unlistedCopies(setOf(registered.name))
        assertEquals(setOf(orphan,words),pending.toSet())
        assertTrue(registered.exists() && original.exists() && orphan.exists() && words.exists())
        assertFalse(temp.exists() || writing.exists())
    }
    @Test fun positionOnlySnapshotDoesNotRewriteRows() {
        val first=QueueSnapshot(listOf(Entry("A"),Entry("B")),0,1,0,false)
        assertTrue(first.copy(position=3000).sameOrder(first))
        assertFalse(first.copy(at=1).sameOrder(first))
        assertFalse(first.copy(rows=first.rows.reversed()).sameOrder(first))
        assertFalse(first.copy(shuffled=true).sameOrder(first))
        assertFalse(first.copy(repeat=1).sameOrder(first))
    }
    @Test fun lastPendingCheckpointWinsIncludingDisable() {
        val jobs=mutableListOf<Runnable>()
        val results=mutableListOf<Int?>()
        val saves=LatestWrite<Int?>(Executor { jobs.add(it) }) { results.add(it) }
        saves.submit(1);saves.submit(2);saves.submit(null)
        jobs.forEach { it.run() }
        assertEquals(listOf<Int?>(null),results)
    }
    @Test fun checkpointSubmittedDuringSavePrecedesNextOpen() {
        val jobs=ArrayDeque<Runnable>()
        val results=mutableListOf<Int>()
        lateinit var saves:LatestWrite<Int>
        saves=LatestWrite(Executor { jobs.add(it) }) {
            results.add(it)
            if (it==1) { saves.submit(2);jobs.add(Runnable { results.add(3) }) }
        }
        saves.submit(1)
        while (jobs.isNotEmpty()) jobs.removeFirst().run()
        assertEquals(listOf(1,2,3),results)
    }
    @Test fun onlyGeneratedPathsAreManaged() {
        val id=uid()
        for (ext in listOf("mp3","part","txt","lrc")) assertTrue(managedAudio("$id.$ext"))
        for (name in listOf("song.mp3","../$id.mp3","$id.png","$id","$id.part.mp3")) assertFalse(managedAudio(name))
    }
    @Test fun titlesPreserveDatesAndMissingNames() {
        assertEquals("2026.12.21 녹음",audioTitle("2026.12.21 녹음"))
        assertEquals("A.B",audioTitle("A.B.MP3"))
        assertTrue(audioTitle("").isNotBlank())
    }
    @Test fun cacheKeyIgnoresOrderingAndFingerprint() {
        assertEquals(song.artKey(),song.copy(albumRank=3,digest="hash",favorite=true).artKey())
        assertNotEquals(song.artKey(),song.copy(lyrics="new").artKey())
        assertNotEquals(song.artKey(),song.copy(uri="new").artKey())
        assertNotEquals(song.artKey(),song.copy(cp949=true).artKey())
    }
}
