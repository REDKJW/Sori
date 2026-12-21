package kr.sori.player

import android.content.Intent
import android.net.Uri
import android.widget.*

const val ADD=41
const val RELINK=42
const val LYRICS=43
const val THEME=44

fun MainActivity.pick(code: Int,owner: String="") {
    if (waiting || player.imports.busy) { player.toast("파일을 읽고 있습니다.");return }
    target=owner
    // MP3 and LRC/TXT are references, so they need a durable SAF grant.
    // A theme is imported once. It can come from any local GET_CONTENT app.
    fun intent(action: String) = Intent(action).apply {
        addCategory(Intent.CATEGORY_OPENABLE)
        type=if (code==ADD || code==RELINK) "audio/*" else "*/*"
        putExtra(Intent.EXTRA_LOCAL_ONLY,true)
        putExtra(Intent.EXTRA_ALLOW_MULTIPLE,code==ADD)
        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        if (action==Intent.ACTION_OPEN_DOCUMENT) addFlags(Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION)
    }
    val title=when(code) { THEME -> "Sori 테마 선택"; LYRICS -> "LRC 또는 TXT 선택"; else -> "MP3 선택" }
    val first=intent(if(code==THEME) Intent.ACTION_GET_CONTENT else Intent.ACTION_OPEN_DOCUMENT)
    try {
        startActivityForResult(Intent.createChooser(first,title),code)
    } catch (_: android.content.ActivityNotFoundException) {
        try { startActivityForResult(intent(Intent.ACTION_OPEN_DOCUMENT),code) }
        catch (_: Exception) { player.toast("파일 선택기를 찾지 못했습니다.") }
    }
}
fun MainActivity.handleFiles(code: Int,uris: List<Uri>) {
    if (uris.isEmpty() || waiting) return
    val owner=vault.songs[target]
    target=""
    val uri=uris.first()
    val docs=player.docs
    if (code==THEME) { prepareTheme("",uri);return }
    if (code==LYRICS && owner!=null) { previewLyrics(uri,owner,false);return }
    if (code==RELINK && owner!=null) {
        waiting=true
        jobs.execute {
            val result=runCatching { docs.inspect(uri).let { it.copy(digest=docs.digest(it)) } }
            ui {
                waiting=false
                val new=result.getOrNull()
                when {
                    new==null -> player.toast("읽을 수 있는 MP3를 선택하세요.")
                    vault.songs.values.any { it.id!=owner.id && (it.uri==new.uri || it.digest==new.digest) } ->
                        player.toast("이미 보관함에 있는 곡입니다.")
                    else -> prompt("음원 다시 연결",
                        "${owner.title}  ·  ${clock(owner.length)}\n→  ${new.title}  ·  ${clock(new.length)}\n\n목록과 가사 연결은 유지하고 재생 위치는 초기화합니다.","연결") {
                        safe {
                            docs.keep(uri)
                            val current=vault.songs.getValue(owner.id)
                            vault.replace(new.copy(id=current.id,favorite=current.favorite,lyrics=current.lyrics,cp949=current.cp949,
                                albumRank=if (new.record==current.record) current.albumRank else -1))
                            if (song?.id==current.id) player.stop()
                            docs.releaseUnused(listOf(current.uri),vault.songs.values)
                            render()
                        }
                    }
                }
            }
        }
        return
    }
    if (code==ADD) player.imports.offer(AudioRequest(uris,shared=false,persistable=true))
}
private fun MainActivity.previewLyrics(uri: Uri,owner: Song,legacy: Boolean) {
    waiting=true
    jobs.execute {
        val preview=runCatching { player.docs.lyrics(uri,legacy) }.getOrNull()
        ui {
            waiting=false
            val body=column()
            body.pad(20)
            body.put(label("가사 미리보기",20,weight=700))
            body.put(label(if(legacy)"CP949" else "UTF-8 · UTF-16 자동",14,skin["accent"],600),gap=12)
            val content=preview?.lines?.take(12)?.joinToString("\n") {
                (if (it.ms>=0) clock(it.ms)+"   " else "")+it.text.take(180)
            } ?: "파일 형식이나 문자 인코딩을 확인하세요."
            body.put(label(content,15,skin["sub"],lines=14).apply { setLineSpacing(dp(3).toFloat(),1f) },gap=15)
            val d=dialog(body)
            body.put(button(if (legacy) "자동으로 다시 읽기" else "CP949로 다시 읽기") {
                d.dismiss();previewLyrics(uri,owner,!legacy)
            },gap=18)
            val controls=row()
            controls.put(button("취소") { d.dismiss() },0,WRAP,1f)
            if (preview!=null) controls.put(button("연결",true) {
                safe {
                    val current=vault.songs.getValue(owner.id)
                    player.docs.keep(uri)
                    vault.replace(current.copy(lyrics=uri.toString(),cp949=legacy))
                    player.docs.releaseUnused(listOf(current.lyrics),vault.songs.values)
                    d.dismiss()
                    if (current.id==song?.id) {
                        words=preview
                        artKey=song
                        lyricsError=false
                        state.lyrics=true;state.follow=true;state.index=0;state.offset=0
                    }
                    render(false)
                }
            },0,WRAP,1f,12)
            body.put(controls,gap=12)
            d.show()
        }
    }
}
