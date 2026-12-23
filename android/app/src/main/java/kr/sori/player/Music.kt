package kr.sori.player

import java.nio.ByteBuffer
import java.nio.charset.Charset
import java.util.UUID

fun uid() = UUID.randomUUID().toString()
fun clock(ms: Long, precise: Boolean = false): String {
    val s = ms.coerceAtLeast(0)
    return "${s/60000}:${(s/1000%60).toString().padStart(2, '0')}" +
        if (precise) "." + (s%1000).toString().padStart(3, '0') else ""
}

data class Song(
    val id: String, val uri: String, val title: String, val artist: String, val album: String,
    val length: Long, val disc: Int, val number: Int, val size: Long, val modified: Long,
    val favorite: Boolean = false, val lyrics: String = "", val cp949: Boolean = false,
    val digest: String = "", val albumRank: Int = -1
) {
    val singer get() = artist.ifBlank { "알 수 없는 아티스트" }
    val record get() = album.ifBlank { "알 수 없는 앨범" }
    fun matches(word: String) = listOf(title, artist, album).joinToString(" ").contains(word, true)
}

data class Entry(val song: String, val id: String = uid(), val rank: Long = 0, val booked: Boolean = false)
data class Playlist(val name: String, val rows: List<Entry>, val id: String = uid())

// gap is a boundary in the *original* list. Both edges of the picked
// row are no-ops. Entry ids distinguish repeats of the same recording.
fun List<Entry>.insertAtGap(id: String, gap: Int): List<Entry> {
    val from=indexOfFirst { it.id==id }
    if (from<0 || gap !in 0..size || gap==from || gap==from+1) return this
    val moved=toMutableList()
    val item=moved.removeAt(from)
    moved.add(if (gap>from) gap-1 else gap,item)
    return moved
}

// In a filtered list only the matching slots may be reordered.
fun List<Entry>.replaceVisible(before: List<Entry>, after: List<Entry>): List<Entry> {
    val ids=before.mapTo(hashSetOf()) { it.id }
    require(after.size==before.size && after.map { it.id }.toSet()==ids)
    var next=0
    val result=map { row ->
        if (row.id !in ids) row else {
            require(before[next].id==row.id)
            after[next++]
        }
    }
    require(next==before.size)
    return result
}

fun List<Entry>.shift(ids: Set<String>, direction: Int): List<Entry> {
    val a = toMutableList()
    val scan = if (direction < 0) 1..lastIndex else lastIndex - 1 downTo 0
    for (i in scan) if (a[i].id in ids && a[i+direction].id !in ids)
        java.util.Collections.swap(a, i, i+direction)
    return a
}

class Queue {
    var rows = listOf<Entry>()
    var at = -1
    var pos = 0L
    var repeat = 0
    var shuffled = false
    val current get() = rows.getOrNull(at)
    private fun endOfBookings(): Int {
        var i = at + 1
        while (i < rows.size && rows[i].booked) i++
        return i
    }
    fun order() {
        val i = endOfBookings()
        val rest = rows.drop(i)
        rows = rows.take(i) + if (shuffled) rest.shuffled() else rest.sortedBy { it.rank }
    }
    fun start(items: List<Entry>, index: Int) {
        require(index in items.indices)
        rows = items.mapIndexed { i, item -> Entry(item.song, rank=i.toLong()) }
        at = index
        pos = 0
        if (shuffled) order()
    }
    fun reserve(items: List<Entry>) {
        val i = endOfBookings()
        var rank = rows.maxOfOrNull { it.rank } ?: 0L
        rows = rows.take(i) + items.map { Entry(it.song, rank=++rank, booked=true) } + rows.drop(i)
        if (at < 0 && rows.isNotEmpty()) select(0)
    }
    fun select(index: Int) {
        require(index in rows.indices)
        at = index
        pos = 0
        rows = rows.mapIndexed { i, item ->
            if (i <= index && item.booked) item.copy(booked=false) else item
        }
    }
    fun next(natural: Boolean): Boolean {
        pos = 0
        if (current == null) return false
        if (natural && repeat == 2) return true
        if (at < rows.lastIndex) select(at+1)
        else if (repeat == 1) {
            if (shuffled) { at = -1; order() }
            select(0)
        } else return false
        return true
    }
    fun previous(seconds: Int) {
        if (at > 0 && (seconds == 0 || pos < seconds*1000L)) select(at-1)
        pos = 0
    }
    fun shift(ids: Set<String>, direction: Int) {
        reorder(rows.shift(ids, direction))
    }
    fun reorder(order: List<Entry>) {
        val currentId = current?.id
        at = order.indexOfFirst { it.id == currentId }
        rows = order.mapIndexed { i, r -> r.copy(rank=i.toLong(), booked=i > at && r.booked) }
    }
    fun remove(ids: Set<String>): Boolean {
        val changed = current?.id in ids
        val idx = if (at < 0) -1 else rows.take(at).count { it.id !in ids }
        rows = rows.filterNot { it.id in ids }
        at = if (idx in rows.indices) idx else -1
        if (changed) { pos = 0; if (at >= 0) select(at) }
        return changed
    }
}

