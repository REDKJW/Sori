package kr.sori.player

import android.content.Context
import android.content.res.ColorStateList
import android.graphics.*
import android.graphics.drawable.Drawable
import android.graphics.drawable.RippleDrawable
import android.view.*
import android.widget.*
import android.text.TextUtils
import kotlin.math.*

const val MATCH = ViewGroup.LayoutParams.MATCH_PARENT
const val WRAP = ViewGroup.LayoutParams.WRAP_CONTENT
fun Context.dp(n: Int) = (resources.displayMetrics.density*n).roundToInt()
fun View.pad(x: Int, y: Int = x) = setPadding(context.dp(x),context.dp(y),context.dp(x),context.dp(y))
fun Context.column() = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER_HORIZONTAL }
fun Context.row() = LinearLayout(this).apply { gravity = Gravity.CENTER_VERTICAL }
fun LinearLayout.put(view: View,w: Int = MATCH,h: Int = WRAP,weight: Float = 0f, gap: Int = 0, side: Int = 0) {
    fun unit(v: Int) = if (v <= 0) v else context.dp(v)
    addView(view,LinearLayout.LayoutParams(unit(w),unit(h),weight).apply {
        if (orientation == LinearLayout.VERTICAL) {
            topMargin = unit(gap)
            leftMargin = unit(side)
            rightMargin = unit(side)
        } else leftMargin = unit(gap)
    })
}
fun LinearLayout.space(amount: Int) = put(Space(context),amount,amount)
fun View.click(action: () -> Unit) {
    isFocusable = true
    setOnClickListener { action() }
}

// A single drawable handles the cropped image, its rounded edge and themed stroke.
class SurfaceArt(val density: Float, val fill: Int, val image: Bitmap?, val opacity: Float, val frame: Frame, val radius: Float) : Drawable() {
    var panel: PlayerStyle?=null
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
    private val clip = Path()
    private val area = RectF()
    private val dst = RectF()
    override fun draw(c: Canvas) {
        val saved = c.save()
        try {
            c.clipRect(bounds)
            area.set(bounds)
            val stroke = frame.width*density
            val r = min(min(area.width(),area.height())/2,(if (frame.radius<0) radius else frame.radius)*density)
            clip.reset()
            clip.addRoundRect(area,r,r,Path.Direction.CW)
            c.clipPath(clip)
            paint.style = Paint.Style.FILL
            paint.color = fill
            c.drawRect(area,paint)
            image?.let {
                val scale = max(area.width()/it.width,area.height()/it.height)
                val w = it.width*scale/2
                val h = it.height*scale/2
                dst.set(area.centerX()-w,area.centerY()-h,area.centerX()+w,area.centerY()+h)
                paint.alpha = (255*opacity).toInt()
                if (panel!=null && area.height()>area.width()*1.35f && it.width>it.height) {
                    val rail=min(14*density,area.width()*.04f)
                    val left=area.left+rail
                    val right=area.right-rail
                    // Preserve the two material transitions without stretching
                    // the texture or applying the image opacity more than once.
                    val isGold=panel==PlayerStyle.GOLD
                    fun slice(x0: Float,x1: Float,anchor: Float,source: Float) {
                        val save=c.save()
                        c.clipRect(x0,area.top,x1,area.bottom)
                        dst.offsetTo(anchor-source*w*2,dst.top)
                        c.drawBitmap(it,null,dst,paint)
                        c.restoreToCount(save)
                    }
                    slice(area.left,left,left,if (isGold) .119f else .348f)
                    slice(left,right,area.centerX(),if (isGold) .595f else .565f)
                    slice(right,area.right,right,if (isGold) .857f else .790f)
                } else c.drawBitmap(it,null,dst,paint)
            }
            if (stroke > 0) {
                paint.style = Paint.Style.STROKE
                paint.strokeWidth = stroke
                paint.color = frame.color
                area.inset(stroke/2,stroke/2)
                c.drawRoundRect(area,max(0f,r-stroke/2),max(0f,r-stroke/2),paint)
            }
        } finally { c.restoreToCount(saved) }
    }
    override fun setAlpha(alpha: Int) {}
    override fun setColorFilter(filter: ColorFilter?) {}
    @Deprecated("Deprecated in Java") override fun getOpacity() = PixelFormat.TRANSLUCENT
}

fun View.surface(skin: Skin, part: String, fill: Int = 0, radius: Int = 0, image: Bitmap? = null, ripple: Boolean = false) {
    val d = resources.displayMetrics.density
    val frame = skin.frame(part)
    val normal = SurfaceArt(d,fill,image,skin.opacity[part] ?: 1f,frame,radius.toFloat())
    if (part=="background") normal.panel=skin.panel
    background = if (!ripple) normal else RippleDrawable(ColorStateList.valueOf(
        if (part == "tab") skin.bar("header","hover").alpha(.6f) else skin["sub"].alpha(.26f)),normal,
        SurfaceArt(d,Color.WHITE,null,1f,frame.copy(width=0f),radius.toFloat()))
}

