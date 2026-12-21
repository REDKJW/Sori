package kr.sori.player

import android.content.Context
import android.graphics.*
import android.graphics.drawable.Drawable
import android.view.View
import kotlin.math.*

/** Android defaults for controls not specified by the theme. */
enum class PlayerStyle(val stroke: Float, val corner: Int, val disc: Int, val tracking: Float) {
    CLASSIC(1.6f,9,32,0f), WOOD(1.3f,4,4,.025f), GOLD(1.3f,4,32,.04f),
    MONO(1.15f,3,32,.075f);

    companion object {
        fun forName(name: String) = when(name) {
            "테마 - 컨템포러리" -> WOOD
            "테마 - 하이엔드" -> GOLD
            "테마 - 모던 블랙" -> MONO
            else -> CLASSIC
        }
    }
}

class Glyph @JvmOverloads constructor(context: Context, kind: String="", ink: Int=Color.BLACK, active: Boolean=false,
                                       private val extent: Float=24f, style: PlayerStyle=PlayerStyle.CLASSIC) : View(context) {
    private val mark = Mark(style,kind,ink,active)
    override fun onDraw(c: Canvas) {
        mark.draw(c,width.toFloat(),height.toFloat(),extent*resources.displayMetrics.density)
    }
}

// Marks are optical-size vectors in a 24-unit square. Their view stays at
// touch-target size regardless of the visible stroke or inset.
class Mark(private val style: PlayerStyle, private val kind: String, private val ink: Int, private val active: Boolean) {
    private val p=Paint(Paint.ANTI_ALIAS_FLAG)
    private val path=Path()
    private val straight=style==PlayerStyle.MONO
    private val solid=style==PlayerStyle.CLASSIC
    private val indicator=Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color=ink
        textSize=8.5f
        textAlign=Paint.Align.CENTER
        typeface=Typeface.DEFAULT_BOLD
    }
    private fun Canvas.stroke(vararg xy: Float) {
        path.rewind()
        path.moveTo(xy[0],xy[1])
        for (i in 2 until xy.size step 2) path.lineTo(xy[i],xy[i+1])
        drawPath(path,p)
    }
    private fun Canvas.triangle(x: Float,y: Float,w: Float,h: Float,fill: Boolean) {
        path.rewind()
        path.moveTo(x,y)
        path.lineTo(x+w,y+h/2)
        path.lineTo(x,y+h)
        path.close()
        p.style=if (fill) Paint.Style.FILL else Paint.Style.STROKE
        drawPath(path,p)
        p.style=Paint.Style.STROKE
    }
    private fun Canvas.favorite() {
        path.rewind()
        for (i in 0 until 10) {
            val angle=i*Math.PI/5-Math.PI/2
            val r=if (i%2==0) 10.35f else 4.9f
            val x=12+cos(angle).toFloat()*r
            val y=12.6f+sin(angle).toFloat()*r
            if (i==0) path.moveTo(x,y) else path.lineTo(x,y)
        }
        path.close()
        if (active) p.style=Paint.Style.FILL_AND_STROKE
        drawPath(path,p)
    }
    fun draw(canvas: Canvas,w: Float,h: Float,extent: Float)=with(canvas) {
        val save=save()
        try {
            clipRect(0f,0f,w,h)
            val size=min(extent,min(w,h))
            translate((w-size)/2,(h-size)/2)
            scale(size/24,size/24)
            p.color=ink
            p.style=Paint.Style.STROKE
            p.strokeWidth=style.stroke
            p.strokeCap=if (straight) Paint.Cap.BUTT else Paint.Cap.ROUND
            p.strokeJoin=if (straight) Paint.Join.MITER else Paint.Join.ROUND
            when(kind) {
                "add" -> { drawLine(4f,12f,20f,12f,p); drawLine(12f,4f,12f,20f,p) }
                "search" -> { drawCircle(10.5f,10.5f,6.8f,p); drawLine(15.6f,15.6f,21f,21f,p) }
                "back" -> { stroke(11f,4.8f,3.8f,12f,11f,19.2f);drawLine(4f,12f,21f,12f,p) }
                "close" -> { drawLine(5f,5f,19f,19f,p); drawLine(5f,19f,19f,5f,p) }
                "more" -> {
                    p.style=Paint.Style.FILL
                    for (i in 0..2) {
                        val x=5f+i*7
                        drawCircle(x,12f,1.65f,p)
                    }
                }
                "sort" -> {
                    for(i in 0..2) drawLine(3f,6f+6*i,21f-5*i,6f+6*i,p)
                }
                "settings" -> {
                    drawCircle(12f,12f,3.35f,p)
                    path.rewind()
                    for(i in 0..5) {
                        for (j in 0..5) {
                            val angle=Math.toRadians(i*60.0+when(j){0->-10;1->10;2->16;3->20;4->40;else->44})
                            val radius=when(j){0,1->10.1f;2,5->8.05f;else->7.8f}
                            val x=12+sin(angle).toFloat()*radius
                            val y=12-cos(angle).toFloat()*radius
                            if(i==0&&j==0)path.moveTo(x,y) else path.lineTo(x,y)
                        }
                    }
                    path.close();drawPath(path,p)
                }
                "favorite" -> favorite()
                "play","pause" -> {
                    if (kind=="play") {
                        triangle(6.2f,3.1f,14.9f,17.8f,true)
                    } else {
                        p.style=Paint.Style.FILL
                        val t=if(straight) 3.5f else 4.1f
                        for (i in 0..1) {
                            val x=7.6f+8.8f*i
                            drawRect(x-t/2,4f,x+t/2,20f,p)
                        }
                    }
                }
                "previous","next" -> {
                    if (kind=="previous") scale(-1f,1f,12f,12f)
                    triangle(4.6f,4.9f,11.3f,14.2f,solid)
                    p.strokeWidth=if (solid) 2.25f else style.stroke
                    drawLine(19.4f,5f,19.4f,19f,p)
                }
                "stop" -> {
                    if (solid) p.style=Paint.Style.FILL
                    val r=if (straight) 0f else 2.2f
                    drawRoundRect(5.3f,5.3f,18.7f,18.7f,r,r,p)
                }
                "repeat" -> {
                    repeat(2) {
                        path.rewind()
                        path.moveTo(3f,11f);path.lineTo(3f,10f)
                        path.quadTo(3f,5.8f,7.4f,5.8f);path.lineTo(19.8f,5.8f)
                        drawPath(path,p)
                        stroke(16.8f,2.8f,20f,5.8f,16.8f,8.8f)
                        rotate(180f,12f,12f)
                    }
                    if (active) drawText("1",12f,15f,indicator)
                }
                "shuffle" -> {
                    path.rewind()
                    path.moveTo(2.8f,6f)
                    path.cubicTo(11.6f,6f,11.9f,18f,19.9f,18f)
                    path.moveTo(2.8f,18f);path.quadTo(6.6f,18f,9.3f,14.2f)
                    path.moveTo(13.9f,9.8f);path.quadTo(17f,6f,20f,6f)
                    drawPath(path,p)
                    stroke(17.6f,2.9f,20.8f,6f,17.6f,9.1f)
                    stroke(17.6f,14.9f,20.8f,18f,17.6f,21.1f)
                }
                "mute" -> {
                    stroke(2.6f,9f,6.6f,9f,11.3f,5f,11.3f,19f,6.6f,15f,2.6f,15f,2.6f,9f)
                    if (active) { drawLine(16f,9.5f,21f,14.5f,p); drawLine(16f,14.5f,21f,9.5f,p) }
                    else {
                        drawArc(5f,4f,21f,20f,-50f,100f,false,p)
                        drawArc(9f,8f,17f,16f,-46f,92f,false,p)
                    }
                }
                "chevron" -> stroke(9f,5.5f,15.5f,12f,9f,18.5f)
                "lyrics" -> {
                    stroke(3f,5f,21f,5f)
                    stroke(3f,10f,15f,10f)
                    stroke(3f,15f,21f,15f)
                    stroke(3f,20f,12f,20f)
                }
                "down" -> stroke(5.5f,9f,12f,15.5f,18.5f,9f)
                "check" -> stroke(4f,12f,10f,18f,20f,6f)
                "grip" -> {
                    p.style=Paint.Style.FILL
                    for (x in listOf(9f,15f)) for (y in listOf(6f,12f,18f)) drawCircle(x,y,1.55f,p)
                }
                "equalizer" -> {
                    for (i in 0..3) {
                        val half=when(i){0->4f;1->9f;2->6f;else->3f}
                        drawLine(5f+i*4.5f,12f-half,5f+i*4.5f,12f+half,p)
                    }
                }
            }
        } finally { restoreToCount(save) }
    }
}

