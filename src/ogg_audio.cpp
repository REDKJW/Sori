#include "media.h"
#define OV_EXCLUDE_STATIC_CALLBACKS
#include <vorbis/vorbisfile.h>
#include <opusfile.h>
#include <cerrno>

namespace sori {
namespace {
const Error invalid{L"단일 스트림의 모노·스테레오 Ogg Vorbis 또는 Opus 파일을 선택하세요."};
// Both libraries borrow the checked read-only handle. No URL or file-name resolver.
int readBytes(void* ctx,unsigned char* dst,int count) {
    DWORD n=0;
    return count>=0&&ReadFile(static_cast<File*>(ctx)->h,dst,count,&n,nullptr)?int(n):-1;
}
size_t readItems(void* dst,size_t size,size_t count,void* ctx) {
    if(!size||count>INT_MAX/size) return 0;
    int n=readBytes(ctx,static_cast<BYTE*>(dst),int(size*count));
    if(n<0) {errno=EIO;return 0;}
    return size_t(n)/size;
}
int seekBytes(void* ctx,opus_int64 offset,int origin) {
    LARGE_INTEGER pos{}; pos.QuadPart=offset;
    return SetFilePointerEx(static_cast<File*>(ctx)->h,pos,nullptr,origin)?0:-1;
}
opus_int64 tellBytes(void* ctx) {
    LARGE_INTEGER pos{};
    return SetFilePointerEx(static_cast<File*>(ctx)->h,{},&pos,FILE_CURRENT)?pos.QuadPart:-1;
}
long tellVorbis(void* ctx) { return long(tellBytes(ctx)); }
}
struct OggAudio::State {
    OggOpusFile* op=nullptr;
    OggVorbis_File vf{};
    bool opened=false;
    Id cursor=0,silence=0;
    std::deque<vector<short>> pending;
    ~State(){ if(op) op_free(op); if(opened) ov_clear(&vf); }
};
OggAudio::~OggAudio()=default;
OggAudio::OggAudio(File& f):state(std::make_unique<State>()) {
    if(seekBytes(&f,0,SEEK_SET)) throw invalid;
    if(f.opus) {
        const OpusFileCallbacks cb{readBytes,seekBytes,tellBytes,nullptr};
        auto op=state->op=op_open_callbacks(&f,&cb,nullptr,0,nullptr);
        if(!op||op_link_count(op)!=1) throw invalid;
        op_set_gain_offset(op,OP_HEADER_GAIN,0);
        channels=op_channel_count(op,0); rate=48000; frames=op_pcm_total(op,-1);
    } else {
        ov_callbacks cb{readItems,seekBytes,nullptr,tellVorbis};
        auto vf=&state->vf;
        // libvorbisfile's tell callback uses a signed 32-bit long on Windows.
        if(f.size>LONG_MAX||ov_open_callbacks(&f,vf,nullptr,0,cb)) throw invalid;
        state->opened=true;
        auto info=ov_info(vf,0);
        if(!info||ov_streams(vf)!=1) throw invalid;
        channels=info->channels; rate=info->rate; frames=ov_pcm_total(vf,-1);
    }
    if(channels<1||channels>2||rate<8000||rate>192000||frames<=0||frames>LLONG_MAX/1000) throw invalid;
}
void OggAudio::metadata(Metadata& meta) {
    auto scan=[&](const auto* tags){
        if(tags) for(int i=0;i<min(tags->comments,4096)&&meta.remaining;++i)
            meta.comment(tags->user_comments[i],tags->comment_lengths[i]);
    };
    if(state->op) scan(op_tags(state->op,0));
    else scan(ov_comment(&state->vf,0));
}
void OggAudio::seek(Id ms) {
    Id target=min(frames-1,ms*rate/1000);
    state->pending.clear();state->silence=0;state->cursor=target;
    if(state->op?op_pcm_seek(state->op,target):ov_pcm_seek(&state->vf,target))
        throw Error{L"Ogg 오디오를 이 위치로 이동할 수 없습니다."};
}
bool OggAudio::read(vector<short>& samples) {
    auto& s=*state;
    // Fill short, measurable holes with silence to keep track time and lyrics aligned.
    auto fillGap=[&] {
        Id n=min(s.silence,4096LL);
        samples.assign(size_t(n)*channels,0);
        s.silence-=n;s.cursor+=n;
        return true;
    };
    if(s.silence) return fillGap();
    auto deliver=[&] {
        samples=move(s.pending.front());s.pending.pop_front();
        s.cursor+=samples.size()/channels;
        return true;
    };
    if(!s.pending.empty()) return deliver();
    int holes=0;
    Id buffered=0;
    for(int attempt=0;attempt<8192&&holes<=8;++attempt) {
        samples.resize(4096*channels);
        int link=0,n;
        if(s.op) {
            n=op_read(s.op,samples.data(),int(samples.size()),&link);
            if(n==OP_HOLE) {++holes;continue;}
            if(n<0) throw Error{L"Opus 오디오를 읽지 못했습니다."};
            n*=channels;
        } else {
            n=ov_read(&s.vf,reinterpret_cast<char*>(samples.data()),int(samples.size()*2),0,2,1,&link);
            if(n==OV_HOLE) {++holes;continue;}
            if(n<0||n%(2*channels)) throw Error{L"Vorbis 오디오를 읽지 못했습니다."};
            n/=2;
        }
        samples.resize(n);
        if(!holes) {
            s.cursor+=n/channels;
            return n!=0;
        }
        // Vorbis publishes its next granule position at the last packet on the
        // page. Hold at most two seconds of PCM until we know where it starts.
        if(n) {
            buffered+=n/channels;
            s.pending.push_back(move(samples));
        } else if(!buffered) return false;
        Id end=n?(s.op?op_pcm_tell(s.op):ov_pcm_tell(&s.vf)):frames;
        if(end>s.cursor+buffered) {
            auto gap=end-s.cursor-buffered;
            if(gap>5LL*rate) throw Error{L"Ogg 오디오의 누락 구간이 너무 깁니다."};
            s.silence=gap;
            return fillGap();
        }
        if(!n||buffered>=2LL*rate) return deliver();
    }
    throw Error{L"Ogg 오디오의 연속된 누락 구간을 복구하지 못했습니다."};
}
}
