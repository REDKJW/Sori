#include "decoder.h"
#include "tempo.h"
#include "effects.h"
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
using audio_detail::bad;
using audio_detail::Decoder;
constexpr auto noDevice=L"출력 장치를 확인한 뒤 설정에서 장치를 선택하세요.";
// End each buffer at B, even when B is inside an MP3 packet. Reuse the
// unscaled PCM for short segments so wraps need neither I/O nor a new device.
struct PlaybackSource {
    Decoder& d;
    Segment loop;
    Id from,frames=0,offset=0,cursor=0;
    vector<short> cache;
    bool cacheable=false,replay=false,consumed=false;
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
        // If a resumed seek landed beyond the real PCM end, no partial
        // pass was heard. Try A once, then measure the playable length.
        if(!consumed&&offset) {
            cursor=offset=0;
            d.seek(loop.a);
            if(!d.refill()) throw Error{bad};
            return true;
        }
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
        if(frames) {cursor+=n; consumed=true;}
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
    file->validateAudio();
    auto tag=trackGain(*file);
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
    Effects fx(d.format.nSamplesPerSec,d.format.nChannels,tag);
    Id lastPass=0;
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
            const int mode=effects.load();
            if(!source.frames||!mode) fx.process(input,out,n,level,mode);
            else {
                // Tempo can deliver samples from both sides of a wrap at once.
                auto pass=[&](UINT32 i){return (source.offset+tempo.mediaFrames(written+i))/source.frames;};
                for(UINT32 i=0;i<n;) {
                    Id k=pass(i);
                    if(k!=lastPass) { fx.reset(); lastPass=k; }
                    UINT32 j=i+1;
                    while(j<n&&pass(j)==k) ++j;
                    auto start=i*d.format.nChannels;
                    fx.process(input+start,out+start,j-i,level,mode);
                    i=j;
                }
            }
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