class TransportTrack(private val skin: Skin, private val d: Float, private val knob: Boolean) : Drawable() {
    private val p=Paint(Paint.ANTI_ALIAS_FLAG)
    private val style=skin.style
    private val frame=skin.frame("slider")
    private val ink=skin.bar("player","accent")
    private val trackThickness=when(style) {
        PlayerStyle.MONO -> 1.5f
        PlayerStyle.WOOD,PlayerStyle.GOLD -> 3f
        else -> 2.5f
    }
    override fun getIntrinsicWidth()=if(knob) (18*d).roundToInt() else -1
    override fun getIntrinsicHeight()=((if(knob) 18f else 8f)*d).roundToInt()
    override fun onLevelChange(level: Int): Boolean { invalidateSelf();return true }
    override fun draw(canvas: Canvas)=with(canvas) {
        val save=save()
        try {
            clipRect(bounds)
            translate(bounds.left.toFloat(),bounds.exactCenterY())
            scale(d,d)
            val w=bounds.width()/d
            p.color=ink
            p.style=Paint.Style.FILL
            if (knob) {
                translate(w/2,0f)
                when (style) {
                    PlayerStyle.GOLD -> { rotate(45f);drawRect(-3.6f,-3.6f,3.6f,3.6f,p) }
                    PlayerStyle.WOOD -> drawRect(-2.2f,-6f,2.2f,6f,p)
                    PlayerStyle.MONO -> drawRect(-1.35f,-6f,1.35f,6f,p)
                    else -> {
                        drawCircle(0f,0f,5.2f,p)
                        p.color=skin["player"]
                        drawCircle(0f,0f,2f,p)
                    }
                }
            } else {
                val half=trackThickness/2
                val r=if(frame.radius>=0) min(frame.radius,half) else half
                p.color=skin.bar("player","faint").alpha(.42f)
                drawRoundRect(0f,-half,w,half,r,r,p)
                p.color=ink
                drawRoundRect(0f,-half,w*level/10000f,half,r,r,p)
                if (frame.width>0) {
                    p.color=frame.color
                    p.style=Paint.Style.STROKE
                    p.strokeWidth=frame.width
                    drawRoundRect(0f,-half,w,half,r,r,p)
                }
            }
        } finally { restoreToCount(save) }
    }
    override fun setAlpha(alpha: Int) {}
    override fun setColorFilter(filter: ColorFilter?) {}
    @Deprecated("Deprecated in Java") override fun getOpacity()=PixelFormat.TRANSLUCENT
}
