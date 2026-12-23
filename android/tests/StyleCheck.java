import kr.sori.player.*;
import java.util.zip.ZipFile;
import android.graphics.*;
import android.graphics.fonts.*;
import com.android.layoutlib.bridge.Bridge;
import java.io.*;
import java.util.*;

@SuppressWarnings({"unchecked","rawtypes"})
public class StyleCheck {
  public static void main(String[] args) throws Exception {
    String base=args[0];
    Properties props=new Properties();
    try(var in=new FileInputStream(base+"/../build.prop")){props.load(in);}
    String[] keys={base+"/keyboards/Generic.kcm"};
    Bridge b = new Bridge();
    var log = (com.android.ide.common.rendering.api.ILayoutLog) java.lang.reflect.Proxy.newProxyInstance(
      StyleCheck.class.getClassLoader(),new Class<?>[]{com.android.ide.common.rendering.api.ILayoutLog.class},(proxy,m,p)->{
        System.err.println(Arrays.toString(p)); if (p!=null) for(Object a:p) if(a instanceof Throwable t)t.printStackTrace(); return null;});
    if (!b.init((Map)props,new File(base+"/fonts"),base+"/win/lib64",base+"/icu/icudt76l.dat",base+"/hyphen-data",keys,new HashMap<>(),log)) throw new Exception("init");
    var file=new File(args[1]);
    var results=new File(args[2]);
    results.mkdirs();
    InteractionCheck.run();
    headerLayers();
    var fonts=new ThemeFonts(name->{
      try { return new Font.Builder(new File("android/app/src/main/assets/fonts",name)).build(); }
      catch(IOException e) { throw new UncheckedIOException(e); }
    });
    for (String palette:new String[]{"dark","light"}) {
      String json="{\"version\":1,\"name\":\"custom-"+palette+"\",\"base\":\""+palette+"\"}";
      Skin imported=Skin.Companion.parse(json.getBytes(java.nio.charset.StandardCharsets.UTF_8));
      if(imported.modeTarget(imported.getName())!=null) throw new AssertionError("Imported single mode enabled");
    }
    try(var apk=new ZipFile(file)) {
      for(int i=-2;i<3;i++) {
        Skin skin;
        if (i<0) skin=new Skin(i==-2);
        else try(var stream=apk.getInputStream(apk.getEntry("assets/theme"+i+".soritheme"))) {
          skin=Skin.Companion.parse(stream.readAllBytes());
        }
        System.out.println(i+" "+skin.getName()+" / "+fonts.describe(skin));
        inspect(fonts,skin,i,results);
        modeRow(fonts,skin,i,results);
      }
    }
    System.out.println("Dark mode: both defaults switch, 3 bundled and 2 external files locked, stale selection rejected");
  }

  static void headerLayers() {
    for(int scenario=0;scenario<3;scenario++) {
      String header = scenario==0 ? "" : ",\"header\":\""+png(Color.BLACK)+"\"";
      String solid = scenario==2 ? ",\"header\":\"#000000\"" : "";
      String fixture="{\"version\":1,\"name\":\"review\",\"base\":\"dark\",\"colors\":{\"headerText\":\"auto\""+solid+
        "},\"images\":{\"background\":\""+png(Color.WHITE)+"\""+header+"},\"backgroundOpacity\":1,\"headerOpacity\":0.18}";
      var s=Skin.Companion.parse(fixture.getBytes(java.nio.charset.StandardCharsets.UTF_8));
      Bitmap bitmap=Bitmap.createBitmap(384,800,Bitmap.Config.ARGB_8888);
      Canvas c=new Canvas(bitmap);
      draw(c,s,"background",800,s.get("background"));
      draw(c,s,"header",96,s.getColors().getOrDefault("header",0));
      int actual=bitmap.getPixel(192,40);
      boolean light=s.resolveHeader(384,800,96,24);
      int text=s.bar("header","text");
      int status=light?Color.BLACK:Color.WHITE;
      System.out.printf(Locale.ROOT,"scenario=%d actual=%08x text=%08x status=%08x textRatio=%.2f statusRatio=%.2f%n",
        scenario,actual,text,status,contrast(text,actual),contrast(status,actual));
      if (contrast(text,actual)<4.5 || contrast(status,bitmap.getPixel(192,12))<4.5) throw new AssertionError("Low header contrast");
      bitmap.recycle();
    }
    // The status icons and title can need opposite foreground colours.
    Skin s=Skin.Companion.parse(("{\"version\":1,\"name\":\"split\",\"base\":\"light\","
      +"\"colors\":{\"headerText\":\"auto\"}}").getBytes(java.nio.charset.StandardCharsets.UTF_8));
    Bitmap split=Bitmap.createBitmap(384,96,Bitmap.Config.ARGB_8888);
    split.eraseColor(Color.WHITE);
    Canvas c=new Canvas(split); Paint p=new Paint();p.setColor(Color.BLACK);
    c.drawRect(0,0,384,24,p);
    s.getArt().put("header",split);
    s.getOpacity().put("header",1f);
    if(s.resolveHeader(384,800,96,24) || s.bar("header","text")!=Color.BLACK)
        throw new AssertionError("Status strip sampled at title height");
    split.recycle();
  }
  static double contrast(int a,int b) {
    double x=Color.luminance(a)+.05,y=Color.luminance(b)+.05;
    return Math.max(x,y)/Math.min(x,y);
  }
  static void draw(Canvas c,Skin s,String key,int h,int fill) {
    var art=new SurfaceArt(1f,fill,s.getArt().get(key),s.getOpacity().getOrDefault(key,1f),s.frame(key),0);
    art.setBounds(0,0,384,h);art.draw(c);
  }
  static String png(int color) {
    Bitmap b=Bitmap.createBitmap(4,4,Bitmap.Config.ARGB_8888); b.eraseColor(color);
    var out=new ByteArrayOutputStream();
    if (!b.compress(Bitmap.CompressFormat.PNG,100,out)) throw new AssertionError("png");
    b.recycle();
    return "data:image/png;base64,"+Base64.getEncoder().encodeToString(out.toByteArray());
  }

