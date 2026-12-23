package kr.sori.player

import android.graphics.*
import android.util.JsonReader
import android.util.JsonToken
import java.io.StringReader
import java.nio.ByteBuffer
import java.security.MessageDigest
import java.util.Base64
import kotlin.math.*

const val DARK = "다크 모드"
const val LIGHT = "라이트 모드"
const val MIB = 1048576
private fun String.keys() = split(" ").toSet()
private val images = "background header player logo empty cover play pause previous next stop shuffle repeat mute settings favorite".keys()
private val parts = images + "search tab chip button primaryButton icon card row selectedRow lyric currentLyric toggle slider dialog notice".keys()
private val globals = "background player field hover selected rule text sub faint accent primary onPrimary danger".keys()
private val regional = "header headerText headerSub headerAccent headerPrimary headerRule headerHover playerText playerSub playerAccent playerPrimary playerOnPrimary playerRule playerFaint playerDanger playerField".keys()
private val automatic = "headerText headerSub playerText playerSub".keys()
private val darkPalette = "0c222d 12323f 1b3b48 183541 1d4a50 284550 f1f8f6 b3cbd0 8eaab3 70e2c3 b5f598 11352b ffaf97"
private val lightPalette = "f8fbfa e7f2ef e3efec ecf4f1 d1ede4 d5e2df 0c3039 426369 547278 00795f 096856 ffffff a73517"
data class Frame(val color: Int = 0, val width: Float = 0f, val radius: Float = -1f)

fun decodeArt(bytes: ByteArray, limit: Int, format: String? = null): Bitmap {
    require(bytes.size in 8..8*MIB)
    val options = BitmapFactory.Options().apply { inJustDecodeBounds = true }
    BitmapFactory.decodeByteArray(bytes,0,bytes.size,options)
    with(options) {
        require(outWidth > 0 && outHeight > 0 && outWidth.toLong()*outHeight <= 16000000 &&
            outMimeType in setOf("image/png","image/jpeg") && (format == null || outMimeType == format))
        inJustDecodeBounds = false
        inSampleSize = 1
        while (max(outWidth,outHeight)/inSampleSize > limit*1.4) inSampleSize *= 2
    }
    return requireNotNull(BitmapFactory.decodeByteArray(bytes,0,bytes.size,options))
}

private typealias Fields = Map<String,Any>
private fun JsonReader.fields(depth: Int = 0): Fields {
    require(depth <= 2)
    beginObject()
    val map = mutableMapOf<String,Any>()
    while (hasNext()) {
        val key = nextName()
        require(key !in map && map.size < 64)
        map[key] = when (peek()) {
            JsonToken.STRING -> nextString()
            JsonToken.NUMBER -> nextDouble()
            JsonToken.BEGIN_OBJECT -> fields(depth + 1)
            else -> error("속성 형식을 확인하세요.")
        }
    }
    endObject()
    return map
}
private fun Fields.checkKeys(keys: Set<String>) {
    for (key in this.keys) require(key in keys) { "지원하지 않는 테마 속성 · ${key.take(40)}" }
}
@Suppress("UNCHECKED_CAST")
private fun Fields.obj(key: String, allowed: Set<String>) = ((get(key) ?: emptyMap<String,Any>()) as Fields).also { it.checkKeys(allowed) }
private fun Fields.number(key: String, fallback: Float, limit: Int): Float {
    val n = (get(key) ?: return fallback) as Double
    require(n >= 0 && n <= limit)
    return n.toFloat()
}
private fun Fields.integer(key: String, fallback: Int, bounds: IntRange): Int {
    val n = (get(key) ?: return fallback) as Double
    require(n.toInt().toDouble() == n && n.toInt() in bounds)
    return n.toInt()
}
private fun Any.safeString(limit: Int) = (this as String).trim().also { s ->
    require(s.length <= limit && s.none { it.code < 32 || it in '\u202a'..'\u202e' })
}
private fun Fields.font() = (get("fontFamily") ?: "").safeString(128).also { s ->
    require(!s.startsWith("@") && s.none { it in ":/\\" })
}
private fun rgb(value: Any): Int {
    require(value is String && value.matches(Regex("#[a-fA-F0-9]{6}")))
    return Color.parseColor(value)
}
fun Int.alpha(fraction: Float) = (this and 0xffffff) or ((255*fraction).roundToInt() shl 24)

