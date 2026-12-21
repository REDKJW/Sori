package kr.sori.player

import android.content.Context
import android.graphics.Paint
import android.graphics.Typeface
import android.graphics.fonts.Font
import android.graphics.fonts.FontFamily
import android.graphics.fonts.FontStyle
import android.util.TypedValue
import android.widget.TextView
import kotlin.math.*

// Glyph fallback is per character. A Latin display face must never send Korean
// back to the phone's default Gothic when the text face is Noto Serif KR.
class ThemeFonts(private val source: (String) -> Font) {
    private val sources = mutableMapOf<String, Font>()
    private val families = android.util.LruCache<Pair<String,Int>,FontFamily>(32)
    private val faces = android.util.LruCache<Triple<String,String,Int>,Typeface>(48)

    private fun family(name: String, weight: Int): FontFamily {
        val w = when (name) {
            "Great Vibes" -> 400
            "Noto Serif KR" -> weight.coerceIn(200,900)
            else -> weight.coerceIn(100,900)
        }
        val key=name to w
        families.get(key)?.let { return it }
        return run {
            val base = sources.getOrPut(name) { source(name.replace(" ","")+".ttf") }
            val font = if (name=="Great Vibes") base else Font.Builder(base.buffer)
                .setFontVariationSettings("'wght' $w").setWeight(w).build()
            FontFamily.Builder(font).build().also { families.put(key,it) }
        }
    }

    private fun resolve(name: String, fallback: String): String = when (name.lowercase()) {
        "바탕","batang","serif","명조","noto serif kr","본명조" -> "Noto Serif KR"
        "맑은 고딕","malgun gothic","noto sans kr","본고딕" -> "Noto Sans KR"
        "century gothic","jost" -> "Jost"
        "edwardian script itc","great vibes" -> "Great Vibes"
        "sans-serif","roboto" -> "sans-serif"
        "" -> fallback
        else -> if (Typeface.create(name,Typeface.NORMAL)==Typeface.DEFAULT) fallback else name
    }
    private fun body(skin: Skin) = resolve(skin.font,if(skin.name==DARK || skin.name==LIGHT) "sans-serif" else "Noto Sans KR")
    private fun title(skin: Skin) = resolve(skin.titleFont,body(skin))

    fun face(skin: Skin, weight: Int, headline: Boolean=false): Typeface {
        val main = body(skin)
        val name = if (headline) title(skin) else main
        val kr = if (main=="Noto Serif KR") main else "Noto Sans KR"
        val key = Triple(name,kr,weight)
        faces.get(key)?.let { return it }
        val result = when(name) {
            "Jost","Great Vibes","Noto Sans KR","Noto Serif KR" -> {
                val builder=Typeface.CustomFallbackBuilder(family(name,weight))
                if (name=="Jost" || name=="Great Vibes") builder.addCustomFallback(family(kr,weight))
                builder.setStyle(FontStyle(weight,FontStyle.FONT_SLANT_UPRIGHT)).build()
            }
            else -> Typeface.create(Typeface.create(name,Typeface.NORMAL),weight,false)
        }
        faces.put(key,result)
        return result
    }
    fun describe(skin: Skin): String {
        fun display(asked: String, used: String) = when {
            asked.isNotBlank() && !used.equals(asked,true) -> "$asked → $used"
            used=="sans-serif" -> "Android 기본 글꼴"
            else -> used
        }
        val common = display(skin.font,body(skin))
        val special = display(skin.titleFont,title(skin))
        return if (skin.titleFont.isBlank() || common==special) common else "본문  $common\n곡명  $special"
    }
}

// Fit using the shaped run, including kerning, fallback and combining marks.
// On narrow phones scale the display lettering as a unit before reducing
// tracking. A wrapped or ellipsized title uses the font's natural spacing.
object TypeFit {
    fun apply(p: Paint, text: String, available: Float, maxPx: Float, minPx: Float, gapPx: Float) {
        val hangul = text.any { it in '가'..'힣' || it in 'ㄱ'..'ㆎ' || it in 'ᄀ'..'ᇿ' || it in 'ꥠ'..'꥿' || it in 'ힰ'..'퟿' }
        val em = if (text.length<2 || '\n' in text) 0f else min(gapPx/maxPx,if(hangul) .15f else 2f)
        val room=available-max(1f, maxPx*.045f)
        fun fits(px: Float, spacing: Float): Boolean {
            p.textSize=px
            p.letterSpacing=spacing
            return p.measureText(text)<=room
        }
        if (fits(maxPx,em)) return
        fun largest(lo: Float,hi: Float,test: (Float)->Boolean): Float {
            var left=lo
            var right=hi
            repeat(10) {
                val mid=(left+right)/2f
                if (test(mid)) left=mid else right=mid
            }
            return left
        }
        val preferred=max(minPx,maxPx*.75f)
        if (preferred<maxPx && fits(preferred,em)) {
            fits(largest(preferred,maxPx) { fits(it,em) },em)
        } else if (em>0 && fits(preferred,0f)) {
            fits(preferred,largest(0f,em) { fits(preferred,it) })
        } else if (minPx<preferred && fits(minPx,0f)) {
            fits(largest(minPx,preferred) { fits(it,0f) },0f)
        } else fits(minPx,0f)
    }
}

class FitText @JvmOverloads constructor(context: Context, startSize: Int=16, extra: Float=0f, headline: Boolean=false) : TextView(context) {
    private fun sp(size: Int)=TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP,size.toFloat(),resources.displayMetrics)
    private val upper=sp(startSize)
    private val lower=if (headline) sp(18) else upper
    private val spacing=extra*resources.displayMetrics.density
    private var previous=-1
    private var last: CharSequence?=null
    private val probe=Paint()
    override fun onMeasure(widthMeasureSpec: Int,heightMeasureSpec: Int) {
        val available=MeasureSpec.getSize(widthMeasureSpec)-compoundPaddingLeft-compoundPaddingRight
        if (available>0 && (previous!=available || last!=text)) {
            previous=available
            last=text
            probe.set(paint)
            TypeFit.apply(probe,text.toString(),available.toFloat(),upper,lower,spacing)
            setTextSize(TypedValue.COMPLEX_UNIT_PX,probe.textSize)
            letterSpacing=probe.letterSpacing
        }
        super.onMeasure(widthMeasureSpec,heightMeasureSpec)
    }
}
