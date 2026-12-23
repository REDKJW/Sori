package kr.sori.player

import android.graphics.Color
import android.graphics.drawable.ColorDrawable
import android.graphics.drawable.InsetDrawable
import android.util.TypedValue
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.widget.PopupWindow
import android.widget.TextView

private fun MainActivity.rateLabel(rate: PlaybackRate, color: Int, size: Int): TextView =
    label(rate.label,size,color,700,true).apply {
        contentDescription="재생 속도 "+rate.label.replace("×","배")
        pad(3,0)
        setAutoSizeTextTypeUniformWithConfiguration(dp(11),maxOf(dp(12),textSize.toInt()),1,TypedValue.COMPLEX_UNIT_PX)
    }

fun MainActivity.rateButton(): View {
    val current=player.rate
    val chosen=current!=PlaybackRate.NORMAL
    val accent=skin.bar("player","accent")
    return rateLabel(current,if (chosen) accent else skin.bar("player","sub"),14).apply {
        surface(skin,"icon",if (chosen) accent.alpha(.15f) else 0,skin.style.corner,ripple=true)
        background=InsetDrawable(background,dp(2),dp(7),dp(2),dp(7))
        tooltipText="재생 속도"
        click { openRates() }
    }
}

fun rateGrid(widthDp: Int, largeText: Boolean): List<List<PlaybackRate>> {
    val all=PlaybackRate.entries
    return if (widthDp>=if(largeText) 624 else 496) listOf(all) else all.chunked(4)
}

// Keep the popup outside the list and album layout. Opening it must not
// resize the artwork or forward the dismissing tap to a transport control.
private fun MainActivity.openRates() {
    if (ratePopup!=null || bottom.width==0) return
    val density=resources.displayMetrics.density
    val large=resources.configuration.fontScale>1.25f
    val widthDp=minOf((bottom.width/density).toInt()-24,if (large) 664 else 544)
    val grid=rateGrid(widthDp,large)
    val width=dp(minOf(widthDp,if (grid.size==1) widthDp else 344))
    val height=dp(16+grid.size*52)
    val body=column()
    body.pad(8)
    body.surface(skin,"dialog",skin["hover"],skin.style.corner)
    val menu=PopupWindow(body,width,height,true).apply {
        isOutsideTouchable=true
        setBackgroundDrawable(ColorDrawable(Color.TRANSPARENT))
        elevation=dp(10).toFloat()
        inputMethodMode=PopupWindow.INPUT_METHOD_NOT_NEEDED
    }
    val options=mutableListOf<TextView>()
    val current=player.rate
    fun commit(rate: PlaybackRate) {
        menu.dismiss()
        player.chooseRate(rate)
    }
    for (line in grid) {
        val strip=row()
        for (rate in line) {
            val on=rate==current
            val item=rateLabel(rate,skin[if(on) "onPrimary" else "text"],16)
            item.isSelected=on
            item.surface(skin,"icon",if (on) skin["primary"] else 0,skin.style.corner,ripple=true)
            item.background=InsetDrawable(item.background,dp(2),dp(3),dp(2),dp(3))
            item.click { commit(rate) }
            strip.put(item,0,52,1f)
            options.add(item)
        }
        body.put(strip)
    }
    val keys=View.OnKeyListener { view,code,event ->
        val index=options.indexOf(view).takeIf { it>=0 } ?: current.ordinal
        val target=when(code) {
            KeyEvent.KEYCODE_DPAD_LEFT -> index-1
            KeyEvent.KEYCODE_DPAD_RIGHT -> index+1
            KeyEvent.KEYCODE_DPAD_UP -> index-if (grid.size==2) 4 else 1
            KeyEvent.KEYCODE_DPAD_DOWN -> index+if (grid.size==2) 4 else 1
            KeyEvent.KEYCODE_TAB -> if (event.isShiftPressed) index-1 else index+1
            KeyEvent.KEYCODE_MOVE_HOME -> 0
            KeyEvent.KEYCODE_MOVE_END -> options.lastIndex
            KeyEvent.KEYCODE_ENTER,KeyEvent.KEYCODE_NUMPAD_ENTER,KeyEvent.KEYCODE_DPAD_CENTER,KeyEvent.KEYCODE_SPACE -> {
                if (event.action==KeyEvent.ACTION_UP && !event.isCanceled) commit(PlaybackRate.entries[index])
                return@OnKeyListener true
            }
            KeyEvent.KEYCODE_ESCAPE -> {
                if (event.action==KeyEvent.ACTION_UP) menu.dismiss()
                return@OnKeyListener true
            }
            else -> return@OnKeyListener false
        }
        if (event.action==KeyEvent.ACTION_DOWN) options[target.mod(options.size)].requestFocus()
        true
    }
    body.isFocusableInTouchMode=true
    body.setOnKeyListener(keys)
    options.forEach { it.setOnKeyListener(keys) }
    menu.setOnDismissListener { ratePopup=null }
    ratePopup=menu
    val top=bottom.top-height-dp(8)
    val inset=(bottom.width-width)/2
    val x=if (bottom.layoutDirection==View.LAYOUT_DIRECTION_RTL) -inset else inset
    if (top>=topInset) menu.showAsDropDown(bottom,x,top-bottom.bottom,Gravity.START)
    else menu.showAtLocation(screen,Gravity.CENTER,0,0)
    if (body.isInTouchMode) body.requestFocus() else options[current.ordinal].requestFocus()
}