class Skin(val dark: Boolean) {
    var name = if (dark) DARK else LIGHT
        private set
    // A v1 file's base specifies a single palette. Only the built-in pair
    // defines a counterpart. A failed load may also leave a fallback on screen.
    fun modeTarget(activeName: String): String? = when {
        activeName!=name -> null
        name==DARK -> LIGHT
        name==LIGHT -> DARK
        else -> null
    }

    val colors = globals.zip((if (dark) darkPalette else lightPalette).split(" ").map { rgb("#$it") }).toMap().toMutableMap()
    val art = mutableMapOf<String,Bitmap>()
    val opacity = mutableMapOf<String,Float>()
    private val frames = mutableMapOf<String,Frame>()
    private val auto = mutableSetOf<String>()
    var primaryLyrics = false
    var titleSize = 32
    var titleWeight = 700
    var titleSpacing = 0f
    var albumSpacing = 0f
    var barSpacing = 0f
    var font = ""
    var titleFont = ""
    var oldRecord = false
    var panel: PlayerStyle? = null
        private set
    val style get() = PlayerStyle.forName(name)
    fun frame(key: String): Frame {
        // The 48 DIP original is a full circle. Preserve its concentric
        // rings at both mobile playback sizes.
        val original=if (key=="pause") frames[key] ?: frames["play"] else frames[key]
        if ((key=="play" || key=="pause") && panel==PlayerStyle.GOLD && oldRecord && original?.radius==24f)
            return original.copy(radius=32f)
        return original ?: when (key) {
            "pause" -> frame("play")
            "previous","next","stop","shuffle","repeat","mute","settings","favorite" -> frame("icon")
            "selectedRow" -> frame("row")
            "currentLyric" -> frame("lyric")
            "primaryButton","chip" -> frame("button")
            else -> Frame()
        }
    }
    operator fun get(key: String) = colors[key] ?: colors.getValue("background")
    fun bar(section: String, key: String): Int {
        val k = section + key.replaceFirstChar { it.uppercase() }
        return colors[k] ?: this[key]
    }
    // Match SurfaceArt: solid fill, centre-cropped image, then the next layer.
    // A missing header fill exposes the top of the full screen background.
    private fun layer(key:String,base:Int,x:Float,y:Float,ratio:Float):Int {
        val img=art[key] ?: return base
        val r=img.width.toFloat()/img.height
        val px=((.5f+(x-.5f)*min(1f,ratio/r))*img.width).toInt().coerceIn(0,img.width-1)
        val py=((.5f+(y-.5f)*min(1f,r/ratio))*img.height).toInt().coerceIn(0,img.height-1)
        val p=img.getPixel(px,py)
        val a=Color.alpha(p)/255f*(255*(opacity[key] ?: 1f)).toInt()/255f
        fun mix(shift:Int)=(((p shr shift) and 255)*a+((base shr shift) and 255)*(1-a)).roundToInt()
        return Color.rgb(mix(16),mix(8),mix(0))
    }
    private fun lightSurface(section:String,ratio:Float,y:Float,screenRatio:Float):Boolean {
        var light=0.0
        for (i in 1..9) {
            val x=i/10f
            val base=colors[section] ?: layer("background",this["background"],x,y*screenRatio/ratio,screenRatio)
            light+=Color.luminance(layer(section,base,x,y,ratio))
        }
        return light/9>.179
    }
    private fun resolveAuto(section:String,ratio:Float,screenRatio:Float=.48f,top:Float=0f) {
        for (role in listOf("Text","Sub")) {
            val k=section+role
            if (k !in auto) continue
            val y=top+(1-top)*if (role=="Text") .35f else .65f
            colors[k]=if (lightSurface(section,ratio,y,screenRatio)) Color.BLACK else Color.WHITE
        }
    }
    fun resolveHeader(width:Int,height:Int,barHeight:Int,inset:Int):Boolean {
        val ratio=width.coerceAtLeast(1).toFloat()/barHeight.coerceAtLeast(1)
        val screenRatio=width.coerceAtLeast(1).toFloat()/height.coerceAtLeast(1)
        val top=(inset.toFloat()/barHeight.coerceAtLeast(1)).coerceIn(0f,1f)
        resolveAuto("header",ratio,screenRatio,top)
        return lightSurface("header",ratio,top/2,screenRatio)
    }

