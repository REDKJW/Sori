package kr.sori.player

import android.content.Intent
import android.net.Uri
import android.widget.*

const val ADD=41
const val RELINK=42
const val LYRICS=43
const val THEME=44

private class CopyRequired:Exception()
private fun MainActivity.connectFile(copy:Boolean=false,change:(LibraryData,Documents.Links,Boolean)->LibraryData,
                                     after:()->Unit={render()}) {
    editLibrary({ data,links -> change(data,links,copy) },onFailure={ error ->
        if (error is CopyRequired && !copy) {
            prompt("사본으로 연결","기존 파일의 권한을 유지하면서 새 파일을 계속 읽을 수 없습니다. 기기 저장 공간을 사용해 Sori에 사본을 저장할까요?","사본 저장") {
                connectFile(true,change,after)
            }
        } else player.toast("파일을 연결하지 못했습니다. 기존 연결을 유지합니다.")
    },after=after)
}

fun MainActivity.pick(code: Int,owner: String="") {
    if (waiting || player.imports.busy) { player.toast("파일을 읽고 있습니다.");return }
    target=owner
    // Tracks and LRC/TXT are references, so they need a durable SAF grant.
    // A theme is imported once. It can come from any local GET_CONTENT app.
    fun intent(action: String) = Intent(action).apply {
        addCategory(Intent.CATEGORY_OPENABLE)
        type="*/*"
        if (code==ADD || code==RELINK) putExtra(Intent.EXTRA_MIME_TYPES,
            arrayOf("audio/*","application/ogg","application/mp3","application/x-mp3","application/octet-stream"))
        putExtra(Intent.EXTRA_LOCAL_ONLY,true)
        putExtra(Intent.EXTRA_ALLOW_MULTIPLE,code==ADD)
        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        if (action==Intent.ACTION_OPEN_DOCUMENT) addFlags(Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION)
    }
    val title=when(code) { THEME -> "Sori 테마 선택"; LYRICS -> "LRC 또는 TXT 선택"; else -> "음원 선택" }
    val first=intent(if(code==THEME) Intent.ACTION_GET_CONTENT else Intent.ACTION_OPEN_DOCUMENT)
    try {
        startActivityForResult(Intent.createChooser(first,title),code)
    } catch (_: android.content.ActivityNotFoundException) {
        try { startActivityForResult(intent(Intent.ACTION_OPEN_DOCUMENT),code) }
        catch (_: Exception) { player.toast("파일 선택기를 찾지 못했습니다.") }
    }
}
// This also handles pipes, where we cannot read the title until the user has
// agreed to store a copy. All validation happens before replacing the old link.
private fun MainActivity.relinkAudio(owner:Song,uri:Uri,expected:Song?,copy:Boolean) {
    val service=player
    val store=vault
    waiting=true
    store.prepareAudio({ snapshot,stage ->
        val source=if (copy) stage.copy(uri) else requireNotNull(expected)
        require(expected==null || source.digest==expected.digest)
        val index=AudioIndex(snapshot.values.filter { it.id!=owner.id },store.docs::digest)
        index.duplicate(source.size,source.digest)
        val commit:LibraryEdit={ data,links ->
            val current=data.songs.getValue(owner.id)
            require(current.uri==owner.uri && current.modified==owner.modified && current.size==owner.size)
            val songs=index.merge(data.songs,emptyList())
            if (songs.values.any { it.id!=owner.id && (it.uri==uri.toString() || it.digest==source.digest) })
                throw AudioProblem("이미 보관함에 있는 곡입니다.")
            if (copy) links.adopt(stage,source)
            else if (!links.keep(uri)) throw CopyRequired()
            data.copy(songs=songs).replace(source.copy(id=current.id,favorite=current.favorite,
                lyrics=current.lyrics,cp949=current.cp949,albumRank=if (source.record==current.record) current.albumRank else -1))
        }
        commit
    }) { saved ->
        if (!ready || isDestroyed || isFinishing || player!==service) return@prepareAudio
        waiting=false
        saved.onSuccess {
            if (song?.id==owner.id && owner.uri==it.songs[owner.id]?.uri) player.stop()
            artKey=null
            render()
        }.onFailure { error ->
            if (error is CopyRequired && !copy) {
                prompt("사본으로 연결","새 파일의 읽기 권한을 유지할 수 없습니다. Sori에 사본을 저장해 연결할까요?","사본 저장") {
                    relinkAudio(owner,uri,expected,true)
                }
            } else player.toast((error as? AudioProblem)?.reason ?: "연결하지 못했습니다. 기존 연결을 유지합니다.")
        }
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
        Storage.audio.execute {
            val result=runCatching { docs.inspect(uri).let { it.copy(digest=docs.digest(it)) } }
            val pipe=result.exceptionOrNull() is NeedsAudioCopy
            val name=if (pipe) runCatching { docs.info(uri).name }.getOrNull().orEmpty().ifBlank { "선택한 음원" } else ""
            ui {
                if (!ready || player.docs!==docs) return@ui
                waiting=false
                val new=result.getOrNull()
                when {
                    pipe -> prompt("사본으로 다시 연결",
                        "${owner.title}\n→  $name\n\n이 파일은 사본으로만 읽을 수 있습니다. 검사 후 연결하며 목록과 가사는 유지하고 재생 위치는 초기화합니다.","사본 저장") {
                        relinkAudio(owner,uri,null,true)
                    }
                    new==null -> player.toast((result.exceptionOrNull() as? AudioProblem)?.reason ?: "읽을 수 있는 음원을 선택하세요.")
                    vault.songs.values.any { it.id!=owner.id && (it.uri==new.uri || it.digest==new.digest) } ->
                        player.toast("이미 보관함에 있는 곡입니다.")
                    else -> prompt("음원 다시 연결",
                        "${owner.title}  ·  ${clock(owner.length)}\n→  ${new.title}  ·  ${clock(new.length)}\n\n목록과 가사 연결은 유지하고 재생 위치는 초기화합니다.","연결") {
                        relinkAudio(owner,uri,new,false)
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
    val docs=player.docs
    jobs.execute {
        val preview=runCatching { docs.lyrics(uri,legacy) }.getOrNull()
        ui {
            if (!ready || player.docs!==docs) return@ui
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
                d.dismiss()
                connectFile(change={ data,links,copy ->
                    val current=data.songs.getValue(owner.id)
                    require(current.lyrics==owner.lyrics)
                    val ref=when {
                        links.keep(uri) -> uri.toString()
                        !copy -> throw CopyRequired()
                        else -> links.lyricsCopy(uri)
                    }
                    data.replace(current.copy(lyrics=ref,cp949=legacy))
                }) {
                    if (owner.id==song?.id) {
                        words=preview
                        artKey=null
                        lyricsError=false
                        selectLyrics(true)
                    }
                    render(false)
                }
            },0,WRAP,1f,12)
            body.put(controls,gap=12)
            d.show()
        }
    }
}
