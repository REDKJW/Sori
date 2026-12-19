#include "theme.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <wincrypt.h>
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
Art picture(const Str& uri,Part part) {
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
    const bool backdrop=part==Part::Background||part==Part::Header||part==Part::Player;
    auto img=decodeImage(b,backdrop?1920:part==Part::Cover?640:256);
    if(!img) throw Error{L"테마 이미지가 손상되었거나 1,600만 화소를 초과했습니다."};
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
Style parseTheme(const Bytes& data) {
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
        knownKeys(obj,{L"version",L"name",L"base",L"colors",L"images",L"borders",L"backgroundOpacity",L"playerOpacity",L"headerOpacity"});
        if(obj.GetNamedNumber(L"version")!=1) throw Error{L"지원하는 테마 형식은 버전 1입니다."};
        auto base=stringOf(obj.GetNamedString(L"base"));
        if(base!=L"dark"&&base!=L"light") throw Error{L"base에는 dark 또는 light를 지정하세요."};
        auto s=std::make_shared<Skin>(base==L"dark");
        s->name=trim(stringOf(obj.GetNamedString(L"name")));
        if(s->name.empty()||s->name.size()>48||s->builtin()||
           std::any_of(s->name.begin(),s->name.end(),[](wchar_t ch){return ch<32||(ch>=0x202a&&ch<=0x202e);}))
            throw Error{L"기본 테마와 다른 이름을 1~48자로 지정하세요."};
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
                s->pictures[i]=picture(stringOf(pair.Value().GetString()),Part(i));
            }
        }
        return s;
    } catch(const winrt::hresult_error&) {
        throw Error{L"테마 JSON과 필수 항목(version, name, base)의 형식이 올바른지 확인하세요."};
    }
}
}
