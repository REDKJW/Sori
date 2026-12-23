package kr.sori.player

import kotlin.math.*

data class TrackGain(val db:Double=0.0,val peak:Double?=null) {
    companion object {
        private val number=Regex("""[+-]?(?:\d+(?:\.\d*)?|\.\d+)""")
        fun parse(tag:String?,peak:String?):TrackGain {
            val text=tag?.trim()?.lowercase()?.removeSuffix("db")?.trim() ?: return TrackGain()
            val db=text.takeIf { number.matches(it) }?.toDoubleOrNull()?.takeIf { it in -40.0..20.0 } ?: return TrackGain()
            val p=peak?.trim()?.takeIf { number.matches(it) }?.toDoubleOrNull()?.takeIf { it>0.0 && it<=16.0 }
            return TrackGain(db,p)
        }
    }
    // MediaPlayer.setVolume accepts only 0..1. Do not boost without a known peak.
    fun scale(volume:Int,muted:Boolean,normalize:Boolean,eqBoost:Int,ducked:Boolean):Float {
        if (muted) return 0f
        val correction=if (!normalize || db==0.0) 1.0 else
            min(10.0.pow(db.coerceAtMost(6.0)/20),peak?.let { 1/it } ?: 1.0)
        val headroom=10.0.pow(-eqBoost.coerceAtLeast(0)/2000.0)
        return ((volume.coerceIn(0,100)/100.0*correction).coerceAtMost(1.0)*headroom*
            (if (ducked) .25 else 1.0)).toFloat()
    }
}

enum class Preset(val title:String,private vararg val levels:Int) {
    OFF("꺼짐",0,0,0,0,0),
    BASS("저음 강조",300,150,0,0,0),
    VOCAL("보컬 강조",-100,0,150,200,0),
    SPEECH("음성 선명하게",-250,-100,100,225,-50),
    TREBLE("고음 강조",0,0,0,125,250),
    SOFT("부드럽게",50,25,0,-125,-225);

    // Interpolate on a logarithmic scale at the device's band centres.
    fun level(hz:Double,minMb:Int,maxMb:Int):Int {
        val anchors=listOf(60,230,910,3600,14000)
        val upper=anchors.indexOfFirst { it>=hz }
        val value=when {
            upper<0 -> levels.last()
            upper==0 -> levels.first()
            else -> {
                val a=anchors[upper-1].toDouble()
                val f=ln(hz/a)/ln(anchors[upper]/a)
                (levels[upper-1]*(1-f)+levels[upper]*f).roundToInt()
            }
        }
        return value.coerceIn(minMb,maxMb)
    }
}
enum class AlertMode(val title:String) {
    DUCK("음량을 낮추고 계속 재생"), RESUME("일시정지 후 자동 재개"), HOLD("일시정지 유지")
}

enum class FocusAction { WAIT, LOWER, RESTORE, SUSPEND, PAUSE, PLAY }
class FocusPolicy {
    var waiting=false
        private set
    var ducked=false
        private set
    fun cancel() { waiting=false;ducked=false }
    fun loss(mode:AlertMode,canDuck:Boolean,permanent:Boolean,playing:Boolean):FocusAction {
        if (permanent || mode==AlertMode.HOLD) { cancel();return FocusAction.PAUSE }
        if (waiting) return FocusAction.WAIT
        if (canDuck && mode==AlertMode.DUCK) {
            ducked=true
            return FocusAction.LOWER
        }
        ducked=false
        waiting=playing
        return if (waiting) FocusAction.SUSPEND else FocusAction.PAUSE
    }
    fun gain():FocusAction {
        val action=when { waiting -> FocusAction.PLAY;ducked -> FocusAction.RESTORE;else -> FocusAction.WAIT }
        cancel()
        return action
    }
}

// The player may not report an actual route until start(). Keep a resumed
// session silent while waiting for the previously interrupted output.
enum class RouteDecision { ALLOW, WAIT, PAUSE }
class ResumeRoute {
    private var expected:Int?=null
    val checking get()=expected!=null
    fun expect(id:Int?) { expected=id }
    fun check(actual:Int?,expired:Boolean):RouteDecision=when {
        expected==null || expected==actual -> RouteDecision.ALLOW
        actual!=null || expired -> RouteDecision.PAUSE
        else -> RouteDecision.WAIT
    }
}

enum class BaseMode(val title:String) {
    SYSTEM("시스템 설정 따르기"), FORCE_DARK("다크"), FORCE_LIGHT("라이트");
    fun theme(night:Boolean)=if (this==FORCE_DARK || this==SYSTEM && night) DARK else LIGHT
    companion object {
        fun stored(value:String?,legacy:String)=entries.find { it.name==value }
            ?: if (legacy==LIGHT) FORCE_LIGHT else FORCE_DARK
    }
}