data class Line(val ms: Long, val text: String)

// null means this entry's metadata is still loading. Keep the previous
// view while restoring the same entry, including a manual return to cover.
fun showLyricPage(manual:Boolean?,embedded:Boolean?,previous:Boolean,hasLink:Boolean):Boolean = when {
    manual==false -> false
    embedded==null -> manual ?: previous
    manual==true -> embedded || hasLink
    else -> embedded
}

class Words(val lines: List<Line>) {
    private val stamps = lines.map { it.ms }.filter { it >= 0 }.distinct().sorted()
    val timed get() = stamps.isNotEmpty()
    fun current(ms: Long): Long {
        val index = stamps.binarySearch(ms)
        return stamps.getOrNull(if (index < 0) -index - 2 else index) ?: -1L
    }
    companion object {
        private val tag = Regex("""\[(\d{1,7}):([0-5]\d)(?:[.:](\d{1,3}))?]""")
        fun parse(bytes: ByteArray, lrc: Boolean, cp949: Boolean): Words {
            require(bytes.size in 1..1048576) { "가사는 비어 있지 않은 1 MiB 이하 파일만 연결할 수 있습니다." }
            val bom = bytes.take(2).map { it.toInt() and 255 }
            val charset = when {
                cp949 -> Charset.forName("x-windows-949")
                bom == listOf(254,255) || bom == listOf(255,254) -> Charsets.UTF_16
                else -> Charsets.UTF_8
            }
            val source = charset.newDecoder().decode(ByteBuffer.wrap(bytes)).toString().removePrefix("\uFEFF")
            require('\u0000' !in source)
            val lines = ArrayList<Line>()
            var chars = 0L
            source.lineSequence().forEach { raw ->
                var n = 0
                val text = raw.trim()
                val times = ArrayList<Long>()
                while (lrc && text.getOrNull(n) == '[') {
                    val match = tag.matchAt(text,n) ?: break
                    val (m,s,frac) = match.destructured
                    times.add(m.toLong()*60000 + s.toLong()*1000 + frac.padEnd(3,'0').toInt())
                    n = match.range.last+1
                }
                val body = text.substring(n).trim()
                if (body.isNotEmpty() && times.isEmpty()) times.add(-1)
                chars += body.length.toLong() * times.size
                require(chars <= 4194304 && lines.size + times.size <= 100000) { "가사 행이 너무 많습니다." }
                times.forEach { lines.add(Line(it,body)) }
            }
            require(lines.isNotEmpty()) { "표시할 가사가 없습니다." }
            if (lines.all { it.ms >= 0 }) lines.sortBy { it.ms }
            return Words(lines)
        }
    }
}
