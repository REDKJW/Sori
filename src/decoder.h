#pragma once
#include "media.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#include <mmreg.h>

namespace sori::audio_detail {
inline constexpr auto bad=L"오디오를 디코딩할 수 없습니다.";
// Media Foundation only sees this seekable read-only stream. It never resolves a path or URL.
class Stream final : public IStream {
    std::atomic<ULONG> refs=1;
    std::shared_ptr<File> file;
    Id cursor=0,origin=0;
    std::mutex guard;
public:
    Stream(std::shared_ptr<File> f,Id start):file(move(f)),origin(start){}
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
        if(cursor>=file->size-origin) return cb?S_FALSE:S_OK;
        std::lock_guard fileLock(file->streamGuard);
        LARGE_INTEGER off{}; off.QuadPart=origin+cursor; DWORD n=0;
        if(!SetFilePointerEx(file->h,off,nullptr,FILE_BEGIN)||!ReadFile(file->h,p,cb,&n,nullptr)) return STG_E_READFAULT;
        if(count) *count=n;
        cursor+=n;
        return n==cb?S_OK:S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER off,DWORD from,ULARGE_INTEGER* out) override {
        std::lock_guard lock(guard);
        if(from>STREAM_SEEK_END) return STG_E_INVALIDFUNCTION;
        Id base=from==STREAM_SEEK_SET?0:from==STREAM_SEEK_CUR?cursor:file->size-origin;
        if(off.QuadPart < -base||off.QuadPart>LLONG_MAX-base) return STG_E_SEEKERROR;
        cursor=base+off.QuadPart;
        if(out) out->QuadPart=cursor;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Stat(STATSTG* s,DWORD) override {
        if(!s) return E_POINTER;
        *s={}; s->type=STGTY_STREAM; s->cbSize.QuadPart=file->size-origin; s->grfMode=STGM_READ;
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
// The MF duration and seek timestamps for raw ADTS can be bitrate estimates.
// Keep sparse byte offsets and count decoded frames from a nearby packet boundary.
struct AdtsIndex {
    static constexpr Id block=64*1024;
    Id samples=0,bytes=0,stamp=0,start=0;
    int rate=0;
    Str key;
    vector<Id> offsets;
    static std::shared_ptr<const AdtsIndex> scan(File& f) {
        static thread_local std::shared_ptr<AdtsIndex> cache;
        if(cache&&cache->key==f.key&&cache->bytes==f.size&&cache->stamp==f.stamp&&cache->start==f.audioStart)
            return cache;
        auto index=std::make_shared<AdtsIndex>();
        index->key=f.key;index->bytes=f.size;index->stamp=f.stamp;index->start=f.audioStart;
        static constexpr int rates[]{96000,88200,64000,48000,44100,32000,24000,22050,16000,12000,11025,8000,7350};
        Id pos=f.audioStart,base=pos;
        Bytes chunk;
        while(pos<f.size) {
            if(pos-base+7>Id(chunk.size())) {
                base=pos; chunk=f.read(pos,128*1024);
                if(chunk.size()<7) return {};
            }
            auto h=chunk.data()+size_t(pos-base);
            if(f.size-pos==128&&!memcmp(h,"TAG",3)) break;
            int rateIndex=(h[2]>>2)&15;
            int size=((h[3]&3)<<11)|(h[4]<<3)|(h[5]>>5);
            if(h[0]!=255||(h[1]&246)!=240||(h[2]>>6)!=1||rateIndex>=int(std::size(rates))||
               (h[6]&3)||size<=(h[1]&1?7:9)||size>f.size-pos) return {};
            if(index->rate&&index->rate!=rates[rateIndex]) return {};
            index->rate=rates[rateIndex];
            if(index->samples%block==0) {
                if(index->offsets.size()>=262144) return {};
                index->offsets.push_back(pos);
            }
            index->samples+=1024;
            pos+=size;
        }
        if(index->offsets.empty()) return {};
        cache=index;
        return index;
    }
};
struct Decoder {
    std::shared_ptr<File> sourceFile;
    std::shared_ptr<const AdtsIndex> adts;
    Id skipFrames=0;
    ComPtr<IMFSourceReader> reader;
    WAVEFORMATEX format{};
    std::unique_ptr<OggAudio> ogg;
    unsigned stride=2;
    Id duration=0, target=0;
    vector<short> data;
    size_t used=0;
    bool end=false;
    static constexpr DWORD audio=DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    Decoder(const std::shared_ptr<File>& f,Id from):sourceFile(f) {
        auto kind=f->format;
        if(kind==Format::Ogg||kind==Format::Opus) {
            ogg=std::make_unique<OggAudio>(*f);
            WORD ch=WORD(ogg->channels);
            DWORD rate=ogg->rate;
            format={WAVE_FORMAT_PCM,ch,rate,rate*2*ch,WORD(2*ch),16,0};
            duration=ogg->frames*1000/rate;
            if(from>0) seek(from);
            return;
        }
        if(kind==Format::Aac) adts=AdtsIndex::scan(*f);
        openReader(from);
    }
    void openReader(Id from) {
        auto& f=sourceFile;
        auto kind=f->format;
        Id origin=f->audioStart;
        if(adts) {
            Id goal=clamp(from,0LL,adts->samples*1000/adts->rate)*adts->rate/1000;
            // Leave at least 8 packets for AAC filter-bank priming.
            Id slot=max(0LL,goal-8192)/AdtsIndex::block;
            origin=adts->offsets[size_t(slot)];
            skipFrames=goal-slot*AdtsIndex::block;
        }
        reader.Reset();
        auto mime=L"audio/mpeg";
        GUID expected=MFAudioFormat_MP3;
        if(kind==Format::Wav) { mime=L"audio/wav"; expected=MFAudioFormat_PCM; }
        if(kind==Format::Flac) { mime=L"audio/flac"; expected=MFAudioFormat_FLAC; }
        if(kind==Format::M4a||kind==Format::Aac) {
            mime=kind==Format::M4a?L"audio/mp4":L"audio/aac"; expected=MFAudioFormat_AAC;
        }
        ComPtr<IStream> stream; stream.Attach(new Stream(f,origin));
        ComPtr<IMFByteStream> bytes;
        check(MFCreateMFByteStreamOnStream(stream.Get(),&bytes),bad);
        ComPtr<IMFAttributes> attrs;
        if(SUCCEEDED(bytes.As(&attrs))) attrs->SetString(MF_BYTESTREAM_CONTENT_TYPE,mime);
        check(MFCreateSourceReaderFromByteStream(bytes.Get(),nullptr,&reader),bad);
        ComPtr<IMFMediaType> type,native;
        check(reader->GetNativeMediaType(audio,0,&native),bad);
        GUID codec{};
        if(FAILED(native->GetGUID(MF_MT_SUBTYPE,&codec))||codec!=expected)
            throw Error{L"지원하지 않는 코덱입니다. M4A는 AAC, WAV는 16비트 PCM만 지원합니다."};
        ComPtr<IMFMediaType> video;
        if(kind==Format::M4a&&SUCCEEDED(reader->GetNativeMediaType(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM),0,&video)))
            throw Error{L"비디오가 없는 M4A 음원을 선택하세요."};
        if(kind==Format::Wav&&MFGetAttributeUINT32(native.Get(),MF_MT_AUDIO_BITS_PER_SAMPLE,0)!=16)
            throw Error{L"16비트 PCM WAV만 지원합니다."};
        check(MFCreateMediaType(&type),bad);
        type->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio);
        type->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_PCM);
        check(reader->SetCurrentMediaType(audio,nullptr,type.Get()),bad);
        ComPtr<IMFMediaType> actual;
        check(reader->GetCurrentMediaType(audio,&actual),bad);
        WAVEFORMATEX* wave=nullptr; UINT32 size=0;
        check(MFCreateWaveFormatExFromMFMediaType(actual.Get(),&wave,&size),bad);
        format=*wave; CoTaskMemFree(wave);
        if(kind==Format::Flac&&format.wBitsPerSample==24) stride=3;
        if(format.wBitsPerSample!=stride*8||format.nChannels<1||format.nChannels>2||
           format.nSamplesPerSec<8000||format.nSamplesPerSec>192000||format.nBlockAlign!=stride*format.nChannels)
            throw Error{L"지원하지 않는 채널 수, 정밀도 또는 표본화 주파수입니다."};
        format.wBitsPerSample=16; format.nBlockAlign=WORD(2*format.nChannels);
        format.nAvgBytesPerSec=format.nSamplesPerSec*format.nBlockAlign;
        format.wFormatTag=WAVE_FORMAT_PCM; format.cbSize=0;
        if(adts) {
            if(format.nSamplesPerSec!=DWORD(adts->rate)) {
                adts.reset();skipFrames=0;
                openReader(from);
                return;
            }
            duration=adts->samples*1000/adts->rate;
            return;
        }
        PROPVARIANT v{};
        if(SUCCEEDED(reader->GetPresentationAttribute(DWORD(MF_SOURCE_READER_MEDIASOURCE),MF_PD_DURATION,&v))) {
            if(v.vt==VT_UI8) duration=Id(v.uhVal.QuadPart/10000);
            PropVariantClear(&v);
        }
        if(from>0) seek(from);
    }
    void seek(Id from) {
        data.clear(); used=0; end=false;
        if(ogg) {ogg->seek(from);return;}
        if(adts) {
            auto previous=format;
            openReader(from);
            if(format.nChannels!=previous.nChannels||format.nSamplesPerSec!=previous.nSamplesPerSec)
                throw Error{bad};
            return;
        }
        target=from*10000;
        PROPVARIANT v{};
        v.vt=VT_I8; v.hVal.QuadPart=max(0LL,target-2000000);
        check(reader->SetCurrentPosition(GUID_NULL,v),L"이 위치로 이동할 수 없습니다.");
    }
    bool refill() {
        if(used<data.size()) return true;
        if(ogg) {
            used=0; end=!ogg->read(data); return !end;
        }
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
            if(n>8*1024*1024||n%(stride*format.nChannels)) throw Error{bad};
            data.resize(n/stride); used=0;
            BYTE* p=nullptr;
            check(buf->Lock(&p,nullptr,nullptr),bad);
            if(stride==3) {
                for(size_t i=0;i<data.size();++i) {
                    const auto s=p+i*3;
                    int pcm=int(s[0])+(int(s[1])<<8)+(int(s[2])<<16);
                    if(pcm&0x800000) pcm-=0x1000000;
                    int rounded=(pcm+(pcm<0?-128:128))/256;
                    data[i]=short(clamp(rounded,-32768,32767));
                }
            } else if(n) memcpy(data.data(),p,n);
            buf->Unlock();
            if(skipFrames) {
                Id skip=min(skipFrames,Id(data.size()/format.nChannels));
                skipFrames-=skip;
                used=size_t(skip)*format.nChannels;
            } else if(target>0 && stamp<target) {
                Id skip=(target-stamp)*format.nSamplesPerSec/10000000;
                used=size_t(min(skip,Id(data.size()/format.nChannels)))*format.nChannels;
            }
            if(used<data.size()) { target=0; return true; }
        }
        if(!end) throw Error{bad};
        return false;
    }
};
}