class Vinyl @JvmOverloads constructor(context: Context, private val skin: Skin=Skin(true), private val seed: Int = 0) : View(context) {
    private val paint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val dark = 0xff071419.toInt()
    private val grooves = SweepGradient(0f,0f,intArrayOf(dark,0xff32515b.toInt(),dark,0xff142934.toInt(),
        dark,0xff44636b.toInt(),dark,0xff142934.toInt(),dark),null)
    private val center = LinearGradient(-20f,-40f,30f,30f,skin["primary"],skin["accent"],Shader.TileMode.CLAMP)
    override fun onDraw(c: Canvas) {
        val saved = c.save()
        try {
            c.clipRect(0,0,width,height)
            c.translate(width/2f,height/2f)
            val scale = min(width,height)/210f
            c.scale(scale,scale)
            paint.style=Paint.Style.FILL
            paint.alpha=255
            paint.shader=grooves
            c.rotate((seed % 70)-55f)
            c.drawCircle(0f,0f,101f,paint)
            paint.shader=null
            paint.style=Paint.Style.STROKE
            paint.strokeWidth=.6f
            for (i in 43..100 step 2) {
                paint.color=if (i%7==0) 0x557ab8b8 else 0x217ab8b8
                c.drawCircle(0f,0f,i.toFloat(),paint)
            }
            paint.style=Paint.Style.FILL
            paint.alpha=255
            paint.shader=center
            c.drawCircle(0f,0f,39f,paint)
            paint.shader=null
            paint.color=dark
            c.drawCircle(0f,0f,6f,paint)
            paint.style=Paint.Style.STROKE
            paint.color=skin["onPrimary"].alpha(.4f)
            c.drawCircle(0f,0f,33f,paint)
        } finally { c.restoreToCount(saved) }
    }
}

fun MainActivity.label(value: String, size: Int = 15, color: Int = skin["text"], weight: Int = 400,
                       center: Boolean = false, lines: Int = 1, extra: Float = 0f, headline: Boolean = false): TextView {
    val view = if (headline || extra>0) FitText(this,size,extra,headline) else TextView(this)
    return view.apply {
        text = value
        textSize = size.toFloat()
        setTextColor(color)
        typeface = fonts.face(skin,weight,headline)
        gravity = if (center) Gravity.CENTER else Gravity.START or Gravity.CENTER_VERTICAL
        maxLines = lines
        ellipsize = TextUtils.TruncateAt.END
        includeFontPadding = false
    }
}
fun MainActivity.button(text: String, primary: Boolean = false, part: String = if (primary) "primaryButton" else "button",
                        action: () -> Unit): TextView {
    val chip = part == "chip"
    return label(text,15,skin[if (primary) "onPrimary" else if (chip) "accent" else "text"],600,true,3).apply {
        letterSpacing=skin.style.tracking
        pad(18,10)
        minHeight=dp(48)
        surface(skin,part,skin[if (primary) "primary" else if (chip) "selected" else "field"],skin.style.corner,ripple=true)
        click(action)
    }
}
fun MainActivity.icon(kind: String, description: String, color: Int = skin["sub"], active: Boolean = false,
                      size: Int = 24, part: String = kind, action: () -> Unit): View {
    val custom = skin.art[kind]?.takeIf { active || kind !in setOf("mute","favorite") }
    val play = kind == "play" || kind == "pause"
    val v = if (custom == null) Glyph(this,kind,color,active,size.toFloat(),skin.style)
    else if (play) View(this) else ImageView(this).apply {
        setImageBitmap(custom)
        scaleType=ImageView.ScaleType.CENTER_CROP
        pad(11)
    }
    return v.apply {
        contentDescription=description
        minimumWidth=dp(48)
        minimumHeight=dp(48)
        surface(skin,part,if (play && custom==null) skin.bar("player","primary") else 0,
            if(play) skin.style.disc else skin.style.corner,if(play) custom else null,ripple=true)
        click(action)
    }
}
fun MainActivity.art(part: String, bitmap: Bitmap? = null, seed: Int = 0): View {
    val img = bitmap ?: skin.art[part]
    val cover = part=="cover"
    val body = FrameLayout(this)
    body.surface(skin,part,if (cover) skin["field"] else 0,if (cover) 20 else 10,img)
    if (img == null) body.addView(Vinyl(this,skin,seed),FrameLayout.LayoutParams(MATCH,MATCH))
    if ((part=="empty" && skin.oldRecord) || cover && img == null) {
        body.addView(ImageView(this).apply { setImageResource(R.drawable.brand) }, FrameLayout.LayoutParams(1,1,Gravity.CENTER))
        body.addOnLayoutChangeListener { v,_,_,_,_,_,_,_,_ ->
            val mark = body.getChildAt(body.childCount-1)
            val target = (v.width * if (cover) .24f else .29f).toInt()
            if (mark.layoutParams.width!=target) mark.layoutParams=FrameLayout.LayoutParams(target,target,Gravity.CENTER)
        }
    }
    return body
}
