import android.content.ClipData;
import android.content.Intent;
import android.graphics.Insets;
import android.net.Uri;
import android.view.WindowInsets;
import kr.sori.player.*;
import java.io.*;
import java.util.*;
import java.util.concurrent.atomic.AtomicInteger;

final class InteractionCheck {
    static void check(boolean condition,String name) {
        if (!condition) throw new AssertionError(name);
    }
    static void run() {
        speed();
        order();
        duplicate();
        storage();
        for (int sdk:new int[]{30,33,35}) {
            android.os.Build.VERSION.SDK_INT=sdk;
            share();
        }
        navigation();
    }
    static void speed() {
        float[] factors={.5f,.75f,1f,1.25f,1.5f,2f,2.5f,3f};
        String[] labels={"0.5×","0.75×","1×","1.25×","1.5×","2×","2.5×","3×"};
        check(PlaybackRate.values().length==labels.length,"preset count");
        int transitions=0;
        for (var rate:PlaybackRate.values()) {
            int i=rate.ordinal();
            var params=rate.parameters();
            check(rate.getLabel().equals(labels[i]) && params.getSpeed()==factors[i] && params.getPitch()==1f,
                    "speed or pitch at "+labels[i]);
            check(params.getAudioFallbackMode()==android.media.PlaybackParams.AUDIO_FALLBACK_MODE_FAIL,"silent fallback");
            check(rate.loopDelay(75)==(long)(75/factors[i]) && rate.loopDelay(-1)==6 &&
                rate.loopDelay(10000)==200,"loop timing");
            check(rate.getUpdateDelay()*rate.getFactor()<=150,"lyrics timing");
            for(var next:PlaybackRate.values()) {
                var session=new SessionRate();
                check(session.getSelected()==PlaybackRate.NORMAL,"new session");
                var applied=new ArrayList<PlaybackRate>();
                check(session.choose(rate,true,applied::add),"live rate");
                check(session.reported(true)==rate.getFactor(),"reported speed");
                check(session.choose(next,false,r->{throw new AssertionError("auto-started while paused");}),"pause");
                check(session.reported(false)==0 && session.getSelected()==next,"paused speed");
                applied.clear();
                check(session.start(applied::add) && session.reported(true)==next.getFactor(),"resume speed");
                check(applied.equals(next==rate ? List.of() : List.of(next)),"wrong resume call");
                session.newTrack();
                applied.clear();
                check(session.start(applied::add) && session.reported(true)==next.getFactor(),"next track");
                check(applied.equals(next==PlaybackRate.NORMAL ? List.of() : List.of(next)),"new player setup");
                check(session.choose(rate,true,applied::add) && session.reported(true)==rate.getFactor(),"live switch");
                if (next!=rate) {
                    check(!session.choose(next,true,r->false) && session.getSelected()==rate,"rejected live speed");
                    session.choose(next,false,r->true);
                    check(!session.start(r->false) && session.getSelected()==rate,"rejected resume speed");
                }
                transitions++;
            }
        }
        for(int width:new int[]{256,296,336,360,388,495,496,623,624}) for(boolean large:new boolean[]{false,true}) {
            var grid=RatePickerKt.rateGrid(width,large);
            check(grid.size()==(width>=(large?624:496)?1:2),"wrong rate grid");
            var items=new ArrayList<PlaybackRate>();
            for(var line:grid) {
                check((width-16)/line.size()>=48,"button target too small");
                items.addAll(line);
            }
            check(items.equals(Arrays.asList(PlaybackRate.values())),"missing or misordered speeds");
        }
        check(transitions==64,"missing rate transition");
        System.out.println("Speed: 8 PlaybackParams, "+transitions+" transition pairs, pause, new player, rejection, timing and 18 layouts passed");
    }
    static void order() {
        int trials=0;
        for (int n=1;n<=24;n++) {
            List<Entry> entries=new ArrayList<>();
            for (int i=0;i<n;i++) entries.add(new Entry("track"+(i%3),"id"+i,i,false));
            for (int i=0;i<n;i++) for (int gap=0;gap<=n;gap++) {
                var next=MusicKt.insertAtGap(entries,"id"+i,gap);
                var expected=new ArrayList<>(entries);
                var row=expected.remove(i);
                expected.add(gap>i?gap-1:gap,row);
                check(next.equals(expected),"insertion index");
                check((next==entries)==(gap==i || gap==i+1),"stationary drop");
                kr.sori.player.Queue q=new kr.sori.player.Queue();
                q.setRows(entries);
                q.setAt(n/2);
                q.setPos(87654L);
                String active=q.getCurrent().getId();
                q.reorder(next);
                check(q.getCurrent().getId().equals(active) && q.getPos()==87654L,"playback moved");
                for (int j=0;j<n;j++) check(q.getRows().get(j).getRank()==j,"order lost on unshuffle");
                trials++;
            }
        }
        var l=List.of(new Entry("x","1",0,false),new Entry("y","2",1,false),
                    new Entry("x","3",2,false),new Entry("x","4",3,false));
        var part=List.of(l.get(0),l.get(2),l.get(3));
        check(MusicKt.replaceVisible(l,part,MusicKt.insertAtGap(part,"4",0))
            .equals(List.of(l.get(3),l.get(1),l.get(0),l.get(2))),"filtered slots");
        check(MusicKt.insertAtGap(l,"missing",0)==l && MusicKt.insertAtGap(l,"2",-1)==l,"invalid drop");
        System.out.println("Insertion and playback identity: "+trials+" positions plus filtered, invalid and duplicate tracks");
    }
    static Song song(String id,long size,String hash,boolean fav) {
        return new Song(id,"content://music/"+id,"same title","artist","album",10000L,1,1,size,0,fav,"",false,hash,-1);
    }
    static void duplicate() {
        byte[] data=new byte[150000];
        new Random(125).nextBytes(data);
        var out=new ByteArrayOutputStream();
        String digest=AudioImportsKt.fingerprint(new ByteArrayInputStream(data),out,data.length);
        check(Arrays.equals(data,out.toByteArray()) && digest.length()==64,"copy");
        data[data.length-1]^=1;
        String other=AudioImportsKt.fingerprint(new ByteArrayInputStream(data),null,data.length);
        check(!digest.equals(other),"same size with different bytes");
        try {
            AudioImportsKt.fingerprint(new ByteArrayInputStream(data),out,100000);
            throw new AssertionError("copy budget ignored");
        } catch(IllegalArgumentException expected) {}
        var old=song("a",data.length,"",false);
        var count=new AtomicInteger();
        var index=new AudioIndex(List.of(old),s->{count.incrementAndGet();return digest;});
        check(!index.duplicate(40,"other") && count.get()==0,"read unrelated entry");
        check(index.duplicate(data.length,digest) && !index.duplicate(data.length,other),"old library collision");
        var added=song("b",data.length,other,false);
        index.add(added);
        check(index.duplicate(-1,other) && count.get()==1,"duplicate within same request");
        var records=index.merge(Map.of("a",song("a",data.length,"",true)),List.of(added));
        check(records.size()==2 && records.get("a").getFavorite() && records.get("a").getDigest().equals(digest),
            "concurrent favourite edit");
        check(index.merge(Map.of(),List.of()).isEmpty(),"removed song resurrected");
        var again=new AudioIndex(records.values(),s->{throw new AssertionError("unnecessary hash");});
        check(again.duplicate(data.length,other),"repeated share");
        System.out.println("Deduplication: legacy, repeated, mixed, equal-size distinct, bounded copy and merge passed");
    }
    static void storage() {
        var copy=new Song("d","sori-copy:55f3ee71-5bcd-441d-922a-ce5c18bcffed","하루","가수","앨범",17000L,
            1,5,80000L,-1L,true,"content://lyrics/1",false,"file-hash",2);
        var legacy=song("old",300,"",false);
        var songs=List.of(copy,legacy);
        var output=VaultKt.encodeSongs(songs);
        try {
            var input=new org.json.JSONArray(output.toString());
            input.getJSONObject(1).remove("digest");
            input.getJSONObject(1).remove("albumRank");
            check(VaultKt.decodeSongs(input).equals(songs),"song order and legacy migration");
            var entries = new ArrayList<Entry>();
            for (int i=0;i<5000;i++) entries.add(new Entry(copy.getId(),"r"+i,i,false));
            var session=VaultKt.encodeSession(new QueueSnapshot(entries,4000,2500L,2,true),"current");
            var cursor=VaultKt.encodePosition("current",16000L);
            var q=new kr.sori.player.Queue();
            var known=Map.of(copy.getId(),copy);
            VaultKt.restoreSession(q,session,cursor,known);
            check(q.getRows().equals(entries) && q.getAt()==4000 && q.getPos()==16000L && q.getRepeat()==2
                && q.getShuffled(),"matching position");
            VaultKt.restoreSession(q,session,VaultKt.encodePosition("old",300L),known);
            check(q.getPos()==2500L,"stale checkpoint");
            VaultKt.restoreSession(q,session,VaultKt.encodePosition("current",99000L),known);
            check(q.getPos()==copy.getLength(),"checkpoint clamp");
            session.remove("token");
            VaultKt.restoreSession(q,session,cursor,known);
            check(q.getPos()==2500L,"legacy checkpoint");
            VaultKt.restoreSession(q,session,cursor,Map.of());
            check(q.getAt()==-1 && q.getPos()==0 && q.getRows().isEmpty(),"removed items");
            System.out.println("Session JSON: 5000 entries "+session.toString().length()+" chars, position "+cursor.toString().length()+" chars, stale and legacy checks passed");
        } catch(Exception e) {throw new AssertionError(e);}
        System.out.println("Library round trip: order, private URI, favourite, lyric, album rank and legacy defaults passed");
    }
    static void share() {
        var one=Uri.parse("content://docs/one.mp3");
        var two=Uri.parse("content://docs/two.mp3");
        var bad=Uri.parse("file:///example.mp3");
        var denied=Uri.parse("content://docs/no.mp3");
        var single=new Intent(Intent.ACTION_SEND).putExtra(Intent.EXTRA_STREAM,one);
        check(AudioImportsKt.sharedRequest(single,u->true).getUris().isEmpty(),"missing read grant");
        single.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        var request=AudioImportsKt.sharedRequest(single,u->true);
        check(request.getUris().equals(List.of(one)) && !request.getPersistable(),"send");
        var clip=ClipData.newRawUri("copy",one);
        clip.addItem(new ClipData.Item(two));
        var multi=new Intent(Intent.ACTION_SEND_MULTIPLE).addFlags(
            Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        multi.putParcelableArrayListExtra(Intent.EXTRA_STREAM,new ArrayList<>(List.of(one,bad,one,denied)));
        multi.setClipData(clip);
        var files=AudioImportsKt.sharedRequest(multi,u->!denied.equals(u));
        check(files.getUris().equals(List.of(one,two)) && files.getPersistable(),"stream, clip and grant");
        multi.addFlags(Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY);
        check(AudioImportsKt.sharedRequest(multi,u->true)==null,"recent task replay");
        check(AudioImportsKt.sharedRequest(new Intent(Intent.ACTION_VIEW),u->true)==null,"unexpected intent");
        System.out.println("Share reader SDK "+android.os.Build.VERSION.SDK_INT+": single, multiple, mixed clip, missing grant, history and scheme passed");
    }
    static void navigation() {
        int nav=WindowInsets.Type.navigationBars(), ime=WindowInsets.Type.ime();
        int steps=0;
        for (int stable:new int[]{0,48,135}) for (boolean hide:new boolean[]{false,true})
            for (int current:new int[]{0,1,52,135,52,0}) {
                var builder=new WindowInsets.Builder().setInsetsIgnoringVisibility(nav,Insets.of(0,0,0,stable))
                    .setInsets(nav,Insets.of(0,0,0,current)).setVisible(nav,current>0);
                var normal=NavigationKt.navigationSpace(builder.build(),hide);
                int expected=hide?0:stable;
                check(normal.getBottom()==expected && normal.getStrip()==expected,"transient layout jump");
                var typing=NavigationKt.navigationSpace(builder.setInsets(ime,Insets.of(0,0,0,650)).build(),hide);
                check(typing.getBottom()==650 && typing.getStrip()==0,"keyboard");
                steps++;
            }
        check(NavigationKt.navigationSpace(135,32,0,true).getBottom()==32,"bottom cutout");
        System.out.println("Navigation: "+steps+" visibility/height transitions plus IME and cutout passed");
    }
}
