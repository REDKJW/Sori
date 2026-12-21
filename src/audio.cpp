#include "model.h"
#include "tempo.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propvarutil.h>
#include <chrono>
#include <cmath>

namespace sori {
namespace {
constexpr auto bad=L"MP3를 디코딩할 수 없습니다.";
constexpr auto noDevice=L"출력 장치를 확인한 뒤 설정에서 장치를 선택하세요.";
// Media Foundation only sees this seekable read-only stream. It never resolves a path or URL.
class Stream final : public IStream {
    std::atomic<ULONG> refs=1;
    std::shared_ptr<File> file;
    Id cursor=0;
    std::mutex guard;
public:
    explicit Stream(std::shared_ptr<File> f):file(move(f)){}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** p) override {
        if(!p) return E_POINTER;
        *p=nullptr;
        if(iid==IID_IUnknown||iid==IID_IStream||iid==IID_ISequentialStream) {
            *p=static_cast<IStream*>(this); AddRef(); return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { ULONG n=--refs; if(!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE Read(void* p,ULONG cb,ULONG* count) override {
        std::lock_guard lock(guard);
        if(count) *count=0;
        LARGE_INTEGER off{}; off.QuadPart=cursor; DWORD n=0;
        if(!SetFilePointerEx(file->h,off,nullptr,FILE_BEGIN)||!ReadFile(file->h,p,cb,&n,nullptr)) return STG_E_READFAULT;
        if(count) *count=n;
        cursor+=n;
        return n==cb?S_OK:S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER off,DWORD from,ULARGE_INTEGER* out) override {
        std::lock_guard lock(guard);
        if(from>STREAM_SEEK_END) return STG_E_INVALIDFUNCTION;
        Id base=from==STREAM_SEEK_SET?0:from==STREAM_SEEK_CUR?cursor:file->size;
        if(off.QuadPart < -base||off.QuadPart>LLONG_MAX-base) return STG_E_SEEKERROR;
        cursor=base+off.QuadPart;
        if(out) out->QuadPart=cursor;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Stat(STATSTG* s,DWORD) override {
        if(!s) return E_POINTER;
        *s={}; s->type=STGTY_STREAM; s->cbSize.QuadPart=file->size; s->grfMode=STGM_READ;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Write(const void*,ULONG,ULONG*) override { return STG_E_ACCESSDENIED; }
    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER) override { return STG_E_ACCESSDENIED; }
    HRESULT STDMETHODCALLTYPE CopyTo(IStream*,ULARGE_INTEGER,ULARGE_INTEGER*,ULARGE_INTEGER*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Revert() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER,ULARGE_INTEGER,DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER,ULARGE_INTEGER,DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Clone(IStream**) override { return E_NOTIMPL; }
};
struct Decoder {
    ComPtr<IMFSourceReader> reader;
    WAVEFORMATEX format{};
    Id duration=0, target=0;
    vector<short> data;
    size_t used=0;
    bool end=false;
    static constexpr DWORD audio=DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    Decoder(const std::shared_ptr<File>& f,Id from) {
        ComPtr<IStream> stream; stream.Attach(new Stream(f));
        ComPtr<IMFByteStream> bytes;
        check(MFCreateMFByteStreamOnStream(stream.Get(),&bytes),bad);
        ComPtr<IMFAttributes> attrs;
        if(SUCCEEDED(bytes.As(&attrs))) attrs->SetString(MF_BYTESTREAM_CONTENT_TYPE,L"audio/mpeg");
        check(MFCreateSourceReaderFromByteStream(bytes.Get(),nullptr,&reader),bad);
        ComPtr<IMFMediaType> type,native;
        check(reader->GetNativeMediaType(audio,0,&native),bad);
        GUID codec{};
        if(FAILED(native->GetGUID(MF_MT_SUBTYPE,&codec))||codec!=MFAudioFormat_MP3) throw Error{bad};
        check(MFCreateMediaType(&type),bad);
        type->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio);
        type->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_PCM);
        check(reader->SetCurrentMediaType(audio,nullptr,type.Get()),bad);
        ComPtr<IMFMediaType> actual;
        check(reader->GetCurrentMediaType(audio,&actual),bad);
        WAVEFORMATEX* wave=nullptr; UINT32 size=0;
        check(MFCreateWaveFormatExFromMFMediaType(actual.Get(),&wave,&size),bad);
        format=*wave; CoTaskMemFree(wave);
        if(format.wBitsPerSample!=16||format.nChannels<1||format.nChannels>2||
           !format.nSamplesPerSec || format.nBlockAlign!=2*format.nChannels) throw Error{bad};
        format.wFormatTag=WAVE_FORMAT_PCM; format.cbSize=0;
        PROPVARIANT v{};
        if(SUCCEEDED(reader->GetPresentationAttribute(DWORD(MF_SOURCE_READER_MEDIASOURCE),MF_PD_DURATION,&v))) {
            if(v.vt==VT_UI8) duration=Id(v.uhVal.QuadPart/10000);
            PropVariantClear(&v);
        }
        if(from>0) seek(from);
    }
    void seek(Id from) {
        data.clear(); used=0; end=false;
        target=from*10000;
        PROPVARIANT v{};
        v.vt=VT_I8; v.hVal.QuadPart=max(0LL,target-2000000);
        check(reader->SetCurrentPosition(GUID_NULL,v),L"이 위치로 이동할 수 없습니다.");
    }
    bool refill() {
        if(used<data.size()) return true;
        for(int attempt=0;!end&&attempt<8192;++attempt) {
            DWORD flags=0; LONGLONG stamp=0;
            ComPtr<IMFSample> sample;
            check(reader->ReadSample(audio,0,nullptr,&flags,&stamp,&sample),bad);
            if(flags&(MF_SOURCE_READERF_ERROR|MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)) throw Error{bad};
            end=(flags&MF_SOURCE_READERF_ENDOFSTREAM)!=0;
            if(!sample) continue;
            ComPtr<IMFMediaBuffer> buf;
            check(sample->ConvertToContiguousBuffer(&buf),bad);
            DWORD n=0;
            check(buf->GetCurrentLength(&n),bad);
            if(n>8*1024*1024||n%format.nBlockAlign) throw Error{bad};
            data.resize(n/2); used=0;
            BYTE* p=nullptr;
            check(buf->Lock(&p,nullptr,nullptr),bad);
            if(n) memcpy(data.data(),p,n);
            buf->Unlock();
            if(target>0 && stamp<target) {
                Id skip=(target-stamp)*format.nSamplesPerSec/10000000;
                used=size_t(min(skip,Id(n/format.nBlockAlign)))*format.nChannels;
            }
            if(used<data.size()) { target=0; return true; }
        }
        if(!end) throw Error{bad};
        return false;
    }
};
// End each buffer at B, even when B is inside an MP3 packet. Reuse the
// unscaled PCM for short segments so wraps need neither I/O nor a new device.
struct PlaybackSource {
    Decoder& d;
    Segment loop;
    Id from,frames=0,offset=0,cursor=0;
    vector<short> cache;
    bool cacheable=false,replay=false;
    Id frameAt(Id ms) const {
        Id rate=d.format.nSamplesPerSec;
        return ms/1000*rate+ms%1000*rate/1000;
    }
    PlaybackSource(Decoder& decoder,Id start,Segment segment):d(decoder),loop(segment),from(start) {
        if(!loop.active()) return;
        frames=max(1LL,frameAt(loop.b)-frameAt(loop.a));
        cursor=offset=clamp(frameAt(from)-frameAt(loop.a),0LL,frames-1);
        cacheable=frames<=16*1024*1024/d.format.nBlockAlign;
        if(cacheable) cache.reserve(size_t(frames)*d.format.nChannels);
    }
    bool refill() {
        if(!frames) return d.refill();
        if(replay) {
            if(cursor==frames) cursor=0;
            return true;
        }
        if(cursor<frames&&d.refill()) return true;
        // Duration metadata may overestimate the playable tail of a file.
        if(!cursor) throw Error{bad};
        frames=cursor;
        cursor=0;
        if(Id(cache.size()/d.format.nChannels)==frames) replay=true;
        else {
            d.seek(loop.a);
            if(!d.refill()) throw Error{bad};
        }
        return true;
    }
    const short* consume(UINT32& n) {
        const auto channels=d.format.nChannels;
        if(frames) n=UINT32(min(Id(n),frames-cursor));
        if(replay) {
            auto p=cache.data()+size_t(cursor)*channels;
            cursor+=n;
            return p;
        }
        n=min(n,UINT32((d.data.size()-d.used)/channels));
        auto p=d.data.data()+d.used;
        // On resume inside a loop, cache only from the next complete pass.
        if(cacheable&&cache.size()==size_t(cursor)*channels) cache.insert(cache.end(),p,p+n*channels);
        d.used+=n*channels;
        if(frames) cursor+=n;
        return p;
    }
    Id position(Id played) const {
        if(!frames) return from+played*1000/d.format.nSamplesPerSec;
        return loop.a+((offset+played)%frames)*1000/d.format.nSamplesPerSec;
    }
};
struct Disconnected {};
void output(HRESULT hr) { if(FAILED(hr)) throw Disconnected{}; }
ComPtr<IMMDeviceEnumerator> enumerator() {
    ComPtr<IMMDeviceEnumerator> en;
    output(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&en)));
    return en;
}
Str deviceId(IMMDevice* dev) {
    LPWSTR id=nullptr; output(dev->GetId(&id));
    Str s(id); CoTaskMemFree(id); return s;
}
}
vector<Device> devices() {
    vector<Device> result;
    try {
        auto en=enumerator();
        ComPtr<IMMDevice> def;
        Str system;
        if(SUCCEEDED(en->GetDefaultAudioEndpoint(eRender,eMultimedia,&def))) system=deviceId(def.Get());
        ComPtr<IMMDeviceCollection> all;
        output(en->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&all));
        UINT count=0; output(all->GetCount(&count));
        for(UINT i=0;i<count;++i) {
            ComPtr<IMMDevice> d; ComPtr<IPropertyStore> store;
            if(FAILED(all->Item(i,&d))||FAILED(d->OpenPropertyStore(STGM_READ,&store))) continue;
            PROPVARIANT value{};
            if(SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName,&value))&&value.vt==VT_LPWSTR) {
                Device item{deviceId(d.Get()),value.pwszVal};
                if(item.id==system) result.insert(result.begin(),item); else result.push_back(item);
            }
            PropVariantClear(&value);
        }
    } catch(const Disconnected&) {}
    return result;
}
Id probe(const std::shared_ptr<File>& file) {
    Decoder d(file,0);
    if(!d.refill()) throw Error{bad};
    return d.duration;
}
Player::Player() { thread=std::thread([this]{run();}); }
Player::~Player() {
    { std::lock_guard lock(mutex); quitting=true; ++epoch; }
    wake.notify_one(); thread.join();
}
void Player::stop() {
    std::lock_guard lock(mutex);
    ++epoch; pending.reset(); events.clear();
    wake.notify_one();
}
void Player::play(const Track& t,const Str& dev,Id from,Segment segment,int rateIndex) {
    std::lock_guard lock(mutex);
    ++epoch; events.clear(); position=from;
    pending=Request{epoch,t,dev,from,segment,playbackRates[rateIndex].percent};
    wake.notify_one();
}
void Player::post(Event e) {
    std::lock_guard lock(mutex);
    if(epoch==e.generation) events.push_back(move(e));
}
std::optional<Event> Player::pop() {
    std::lock_guard lock(mutex);
    if(events.empty()) return {};
    auto e=move(events.front()); events.pop_front();
    return e;
}
void Player::run() {
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    while(true) {
        std::unique_lock lock(mutex);
        wake.wait(lock,[this]{return quitting||pending.has_value();});
        if(quitting) break;
        auto r=move(*pending); pending.reset(); lock.unlock();
        try { render(r); }
        catch(const Disconnected&) { post({Event::Detached,r.gen,noDevice}); }
        catch(const Error& e) { post({Event::Failed,r.gen,e.why}); }
        catch(...) { post({Event::Failed,r.gen,bad}); }
    }
    CoUninitialize();
}
void Player::render(const Request& r) {
    auto file=std::make_shared<File>(r.song.path);
    if(!file->same(r.song)) throw Error{L"파일이 바뀌었습니다. 곡 메뉴에서 다시 연결하세요."};
    file->validateMp3();
    Decoder d(file,r.from);
    if(epoch!=r.gen) return;
    PlaybackSource source(d,r.from,r.segment);
    TempoSource tempo(source,d.format.nSamplesPerSec,d.format.nChannels,r.percent);
    if(!tempo.refill()) {
        if(r.from) {post({Event::Ended,r.gen,{}}); return;}
        throw Error{bad};
    }
    ComPtr<IMMDevice> dev;
    auto en=enumerator();
    if(r.device.empty()) throw Disconnected{};
    output(en->GetDevice(r.device.c_str(),&dev));
    ComPtr<IAudioClient> client;
    output(dev->Activate(__uuidof(IAudioClient),CLSCTX_INPROC_SERVER,nullptr,&client));
    output(client->Initialize(AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM|AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY|AUDCLNT_STREAMFLAGS_NOPERSIST,
        800000,0,&d.format,nullptr));
    ComPtr<IAudioRenderClient> sink;
    output(client->GetService(IID_PPV_ARGS(&sink)));
    UINT32 capacity=0; output(client->GetBufferSize(&capacity));
    Id written=0;
    auto channels=d.format.nChannels;
    bool started=false;
    ULONGLONG nextDeviceCheck=0;
    struct Stop { IAudioClient* client; ~Stop(){ client->Stop(); client->Reset(); } } stop{client.Get()};
    while(epoch==r.gen) {
        if(GetTickCount64()>=nextDeviceCheck) {
            DWORD state=0;
            output(dev->GetState(&state));
            if(state!=DEVICE_STATE_ACTIVE) throw Disconnected{};
            nextDeviceCheck=GetTickCount64()+100;
        }
        UINT32 padding=0;
        output(client->GetCurrentPadding(&padding));
        {
            std::lock_guard lock(mutex);
            if(epoch!=r.gen) return;
            position=source.position(tempo.mediaFrames(max(0LL,written-padding)));
        }
        if(padding<capacity && tempo.refill()) {
            UINT32 n=capacity-padding;
            const short* input=tempo.consume(n);
            BYTE* raw=nullptr;
            output(sink->GetBuffer(n,&raw));
            auto out=reinterpret_cast<short*>(raw);
            int level=gain.load();
            for(UINT32 i=0;i<n*channels;++i) out[i]=short(int(input[i])*level/100);
            output(sink->ReleaseBuffer(n,level?0:AUDCLNT_BUFFERFLAGS_SILENT));
            written+=n;
            if(!started) {
                { std::lock_guard lock(mutex); if(epoch!=r.gen) return; output(client->Start()); }
                started=true; post({Event::Started,r.gen,{}});
            }
            continue;
        }
        if(!padding&&d.end) { post({Event::Ended,r.gen,{}}); return; }
        std::unique_lock lock(mutex);
        wake.wait_for(lock,std::chrono::milliseconds(5),[&]{return epoch!=r.gen;});
    }
}
}
