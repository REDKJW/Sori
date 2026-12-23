#include "theme.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <wincrypt.h>
#include <dwrite.h>
#include <cmath>

namespace sori {
namespace {
using namespace winrt::Windows::Data::Json;
constexpr std::wstring_view parts[]{
    L"background",L"header",L"player",L"logo",L"empty",L"cover",L"play",L"pause",L"previous",L"next",L"stop",
    L"shuffle",L"repeat",L"mute",L"settings",L"favorite",L"search",L"tab",L"chip",L"button",L"primaryButton",
    L"icon",L"card",L"row",L"selectedRow",L"lyric",L"currentLyric",L"toggle",L"slider",L"dialog",L"notice"
};
static_assert(std::size(parts)==size_t(Part::Count));
const std::map<Str,Color Theme::*> colors{
    {L"background",&Theme::bg},{L"player",&Theme::bar},{L"field",&Theme::field},{L"hover",&Theme::hover},
    {L"selected",&Theme::selected},{L"rule",&Theme::rule},{L"text",&Theme::text},{L"sub",&Theme::sub},
    {L"faint",&Theme::faint},{L"accent",&Theme::accent},{L"primary",&Theme::primary},
    {L"onPrimary",&Theme::onPrimary},{L"danger",&Theme::danger}
};
using BarField=std::optional<Color> BarStyle::*;
const std::map<Str,BarField> barColors{
    {L"headerText",&BarStyle::text},{L"headerSub",&BarStyle::sub},{L"headerAccent",&BarStyle::accent},
    {L"headerPrimary",&BarStyle::primary},{L"headerRule",&BarStyle::rule},{L"headerHover",&BarStyle::hover},
    {L"playerText",&BarStyle::text},{L"playerSub",&BarStyle::sub},{L"playerAccent",&BarStyle::accent},
    {L"playerPrimary",&BarStyle::primary},{L"playerOnPrimary",&BarStyle::onPrimary},
    {L"playerRule",&BarStyle::rule},{L"playerFaint",&BarStyle::faint},
    {L"playerDanger",&BarStyle::danger},{L"playerField",&BarStyle::field}
};
Str stringOf(const winrt::hstring& h) {return Str(h.c_str(),h.size());}
void readFont(const JsonObject& obj,Str& requested,bool& missing,Str* editFamily=nullptr) {
    if(!obj.HasKey(L"fontFamily")) return;
    auto value=obj.GetNamedValue(L"fontFamily");
    if(value.ValueType()!=JsonValueType::String)
        throw Error{L"fontFamily에는 Windows에 설치된 글꼴 이름을 입력하세요."};
    auto name=trim(stringOf(value.GetString()));
    if(name.empty()) return;
    if(name.size()>128||name.front()==L'@'||name.find_first_of(L":/\\")!=Str::npos||
       std::any_of(name.begin(),name.end(),[](wchar_t ch){return ch<32||(ch>=0x202a&&ch<=0x202e);}))
        throw Error{L"fontFamily에 파일 경로 대신 글꼴 이름을 입력하세요."};
    requested=name;
    // Query local families when importing or restoring. Keep the original JSON
    // so that a font installed later can be picked up on the next load.
    ComPtr<IDWriteFactory> writer;
    ComPtr<IDWriteFontCollection> families;
    UINT32 index=0; BOOL found=FALSE;
    missing=FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),
                         reinterpret_cast<IUnknown**>(writer.GetAddressOf())))||
        FAILED(writer->GetSystemFontCollection(&families,TRUE))||
        FAILED(families->FindFamilyName(name.c_str(),&index,&found))||!found;
    if(missing||!editFamily) return;
    if(name.size()<LF_FACESIZE) {
        *editFamily=name;
        return;
    }
    // Long family names need the legacy face name rather than a truncated prefix.
    ComPtr<IDWriteFontFamily> family;
    ComPtr<IDWriteFont> font;
    ComPtr<IDWriteGdiInterop> gdi;
    LOGFONTW face{}; BOOL system=FALSE;
    if(SUCCEEDED(families->GetFontFamily(index,&family))&&
       SUCCEEDED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL,DWRITE_FONT_STRETCH_NORMAL,DWRITE_FONT_STYLE_NORMAL,&font))&&
       SUCCEEDED(writer->GetGdiInterop(&gdi))&&SUCCEEDED(gdi->ConvertFontToLOGFONT(font.Get(),&face,&system))&&
       face.lfFaceName[0]) *editFamily=face.lfFaceName;
}
void knownKeys(const JsonObject& obj,std::initializer_list<std::wstring_view> keys) {
    for(auto pair:obj) {
        auto name=stringOf(pair.Key());
        if(std::find(keys.begin(),keys.end(),name)==keys.end())
            throw Error{L"지원하지 않는 테마 속성입니다.  "+name.substr(0,40)};
    }
}
float value(const JsonObject& obj,const wchar_t* key,float fallback,double high) {
    if(!obj.HasKey(key)) return fallback;
    auto n=obj.GetNamedNumber(key);
    if(!std::isfinite(n)||n<0||n>high) throw Error{Str(key)+L" 값이 허용 범위를 벗어났습니다."};
    return float(n);
}
int integer(const JsonObject& obj,const wchar_t* key,int fallback,int low,int high) {
    if(!obj.HasKey(key)) return fallback;
    double n=obj.GetNamedNumber(key);
    if(!std::isfinite(n)||n<low||n>high||n!=std::floor(n))
        throw Error{Str(key)+L" 값은 "+to_wstring(low)+L"~"+to_wstring(high)+L" 사이의 정수로 지정하세요."};
    return int(n);
}
void readTypography(Skin& skin,const JsonObject& root) {
    if(root.HasKey(L"lyricsButtonStyle")) {
        auto mode=root.GetNamedString(L"lyricsButtonStyle");
        if(mode!=L"default"&&mode!=L"primary")
            throw Error{L"lyricsButtonStyle에는 default 또는 primary를 지정하세요."};
        skin.primaryLyricsButton=mode==L"primary";
    }
    if(!root.HasKey(L"typography")) return;
    auto obj=root.GetNamedObject(L"typography");
    knownKeys(obj,{L"nowTitle",L"nowAlbum",L"playerTitle"});
    auto& type=skin.typography;
    if(obj.HasKey(L"nowTitle")) {
        auto settings=obj.GetNamedObject(L"nowTitle");
        knownKeys(settings,{L"maxSize",L"letterSpacing",L"fontFamily",L"weight"});
        auto& title=type.nowTitle;
        title.maxSize=integer(settings,L"maxSize",0,18,64);
        title.weight=integer(settings,L"weight",700,1,999);
        title.letterSpacing=value(settings,L"letterSpacing",0,32);
        readFont(settings,title.fontFamily,title.fontMissing);
    }
    auto spacing=[&](const wchar_t* key) {
        if(!obj.HasKey(key)) return 0.f;
        auto settings=obj.GetNamedObject(key);
        knownKeys(settings,{L"letterSpacing"});
        return value(settings,L"letterSpacing",0,32);
    };
    type.nowAlbumSpacing=spacing(L"nowAlbum");
    type.playerTitleSpacing=spacing(L"playerTitle");
}
Color color(const Str& s) {
    if(s.size()!=7||s[0]!=L'#'||s.find_first_not_of(L"0123456789abcdefABCDEF",1)!=Str::npos)
        throw Error{L"색상은 #RRGGBB 형식으로 입력하세요."};
    return wcstoul(s.c_str()+1,nullptr,16);
}
void setColor(Skin& skin,const Str& key,const Str& v) {
    if(key==L"header") {skin.headerBase=color(v);return;}
    if(auto it=colors.find(key);it!=colors.end()) {skin.colors.*(it->second)=color(v);return;}
    auto it=barColors.find(key);
    if(it==barColors.end()) throw Error{L"색상 이름을 확인하세요.  "+key.substr(0,40)};
    auto& bar=key.starts_with(L"header")?skin.header:skin.player;
    if(v==L"auto"&&it->second==&BarStyle::text) bar.autoText=true;
    else if(v==L"auto"&&it->second==&BarStyle::sub) bar.autoSub=true;
    else bar.*(it->second)=color(v);
}
size_t index(const Str& key,bool image) {
    auto it=std::find(std::begin(parts),std::end(parts),key);
    size_t i=it-std::begin(parts);
    if(i==std::size(parts)||(image&&i>=size_t(Part::Search)))
        throw Error{L"지원하지 않는 테마 요소입니다.  "+key.substr(0,40)};
    return i;
}
// Earlier releases shipped the wave mark twice in the High-end theme.
// Identify only those two original PNGs, including copies already saved in SQLite.
// Names, custom replacements and the stored theme bytes remain untouched.
bool legacyWave(const Bytes& bytes,Part part) {
    if(!((part==Part::Logo&&bytes.size()==8687)||(part==Part::Empty&&bytes.size()==61521))) return false;
    constexpr std::array<BYTE,32> logo{
        0x85,0x77,0x4B,0x26,0x45,0x23,0x8B,0xF9,0x87,0xB6,0xF6,0xBB,0x17,0x51,0x32,0x3B,
        0x58,0x31,0xE9,0x1C,0xB5,0x92,0xF2,0x24,0x33,0x5C,0x2D,0xF9,0x21,0xA0,0x14,0xE5};
    constexpr std::array<BYTE,32> record{
        0x5A,0x3E,0xEE,0x50,0x26,0x51,0x16,0xD4,0x77,0xEC,0xB0,0xAD,0x9D,0xA0,0xE6,0x3D,
        0x07,0xB2,0x26,0x60,0xE9,0x56,0xED,0x91,0x70,0xC2,0x67,0x74,0x37,0xF1,0x3C,0x11};
    std::array<BYTE,32> hash{};
    DWORD n=DWORD(hash.size());
    return CryptHashCertificate2(L"SHA256",0,nullptr,bytes.data(),DWORD(bytes.size()),hash.data(),&n)&&
           hash==(part==Part::Logo?logo:record);
}
Art picture(const Str& uri,Part part,Skin& skin,Bytes* originalBackground) {
    constexpr std::wstring_view png=L"data:image/png;base64,",jpeg=L"data:image/jpeg;base64,";
    size_t start=uri.starts_with(png)?png.size():uri.starts_with(jpeg)?jpeg.size():0;
    const Error invalid{L"이미지는 테마 파일에 포함된 PNG 또는 JPEG만 사용할 수 있습니다."};
    if(!start||uri.size()==start||(uri.size()-start)%4) throw invalid;
    auto len=DWORD(uri.size()-start);
    DWORD n=0;
    auto raw=uri.data()+start;
    constexpr DWORD flags=CRYPT_STRING_BASE64|CRYPT_STRING_STRICT;
    if(!CryptStringToBinaryW(raw,len,flags,nullptr,&n,nullptr,nullptr)||n<8||n>8*1024*1024) throw invalid;
    Bytes b(n);
    if(!CryptStringToBinaryW(raw,len,flags,b.data(),&n,nullptr,nullptr)||
       (uri.starts_with(png)?b[0]!=137:b[0]!=255)) throw invalid;
    if(part==Part::Logo) skin.legacyLogo=legacyWave(b,part);
    if(part==Part::Empty) skin.legacyRecord=legacyWave(b,part);
    const bool backdrop=part==Part::Background||part==Part::Header||part==Part::Player;
    auto img=decodeImage(b,backdrop?1920:part==Part::Cover?640:256);
    if(!img) throw Error{L"테마 이미지가 손상되었거나 1,600만 화소를 초과했습니다."};
    if(part==Part::Background&&originalBackground) *originalBackground=move(b);
    return img;
}
}
Style builtin(bool dark) {
    static const auto black=std::make_shared<Skin>(true),white=std::make_shared<Skin>(false);
    return dark?black:white;
}
Bytes readThemeFile(const Str& path) {
    File f(path,FileKind::Theme);
    if(f.size<=0||f.size>maxThemeSize) throw Error{L"테마 파일은 비어 있지 않아야 하며 최대 12 MiB입니다."};
    return f.read(0,size_t(f.size));
}
Style parseTheme(const Bytes& data,Bytes* originalBackground) {
    if(originalBackground) originalBackground->clear();
    if(data.empty()||data.size()>maxThemeSize) throw Error{L"테마 파일 크기가 올바르지 않습니다."};
    const char* bytes=reinterpret_cast<const char*>(data.data());
    int len=int(data.size());
    int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes,len,nullptr,0);
    if(!count) throw Error{L"테마는 UTF-8로 저장하세요."};
    Str json(count,0);
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes,len,json.data(),count);
    if(json[0]==0xfeff) json.erase(0,1);
    if(json.find(L'\0')!=Str::npos) throw Error{L"올바른 테마 파일이 아닙니다."};
    try {
        auto obj=JsonObject::Parse(json);
        knownKeys(obj,{L"version",L"name",L"base",L"fontFamily",L"typography",L"lyricsButtonStyle",
                       L"colors",L"images",L"borders",L"backgroundOpacity",L"playerOpacity",L"headerOpacity"});
        if(obj.GetNamedNumber(L"version")!=1) throw Error{L"지원하는 테마 형식은 버전 1입니다."};
        auto base=stringOf(obj.GetNamedString(L"base"));
        if(base!=L"dark"&&base!=L"light") throw Error{L"base에는 dark 또는 light를 지정하세요."};
        auto s=std::make_shared<Skin>(base==L"dark");
        s->name=trim(stringOf(obj.GetNamedString(L"name")));
        if(s->name.empty()||s->name.size()>48||s->builtin()||
           std::any_of(s->name.begin(),s->name.end(),[](wchar_t ch){return ch<32||(ch>=0x202a&&ch<=0x202e);}))
            throw Error{L"기본 테마와 다른 이름을 1~48자로 지정하세요."};
        readFont(obj,s->fontFamily,s->fontMissing,&s->editFamily);
        readTypography(*s,obj);
        s->backgroundOpacity=value(obj,L"backgroundOpacity",s->backgroundOpacity,1);
        s->playerOpacity=value(obj,L"playerOpacity",s->playerOpacity,1);
        s->headerOpacity=value(obj,L"headerOpacity",s->playerOpacity,1);
        if(obj.HasKey(L"colors"))
            for(auto pair:obj.GetNamedObject(L"colors"))
                setColor(*s,stringOf(pair.Key()),stringOf(pair.Value().GetString()));
        if(s->colors.bg==s->colors.text||s->colors.primary==s->colors.onPrimary)
            throw Error{L"글자와 배경에 서로 다른 색을 지정하세요."};
        if(obj.HasKey(L"borders")) {
            for(auto pair:obj.GetNamedObject(L"borders")) {
                size_t i=index(stringOf(pair.Key()),false);
                auto b=pair.Value().GetObject();
                knownKeys(b,{L"color",L"width",L"radius"});
                s->frames[i]=Border{b.HasKey(L"color")?color(stringOf(b.GetNamedString(L"color"))):s->colors.rule,
                    value(b,L"width",1,5),value(b,L"radius",-1,32)};
            }
        }
        if(obj.HasKey(L"images")) {
            for(auto pair:obj.GetNamedObject(L"images")) {
                size_t i=index(stringOf(pair.Key()),true);
                s->pictures[i]=picture(stringOf(pair.Value().GetString()),Part(i),*s,originalBackground);
            }
        }
        return s;
    } catch(const winrt::hresult_error&) {
        throw Error{L"테마 JSON과 필수 항목(version, name, base)의 형식이 올바른지 확인하세요."};
    }
}
}