    companion object {
        fun parse(bytes: ByteArray): Skin {
            require(bytes.size in 1..12*MIB)
            val json = Charsets.UTF_8.newDecoder().decode(ByteBuffer.wrap(bytes)).toString().removePrefix("\uFEFF")
            val root = JsonReader(StringReader(json)).use { reader ->
                reader.fields().also { require(reader.peek() == JsonToken.END_DOCUMENT) }
            }
            root.checkKeys("version name base fontFamily typography lyricsButtonStyle colors borders images backgroundOpacity playerOpacity headerOpacity".keys())
            require(root["version"] == 1.0 && root["base"] in setOf("dark","light"))
            return Skin(root["base"] == "dark").apply {
                name = root.getValue("name").safeString(48)
                require(name.isNotBlank() && name != DARK && name != LIGHT)
                font = root.font()
                val lyricsStyle = root["lyricsButtonStyle"] ?: "default"
                require(lyricsStyle == "default" || lyricsStyle == "primary")
                primaryLyrics = lyricsStyle == "primary"
                val type = root.obj("typography","nowTitle nowAlbum playerTitle".keys())
                val title = type.obj("nowTitle","fontFamily maxSize weight letterSpacing".keys())
                titleSize = title.integer("maxSize",32,18..64)
                titleWeight = title.integer("weight",700,1..999)
                titleFont = title.font()
                titleSpacing = title.number("letterSpacing",0f,32)
                albumSpacing = type.obj("nowAlbum",setOf("letterSpacing")).number("letterSpacing",0f,32)
                barSpacing = type.obj("playerTitle",setOf("letterSpacing")).number("letterSpacing",0f,32)
                opacity["background"] = root.number("backgroundOpacity",.22f,1)
                opacity["player"] = root.number("playerOpacity",.18f,1)
                opacity["header"] = root.number("headerOpacity",opacity.getValue("player"),1)
                root.obj("colors",globals + regional).forEach { (k,v) ->
                    if (k in automatic && v == "auto") auto.add(k) else colors[k] = rgb(v)
                }
                require(this["background"] != this["text"] && this["primary"] != this["onPrimary"])
                val border = root.obj("borders",parts)
                border.keys.forEach { k ->
                    val b = border.obj(k,"color width radius".keys())
                    frames[k] = Frame(b["color"]?.let(::rgb) ?: this["rule"], b.number("width",1f,5), b.number("radius",-1f,32))
                }
                root.obj("images",images).forEach { (key,value) ->
                    val s = value as String
                    val mime = s.substringBefore(",").removePrefix("data:").removeSuffix(";base64")
                    require(mime in setOf("image/png","image/jpeg") && s.startsWith("data:$mime;base64,"))
                    val encoded = s.substringAfter(",")
                    require(encoded.length%4 == 0)
                    val data = Base64.getDecoder().decode(encoded)
                    // Only reframe the original wide desktop panels. Custom
                    // backgrounds retain the format's normal centre crop.
                    if (key=="background" && (style==PlayerStyle.WOOD || style==PlayerStyle.GOLD)) {
                        panel=when(MessageDigest.getInstance("SHA-256").digest(data).joinToString("") { "%02x".format(it) }) {
                            "70b0a9eaff8a9a001296f8f9183cd9e877fca0a212a2fb508fbd6d32f0535e5d" -> PlayerStyle.WOOD
                            "96120df3b346ea6c308a46934b7a778f907cfb1cb3764803ad40f7c9556d18f2" -> PlayerStyle.GOLD
                            else -> null
                        }
                    }
                    if ((key=="logo" && data.size == 8687) || (key=="empty" && data.size == 61521)) {
                        val hash = MessageDigest.getInstance("SHA-256").digest(data).joinToString("") { "%02x".format(it) }
                        if (key == "logo" && hash == "85774b2645238bf987b6f6bb1751323b5831e91cb592f224335c2df921a014e5") return@forEach
                        oldRecord = oldRecord || (key=="empty" && hash == "5a3eee50265116d477ecb0ad9da0e63d07b22660e956ed9170c2677437f13c11")
                    }
                    val limit = when(key) { "background" -> 1920; "header","player" -> 1440; "cover","empty" -> 960; else -> 256 }
                    art[key] = decodeArt(data,limit,mime)
                }
                resolveAuto("player",2.5f)
                resolveAuto("header",4f)
            }
        }
    }
}
