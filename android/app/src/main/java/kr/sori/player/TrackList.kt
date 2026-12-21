package kr.sori.player

import android.content.Context
import android.graphics.*
import android.view.*
import android.widget.ListView
import kotlin.math.abs
import kotlin.math.roundToInt

// Gesture ownership stays with the list, even when the original row has
// scrolled off screen and its View is rebound to another song.
class TrackList(context: Context) : ListView(context) {
    lateinit var showSelection: () -> Unit
    private val a=context as MainActivity
    private val slop=ViewConfiguration.get(context).scaledTouchSlop
    private val paint=Paint(Paint.ANTI_ALIAS_FLAG or Paint.FILTER_BITMAP_FLAG)
    private var pressed=INVALID_POSITION
    private var down=0f
    private var finger=0f
    private var offset=0f
    private var picked: String?=null
    private var startedSelection=false
    private var image: Bitmap?=null
    private var gap=0
    private var boundary=0f
    private var before=emptyList<Entry>()
    private val edge=context.dp(56)
    private val speed=context.dp(13)

    fun hold(row: View,item: Entry): Boolean {
        if (pressed<0 || row!==getChildAt(pressed-firstVisiblePosition) ||
            a.visible.getOrNull(pressed)?.id!=item.id || !a.canInsert()) return false
        if (picked==item.id) return true
        if (a.state.selection.isNotEmpty()) return false
        startedSelection=true
        a.state.selection.add(item.id)
        arm(item.id)
        return true
    }

    private fun arm(id: String) {
        picked=id
        before=a.visible
        offset=down-getChildAt(pressed-firstVisiblePosition).top
        requestDisallowInterceptTouchEvent(true)
    }
    private fun cancelChild(event: MotionEvent) {
        val stop=MotionEvent.obtain(event)
        stop.action=MotionEvent.ACTION_CANCEL
        try { super.dispatchTouchEvent(stop) } finally { stop.recycle() }
    }

    override fun dispatchTouchEvent(event: MotionEvent): Boolean {
        val action=event.actionMasked
        if (action==MotionEvent.ACTION_DOWN) {
            reset()
            down=event.y
            pressed=pointToPosition(event.x.toInt(),down.toInt())
            val id=a.state.selection.singleOrNull()
            if (id!=null && a.canInsert() && a.visible.getOrNull(pressed)?.id==id &&
                event.x < width-paddingRight-a.dp(96)) arm(id)
        }
        val id=picked
        if (id!=null && action!=MotionEvent.ACTION_DOWN) {
            val cancelled=action==MotionEvent.ACTION_CANCEL || event.pointerCount!=1 ||
                a.visible!==before || a.state.selection.singleOrNull()!=id
            finger=event.y
            if (!cancelled && action==MotionEvent.ACTION_MOVE && image==null && abs(finger-down)>slop) {
                val row=getChildAt(pressed-firstVisiblePosition) ?: return finish(false)
                cancelChild(event)
                row.isPressed=false
                image=Bitmap.createBitmap(row.width,row.height,Bitmap.Config.ARGB_8888).also {
                    row.draw(Canvas(it))
                }
                postOnAnimation(pan)
            }
            if (cancelled || action==MotionEvent.ACTION_UP) {
                if (image==null && !startedSelection && !cancelled) {
                    reset()
                    return super.dispatchTouchEvent(event)
                }
                if (image==null) cancelChild(event)
                if (!cancelled) locateGap()
                return finish(!cancelled && image!=null)
            }
            if (image!=null) {
                locateGap()
                return true
            }
        }
        if (action==MotionEvent.ACTION_CANCEL || action==MotionEvent.ACTION_UP) pressed=INVALID_POSITION
        return super.dispatchTouchEvent(event)
    }
    private fun locateGap() {
        if (childCount==0) return
        var i=0
        while (i<childCount) {
            val child=getChildAt(i)
            if (finger<(child.top+child.bottom)/2f) break
            i++
        }
        gap=firstVisiblePosition+i
        boundary=(if (i<childCount) getChildAt(i).top else getChildAt(i-1).bottom).toFloat()
        invalidate()
    }
    private val pan=object : Runnable {
        override fun run() {
            if (image==null || !isAttachedToWindow) return
            val zone=minOf(edge,height/3).coerceAtLeast(1)
            val distance=when {
                finger<zone -> finger-zone
                finger>height-zone -> finger-height+zone
                else -> 0f
            }
            if (distance!=0f && canScrollList(if (distance<0) -1 else 1)) {
                val amount=(speed*(distance/zone).coerceIn(-1f,1f)).roundToInt()
                if (amount!=0) { scrollListBy(amount); locateGap() }
            }
            postOnAnimation(this)
        }
    }
    private fun finish(commit: Boolean): Boolean {
        val id=picked
        val showToolbar=startedSelection
        val rows=before
        reset()
        if (a.list===this) {
            if (commit && id!=null && a.visible===rows) a.insertRow(id,gap)
            if (showToolbar) showSelection()
        }
        return true
    }
    private fun reset() {
        removeCallbacks(pan)
        if (picked!=null) requestDisallowInterceptTouchEvent(false)
        picked=null
        image=null
        startedSelection=false
        pressed=INVALID_POSITION
        before=emptyList()
        invalidate()
    }
    override fun onDetachedFromWindow() {
        reset()
        super.onDetachedFromWindow()
    }
    override fun drawChild(canvas: Canvas,child: View,time: Long): Boolean {
        if (image!=null && child===getChildAt(pressed-firstVisiblePosition)) return false
        return super.drawChild(canvas,child,time)
    }
    override fun dispatchDraw(canvas: Canvas) {
        super.dispatchDraw(canvas)
        val lifted=image ?: return
        val save=canvas.save()
        try {
            canvas.clipRect(0,0,width,height)
            val x=(width-lifted.width)/2f
            val y=(finger-offset).coerceIn(0f,(height-lifted.height).coerceAtLeast(0).toFloat())
            val top=boundary.coerceIn(0f,height.toFloat())
            paint.style=Paint.Style.FILL
            paint.color=a.skin["accent"]
            val thickness=a.dp(2).toFloat()
            canvas.drawRect(x,top-thickness/2,width-x,top+thickness/2,paint)
            val card=canvas.save()
            canvas.scale(.92f,.92f,width/2f,y+lifted.height/2)
            val radius=a.dp(a.skin.style.corner).toFloat()
            paint.color=a.skin["selected"].alpha(1f)
            canvas.drawRoundRect(x,y,x+lifted.width,y+lifted.height,radius,radius,paint)
            paint.color=Color.WHITE
            canvas.drawBitmap(lifted,x,y,paint)
            paint.color=a.skin["accent"]
            paint.style=Paint.Style.STROKE
            paint.strokeWidth=a.dp(1).toFloat()
            canvas.drawRoundRect(x,y,x+lifted.width,y+lifted.height,radius,radius,paint)
            canvas.restoreToCount(card)
            paint.style=Paint.Style.FILL
            canvas.drawCircle(x,top,thickness*2,paint)
            canvas.drawCircle(width-x,top,thickness*2,paint)
        } finally { canvas.restoreToCount(save) }
    }
}
