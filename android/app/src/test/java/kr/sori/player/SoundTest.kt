package kr.sori.player

import org.junit.Assert.*
import org.junit.Test

class SoundTest {
    @Test fun trackGainIsBoundedAndLocalToOneSong() {
        val low=TrackGain.parse("-6.02 dB","0.93")
        assertEquals(.5f,low.scale(100,false,true,0,false),.002f)
        assertEquals(.72f,low.scale(72,false,false,0,false),.0001f)
        val high=TrackGain.parse("+12.0 dB","0.8")
        assertEquals(.625f,high.scale(50,false,true,0,false),.001f)
        assertEquals(1f,high.scale(100,false,true,0,false),0f)
        assertEquals(.5f,TrackGain.parse("+6",null).scale(50,false,true,0,false),0f)
        assertEquals(.5f,TrackGain().scale(50,false,true,0,false),0f)
    }
    @Test fun damagedTagsNeverSetSystemOrPlaybackVolume() {
        for (tag in listOf(null,"","Infinity","NaN","1e9","234 dB","-99dB","+","bad dB")) {
            assertEquals(.64f,TrackGain.parse(tag,"9").scale(64,false,true,0,false),0f)
        }
        assertEquals(0f,TrackGain.parse("+3","0.3").scale(99,true,true,0,false),0f)
    }
    @Test fun gainAndEqAndManualDuckingAreIndependent() {
        val track=TrackGain(-6.0,1.0)
        for (norm in listOf(true,false)) for (eq in listOf(0,300)) {
            val v=track.scale(60,false,norm,eq,false)
            val attenuation=(if (norm) 6 else 0)+eq/100
            assertEquals(.6*Math.pow(10.0,-attenuation/20.0),v.toDouble(),.00001)
            assertEquals(v*.25f,track.scale(60,false,norm,eq,true),.0001f)
            assertEquals(v/2,track.scale(30,false,norm,eq,false),.0001f)
        }
    }
    @Test fun presetsRespectHardwareLimits() {
        for (p in Preset.entries) for (hz in listOf(25.0,60.0,400.0,1300.0,3600.0,19000.0))
            assertTrue(p.level(hz,-80,90) in -80..90)
        assertEquals(300,Preset.BASS.level(60.0,-1500,1500))
        assertEquals(-225,Preset.SOFT.level(14000.0,-1500,1500))
        assertEquals(0,Preset.OFF.level(1000.0,-1500,1500))
    }
    @Test fun threeNotificationChoices() {
        val focus=FocusPolicy()
        assertEquals(FocusAction.LOWER,focus.loss(AlertMode.DUCK,true,false,true))
        assertTrue(focus.ducked)
        assertEquals(FocusAction.RESTORE,focus.gain())
        assertFalse(focus.ducked)
        assertEquals(FocusAction.SUSPEND,focus.loss(AlertMode.RESUME,true,false,true))
        assertEquals(FocusAction.PLAY,focus.gain())
        assertEquals(FocusAction.PAUSE,focus.loss(AlertMode.HOLD,true,false,true))
        assertEquals(FocusAction.WAIT,focus.gain())
    }
    @Test fun callsAndOverlappingAlertsResumeOnceOnly() {
        val f=FocusPolicy()
        for (mode in listOf(AlertMode.RESUME,AlertMode.DUCK)) {
            assertEquals(FocusAction.SUSPEND,f.loss(mode,false,false,true))
            assertEquals(FocusAction.WAIT,f.loss(mode,true,false,false))
            assertEquals(FocusAction.PLAY,f.gain())
            assertEquals(FocusAction.WAIT,f.gain())
        }
    }
    @Test fun userPauseAndPermanentLossCancelResume() {
        val f=FocusPolicy()
        for (mode in AlertMode.entries) {
            f.loss(mode,false,false,true)
            f.cancel()
            assertEquals(FocusAction.WAIT,f.gain())
            f.loss(mode,false,false,true)
            assertEquals(FocusAction.PAUSE,f.loss(mode,false,true,false))
            assertEquals(FocusAction.WAIT,f.gain())
            assertEquals(FocusAction.PAUSE,f.loss(mode,false,false,false))
            assertEquals(FocusAction.WAIT,f.gain())
        }
    }
    @Test fun baseThemeUsesPreviousPreference() {
        assertEquals(DARK,BaseMode.stored(null,DARK).theme(false))
        assertEquals(LIGHT,BaseMode.stored(null,LIGHT).theme(true))
        assertEquals(DARK,BaseMode.stored(null,"custom").theme(false))
        for (night in listOf(true,false)) {
            assertEquals(if (night) DARK else LIGHT,BaseMode.stored("SYSTEM","custom").theme(night))
            assertEquals(LIGHT,BaseMode.stored("FORCE_LIGHT","custom").theme(night))
        }
    }
}