  static void modeRow(ThemeFonts fonts,Skin s,int i,File dir) throws IOException {
    String target=s.modeTarget(s.getName());
    boolean enabled=target!=null;
    if (enabled!=(i<0) || s.modeTarget("missing-theme")!=null)
      throw new AssertionError("Incorrect switch availability for "+s.getName());
    if (enabled) {
      Skin other=new Skin(!s.getDark());
      if (!other.getName().equals(target) || !s.getName().equals(other.modeTarget(target)))
        throw new AssertionError("Dark/light round trip");
    }
    Bitmap b=Bitmap.createBitmap(384*D,260*D,Bitmap.Config.ARGB_8888);
    Canvas c=new Canvas(b);
    surface(c,s,"background",0,-210,384,790,s.get("background"),0);
    surface(c,s,"card",16,16,352,228,SkinKt.alpha(s.get("hover"),.90f),s.getStyle().getCorner());
    Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
    String[] headings={"테마 관리","화면 모드","하단 탐색 바"};
    String[] details={s.getName(),SettingsKt.modeDetail(enabled, BaseMode.SYSTEM),"자동 · 시스템 기본 여백 사용"};
    for (int row=0;row<3;row++) {
      int y=18+75*row;
      if (row>0) {
        p.setColor(SkinKt.alpha(s.get("rule"),.42f));
        c.drawRect(32*D,(y-1)*D,352*D,y*D,p);
      }
      p.setTextSize(16*D); p.setTypeface(fonts.face(s,600,false)); p.setColor(s.get("text"));
      c.drawText(headings[row],33*D,(y+30)*D,p);
      p.setTextSize(14*D); p.setTypeface(fonts.face(s,400,false)); p.setColor(s.get("sub"));
      c.drawText(details[row],33*D,(y+55)*D,p);
      mark(c,s,"chevron",342,y+37,18,s.get("faint"));
    }
    if (!enabled) {
      var mask=SettingsKt.disabledSettingMask(s);
      mask.setBounds(18*D,93*D,366*D,167*D);
      Bitmap test=Bitmap.createBitmap(b.getWidth(),b.getHeight(),Bitmap.Config.ARGB_8888);
      mask.draw(new Canvas(test));
      int opacity=Color.alpha(test.getPixel(18*D,93*D));
      if(opacity<=0 || opacity>=255 || Color.alpha(test.getPixel(366*D-1,167*D-1))!=opacity ||
          test.getPixel(200*D,93*D-1)!=0 || test.getPixel(200*D,167*D)!=0)
        throw new AssertionError("Mask bounds or opacity");
      test.recycle();
      mask.draw(c);
    }
    try (var out=new FileOutputStream(new File(dir,"mode-"+i+".png"))) {
      if(!b.compress(Bitmap.CompressFormat.PNG,100,out))throw new IOException("Mode PNG write failed");
    }
    b.recycle();
  }
  static void inspect(ThemeFonts fonts,Skin skin,int i,File dir) throws Exception {
    Paint digits=new Paint(Paint.ANTI_ALIAS_FLAG);
    digits.setTypeface(fonts.face(skin,700,false));
    for(var rate:PlaybackRate.values()) for(float scale:new float[]{1f,1.5f,2f}) {
      float size=14f*scale;
      while(size>11f) {
        digits.setTextSize(size*D);
        if (digits.measureText(rate.getLabel())<=50*D) break;
        size-=1f/D;
      }
      digits.setTextSize(size*D);
      if(digits.measureText(rate.getLabel())>50*D || !digits.hasGlyph("×"))
        throw new AssertionError("Speed label clipped or missing "+rate.getLabel());
    }
    if ((skin.getName().equals("테마 - 컨템포러리") || skin.getName().equals("테마 - 하이엔드")) &&
        skin.getPanel()!=skin.getStyle()) throw new AssertionError("Original side panels not detected");
    if (skin.getStyle()==PlayerStyle.GOLD && skin.frame("play").getRadius()!=32f)
      throw new AssertionError("Metal trim not concentric");
    Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
    p.setTypeface(fonts.face(skin,skin.getTitleWeight(),true));
    String title=switch(skin.getStyle()) {
      case MONO->"NOCTURNE"; default->"빛이 머문 자리";
    };
    for(int w:new int[]{320,360,384,412,480}) for(float scale:new float[]{1f,1.5f}) {
      for(String sample:new String[]{title,"Still Hours","겨울 밤의 소리 · Nocturne","눈 내리는 밤, 편지를 쓰고 마음을 담아 보내는 노래"}) {
        float width=(w-40)*3f;
        TypeFit.INSTANCE.apply(p,sample,width,skin.getTitleSize()*3f*scale,54f*scale,skin.getTitleSpacing()*3f);
        if(p.getLetterSpacing()>0 && p.measureText(sample)>width) throw new AssertionError("Tracked text clips");
        if(p.getTextSize()<54f*scale) throw new AssertionError("Title below minimum");
        if (w==384 && scale==1f && sample.equals(title)) {
          if(skin.getTitleSpacing()>0 && p.getLetterSpacing()<=0) throw new AssertionError("Lost tracking on "+skin.getName());
          if(skin.getStyle()==PlayerStyle.MONO && p.getLetterSpacing()<.3f) throw new AssertionError("Lost wide tracking");
          System.out.printf(Locale.ROOT,"  title %.1f  gap %.2f  width %.1f/344%n",
             p.getTextSize()/3,p.getLetterSpacing()*p.getTextSize()/3,p.measureText(sample)/3);
        }
      }
    }
    render(fonts,skin,i,dir,title);
  }

