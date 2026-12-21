#pragma once
#include "model.h"

namespace sori {
// Streaming waveform-similarity overlap-add. The synthesis hop is fixed.
// Search around the absolute source position, so phase corrections never
// accumulate into clock drift. The two channels always use the same offset.
template<class Source> class TempoSource {
    Source& input;
    const int channels,percent,hop,radius;
    vector<short> window,tail,block;
    Id first=0,produced=0;
    size_t used=0;
    bool eof=false;
    Id endFrame() const { return first+Id(window.size()/channels); }
    const short* at(Id frame) const { return window.data()+size_t(frame-first)*channels; }
    void load(Id center) {
        Id discard=clamp(center-radius-first,0LL,endFrame()-first);
        window.erase(window.begin(),window.begin()+discard*channels);
        first+=discard;
        // At 3x the next input hop is longer than the matching window.
        // Read that far before deciding whether this is the final block.
        const Id need=center+max(radius+2*hop,hop*percent/100);
        while(!eof&&endFrame()<need) {
            if(!input.refill()) {eof=true;break;}
            UINT32 n=UINT32(need-endFrame());
            auto p=input.consume(n);
            window.insert(window.end(),p,p+n*channels);
        }
    }
    Id match(Id center,int count) const {
        const Id hi=min(center+radius,endFrame()-count);
        const Id lo=min(hi,max(first,center-radius));
        if(tail.empty()||lo==hi) return clamp(center,lo,hi);
        const int overlap=min(count,int(tail.size()/channels));
        const int stride=max(1,hop/160);
        double best=-2;
        Id selected=lo;
        auto score=[&](Id start) {
            auto p=at(start);
            double energy=0,dot=0;
            for(int frame=0;frame<overlap;frame+=stride) {
                for(int ch=0;ch<channels;++ch) {
                    int i=frame*channels+ch;
                    double a=tail[i],b=p[i];
                    dot+=a*b;
                    energy+=a*a+b*b;
                }
            }
            double distance=double(start-center)/radius;
            double similarity=2*dot/(energy+1)-.035*distance*distance;
            if(similarity>best) {best=similarity;selected=start;}
        };
        score(clamp(center,lo,hi));
        const int step=max(1,hop/240);
        for(Id i=lo;i<=hi;i+=step) score(i);
        const Id fineLo=max(lo,selected-step+1),fineHi=min(hi,selected+step-1);
        for(Id i=fineLo;i<=fineHi;++i) score(i);
        return selected;
    }
public:
    TempoSource(Source& src,UINT sampleRate,int channelCount,int rate):
        input(src),channels(channelCount),percent(rate),
        hop(clamp(int(sampleRate/200)*4,64,4096)),radius(hop/2) {
        if(percent!=100) {
            window.reserve(size_t(4)*hop*channels);
            tail.reserve(size_t(hop)*channels);
            block.reserve(size_t(hop)*channels);
        }
    }
    Id mediaFrames(Id outputFrames) const {return outputFrames*percent/100;}
    bool refill() {
        if(percent==100) return input.refill();
        if(used<block.size()) return true;
        const Id center=mediaFrames(produced);
        load(center);
        // Flush the last partial block exactly once, even after a seek near EOF.
        const Id remaining=(endFrame()*100+percent-1)/percent-produced;
        if(remaining<=0) return false;
        const int count=eof?int(min({Id(hop),remaining,endFrame()-first})):hop;
        const Id start=match(center,count);
        auto p=at(start);
        block.assign(p,p+count*channels);
        int overlap=min(count,int(tail.size()/channels));
        for(int f=0;f<overlap;++f) {
            for(int ch=0;ch<channels;++ch) {
                int i=f*channels+ch;
                block[i]=short((int(tail[i])*(overlap-f)+int(block[i])*f)/overlap);
            }
        }
        tail.assign(p+count*channels,at(min(endFrame(),start+count+hop)));
        used=0;
        produced+=count;
        return true;
    }
    const short* consume(UINT32& frames) {
        if(percent==100) return input.consume(frames);
        frames=min(frames,UINT32((block.size()-used)/channels));
        auto p=block.data()+used;
        used+=size_t(frames)*channels;
        return p;
    }
};
}
