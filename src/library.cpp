#include "model.h"
#include <wincodec.h>
#include <cwctype>

namespace sori {
namespace {
constexpr size_t MiB=1024*1024;
constexpr DWORD rejectAttrs=FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_OFFLINE|
                           FILE_ATTRIBUTE_RECALL_ON_OPEN|FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS;
const Error badPath{L"이 PC에 저장된 일반 파일만 열 수 있습니다."};
const Error badAudio{L"MP3 오디오 프레임을 확인하지 못했습니다."};
struct Fd {
    HANDLE h;
    ~Fd(){ if(h!=INVALID_HANDLE_VALUE) CloseHandle(h); }
};
void validatePath(const Str& p,FileKind kind) {
    if(p.size()<7 || p.size()>=32760 || !((p[0]>=L'A'&&p[0]<=L'Z')||(p[0]>=L'a'&&p[0]<=L'z')) ||
       p.substr(1,2)!=L":\\" || p.find_first_of(L"/:*?\"<>|",2)!=Str::npos) throw badPath;
    auto ext=lower(p.substr(p.size()-4));
    if((kind==FileKind::Audio && ext!=L".mp3") ||
       (kind==FileKind::Lyrics && ext!=L".lrc" && ext!=L".txt") ||
       (kind==FileKind::Theme && !lower(p).ends_with(L".soritheme"))) throw badPath;
    for(size_t i=3; i<p.size();) {
        auto end=p.find(L'\\',i);
        auto part=p.substr(i,end-i);
        if(part.empty()||part.back()==L' '||part.back()==L'.'||part.find_first_of(L"\r\n\t")!=Str::npos) throw badPath;
        if(end==Str::npos) break;
        i=end+1;
    }
    wchar_t volume[128]{};
    if(!GetVolumeNameForVolumeMountPointW(p.substr(0,3).c_str(),volume,128) ||
       !Str(volume).starts_with(L"\\\\?\\Volume{")) throw badPath;
    UINT drive=GetDriveTypeW(p.substr(0,3).c_str());
    if(drive!=DRIVE_FIXED&&drive!=DRIVE_REMOVABLE) throw badPath;
}
unsigned be(const BYTE* p,int n,bool sync=false) {
    unsigned v=0;
    while(n--) v=(v<<(sync?7:8))|(*p++&(sync?127:255));
    return v;
}
unsigned id3size(const Bytes& b) {
    if(b.size()<10||memcmp(b.data(),"ID3",3)) return 0;
    return 10+be(b.data()+6,4,true)+((b[3]==4 && (b[5]&16))?10:0);
}
int frameSize(const BYTE* p) {
    int version=(p[1]>>3)&3, layer=(p[1]>>1)&3, rate=(p[2]>>2)&3, br=p[2]>>4;
    if(p[0]!=255||(p[1]&224)!=224||version==1||layer!=1||rate==3||!br||br==15) return 0;
    static const int freq[]={44100,48000,32000};
    static const int kbps[][15]={{0,8,16,24,32,40,48,56,64,80,96,112,128,144,160},
                                 {0,32,40,48,56,64,80,96,112,128,160,192,224,256,320}};
    int hz=freq[rate]>>(version==3?0:version==2?1:2);
    return (version==3?144000:72000)*kbps[version==3][br]/hz+((p[2]>>1)&1);
}
Str decode(const BYTE* p, size_t len,int cp) {
    if(!len) return {};
    Str s;
    if(cp==1200||cp==1201) {
        if(len%2) return {};
        s.reserve(len/2);
        for(size_t i=0;i<len;i+=2) s.push_back(wchar_t(cp==1200?p[i]+256*p[i+1]:256*p[i]+p[i+1]));
        for(size_t i=0;i<s.size();++i) {
            if(IS_HIGH_SURROGATE(s[i])) { ++i; if(i==s.size()||!IS_LOW_SURROGATE(s[i])) return {}; }
            else if(IS_LOW_SURROGATE(s[i])) return {};
        }
    } else {
        auto str=reinterpret_cast<const char*>(p);
        int n=MultiByteToWideChar(cp,MB_ERR_INVALID_CHARS,str,int(len),nullptr,0);
        if(!n) return {};
        s.resize(n); MultiByteToWideChar(cp,MB_ERR_INVALID_CHARS,str,int(len),s.data(),n);
    }
    return s;
}
Str tagText(const BYTE* p,size_t len,int enc) {
    len=min(len,size_t(4096));
    int cp=enc==1?1200:enc==2?1201:enc==3?65001:1252;
    if(enc==1&&len>=2 && be(p,2)==0xfeff) cp=1201;
    Str s;
    if(!enc && std::any_of(p,p+len,[](BYTE c){return c>=128;})) {
        s=decode(p,len,65001);
        if(s.empty()) s=decode(p,len,949);
    }
    if(s.empty()) s=decode(p,len,cp);
    if(!s.empty()&&s[0]==0xfeff) s.erase(0,1);
    s.resize(wcslen(s.c_str()));
    for(auto& c:s) if(c<32) c=L' ';
    return trim(s);
}
Bytes tags(File& f,Track* t) {
    auto head=f.read(0,10);
    unsigned limit=id3size(head);
    if(limit && head[3]>=2 && head[3]<=4) {
        int ver=head[3], bytes=ver==2?6:10;
        Id off=10;
        if((head[5]&64)&&ver>=3) {
            auto len=f.read(off,4);
            if(len.size()!=4) return {};
            off+=be(len.data(),4,ver==4)+(ver==3?4:0);
        }
        for(int i=0;i<4096 && off+bytes<=limit;i++) {
            auto h=f.read(off,bytes);
            if(h.size()!=size_t(bytes)||!h[0]) break;
            std::string id(reinterpret_cast<char*>(h.data()),ver==2?3:4);
            unsigned len=ver==2?be(h.data()+3,3):be(h.data()+4,4,ver==4);
            off+=bytes;
            if(!len||off+len>limit||off+len>f.size) break;
            if(t&&id[0]=='T'&&len<=16384) {
                auto b=f.read(off,len);
                Str v=tagText(b.data()+1,b.size()-1,b[0]);
                if(id=="TIT2"||id=="TT2") t->title=v;
                if(id=="TPE1"||id=="TP1") t->artist=v;
                if(id=="TALB"||id=="TAL") t->album=v;
                if(id=="TRCK"||id=="TRK") t->number=_wtoi(v.substr(0,6).c_str());
                if(id=="TPOS"||id=="TPA") t->disk=_wtoi(v.substr(0,6).c_str());
            }
            if(!t&&(id=="APIC"||id=="PIC")&&len<=8*MiB+4096&&len>=8) {
                auto b=f.read(off,len);
                size_t j=1;
                if(id=="PIC") j+=3;
                else { while(j<len && b[j]) ++j; ++j; }
                ++j;
                if(b[0]==1||b[0]==2) { while(j+1<len&&(b[j]||b[j+1])) j+=2; j+=2; }
                else { while(j<len && b[j]) ++j; ++j; }
                if(j+8<=len&&len-j<=8*MiB&&((b[j]==255&&b[j+1]==216&&b[j+2]==255)||
                    !memcmp(b.data()+j,"\x89PNG\r\n\x1a\n",8))) return Bytes(b.begin()+j,b.end());
            }
            off+=len;
        }
    }
    if(t&&f.size>=128) {
        auto b=f.read(f.size-128,128);
        if(!memcmp(b.data(),"TAG",3)) {
            if(t->title.empty()) t->title=tagText(b.data()+3,30,0);
            if(t->artist.empty()) t->artist=tagText(b.data()+33,30,0);
            if(t->album.empty()) t->album=tagText(b.data()+63,30,0);
            if(!t->number && !b[125]) t->number=b[126];
        }
    }
    return {};
}
}
File::File(const Str& p,FileKind kind) {
    validatePath(p,kind);
    const Str path=L"\\\\?\\"+p;
    // Pin directories while checking each component, without following links.
    vector<std::unique_ptr<Fd>> dirs;
    for(size_t end=path.find(L'\\',7);;end=path.find(L'\\',end+1)) {
        bool last=end==Str::npos;
        const auto component=path.substr(0,end);
        const auto attrs=GetFileAttributesW(component.c_str());
        if(attrs==INVALID_FILE_ATTRIBUTES) throw Error{L"파일을 찾거나 읽을 수 없습니다."};
        if(attrs&rejectAttrs) throw badPath;
        auto fd=std::make_unique<Fd>();
        fd->h=CreateFileW(component.c_str(),last?GENERIC_READ:FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ|(last?0:FILE_SHARE_WRITE),nullptr,OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT|(last?0:FILE_FLAG_BACKUP_SEMANTICS),nullptr);
        if(fd->h==INVALID_HANDLE_VALUE) throw Error{L"파일을 찾거나 읽을 수 없습니다."};
        BY_HANDLE_FILE_INFORMATION info{};
        if(!GetFileInformationByHandle(fd->h,&info)||(info.dwFileAttributes&rejectAttrs) ||
           bool(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)==last || GetFileType(fd->h)!=FILE_TYPE_DISK) throw badPath;
        if(!last) { dirs.push_back(move(fd)); continue; }
        Str finalPath(32768,0);
        auto n=GetFinalPathNameByHandleW(fd->h,finalPath.data(),DWORD(finalPath.size()),FILE_NAME_NORMALIZED);
        if(!n||n>=finalPath.size()||_wcsicmp(path.c_str(),finalPath.c_str())) throw badPath;
        key=to_wstring(info.dwVolumeSerialNumber)+L"-"+to_wstring(info.nFileIndexHigh)+L"-"+to_wstring(info.nFileIndexLow);
        size=(Id(info.nFileSizeHigh)<<32)+info.nFileSizeLow;
        stamp=(Id(info.ftLastWriteTime.dwHighDateTime)<<32)+info.ftLastWriteTime.dwLowDateTime;
        h=fd->h; fd->h=INVALID_HANDLE_VALUE;
        break;
    }
}
Bytes File::read(Id at,size_t count) {
    if(at<0||at>=size) return {};
    Bytes b(min(count,size_t(size-at)));
    LARGE_INTEGER pos{}; pos.QuadPart=at; DWORD n=0;
    if(!SetFilePointerEx(h,pos,nullptr,FILE_BEGIN)||!ReadFile(h,b.data(),DWORD(b.size()),&n,nullptr)||n!=b.size())
        throw Error{L"파일을 읽을 수 없습니다."};
    return b;
}
void File::validateMp3() {
    auto b=read(id3size(read(0,10)),65536);
    for(size_t i=0;i+8<b.size();++i) {
        int size1=frameSize(&b[i]);
        if(!size1||i+size1+4>b.size()) continue;
        int size2=frameSize(&b[i+size1]);
        if(size2&&i+size1+size2<=b.size()&&b[i+1]/2==b[i+size1+1]/2) return;
    }
    throw badAudio;
}
Track inspect(const Str& path) {
    auto file=std::make_shared<File>(path);
    file->validateMp3();
    Track t; t.path=path; t.fileId=file->key; t.size=file->size; t.stamp=file->stamp;
    tags(*file,&t);
    if(t.title.empty()) { auto n=nameOf(path); t.title=n.substr(0,n.size()-4); }
    t.ms=probe(file);
    return t;
}
Art cover(const Track& t,UINT size) {
    File f(t.path); if(!f.same(t)) return {};
    auto b=tags(f,nullptr);
    return decodeImage(b,size);
}
Art decodeImage(Bytes& b,UINT size) {
    if(b.size()<8 || b.size()>8*MiB ||
       (memcmp(b.data(),"\x89PNG\r\n\x1a\n",8) && memcmp(b.data(),"\xff\xd8\xff",3))) return {};
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICFormatConverter> fmt;
    UINT w=0,h=0;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)))||
       FAILED(factory->CreateStream(&stream))||FAILED(stream->InitializeFromMemory(b.data(),DWORD(b.size())))||
       FAILED(factory->CreateDecoder(b[0]==255?GUID_ContainerFormatJpeg:GUID_ContainerFormatPng,&GUID_VendorMicrosoft,&decoder))||
       FAILED(decoder->Initialize(stream.Get(),WICDecodeMetadataCacheOnDemand))||FAILED(decoder->GetFrame(0,&frame))||
       FAILED(frame->GetSize(&w,&h))||!w||!h||w>16000000/h) return {};
    size=min(size,max(w,h));
    auto img=std::make_shared<Image>();
    img->w=max(1u,UINT(Id(w)*size/max(w,h))); img->h=max(1u,UINT(Id(h)*size/max(w,h)));
    img->pixels.resize(img->w*img->h*4);
    if(FAILED(factory->CreateBitmapScaler(&scaler))||
       FAILED(scaler->Initialize(frame.Get(),img->w,img->h,WICBitmapInterpolationModeFant))||
       FAILED(factory->CreateFormatConverter(&fmt))||
       FAILED(fmt->Initialize(scaler.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))||
       FAILED(fmt->CopyPixels(nullptr,img->w*4,UINT(img->pixels.size()),img->pixels.data()))) return {};
    return img;
}
namespace {
Id timestamp(const Str& tag) {
    size_t c=tag.find(L':');
    if(!c||c>5||tag.size()<c+3||tag.find_first_not_of(L"0123456789")!=c) return -1;
    const auto seconds=tag.substr(c+1);
    if(!iswdigit(seconds[0])||!iswdigit(seconds[1])||seconds[0]>L'5') return -1;
    int ms=0;
    if(seconds.size()>2) {
        if((seconds[2]!=L'.'&&seconds[2]!=L':')||seconds.size()>6||seconds.size()==3) return -1;
        int factor=100;
        for(size_t i=3;i<seconds.size();i++,factor/=10) {
            if(!iswdigit(seconds[i])) return -1;
            ms+=(seconds[i]-L'0')*factor;
        }
    }
    return Id(_wtoi(tag.c_str()))*60000+_wtoi(seconds.c_str())*1000+ms;
}
}
Words parseLyrics(const Str& path,int cp) {
    File f(path,FileKind::Lyrics);
    if(f.size>MiB) throw Error{L"가사는 1 MiB까지 연결할 수 있습니다."};
    auto b=f.read(0,MiB);
    if(b.empty()) throw Error{L"빈 가사 파일입니다."};
    int offset=0;
    if(cp!=949) {
        cp=65001;
        if(b.size()>=2&&(be(b.data(),2)==0xfeff||be(b.data(),2)==0xfffe)) {
            cp=b[0]==255?1200:1201; offset=2;
        } else if(b.size()>=3&&be(b.data(),3)==0xefbbbf) offset=3;
    }
    auto s=decode(b.data()+offset,b.size()-offset,cp);
    if(s.empty()||s.find(L'\0')!=Str::npos) throw Error{L"가사를 읽지 못했습니다. 문자 인코딩을 확인하세요."};
    bool lrc=lower(path.substr(path.size()-4))==L".lrc";
    Words w;
    size_t total=0;
    for(size_t start=0;start<s.size();) {
        auto end=s.find(L'\n',start);
        auto text=trim(s.substr(start,end-start));
        vector<Id> times;
        size_t k=0;
        while(lrc && k<text.size()&&text[k]==L'[') {
            auto j=text.find(L']',k+1);
            if(j==Str::npos||j>k+14) break;
            auto ms=timestamp(text.substr(k+1,j-k-1));
            if(ms<0) break;
            times.push_back(ms); k=j+1;
        }
        text=trim(text.substr(k));
        if(!text.empty()||!times.empty()) {
            if(times.empty()) times.push_back(-1);
            total+=times.size()*text.size();
            if(total>4*MiB||w.lines.size()+times.size()>100000) throw Error{L"가사 행이 너무 많습니다."};
            for(auto t:times) { w.lines.push_back({t,text}); if(t>=0) w.times.push_back(t); }
        }
        if(end==Str::npos) break;
        start=end+1;
    }
    if(w.lines.empty()) throw Error{L"표시할 가사가 없습니다."};
    std::sort(w.times.begin(),w.times.end());
    if(w.times.size()==w.lines.size())
        std::stable_sort(w.lines.begin(),w.lines.end(),[](auto& a,auto& b){return a.ms<b.ms;});
    return w;
}
}