  // Offscreen component proof. Uses the app's release classes and theme data
  // with Android Studio layoutlib, independent of any phone, AVD or adb.
  static final int D=2;
  static void surface(Canvas c,Skin s,String key,int x,int y,int w,int h,int bg,int radius) {
    SurfaceArt a=new SurfaceArt(D,bg,s.getArt().get(key),s.getOpacity().getOrDefault(key,1f),s.frame(key),radius);
    if (key.equals("background")) a.setPanel(s.getPanel());
    a.setBounds(D*x,D*y,D*(x+w),D*(y+h));
    a.draw(c);
  }
  static void mark(Canvas c,Skin s,String key,float x,float y,float extent,int color) {
    if(key.equals("play")) {
      surface(c,s,key,(int)x-31,(int)y-31,62,62,s.getArt().containsKey(key)?0:s.bar("player","primary"),s.getStyle().getDisc());
      if(s.getArt().containsKey(key))return;
    }
    int save=c.save();
    c.translate((x-24)*D,(y-24)*D);
    new Mark(s.getStyle(),key,color,false).draw(c,48*D,48*D,extent*D);
    c.restoreToCount(save);
  }
  static void label(Canvas c,ThemeFonts fonts,Skin s,String text,float x,float y,int color,int weight,float size,float gap,boolean headline) {
    Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
    p.setTypeface(fonts.face(s,weight,headline));
    p.setColor(color);
    p.setTextAlign(Paint.Align.CENTER);
    TypeFit.INSTANCE.apply(p,text,344*D,size*D,(headline?18:size)*D,gap*D);
    c.drawText(text,x*D,y*D-(p.ascent()+p.descent())/2,p);
  }
  static void slider(Canvas c,Skin s,int x,int y,int w,int level) {
    TransportTrack track=new TransportTrack(s,D,false);
    track.setBounds(x*D,(y-6)*D,(x+w)*D,(y+6)*D);
    track.setLevel(level);
    track.draw(c);
    int left=x+w*level/10000;
    TransportTrack knob=new TransportTrack(s,D,true);
    knob.setBounds((left-9)*D,(y-9)*D,(left+9)*D,(y+9)*D);
    knob.draw(c);
  }
  static void render(ThemeFonts fonts,Skin s,int i,File dir,String title) throws Exception {
    Bitmap b=Bitmap.createBitmap(384*D,484*D,Bitmap.Config.ARGB_8888);
    Canvas c=new Canvas(b);
    surface(c,s,"background",0,-285,384,790,s.get("background"),0);
    label(c,fonts,s,title,192,58,s.get("text"),s.getTitleWeight(),s.getTitleSize(),s.getTitleSpacing(),true);
    label(c,fonts,s,"한여울",192,118,s.get("accent"),600,17,0,false);
    label(c,fonts,s,"Still Hours",192,155,s.get("sub"),400,15,s.getAlbumSpacing(),false);
    boolean primary=s.getPrimaryLyrics();
    surface(c,s,primary?"primaryButton":"chip",113,186,158,48,s.get(primary?"primary":"selected"),s.getStyle().getCorner());
    label(c,fonts,s,"가사 파일 연결",192,210,s.get(primary?"onPrimary":"accent"),600,15,15*s.getStyle().getTracking(),false);
    mark(c,s,"favorite",81,210,23,s.get("sub"));
    mark(c,s,"more",303,210,24,s.get("sub"));
    surface(c,s,"player",0,258,384,178,s.get("player"),0);
    int sub=s.bar("player","sub"),text=s.bar("player","text");
    label(c,fonts,s,"1:37",37,288,text,600,13,0,false);
    label(c,fonts,s,"4:08",347,288,sub,500,13,0,false);
    slider(c,s,72,288,240,3911);
    mark(c,s,"shuffle",51,343,23,sub);
    mark(c,s,"previous",124,343,28,text);
    mark(c,s,"play",192,343,29,s.bar("player","onPrimary"));
    mark(c,s,"next",260,343,28,text);
    mark(c,s,"repeat",333,343,23,sub);
    int accent=s.bar("player","accent");
    surface(c,s,"icon",16,386,52,34,SkinKt.alpha(accent,.15f),s.getStyle().getCorner());
    label(c,fonts,s,PlaybackRate.ONE_AND_QUARTER.getLabel(),42,403,accent,700,14,0,false);
    label(c,fonts,s,"A–B",94,403,sub,700,14,s.getStyle().getTracking()*14,false);
    mark(c,s,"mute",142,403,22,sub);
    slider(c,s,178,403,134,6500);
    label(c,fonts,s,"65%",347,403,text,500,13,0,false);
    int before=b.getPixel(180*D,436*D-1);
    NavigationFinish finish=new NavigationFinish(s);
    finish.setBounds(0,436*D,384*D,484*D);
    finish.draw(c);
    if (b.getPixel(180*D,436*D-1)!=before || Color.alpha(b.getPixel(180*D,480*D))!=255)
      throw new AssertionError("Navigation finish affected controls or leaked the wallpaper");
    if (b.getPixel(180*D,436*D)==b.getPixel(180*D,480*D))
      throw new AssertionError("Missing navigation edge");
    try(var out=new FileOutputStream(new File(dir,"theme-"+i+".png"))) {
      if(!b.compress(Bitmap.CompressFormat.PNG,100,out))throw new IOException("PNG write failed");
    }
    // Portrait popup at the same 8dp gap above the transport as in RatePicker.
    var rows=RatePickerKt.rateGrid(360,false);
    int top=258-8-16-rows.size()*52;
    surface(c,s,"dialog",20,top,344,250-top,s.get("hover"),s.getStyle().getCorner());
    int y=top+8;
    for(var row:rows) {
      for(int n=0;n<row.size();n++) {
        int x=28+n*328/row.size(), w=28+(n+1)*328/row.size()-x;
        PlaybackRate rate=row.get(n);
        boolean on=rate==PlaybackRate.ONE_AND_QUARTER;
        surface(c,s,"icon",x+2,y+3,w-4,46,on?s.get("primary"):0,s.getStyle().getCorner());
        label(c,fonts,s,rate.getLabel(),x+w/2f,y+26,s.get(on?"onPrimary":"text"),700,16,0,false);
      }
      y+=52;
    }
    try(var out=new FileOutputStream(new File(dir,"speed-"+i+".png"))) {
      if(!b.compress(Bitmap.CompressFormat.PNG,100,out))throw new IOException("PNG write failed");
    }
    b.recycle();
  }
}
