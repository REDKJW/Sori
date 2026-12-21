package kr.sori.player

import android.content.Context.MODE_PRIVATE
import android.content.Context
import android.graphics.*
import android.graphics.drawable.Drawable
import android.view.*
import android.widget.FrameLayout

// Only the keyboard has a live inset. A transient system bar must never resize
// the list, the artwork or the player, even for a single animation frame.
data class NavigationSpace(val bottom: Int, val strip: Int)

fun navigationSpace(navigation: Int, cutout: Int, keyboard: Int, hidden: Boolean): NavigationSpace {
    val fixed = if (hidden) 0 else navigation
    return NavigationSpace(maxOf(fixed, cutout, keyboard), if (keyboard > 0) 0 else fixed)
}

fun navigationSpace(insets: WindowInsets, hidden: Boolean) = navigationSpace(
    insets.getInsetsIgnoringVisibility(WindowInsets.Type.navigationBars()).bottom,
    insets.getInsetsIgnoringVisibility(WindowInsets.Type.displayCutout()).bottom,
    insets.getInsets(WindowInsets.Type.ime()).bottom,hidden)

class NavigationFinish(skin: Skin) : Drawable() {
    private val base = skin["player"]
    private val accent = skin.bar("player","accent")
    private fun mix(a: Int, b: Int, t: Float): Int {
        fun channel(x: Int, y: Int) = (x + (y - x)*t).toInt()
        return Color.rgb(channel(Color.red(a),Color.red(b)),channel(Color.green(a),Color.green(b)),
            channel(Color.blue(a),Color.blue(b)))
    }
    private val light = Color.luminance(base) > .35
    val tone = mix(mix(base, if (light) Color.WHITE else Color.BLACK, .48f),accent,if(light) .06f else .10f)
    private val edge = mix(tone,accent,.36f)
    private val paint = Paint()
    override fun onBoundsChange(bounds: Rect) {
        if (!bounds.isEmpty) paint.shader = LinearGradient(0f,bounds.top.toFloat(),0f,bounds.bottom.toFloat(),
            mix(tone,base,.38f),tone,Shader.TileMode.CLAMP)
    }
    override fun draw(canvas: Canvas) {
        if (bounds.isEmpty) return
        val save=canvas.save()
        try {
            canvas.clipRect(bounds)
            canvas.drawRect(bounds,paint)
            canvas.clipRect(bounds.left,bounds.top,bounds.right,bounds.top+maxOf(1,bounds.height()/60))
            canvas.drawColor(edge)
        } finally { canvas.restoreToCount(save) }
    }
    override fun setAlpha(alpha: Int) {}
    override fun setColorFilter(filter: ColorFilter?) {}
    @Deprecated("Deprecated in Java") override fun getOpacity() = PixelFormat.OPAQUE
}

class NavigationLayout(context: Context) : FrameLayout(context) {
    private val a=context as MainActivity
    private val finish=View(a).apply { importantForAccessibility=IMPORTANT_FOR_ACCESSIBILITY_NO }
    private var hidden=a.getSharedPreferences("preferences",MODE_PRIVATE).getBoolean("hideNavigation",false)
    init {
        addView(a.screen, LayoutParams(MATCH,MATCH))
        addView(finish,LayoutParams(MATCH,0,Gravity.BOTTOM))
        setOnApplyWindowInsetsListener { _, insets ->
            val bars = insets.getInsetsIgnoringVisibility(WindowInsets.Type.systemBars())
            val cutout = insets.getInsetsIgnoringVisibility(WindowInsets.Type.displayCutout())
            val ime = insets.getInsets(WindowInsets.Type.ime())
            val space = navigationSpace(insets,hidden)
            val left=maxOf(bars.left,cutout.left,ime.left)
            val right=maxOf(bars.right,cutout.right,ime.right)
            val top=maxOf(bars.top,cutout.top)
            val changed = a.screen.paddingBottom != space.bottom || a.topInset != top ||
                a.screen.paddingLeft != left || a.screen.paddingRight != right
            if (finish.layoutParams.height != space.strip)
                finish.layoutParams=finish.layoutParams.apply { height=space.strip }
            if (changed) {
                a.topInset=top
                a.screen.setPadding(left,0,right,space.bottom)
                if (a.ready && a.currentFocus !is android.widget.EditText) post { a.render() }
            }
            WindowInsets.CONSUMED
        }
    }
    fun applyMode(hide: Boolean = hidden) {
        val restore = hidden && !hide
        hidden=hide
        a.window.insetsController?.let { controller ->
            if (hide) {
                controller.systemBarsBehavior=WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
                controller.hide(WindowInsets.Type.navigationBars())
            } else if (restore) {
                @Suppress("DEPRECATION")
                val normal=if (android.os.Build.VERSION.SDK_INT>=31) WindowInsetsController.BEHAVIOR_DEFAULT
                    else WindowInsetsController.BEHAVIOR_SHOW_BARS_BY_SWIPE
                controller.systemBarsBehavior=normal
                controller.show(WindowInsets.Type.navigationBars())
            }
        }
        requestApplyInsets()
    }
    fun style(skin: Skin): Int {
        val drawable=NavigationFinish(skin)
        finish.background=drawable
        return if (hidden) skin["player"] else drawable.tone
    }
}
