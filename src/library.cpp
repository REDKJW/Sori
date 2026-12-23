#include "media.h"
#include <charconv>
#include <cmath>
#include <wincrypt.h>
#include <wincodec.h>
#include <cwctype>

namespace sori {
Words parseWords(const Str&,bool);
Format audioType(const Str& path) {
    constexpr const wchar_t* extensions[]={L".mp3",L".flac",L".wav",L".m4a",L".aac",L".ogg",L".opus"};
    auto pos=path.find_last_of(L'.');
    if(pos!=Str::npos) {
        auto suffix=lower(path.substr(pos));
        for(int i=0;i<int(std::size(extensions));++i) if(suffix==extensions[i]) return Format(i);
    }
    return Format::Unknown;
}
Str audioLabel(const Str& path) {
    constexpr const wchar_t* names[]={L"MP3",L"FLAC",L"WAV",L"M4A · AAC",L"AAC",L"Ogg",L"Ogg Opus",L"오디오"};
    return names[int(audioType(path))];
}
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
    if(kind==FileKind::Audio && audioType(p)==Format::Unknown)
        throw Error{L"지원하지 않는 음원 확장자입니다."};
    if((kind==FileKind::Lyrics && ext!=L".lrc" && ext!=L".txt") ||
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
Str tagText(const BYTE* p,size_t len,int enc,bool multiline=false) {
    // Text frames are capped before reading. Never split a UTF-8 sequence or
    // UTF-16 surrogate pair by truncating the encoded bytes.
    if((enc==1||enc==2)&&(len&1)&&!p[len-1]) --len;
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
    if(multiline) return trim(s);
    if(s.size()>4096) s.resize(IS_HIGH_SURROGATE(s[4095])?4095:4096);
    for(auto& c:s) if(c<32) c=L' ';
    return trim(s);
}
void removeUnsync(Bytes& data) {
    size_t out=0;
    for(size_t i=0;i<data.size();++i) {
        data[out++]=data[i];
        if(data[i]==0xff&&i+1<data.size()&&!data[i+1]) ++i;
    }
    data.resize(out);
}
constexpr int maxTags=8;
size_t separator(const Bytes& b,size_t start,int step) {
    while(start+step<=b.size()) {
        if(!b[start]&&(step==1||!b[start+1])) return start;
        start+=step;
    }
    return b.size();
}
void lyricFrame(const File& file,Metadata& m,const Bytes& b,bool timed) {
    int enc=b[0],step=enc==1||enc==2?2:1;
    if(enc>3||b.size()<7) return;
    auto start=separator(b,timed?6:4,step)+step;
    if(start>=b.size()) return;
    if(!timed) {
        m.field(L"lyrics",tagText(&b[start],b.size()-start,enc,true));
        return;
    }
    Words w;
    while(start<b.size()&&w.lines.size()<100000) {
        size_t end=separator(b,start,step);
        Str text=tagText(&b[start],end-start,enc,true);
        start=end+step;
        Id ms=-1;
        if(start+4<=b.size()) {
            Id units=be(&b[start],4);
            if(b[4]==2) ms=units;
            if(b[4]==1&&file.frameRate) ms=units*file.frameSamples*1000/file.frameRate;
        }
        if(!text.empty()) {
            w.lines.push_back({ms,move(text)});
            if(ms>=0) w.times.push_back(ms);
        }
        start+=4;
    }
    if(w.lines.empty()||(!m.words.lines.empty()&&w.times.empty())) return;
    std::sort(w.times.begin(),w.times.end());
    if(w.lines.size()==w.times.size())
        std::stable_sort(w.lines.begin(),w.lines.end(),[](auto& a,auto& c){return a.ms<c.ms;});
    m.offer(move(w));
}
void id3(File& f,Metadata& m) {
    auto t=m.track;
    Id next=0;
    for(int tag=0;tag<maxTags;++tag) {
        const Id start=next;
        auto head=f.read(start,10);
        auto size=id3size(head);
        if(!size||start+size>f.size) break;
        next=start+size;
        int ver=head[3], bytes=ver==2?6:10;
        if(ver<2||ver>4||(ver==2&&(head[5]&64))) continue;
        Id off=10,limit=size-((ver==4&&(head[5]&16))?10:0);
        // v2.2/v2.3 apply unsynchronisation to the entire tag, before parsing
        // frame sizes. v2.4 stores frame sizes after unsynchronisation.
        Bytes plain;
        if(ver<4&&(head[5]&128)) {
            if(limit>Id(16*MiB)) continue;
            plain=f.read(start,size_t(limit));
            removeUnsync(plain);
            limit=Id(plain.size());
        }
        auto read=[&](Id at,unsigned n)->Bytes {
            if(at+n>limit) return {};
            if(plain.empty()) return f.read(start+at,n);
            return Bytes(plain.begin()+at,plain.begin()+at+n);
        };
        if((head[5]&64)&&ver>=3) {
            auto len=read(off,4);
            if(len.size()!=4) continue;
            off+=be(len.data(),4,ver==4)+(ver==3?4:0);
        }
        for(int i=0;i<4096 && off+bytes<=limit;i++) {
            auto h=read(off,bytes);
            if(h.size()!=size_t(bytes)||!h[0]) break;
            std::string id(reinterpret_cast<char*>(h.data()),ver==2?3:4);
            unsigned len=ver==2?be(h.data()+3,3):be(h.data()+4,4,ver==4);
            off+=bytes;
            if(!len||off+len>limit) break;
            const Id payload=off;
            off+=len;
            bool text=t&&id[0]=='T'&&len<=16384;
            bool picture=m.wantArt&&(id=="APIC"||id=="PIC")&&len<=8*MiB+4096;
            bool lyrics=m.wantWords&&(id=="USLT"||id=="ULT"||id=="SYLT"||id=="SLT")&&len<=MiB;
            bool extra=(m.wantGain||m.wantWords)&&(id=="TXXX"||id=="TXX")&&len<=(m.wantWords?MiB:1024);
            if((!text&&!picture&&!lyrics&&!extra)||len>m.remaining) continue;
            m.remaining-=len;
            unsigned flags=ver==2?0:h[9];
            if((ver==3&&(flags&0xc0))||(ver==4&&(flags&0x0c))) continue; // compressed or encrypted
            auto b=read(payload,len);
            if(ver==4&&((flags&2)||(head[5]&128))) removeUnsync(b);
            size_t prefix=(flags&(ver==4?0x40:0x20))?1:0; // group identifier
            if(ver==4&&(flags&1)) prefix+=4; // data length indicator
            if(b.size()<=prefix) continue;
            b.erase(b.begin(),b.begin()+prefix);
            len=unsigned(b.size());
            if(lyrics) lyricFrame(f,m,b,id[0]=='S');
            if(extra&&b[0]<=3) {
                int step=(b[0]==1||b[0]==2)?2:1;
                auto end=separator(b,1,step);
                if(end+step<b.size()) m.field(tagText(&b[1],end-1,b[0]),tagText(&b[end+step],b.size()-end-step,b[0],m.wantWords));
            }
            if(text) {
                if(b[0]>3) continue;
                Str v=tagText(b.data()+1,b.size()-1,b[0]);
                if(v.empty()) continue;
                if(id=="TIT2"||id=="TT2") t->title=v;
                if(id=="TPE1"||id=="TP1") t->artist=v;
                if(id=="TALB"||id=="TAL") t->album=v;
                if(id=="TRCK"||id=="TRK") t->number=_wtoi(v.substr(0,6).c_str());
                if(id=="TPOS"||id=="TPA") t->disk=_wtoi(v.substr(0,6).c_str());
            }
            if(picture&&len>=8) {
                size_t j=1;
                if(id=="PIC") j+=3;
                else { while(j<len && b[j]) ++j; ++j; }
                ++j;
                if(b[0]==1||b[0]==2) { while(j+1<len&&(b[j]||b[j+1])) j+=2; j+=2; }
                else { while(j<len && b[j]) ++j; ++j; }
                if(j+8<=len&&len-j<=8*MiB&&((b[j]==255&&b[j+1]==216&&b[j+2]==255)||
                    !memcmp(b.data()+j,"\x89PNG\r\n\x1a\n",8))) { m.art.assign(b.begin()+j,b.end()); return; }
            }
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
}
}
File::File(const Str& p,FileKind kind) {
    validatePath(p,kind);
    if(kind==FileKind::Audio) format=audioType(p);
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
            FILE_SHARE_READ|(last?FILE_SHARE_DELETE:FILE_SHARE_WRITE),nullptr,OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT|(last?0:FILE_FLAG_BACKUP_SEMANTICS),nullptr);
        if(fd->h==INVALID_HANDLE_VALUE) {
            if(GetLastError()==ERROR_SHARING_VIOLATION)
                throw Error{L"다른 프로그램에서 파일을 사용 중입니다. 작업이 끝나면 다시 시도하세요."};
            throw Error{L"파일을 찾거나 읽을 수 없습니다."};
        }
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
    Id start=0;
    for(int tag=0;tag<maxTags;++tag) {
        auto len=id3size(read(start,10));
        if(!len) break;
        if(start+len>size) throw badAudio;
        start+=len;
    }
    // Skip bounded runs of zero padding without scanning an entire file.
    Bytes b;
    for(int block=0;block<=16;++block) {
        b=read(start,65536);
        if(b.empty()) throw badAudio;
        auto first=std::find_if(b.begin(),b.end(),[](BYTE byte){return byte!=0;});
        if(first!=b.end()) {
            if(first!=b.begin()) {start+=first-b.begin(); b=read(start,65536);}
            break;
        }
        start+=b.size();
    }
    for(size_t i=0;i+8<b.size();++i) {
        int size1=frameSize(&b[i]);
        if(!size1) continue;
        // A complete one-frame clip must also pass the Media Foundation decoder.
        if(i||start+size1!=size) {
            if(i+size1+4>b.size()) continue;
            int size2=frameSize(&b[i+size1]);
            if(!size2||i+size1+size2>b.size()||b[i+1]/2!=b[i+size1+1]/2) continue;
        }
        static constexpr int hz[]{44100,48000,32000};
        int version=(b[i+1]>>3)&3;
        frameSamples=version==3?1152:576;
        frameRate=hz[(b[i+2]>>2)&3]>>(version==3?0:version==2?1:2);
        return;
    }
    throw badAudio;
}
void File::validateAudio() {
    if(format==Format::Mp3) { validateMp3(); return; }
    audioStart=0;
    if(format==Format::Aac||format==Format::Flac) {
        // Permit leading ID3 tags and bounded padding, never scan for arbitrary sync bytes.
        for(int i=0;i<maxTags;++i) {
            auto len=id3size(read(audioStart,10));
            if(!len) break;
            if(audioStart+len>=size) throw Error{L"음원 앞의 ID3 태그 길이가 잘못되었습니다."};
            audioStart+=len;
        }
        for(int i=0;i<16;++i) {
            auto bytes=read(audioStart,65536);
            auto p=std::find_if(bytes.begin(),bytes.end(),[](BYTE c){return c!=0;});
            audioStart+=p-bytes.begin();
            if(p!=bytes.end()||bytes.empty()) break;
        }
    }
    auto b=read(audioStart,512);
    auto is=[&](size_t p,const char* name) {return p+4<=b.size()&&!memcmp(&b[p],name,4);};
    switch(format) {
    case Format::Flac:
        if(is(0,"fLaC")&&b.size()>=42&&(b[4]&127)==0&&be(&b[5],3)==34) {
            int bits=((b[20]&1)<<4)+(b[21]>>4)+1;
            if(bits==16||bits==24) return;
            throw Error{L"16·24비트 FLAC만 지원합니다."};
        }
        break;
    case Format::Wav: if(is(0,"RIFF")&&is(8,"WAVE")) return; break;
    case Format::M4a: if(is(4,"ftyp")) return; break;
    case Format::Aac:
        if(b.size()>=7&&b[0]==255&&(b[1]&246)==240&&(b[2]>>6)==1) return;
        throw Error{L"ADTS 형식의 AAC-LC 음원을 선택하세요."};
    case Format::Ogg: case Format::Opus:
        if(is(0,"OggS")&&b.size()>=28&&b[4]==0&&(b[5]&2)) {
            size_t p=27+b[26];
            if(p+16>b.size()) break;
            opus=!memcmp(&b[p],"OpusHead",8);
            if(opus||(format==Format::Ogg&&!memcmp(&b[p],"\x01vorbis",7))) return;
        }
        break;
    default: break;
    }
    throw Error{L"확장자와 실제 오디오 형식이 다르거나 파일이 손상되었습니다."};
}
void Metadata::offer(Words candidate) {
    if(duration>0) {
        for(auto& l:candidate.lines) if(l.ms>=duration) l.ms=-1;
        std::erase_if(candidate.times,[&](Id ms){return ms>=duration;});
    }
    if(std::none_of(candidate.lines.begin(),candidate.lines.end(),[](const auto& l){return !l.text.empty();})) return;
    if(words.lines.empty()||(words.times.empty()&&!candidate.times.empty())) words=move(candidate);
}
namespace {
Str cleanField(Str s) {
    // Accept trailing padding only. Do not join fragments around an embedded NUL.
    auto end=s.find_last_not_of(L" \r\n\t\0",Str::npos,5);
    if(end==Str::npos) return {};
    s.resize(end+1);
    return trim(move(s));
}
}
void Metadata::field(Str key,Str value) {
    key=lower(cleanField(move(key))); value=cleanField(move(value));
    if(value.empty()||value.find(L'\0')!=Str::npos) return;
    if(wantWords&&(key==L"lyrics"||key==L"uslt"||key==L"unsyncedlyrics"||key==L"syncedlyrics"||
        key==L"unsynced lyrics"||key==L"synced lyrics"||key==L"unsynced_lyrics")) {
        if(!words.times.empty()||value.size()>MiB) return;
        try {
            offer(parseWords(value,true));
        } catch(const Error&) {}
    }
    if(wantGain&&(key==L"replaygain_track_gain"||key==L"replaygain_track_peak")) {
        bool level=key.ends_with(L"_gain");
        if(level&&lower(value).ends_with(L"db")) value=trim(value.substr(0,value.size()-2));
        if(value.empty()||value.size()>40||value.find_first_not_of(L"0123456789+-.")!=Str::npos) return;
        std::string s;
        for(wchar_t c:value) s.push_back(char(c));
        double n=0;
        auto last=s.data()+s.size();
        if(s[0]=='+'&&(s.size()==1||s[1]=='-')) return;
        auto result=std::from_chars(s.data()+(s[0]=='+'),last,n,std::chars_format::fixed);
        if(result.ec!=std::errc{}||result.ptr!=last||!std::isfinite(n)) return;
        if(level&&n>=-60&&n<=30) gain.db=n;
        if(!level&&n>0&&n<=16) gain.peak=n;
    }
    if(!track) return;
    if(value.size()>4096) value.resize(IS_HIGH_SURROGATE(value[4095])?4095:4096);
    for(auto& c:value) if(c<32) c=L' ';
    if(key==L"title") track->title=value;
    if(key==L"artist") track->artist=value;
    if(key==L"album") track->album=value;
    if(key==L"tracknumber") track->number=_wtoi(value.substr(0,6).c_str());
    if(key==L"discnumber") track->disk=_wtoi(value.substr(0,6).c_str());
}
namespace {
void takePicture(Metadata& m,const BYTE* bytes,size_t length) {
    if(!m.art.empty()||length<8||length>8*MiB) return;
    if(!memcmp(bytes,"\x89PNG\r\n\x1a\n",8)||!memcmp(bytes,"\xff\xd8\xff",3))
        m.art.assign(bytes,bytes+length);
}
void picture(Metadata& m,const Bytes& b) {
    if(b.size()<32||!m.art.empty()) return;
    size_t p=4;
    for(int i=0;i<2;++i) {
        if(p+4>b.size()) return;
        p+=4+size_t(be(&b[p],4));
    }
    if(p+20>b.size()) return;
    size_t len=be(&b[p+16],4); p+=20;
    if(len<=b.size()-p) takePicture(m,b.data()+p,len);
}
unsigned le(const BYTE* p) { unsigned n; memcpy(&n,p,4); return n; }
void flac(File& f,Metadata& m) {
    Id pos=f.audioStart+4;
    size_t scanBudget=32*MiB;
    for(int i=0;i<4096;++i) {
        auto h=f.read(pos,4);
        if(h.size()!=4) break;
        size_t len=be(&h[1],3);
        int type=h[0]&127;
        pos+=4;
        if(pos+Id(len)>f.size) break;
        if(len<=scanBudget) {
            if(type==6&&m.wantArt&&len<=8*MiB+4096) {
                scanBudget-=len;
                picture(m,f.read(pos,len));
            }
            if(type==4&&len>=8) {
                scanBudget-=len;
                auto b=f.read(pos,len);
                size_t p=4+size_t(le(b.data()));
                if(p+4>b.size()) break;
                auto count=min(4096u,le(&b[p])); p+=4;
                for(unsigned j=0;j<count&&p+4<=len;++j) {
                    auto n=le(&b[p]); p+=4;
                    if(p+n>len) break;
                    m.comment(reinterpret_cast<const char*>(b.data()+p),n); p+=n;
                }
            }
        }
        pos+=len;
        if(h[0]&128) break;
    }
}
// Iterate only known local iTunes metadata boxes. Limit both nesting and work.
struct Atom { Id body,end; std::string key; };
template<class Fn> void atoms(File& f,Id pos,Id end,int& budget,Fn visit) {
    while(pos<=end-8&&budget-->0) {
        auto h=f.read(pos,16);
        Id n=be(h.data(),4), header=8;
        if(n==1) {
            if(h.size()<16||h[8]>=128) break;
            n=Id(be(&h[8],4))*4294967296LL+be(&h[12],4); header=16;
        } else if(!n) n=end-pos;
        if(n<header||n>end-pos) break;
        visit(Atom{pos+header,pos+n,std::string(reinterpret_cast<char*>(&h[4]),4)});
        pos+=n;
    }
}
void mp4(File& f,Metadata& m,Id pos,Id end,int& budget,int depth=0) {
    if(depth>4) return;
    atoms(f,pos,end,budget,[&](const Atom& a) {
        if(a.key=="moov"||a.key=="udta"||a.key=="meta")
            mp4(f,m,a.body+(a.key=="meta"?4:0),a.end,budget,depth+1);
        if(a.key!="ilst") return;
        atoms(f,a.body,a.end,budget,[&](const Atom& item) {
            Str key;
            if(item.key=="\251nam") key=L"title";
            else if(item.key=="\251ART") key=L"artist";
            else if(item.key=="\251alb") key=L"album";
            else if(item.key=="\251lyr"&&m.wantWords) key=L"lyrics";
            else if(item.key=="trkn") key=L"tracknumber";
            else if(item.key=="disk") key=L"discnumber";
            else if(item.key=="covr"&&m.wantArt) key=L"picture";
            else if(item.key!="----") return;
            atoms(f,item.body,item.end,budget,[&](const Atom& a2) {
                Id len=a2.end-a2.body;
                if(len<=4||len>Id(m.remaining)) return;
                if(a2.key=="name"&&item.key=="----"&&len<256) {
                    auto b=f.read(a2.body+4,size_t(len-4));
                    key=lower(cleanField(decode(b.data(),b.size(),65001)));
                }
                if(a2.key!="data"||len<=8||key.empty()) return;
                bool art=m.wantArt&&item.key=="covr";
                if(m.wantArt!=art) return;
                if(len-8>Id(art?8*MiB:m.wantWords?MiB:16384)) return;
                auto b=f.read(a2.body,size_t(len)); m.remaining-=b.size();
                if(art) takePicture(m,b.data()+8,b.size()-8);
                else if((item.key=="trkn"||item.key=="disk")&&len>=12) m.field(key,to_wstring(be(&b[10],2)));
                else m.field(key,decode(&b[8],b.size()-8,b[3]==2?1201:65001));
            });
        });
    });
}
void metadata(File& f,Metadata& m) {
    int budget=8192;
    switch(f.format) {
    case Format::Mp3: case Format::Aac: id3(f,m); break;
    case Format::Flac:
        if(f.audioStart) id3(f,m);
        flac(f,m); break;
    case Format::Ogg: case Format::Opus: OggAudio(f).metadata(m); break;
    case Format::M4a: mp4(f,m,0,f.size,budget); break;
    default: break;
    }
}
}
void Metadata::comment(const char* bytes,int count) {
    if(count<=0) return;
    auto p=reinterpret_cast<const BYTE*>(bytes);
    auto eq=std::find(p,p+min(128,count),'=');
    if(eq==p+min(128,count)) return;
    auto key=lower(decode(p,eq-p,65001));
    ++eq;
    size_t n=p+count-eq;
    const bool pictureField=key==L"metadata_block_picture";
    if(wantArt!=pictureField||size_t(count)>remaining) return;
    if(n>(pictureField?12*MiB:wantWords?MiB:16384)) return;
    remaining-=count;
    if(pictureField&&n&&art.empty()) {
        Bytes b(n); DWORD size=DWORD(n);
        if(CryptStringToBinaryA(reinterpret_cast<const char*>(eq),size,CRYPT_STRING_BASE64,b.data(),&size,nullptr,nullptr)) {
            b.resize(size); picture(*this,b);
        }
    } else if(!pictureField) field(key,decode(eq,n,65001));
}
GainInfo trackGain(File& f) {
    Metadata m; m.wantGain=true;
    try { metadata(f,m); } catch(const Error&) { return {}; }
    return m.gain;
}
Words embeddedWords(const Track& t) {
    File f(t.path);
    if(!f.same(t)) return {};
    f.validateAudio();
    Metadata m; m.wantWords=true; m.duration=t.ms;
    metadata(f,m);
    return move(m.words);
}
Track inspect(const Str& path) {
    auto file=std::make_shared<File>(path);
    file->validateAudio();
    Track t; t.path=path; t.fileId=file->key; t.size=file->size; t.stamp=file->stamp;
    Metadata m; m.track=&t; metadata(*file,m);
    if(t.title.empty()) { auto n=nameOf(path); t.title=n.substr(0,n.find_last_of(L'.')); }
    t.ms=probe(file);
    return t;
}
Art cover(const Track& t,UINT size) {
    File f(t.path); if(!f.same(t)) return {};
    f.validateAudio();
    Metadata m; m.wantArt=true; metadata(f,m);
    return decodeImage(m.art,size);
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
    return parseWords(s,lrc);
}
Words parseWords(const Str& s,bool lrc) {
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
